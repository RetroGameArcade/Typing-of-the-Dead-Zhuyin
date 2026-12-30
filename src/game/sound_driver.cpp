#include "game/typing_sound_groups.h"
#include "sound_driver.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace game {

namespace {
int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Web: sound ships as Opus and is decoded to WAV on demand by the page
// (asset-loader.js), bounded by an LRU cache, instead of decoding all
// 442MB up front into MEMFS (which OOM-black-screened phones). When a
// file is missing, ask the page to decode that one file; BGM/voice then
// start via RetryPending, SE plays from the next hit.
void RequestWebSound(const std::string& path) {
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (window.TodAssets && TodAssets.requestSound) TodAssets.requestSound(UTF8ToString($0)); },
           path.c_str());
#else
    (void)path;
#endif
}
}  // namespace

void SoundDriver::NotePlayResult(int channel, const std::string& path, bool loop, LoopRegion region, bool ok) {
    Pending* p = channel == kSndBgmChannel ? &pendingBgm_
                 : channel == kSndVoiceChannel ? &pendingVoice_ : nullptr;
    if (ok) {
        if (p) p->active = false;
        return;
    }
    RequestWebSound(path);  // SE included: decode now, next hit plays
    if (!p) return;
#ifdef __EMSCRIPTEN__
    // The file is probably still downloading (staged web loading); keep the request for RetryPending.
    // A fallback attempt right after this one overwrites/clears it, so only the final failure sticks.
    const bool sameRequest = p->active && p->path == path;
    p->path = path;
    p->loop = loop;
    p->region = region;
    p->group = curGroup_;
    if (!sameRequest) { p->sinceMs = NowMs(); p->attempts = 0; }  // voice expiry anchored to first failure
    p->active = true;
    if (!sameRequest) fprintf(stderr, "sound pending (file not arrived yet): %s\n", path.c_str());
#else
    (void)path; (void)loop; (void)region;
#endif
}

void SoundDriver::RetryPending() {
    if (!pendingBgm_.active && !pendingVoice_.active) return;
    const int64_t now = NowMs();
    if (now - lastRetryMs_ < 500) return;
    lastRetryMs_ = now;
    // A voice line replayed long after its subtitle is worse than silence; drop it after 15 s.
    if (pendingVoice_.active && now - pendingVoice_.sinceMs > 15000) pendingVoice_.active = false;
    struct Job { Pending* slot; int channel; };
    for (Job job : {Job{&pendingBgm_, kSndBgmChannel}, Job{&pendingVoice_, kSndVoiceChannel}}) {
        if (!job.slot->active) continue;
        if (job.channel == kSndBgmChannel && pendingSuspended_) continue;
        if (b_.IsPlaying(job.channel)) { job.slot->active = false; continue; }
        const Pending req = *job.slot;
        // Keep the slot active through PlayFile: NotePlayResult clears it on success and
        // recognises the same request on failure (no log spam, voice expiry stays anchored).
        const int savedGroup = curGroup_;
        curGroup_ = req.group;
        const bool ok = PlayFile(req.path, req.loop, job.channel, 0xFFFFFFFF, req.region);
        curGroup_ = savedGroup;
        if (ok) fprintf(stderr, "sound pending arrived, now playing: %s\n", req.path.c_str());
        else if (++job.slot->attempts % 10 == 1)
            fprintf(stderr, "sound pending retry still missing: %s\n", req.path.c_str());
    }
}

bool SoundDriver::InRing(int ch) const {
    for (const Slot& s : ring_)
        if (s.channel == ch) return true;
    return false;
}

void SoundDriver::PushRing(int ch, uint32_t id) {
    ring_[ringPos_].id = id;
    ring_[ringPos_].channel = ch;
    if (++ringPos_ > 5) ringPos_ = 0;
}

