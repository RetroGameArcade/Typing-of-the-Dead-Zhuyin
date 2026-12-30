// Asset loader (staged async prefetch + on-demand sound decode).
//
// Emscripten lazy files use synchronous XHR, which modern browsers ban
// on the main thread (verified: Chrome aborts createLazyFile). So this
// loader downloads asynchronously before main() starts:
//   priority: everything except sound/ ~123MB, into MEMFS, then boot.
//   background: sound/ as Opus (~56MB) downloaded into JS memory only.
// Sound is NOT all decoded up front: decoding 1,314 files back to WAV
// in MEMFS (~442MB on top of the priority data) black-screened a
// Pixel 7a (wasm heap / GPU pressure). Instead the engine asks for a
// file when it actually plays it (TodAssets.requestSound, called from
// SoundDriver on a missing file); we decode that one Opus to a WAV in
// MEMFS and the engine's pending-retry starts BGM/voice when it lands.
// Decoded WAVs live in a bounded LRU cache (48MB); the engine copies
// PCM into its channels on Open, so evicting a file never cuts audio
// that is already playing, and a later re-request just re-decodes.
// Common SE + menu/chapter-1 BGM are pre-decoded for zero-latency hits.
(function () {
  'use strict';
  function ensureDirs(path, made) {
    var parts = path.split('/').slice(0, -1);
    var cur = '';
    parts.forEach(function (p) {
      cur += '/' + p;
      if (!made[cur]) {
        made[cur] = true;
        try { FS.mkdir(cur); } catch (e) {}
      }
    });
  }

  // ---- Opus store + bounded decoded-WAV cache ----
  var DECODED_CAP = 48 * 1048576;
  var opusStore = {};   // lowercased wav path -> {buf, dest, rank}
  var decoded = {};     // lowercased wav path -> {size, at, dest}
  var decodedBytes = 0;
  var decodeChain = Promise.resolve();
  var madeDirs = {};
  var decodeCtx = null;

  function opusToWav(buf) {
    if (!decodeCtx) decodeCtx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 22050 });
    return decodeCtx.decodeAudioData(buf.slice(0)).then(function (audio) {
      var ch = audio.numberOfChannels, frames = audio.length, rate = audio.sampleRate;
      var chans = [];
      for (var c = 0; c < ch; c++) chans.push(audio.getChannelData(c));
      var out = new DataView(new ArrayBuffer(44 + frames * ch * 2));
      function str(off, s) { for (var i = 0; i < s.length; i++) out.setUint8(off + i, s.charCodeAt(i)); }
      str(0, 'RIFF'); out.setUint32(4, 36 + frames * ch * 2, true); str(8, 'WAVEfmt ');
      out.setUint32(16, 16, true); out.setUint16(20, 1, true); out.setUint16(22, ch, true);
      out.setUint32(24, rate, true); out.setUint32(28, rate * ch * 2, true);
      out.setUint16(32, ch * 2, true); out.setUint16(34, 16, true);
      str(36, 'data'); out.setUint32(40, frames * ch * 2, true);
      // Interleave in slices, yielding to the frame loop: a 3-minute BGM
      // is ~4M frames and a single synchronous pass hitches the game
      // (and on phones starves rendering) for hundreds of ms.
      var SLICE = 262144;
      function slice(start) {
        var end = Math.min(frames, start + SLICE);
        var off = 44 + start * ch * 2;
        for (var i = start; i < end; i++) {
          for (var c2 = 0; c2 < ch; c2++) {
            var v = Math.max(-1, Math.min(1, chans[c2][i]));
            out.setInt16(off, v < 0 ? v * 32768 : v * 32767, true);
            off += 2;
          }
        }
        if (end < frames) return new Promise(function (r) { setTimeout(r, 0); }).then(function () { return slice(end); });
        return new Uint8Array(out.buffer);
      }
      return slice(0);
    });
  }

  function evictDecoded(keepKey) {
    if (decodedBytes <= DECODED_CAP) return;
    var now = Date.now();
    var keys = Object.keys(decoded).sort(function (a, b) { return decoded[a].at - decoded[b].at; });
    for (var i = 0; i < keys.length && decodedBytes > DECODED_CAP; i++) {
      var k = keys[i];
      if (k === keepKey) continue;
      // Grace period: a just-decoded file may not have been Opened by
      // the engine's 500ms pending-retry yet.
      if (now - decoded[k].at < 10000) continue;
      try { FS.unlink(decoded[k].dest); } catch (e) {}
      decodedBytes -= decoded[k].size;
      delete decoded[k];
    }
  }

  // Decode one stored Opus into MEMFS (serialised: one at a time bounds
  // the transient float32 AudioBuffer, ~32MB for the longest BGM).
  function decodeOne(key) {
    var entry = opusStore[key];
    if (!entry || decoded[key]) return Promise.resolve();
    return opusToWav(entry.buf).then(function (wav) {
      ensureDirs(entry.dest, madeDirs);
      FS.writeFile(entry.dest, wav);
      decoded[key] = { size: wav.byteLength, at: Date.now(), dest: entry.dest };
      decodedBytes += wav.byteLength;
      evictDecoded(key);
    }).catch(function (e) {
      console.warn('[assets] decode failed', key, e && e.message);
    });
  }
  function queueDecode(key, front) {
    if (decoded[key] || !opusStore[key]) return;
    if (front) {
      // Engine is waiting on this file: run it next, ahead of preloads
      // already queued behind the current decode.
      var prev = decodeChain;
      decodeChain = prev.then(function () { return decodeOne(key); });
    } else {
      decodeChain = decodeChain.then(function () { return decodeOne(key); });
    }
  }

  function download(url, dest, made) {
    return fetch(url).then(function (r) {
      if (!r.ok) throw new Error(url + ' HTTP ' + r.status);
      return r.arrayBuffer();
    }).then(function (buf) {
      ensureDirs(dest, made);
      FS.writeFile(dest, new Uint8Array(buf));
      return buf.byteLength;
    });
  }
  function pool(items, workers, fn, onProgress) {
    var i = 0, done = 0;
    function next() {
      if (i >= items.length) return Promise.resolve();
      var item = items[i++];
      return fn(item).then(function () {
        done++;
        if (onProgress) onProgress(done, items.length);
        return next();
      });
    }
    var runners = [];
    for (var k = 0; k < workers; k++) runners.push(next());
    return Promise.all(runners);
  }

  var earlyBgm = ['ITEM_SELECT','HOD1_ADV','ST1','ST1_AR','ADV_AR','TRA_MOD','CLR','CLR_AR','OVR_AR','NAME','NAM_AR'];
  function soundRank(p) {
    if (p.indexOf('sound/SE/COMMON') === 0 || p.indexOf('sound/SE/STAGE1') === 0 ||
        p.indexOf('sound/SE/TYPOD') === 0 || p.indexOf('sound/SE/START') === 0) return 0;
    if (p.indexOf('sound/bgm/') === 0 && earlyBgm.indexOf(p.split('/').pop().replace(/\.(wav|opus)$/i, '')) >= 0) return 1;
    if (p.indexOf('sound/voice/st1/') === 0 || p.indexOf('sound/voice/com/') === 0 ||
        p === 'sound/voice/org/title_tod.opus') return 2;
    if (p.indexOf('sound/SE/') === 0) return 3;
    if (p.indexOf('sound/voice/org/') === 0) return 4;
    return 5;
  }
  // Pre-decode only what chapter 1 needs immediately: common/stage1 SE
  // (hit latency) + menu and chapter-1 BGM. Everything else decodes on
  // first request; BGM/voice pending-retry covers the decode gap.
  function preloadDecode(p) {
    if (soundRank(p) === 0) return true;
    var name = p.split('/').pop().replace(/\.(wav|opus)$/i, '');
    return p.indexOf('sound/bgm/') === 0 &&
      (name === 'ITEM_SELECT' || name === 'HOD1_ADV' || name === 'ST1' || name === 'ST1_AR');
  }

  window.TodAssets = {
    // Called by the engine (EM_ASM) when a sound file is missing.
    requestSound: function (path) {
      var key = String(path).replace(/\\/g, '/').replace(/^\.?\//, '').toLowerCase();
      if (decoded[key]) { decoded[key].at = Date.now(); return; }
      queueDecode(key, true);
    },
    // Diagnostics for tests: bounded-memory evidence.
    stats: function () {
      var opusBytes = 0;
      Object.keys(opusStore).forEach(function (k) { opusBytes += opusStore[k].buf.byteLength; });
      return { opusFiles: Object.keys(opusStore).length, opusMB: Math.round(opusBytes / 104857.6) / 10,
               decodedFiles: Object.keys(decoded).length,
               decodedMB: Math.round(decodedBytes / 104857.6) / 10,
               decodedCapMB: DECODED_CAP / 1048576 };
    },
    preRun: function (baseUrl, manifestUrl) {
      return function () {
        var Module = window.Module;
        Module.addRunDependency('tod-assets');
        var made = {};
        try { FS.mkdir('/game'); } catch (e) {}
        // Default to the Zhuyin language pack, same as the PC package.
        try { FS.writeFile('/todi18n_save.bin.typing.ini', 'language=zh-TW\n'); } catch (e) {}
        fetch(manifestUrl)
          .then(function (r) { return r.json(); })
          .then(function (files) {
            var priority = files.filter(function (f) { return f.path.indexOf('sound/') !== 0; });
            var background = files.filter(function (f) { return f.path.indexOf('sound/') === 0; });
            var totalMB = Math.round(priority.reduce(function (s, f) { return s + f.size; }, 0) / 1048576);
            console.log('[assets] priority', priority.length, 'files ~' + totalMB + 'MB; background sound', background.length);
            if (Module.setStatus) Module.setStatus('下載遊戲資料中（約 ' + totalMB + 'MB）…');
            var jobs = priority.map(function (f) {
              return {
                url: baseUrl + '/' + f.path.split('/').map(encodeURIComponent).join('/'),
                dest: '/game/' + f.path
              };
            });
            jobs.push({ url: 'typing_reference.bank', dest: '/game/typing_reference.bank' });
            return pool(jobs, 8, function (j) {
              return download(j.url, j.dest, made);
            },
              function (done, total) {
                if (done % 100 === 0 && Module.setStatus) {
                  Module.setStatus('下載遊戲資料中 ' + done + '/' + total + '…');
                }
              }).then(function () {
                console.log('[assets] priority done, starting engine; sound in background');
                Module.removeRunDependency('tod-assets');
                background.sort(function (a, b) {
                  var r = soundRank(a.path) - soundRank(b.path);
                  if (r) return r;
                  return earlyBgm.indexOf(a.path.split('/').pop().replace(/\.(wav|opus)$/i, '')) - earlyBgm.indexOf(b.path.split('/').pop().replace(/\.(wav|opus)$/i, ''));
                });
                pool(background, 6, function (f) {
                  var url = baseUrl + '/' + f.path.split('/').map(encodeURIComponent).join('/');
                  var wavPath = f.path.replace(/\.opus$/i, '.wav');
                  var attempt = function (n) {
                    return fetch(url).then(function (r) {
                      if (!r.ok) throw new Error(url + ' HTTP ' + r.status);
                      return r.arrayBuffer();
                    }).catch(function (e) {
                      if (n >= 3) throw e;
                      return new Promise(function (r) { setTimeout(r, 2000 * n); }).then(function () { return attempt(n + 1); });
                    });
                  };
                  return attempt(1).then(function (buf) {
                    var key = wavPath.toLowerCase();
                    opusStore[key] = { buf: buf, dest: '/game/' + wavPath, rank: soundRank(f.path) };
                    if (preloadDecode(f.path)) queueDecode(key, false);
                  }).catch(function (e) {
                    console.warn('[assets] sound failed', f.path, e.message);
                  });
                }, function (done, total) {
                  if (done % 50 === 0 && Module.setStatus)
                    Module.setStatus('音效背景載入中 ' + done + '/' + total + '（先到的先有聲）');
                  if (done === total) {
                    console.log('[assets] sound complete', total, JSON.stringify(window.TodAssets.stats()));
                    if (Module.setStatus) Module.setStatus('');
                  }
                });
              });
          })
          .catch(function (err) {
            console.error('[assets] failed', err);
            if (Module.setStatus) Module.setStatus('遊戲資料下載失敗：' + err.message);
            Module.removeRunDependency('tod-assets');
          });
      };
    }
  };
})();
