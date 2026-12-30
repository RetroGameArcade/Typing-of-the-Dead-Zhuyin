// IME bridge for the web build.
//
// SDL3's Emscripten backend has no composition support (no TEXT_EDITING,
// and TEXT_INPUT only from keypress), so Chinese IME input would never
// reach the game. This bridge owns a real <input> element, listens to
// the browser's composition events, and forwards them into the engine
// through exported C functions that inject synthetic platform events
// (Editing / Text), so the game's judgment, RANK composition clock and
// composition-string drawing work exactly as on Windows.
//
// Platform notes:
// - Windows/macOS Chrome/Edge/Safari: compositionstart/update/end are
//   well behaved; committed text arrives via compositionend + input.
// - Android Chrome + Gboard: composition events exist but the committed
//   text sometimes only shows up in the input event (insertText /
//   insertCompositionText). We diff the input value as a fallback.
// - iOS Safari: composition events fire; the soft keyboard only opens
//   from a user gesture, so the page focuses the input on tap/click.
//
// The engine calls window.TodIme.setEnabled(bool) when text input should
// be on/off (mirrors SDL_StartTextInput/StopTextInput in play.cpp).
(function () {
  'use strict';
  var input = null;
  var enabled = false;
  var explicitFocus = false; // user tapped the page's keyboard button
  var composing = false;
  var lastValue = '';
  var mirror = null;
  var mirrorTimer = 0;
  var lastRefocus = 0;
  var clearTimer = 0;
  var pendingClearValue = null;
  var pending229Timer = 0;
  function cancelPending229(why) {
    if (pending229Timer) { clearTimeout(pending229Timer); pending229Timer = 0; log('229 pending cancelled', why); }
  }
  var log = function () {
    if (window.TodIme && window.TodIme.debug) {
      console.log.apply(console, ['[ime-bridge]'].concat([].slice.call(arguments)));
    }
  };

  function callEngine(name, text) {
    var fn = window['_' + name];
    if (typeof fn !== 'function' && window.Module && typeof Module['_' + name] === 'function') {
      fn = Module['_' + name];
    }
    if (typeof fn !== 'function') { log('engine not ready for', name, JSON.stringify(text)); return false; }
    var len = lengthBytesUTF8(text) + 1;
    var ptr = _malloc(len);
    stringToUTF8(text, ptr, len);
    fn(ptr);
    _free(ptr);
    return true;
  }

  function sendEditing(text) { callEngine('tod_web_ime_editing', text || ''); }
  function sendCommit(text) { if (text) callEngine('tod_web_ime_commit', text); }

  // RANK composition clock, measured here instead of trusting
  // composition events: Android Gboard often sends compositionupdate
  // with empty data, or batches start/update/end at commit time, so
  // the engine's first-non-empty-Editing clock reads ~0 and every
  // word grades A (user report, Pixel 7a). We timestamp the segment's
  // first input activity (229/Process keydown, beforeinput/input
  // composition activity, or compositionstart -- whichever comes
  // first) and pass the elapsed ms with the commit; the engine
  // prefers it over its Editing clock, so desktop composition and
  // this fallback never double-count. Segment rules mirror Windows:
  // each commit ends the segment (segmented commits accumulate in
  // the engine), cancel/erase-to-empty discards it, retyping after a
  // wrong commit starts a fresh segment that counts.
  var segmentStartAt = 0;
  function noteActivity(source) {
    if (!enabled || segmentStartAt) return;
    segmentStartAt = performance.now();
    log('segment start via', source);
  }
  function resetSegment(why) {
    if (segmentStartAt) log('segment reset', why,
      'after', Math.round(performance.now() - segmentStartAt), 'ms');
    segmentStartAt = 0;
  }
  function sendCommitTimed(text, source) {
    if (!text) { resetSegment('empty commit'); return; }
    var ms = segmentStartAt
      ? Math.max(1, Math.round(performance.now() - segmentStartAt)) : 0;
    log('commit', JSON.stringify(text), 'via', source, 'composeMs=', ms);
    segmentStartAt = 0;
    var fn = window._tod_web_ime_commit_timed ||
      (window.Module && Module._tod_web_ime_commit_timed);
    if (typeof fn === 'function') {
      var len = lengthBytesUTF8(text) + 1;
      var ptr = _malloc(len);
      stringToUTF8(text, ptr, len);
      fn(ptr, ms);
      _free(ptr);
    } else {
      sendCommit(text); // older engine build: untimed commit
    }
  }

  // Menu key mapping (touch): Gboard's \u21b5 often arrives as an
  // insertParagraph/insertLineBreak input event instead of a standard
  // Enter keydown, and sometimes both fire for one press. Dedupe so
  // one physical press sends exactly one engine key.
  var lastNavAt = {};
  function sendNavOnce(key, code, keyCode, source) {
    var now = Date.now();
    if (lastNavAt[key] && now - lastNavAt[key] < 400) {
      log('nav dedupe', key, source);
      return;
    }
    lastNavAt[key] = now;
    log('nav', key, 'via', source);
    if (window.TodSendKey) TodSendKey(key, code, keyCode);
  }
  function sendEnterOnce(source) { sendNavOnce('Enter', 'Enter', 13, source); }
  function sendEscapeOnce(source) { sendNavOnce('Escape', 'Escape', 27, source); }
  // Esc via Gboard backspace only in menus: engine text input off,
  // not composing, field empty. In game backspace deletes composition
  // as usual and never becomes Escape.
  function menuBackspaceIsEscape() {
    return !enabled && !composing && input && input.value === '';
  }

  // Visible composition preview (touch only): Gboard's composing text
  // is not reliably rendered inside the input itself, so mirror the
  // current segment in a readout above the field.
  function showMirror(text, holdMs) {
    if (!mirror) return;
    clearTimeout(mirrorTimer);
    mirror.textContent = text || '';
    mirror.style.display = text ? 'block' : 'none';
    if (text && holdMs) {
      mirrorTimer = setTimeout(function () {
        if (!composing) { mirror.textContent = ''; mirror.style.display = 'none'; }
      }, holdMs);
    }
  }


  // Clear the field shortly after a commit is judged, so committed
  // words do not accumulate into a permanent row (user report), while
  // still showing the committed text briefly (clearing instantly made
  // Android input look like nothing was typed). If the next
  // composition starts before the timer fires, compositionstart
  // clears the stale value first (see below).
  function scheduleClear() {
    clearTimeout(clearTimer);
    pendingClearValue = input.value;
    clearTimer = setTimeout(function () {
      if (!composing && input.value === pendingClearValue) {
        input.value = ''; lastValue = '';
      }
      pendingClearValue = null;
    }, 500);
  }
  function clearNowIfPending() {
    if (pendingClearValue !== null && input.value === pendingClearValue) {
      clearTimeout(clearTimer);
      input.value = ''; lastValue = '';
    }
    pendingClearValue = null;
  }

  function ensureInput() {
    if (input) return input;
    input = document.createElement('input');
    input.type = 'text';
    input.id = 'tod-ime-input';
    input.autocomplete = 'off';
    input.lang = 'zh-Hant';
    input.setAttribute('inputmode', 'text');
    input.setAttribute('enterkeyhint', 'enter');
    // NOTE: do not set autocorrect/autocapitalize/spellcheck off here:
    // on Android Chrome that can push Gboard out of composing mode so
    // every Zhuyin key commits immediately and nothing ever shows.
    // Nearly invisible on desktop but focusable/tappable: iOS/Android
    // refuse the soft keyboard for display:none / visibility:hidden /
    // readonly inputs. On touch devices make it a real visible field
    // above the bottom bar so the composition is readable and the tap
    // target is obvious.
    var touch = window.matchMedia && window.matchMedia('(pointer: coarse)').matches;
    input.style.cssText = touch
      ? 'position:absolute;left:50%;bottom:8px;transform:translateX(-50%);' +
        'width:80%;max-width:560px;height:40px;opacity:1;font-size:16px;text-align:center;' +
        'z-index:45;border:1px solid #555;border-radius:8px;outline:none;' +
        'background:rgba(20,20,20,.45);color:#fff;caret-color:#fff;'
      : 'position:absolute;left:50%;bottom:8px;transform:translateX(-50%);' +
        'width:60%;max-width:560px;height:40px;opacity:0.01;font-size:16px;' +
        'z-index:30;border:0;outline:none;background:transparent;color:transparent;caret-color:transparent;';
    input.placeholder = '請輸入注音';
    input.setAttribute('aria-label', '中文輸入');
    // Inside #app so the input stays in the fullscreen subtree and
    // moves with the visual-viewport-sized app box above the keyboard.
    (document.getElementById('app') || document.body).appendChild(input);
    if (touch) {
      mirror = document.createElement('div');
      mirror.id = 'tod-ime-mirror';
      mirror.style.cssText = 'position:absolute;left:50%;bottom:56px;' +
        'transform:translateX(-50%);max-width:80%;padding:6px 14px;display:none;' +
        'font-size:22px;text-align:center;z-index:45;border-radius:8px;pointer-events:none;' +
        'background:rgba(20,20,20,.6);color:#fff;white-space:nowrap;overflow:hidden;';
      (document.getElementById('app') || document.body).appendChild(mirror);
    }

    input.addEventListener('compositionstart', function (e) {
      cancelPending229('compositionstart');
      clearNowIfPending();
      composing = true;
      noteActivity('compositionstart');
      log('compositionstart', JSON.stringify(e.data || ''));
      showMirror(e.data || '');
      sendEditing(e.data || '');
    });
    input.addEventListener('compositionupdate', function (e) {
      composing = true;
      noteActivity('compositionupdate');
      log('compositionupdate', JSON.stringify(e.data || ''));
      showMirror(e.data || '');
      sendEditing(e.data || '');
    });
    input.addEventListener('compositionend', function (e) {
      composing = false;
      log('compositionend', JSON.stringify(e.data || ''));
      if (!enabled && (e.data === '\n' || e.data === '\r\n' || e.data === '\r')) {
        sendEnterOnce('compositionend:newline');
        lastValue = input.value;
        return;
      }
      // Order matters: clear composition first (engine stashes the
      // segment duration), then commit, mirroring Windows SDL.
      sendEditing('');
      if (e.data) sendCommitTimed(e.data, 'compositionend');
      else resetSegment('compositionend empty (cancel)');
      showMirror(e.data || '', 600);
      // Keep the committed text visible briefly, then clear once the
      // hit has registered (scheduleClear); never accumulate.
      lastValue = input.value;
      if (e.data) scheduleClear();
    });
    input.addEventListener('beforeinput', function (e) {
      log('beforeinput', e.inputType, JSON.stringify(e.data), 'composing=', composing);
      if (e.inputType !== 'insertParagraph' && e.inputType !== 'insertLineBreak') cancelPending229('beforeinput:' + e.inputType);
      // Gboard \u21b5: newline insert instead of Enter keydown. Outside
      // composition it means confirm; cancel the newline and forward.
      if (!composing && !e.isComposing &&
          (e.inputType === 'insertParagraph' || e.inputType === 'insertLineBreak' ||
           (e.inputType === 'insertText' && (e.data === '\n' || e.data === '\r\n' || e.data === '\r')))) {
        cancelPending229('beforeinput:enter');
        e.preventDefault();
        e.stopPropagation();
        sendEnterOnce('beforeinput:' + e.inputType);
        return;
      }
      if (e.inputType === 'insertCompositionText' ||
          (e.inputType === 'insertText' && e.data &&
           e.data !== '\n' && e.data !== '\r\n' && e.data !== '\r'))
        noteActivity('beforeinput:' + e.inputType);
      if (e.data && (composing || e.inputType === 'insertCompositionText')) showMirror(e.data);
    });
    input.addEventListener('input', function (e) {
      log('input', e.inputType, JSON.stringify(e.data), 'value=', JSON.stringify(input.value), 'composing=', composing);
      if (e.inputType !== 'insertParagraph' && e.inputType !== 'insertLineBreak') cancelPending229('input:' + e.inputType);
      if (composing || e.isComposing) {
        noteActivity('input:' + e.inputType);
        // Android sometimes delivers the segment only here (empty
        // compositionupdate data): mirror it and feed the engine.
        var seg = e.data || input.value.slice(lastValue.length) || input.value;
        if (seg) { showMirror(seg); sendEditing(seg); }
        return;
      }
      if (e.inputType === 'insertParagraph' || e.inputType === 'insertLineBreak' ||
          (e.inputType === 'insertText' && (e.data === '\n' || e.data === '\r\n' || e.data === '\r'))) {
        cancelPending229('input:enter');
        // Gboard enter that bypassed beforeinput cancellation.
        input.value = input.value.replace(/[\r\n]+$/, '');
        sendEnterOnce('input:' + e.inputType);
      } else if (e.inputType === 'insertText' && e.data) {
        // Direct commit without composition (e.g. Gboard candidate tap
        // on some Android builds, or a physical keyboard character).
        // The segment clock started at the first 229/beforeinput
        // activity, so candidate-selection time still counts.
        sendCommitTimed(e.data, 'input:insertText');
        showMirror(e.data, 600);
        scheduleClear();
      } else if (e.inputType === 'deleteContentBackward') {
        if (input.value === '') resetSegment('erased to empty');
        if (menuBackspaceIsEscape() && lastValue.length === 0) {
          // Menu state, nothing to delete: Gboard \u232b means Esc/back.
          sendEscapeOnce('input:deleteContentBackward');
        } else if (lastValue.length === 0) {
          // Only forward when deleting past the visible history, so
          // erasing shown text does not send stray engine backspaces.
          callEngine('tod_web_ime_backspace', '');
        }
      }
      lastValue = input.value;
    });
    var NAV = { Enter: ['Enter', 13], Escape: ['Escape', 27],
      ArrowUp: ['ArrowUp', 38], ArrowDown: ['ArrowDown', 40],
      ArrowLeft: ['ArrowLeft', 37], ArrowRight: ['ArrowRight', 39] };
    input.addEventListener('keydown', function (e) {
      log('keydown', e.key, e.keyCode, 'composing=', composing);
      if (enabled && (e.keyCode === 229 || e.key === 'Process' ||
          e.key === 'Unidentified' ||
          (e.key && e.key.length === 1 && e.key !== ' ')))
        noteActivity('keydown:' + (e.keyCode === 229 ? '229' : e.key));
      // Standard Enter first, even if keyCode is 229: in menus (not
      // composing) it is confirm, never candidate selection.
      if (e.key === 'Enter' && !composing && !e.isComposing) {
        cancelPending229('keydown:Enter');
        e.preventDefault(); e.stopPropagation();
        sendEnterOnce('keydown:Enter');
        return;
      }
      // Gboard \u21b5 on Android Chrome often arrives ONLY as keydown
      // keyCode 229 / key 'Unidentified' with no beforeinput (single-line
      // input suppresses the newline insert), indistinguishable from a
      // Zhuyin key at keydown time. In menu state with an empty field,
      // wait briefly: a Zhuyin key starts composition / input almost
      // immediately (which cancels this), a lone 229 with nothing after
      // it is the enter key.
      if (!enabled && !composing && !e.isComposing && input.value === '' &&
          (e.keyCode === 229 || e.key === 'Process' || e.key === 'Unidentified')) {
        e.stopPropagation();
        cancelPending229('rearm');
        pending229Timer = setTimeout(function () {
          pending229Timer = 0;
          if (!enabled && !composing && input.value === '') sendEnterOnce('keydown:229-lone');
        }, 300);
        return;
      }
      if (e.key === 'Backspace' && menuBackspaceIsEscape()) {
        e.preventDefault();
        e.stopPropagation();
        sendEscapeOnce('keydown:Backspace');
        return;
      }
      // SDL's Emscripten key handler preventDefaults keydowns while its
      // text input is off (title/menus). On Android that cancels the
      // Gboard composition (keyCode 229) before any text appears, so
      // composition keys must never reach SDL.
      if (composing || e.isComposing || e.keyCode === 229 ||
          e.key === 'Process' || e.key === 'Unidentified') {
        if (e.key === 'Escape' && composing) {
          // Escape cancels the composition in the browser; tell the
          // engine so its RANK clock discards the segment (as Windows).
          log('escape during composition');
          resetSegment('escape cancel');
          callEngine('tod_web_ime_cancel', '');
        }
        e.stopPropagation();
        return;
      }
      if (NAV[e.key] && window.TodSendKey) {
        // Forward menus/title keys to the engine ourselves (soft
        // keyboard Enter often arrives as 229 and never reaches SDL).
        // Enter/Escape dedupe against the input-event paths above.
        e.preventDefault();
        e.stopPropagation();
        if (e.key === 'Enter') sendEnterOnce('keydown:Enter');
        else if (e.key === 'Escape') sendEscapeOnce('keydown:Escape');
        else TodSendKey(e.key, NAV[e.key][0], NAV[e.key][1]);
      }
      // Other keys (F8/F9, letters) bubble to SDL as before.
    });
    input.addEventListener('keyup', function (e) {
      if (e.key === 'Enter' && !composing && !e.isComposing) {
        e.stopPropagation();
        sendEnterOnce('keyup:Enter'); // deduped against keydown/input paths
        return;
      }
      if (composing || e.isComposing || e.keyCode === 229 ||
          e.key === 'Process' || e.key === 'Unidentified') e.stopPropagation();
    });
    input.addEventListener('focus', function () {
      log('focus');
      if (touch) explicitFocus = true; // tapped the field directly
    });
    input.addEventListener('blur', function () {
      log('blur');
      // Do NOT clear explicitFocus here: tapping the canvas focuses it
      // (tabindex) and blurs us; the setEnabled guard then refocuses.
      // Clearing the flag on blur was what left menus unfocused.
    });
    return input;
  }

  window.TodIme = {
    debug: /[?&]debug=1/.test(location.search),
    setEnabled: function (on) {
      on = !!on;
      if (on === enabled && input) {
        // Focus guard: if something stole focus while text input is on
        // (or the user explicitly opened the keyboard), take it back,
        // throttled. The engine calls this every frame.
        if ((enabled || explicitFocus) && document.activeElement !== input &&
            document.hasFocus()) {
          var now = Date.now();
          if (now - lastRefocus > 500) { lastRefocus = now; log('refocus guard'); input.focus(); }
        }
        return;
      }
      enabled = on;
      if (!enabled) resetSegment('text input off');
      log('setEnabled', enabled);
      var el = ensureInput();
      if (enabled) {
        if (!composing) { el.value = ''; lastValue = ''; showMirror(''); }
        // Desktop: focus immediately so the physical IME attaches.
        // Mobile: focus() outside a user gesture will not open the
        // keyboard; the page's tap handler calls focus() again.
        el.focus();
      } else if (document.activeElement === el && !explicitFocus) {
        el.blur();
      }
    },
    focus: function () {
      // Called synchronously from the page's keyboard button / tap
      // handler: Android Chrome only opens the soft keyboard when
      // focus() happens inside the user-gesture call stack.
      var el = ensureInput();
      explicitFocus = true;
      el.focus();
    },
    isEnabled: function () { return enabled; },
    isComposing: function () { return composing; },
    segmentAgeMs: function () {
      return segmentStartAt ? Math.round(performance.now() - segmentStartAt) : -1;
    }
  };
})();