// 0x004AC020
bool SoundDriver::PlayFile(const std::string& path, bool loop, int channel, uint32_t id, LoopRegion region) {
    const bool customLoop = region.startFrame || region.endFrame || region.sampleRate;
    if (customLoop && (!loop || !region.sampleRate || region.startFrame >= region.endFrame)) return false;
    if (channel == kSndBgmChannel) {
        bgmLoop_ = loop;
        previewMusicId_ = 0;
        previewMusicPaused_ = previewResumeOnActivate_ = false;
    }
    // Free finished SE channels that are not cached in the ring.
    for (int ch = 0; ch < kSndSeChannels; ++ch)
        if (!b_.IsPlaying(ch) && !InRing(ch)) b_.Release(ch);

    int ch = channel;
    if (channel == kSndAutoChannel) {
        ch = -1;
        for (int c = 0; c < kSndSeChannels; ++c) {
            if (!b_.IsPlaying(c) && !InRing(c)) {
                ch = c;
                break;
            }
        }
        if (ch < 0) return false;  // all 15 busy or cached
    } else if (static_cast<uint32_t>(channel) >= kSndChannels) {
        return false;
    }

    // Reuse a cached buffer of the same id (one-shots only): duplicate it into ch and play.
    if (id != 0xFFFFFFFF && !loop) {
        for (const Slot& s : ring_) {
            if (s.id == id && b_.Duplicate(s.channel, ch)) {
                Assign(ch, path);  // port volume setting
                b_.Play(ch, false);
                PushRing(s.channel, id);  // the source channel is pushed again, not ch
                return true;
            }
        }
    }

    if (channel == kSndAutoChannel) {
        b_.Open(ch, path, false);  // result ignored by the original
        Assign(ch, path);  // port volume setting
    } else {
        if (b_.IsPlaying(channel)) {
            b_.Pause(channel);
            b_.Stop(channel);
        }
        b_.Release(channel);
        b_.Open(channel, path, channel == kSndBgmChannel);  // BGM: Snd_OpenChannel(15, path, 1, 3000)
        Assign(channel, path);  // port volume setting
    }
    if (customLoop && !b_.SetLoopRegion(ch, region.startFrame, region.endFrame, region.sampleRate)) {
        b_.Release(ch);
        NotePlayResult(channel, path, loop, region, false);
        return false;
    }
    if (channel == kSndAutoChannel) {
        PushRing(ch, id);
        if (loop && nLoops_ < 6) {
            loops_[nLoops_].channel = ch;
            loops_[nLoops_].id = id;
            ++nLoops_;
        }
    }
    const bool ok = b_.Play(ch, loop);
    NotePlayResult(channel, path, loop, region, ok);
    return ok;
}

// port volume settings (not in the original)
SoundDriver::Category SoundDriver::Classify(int channel, const std::string& path) {
    if (channel == kSndBgmChannel) return kMusic;
    std::string u;
    for (char c : path) u += static_cast<char>(toupper(static_cast<unsigned char>(c)));
    return kSfx;
}

void SoundDriver::SetGroupGains(const float gains[kTypingSoundGroups]) {
    for (int g = 0; g < kTypingSoundGroups; ++g) groupGain_[g] = gains[g];
    for (int ch = 0; ch < kSndChannels; ++ch) ApplyGain(ch);
}

void SoundDriver::SetVolumes(const Volumes& v) {
    vol_ = v;
    for (int ch = 0; ch < kSndChannels; ++ch) ApplyGain(ch);
}

// 0x004AC220
void SoundDriver::StopLoopedSe() {
    for (int i = 0; i < nLoops_; ++i) b_.Stop(loops_[i].channel);
    nLoops_ = 0;
}

// 0x004ABF80
void SoundDriver::Command(uint32_t cmd) {
    switch (cmd) {
    case 0x2A0:
        pendingSuspended_ = true;
        b_.Pause(kSndBgmChannel);
        return;
    case 0x3A0:
        pendingSuspended_ = false;
        if (!b_.Play(kSndBgmChannel, bgmLoop_)) lastRetryMs_ = 0;  // let RetryPending fire at once
        return;
    case 0x300A0:
    case 0x1100A0:
        // The original pauses/stops only the channels that are NOT playing (status test inverted); the release
        // of 0..14 that follows stops everything anyway.
        for (int ch = 0; ch < kSndSeChannels; ++ch) {
            if (!b_.IsPlaying(ch)) {
                b_.Pause(ch);
                b_.Stop(ch);
            }
        }
        for (int ch = 0; ch < kSndSeChannels; ++ch) b_.Release(ch);
        // Released channels must not occupy the loop registry or stop unrelated sounds after reuse.
        nLoops_ = 0;
        return;
    default:
        return;  // 0x100A0 (all sound off), 0x800A0 / 0x900A0 (stereo / mono?) are ignored on PC
    }
}

// 0x00401000
void SoundDriver::StopSlot(int slot) {
    if (slot == 0) {
        previewMusicId_ = 0;
        previewMusicPaused_ = previewResumeOnActivate_ = false;
        if (pendingBgm_.active) fprintf(stderr, "sound pending cleared by stop: %s\n", pendingBgm_.path.c_str());
        pendingBgm_.active = false;
        b_.Stop(kSndBgmChannel);
        b_.Release(kSndBgmChannel);
    } else if (slot == 1) {
        pendingVoice_.active = false;
        b_.Stop(kSndVoiceChannel);
        b_.Release(kSndVoiceChannel);
    } else {
        for (int ch = 0; ch < kSndChannels; ++ch)
            if (b_.IsPlaying(ch)) b_.Stop(ch);
        nLoops_ = 0;
    }
}

// 0x0041D350
void SoundDriver::StopAll() {
    b_.Stop(kPreviewEffectChannel);
    b_.Release(kPreviewEffectChannel);
    curBgm_ = 0;
    StopSlot(slotBgm_);
    StopSlot(slotVoice_);
    for (int i = 1; i < 8; ++i) Command(0x1100A0);
}

// 0x0049E780 (WM_ACTIVATEAPP)
void SoundDriver::OnActivate(bool active) {
    if (previewMusicId_) {
        // An update dialog may temporarily suspend audio. Preserve both one-shot playback and an explicit Pause.
        if (active) {
            if (previewResumeOnActivate_) b_.Play(kSndBgmChannel, false);
            previewResumeOnActivate_ = false;
        } else {
            previewResumeOnActivate_ = b_.IsPlaying(kSndBgmChannel);
            if (previewResumeOnActivate_) b_.Pause(kSndBgmChannel);
            StopSlot(1);
            Command(0x300A0);
        }
        return;
    }
    if (active) {
        Command(0x3A0);
    } else {
        Command(0x2A0);
        StopSlot(1);
        Command(0x300A0);
    }
}

bool SoundDriver::PreviewMusic(const SoundTable& table, uint32_t id, bool restart) {
    const auto request = ResolveSound(table, id);
    if (request.action != SoundAction::PlayFile || request.channel != kSndBgmChannel) return false;
    if (!restart && previewMusicId_ == id) {
        if (b_.IsPlaying(kSndBgmChannel)) return true;
        // Only Pause preserves a position. A finished/reset track must start at the beginning, including when the
        // backend still has a queued-but-drained buffer after a suspend/finish race.
        if (!previewMusicPaused_) b_.Stop(kSndBgmChannel);
        previewMusicPaused_ = previewResumeOnActivate_ = false;
        return b_.Play(kSndBgmChannel, false);
    }
    if (!PlayFile(request.path, false, kSndBgmChannel, 0xFFFFFFFF) &&
        (request.fallbackPath.empty() || !PlayFile(request.fallbackPath, false, kSndBgmChannel, 0xFFFFFFFF))) return false;
    previewMusicId_ = curBgm_ = id;
    return true;
}

void SoundDriver::PausePreviewMusic(uint32_t id) {
    if (previewMusicId_ != id || !b_.IsPlaying(kSndBgmChannel)) return;
    b_.Pause(kSndBgmChannel);
    previewMusicPaused_ = true;
    previewResumeOnActivate_ = false;
}

void SoundDriver::ResetPreviewMusic(uint32_t id) {
    if (previewMusicId_ != id) return;
    b_.Stop(kSndBgmChannel);
    previewMusicPaused_ = previewResumeOnActivate_ = false;
}

bool SoundDriver::PreviewEffect(const SoundTable& table, uint32_t id) {
    const auto request = ResolveSound(table, id);
    if (request.action != SoundAction::PlayFile || request.channel == kSndBgmChannel || request.stopLoopedSe)
        return false;
    // Dedicated channel prevents gameplay ring reuse or a voice/SE stop command from altering the selected music.
    return PlayFile(request.path, false, kPreviewEffectChannel, 0xFFFFFFFF) ||
        (!request.fallbackPath.empty() && PlayFile(request.fallbackPath, false, kPreviewEffectChannel, 0xFFFFFFFF));
}

void SoundDriver::StopPreviews() {
    if (previewMusicId_) {
        StopSlot(0);
        curBgm_ = 0;
    }
    b_.Stop(kPreviewEffectChannel);
    b_.Release(kPreviewEffectChannel);
}

// 0x0041CFD0
void SoundDriver::PlayGameSound(const SoundTable& table, uint32_t id, const SoundContext& ctx) {
    const SoundRequest r = ResolveSound(table, id, ctx);
    curGroup_ = TypingSoundGroupOf(id);
    if (static const bool trace = getenv("TOD_SOUND_TRACE") != nullptr; trace) fprintf(stderr, "sound %08X group %d path %s\n", id, curGroup_, r.path.c_str());
    struct Reset { int& g; ~Reset() { g = -1; } } resetGroup{curGroup_};
    switch (r.action) {
    case SoundAction::PlayFile:
        if (r.stopLoopedSe) StopLoopedSe();
        if (!PlayFile(r.path, r.loop, r.channel, r.dupId, r.region) && !r.fallbackPath.empty())
            PlayFile(r.fallbackPath, r.fallbackLoop, r.channel, r.dupId);
        if (r.setCurrentBgm) curBgm_ = id & ~kTypingSoundFlag;
        break;
    case SoundAction::StopBgm:
        StopSlot(slotBgm_);
        if (r.clearCurrentBgm) curBgm_ = 0;
        break;
    case SoundAction::StopAllSe:
        for (int i = 1; i < 4; ++i) Command(0x1100A0);
        break;
    case SoundAction::StopVoice:
        StopSlot(slotVoice_);
        break;
    case SoundAction::AllOff:
        Command(0x100A0);
        break;
    case SoundAction::None:
        break;
    }
}

}  // namespace game
