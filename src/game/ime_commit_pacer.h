// Pacing for IME commits (ime_commit languages, e.g. zh-TW Microsoft New Zhuyin).
//
// A multi-character commit ("醫院" sent at once) is judged character by character,
// but if the whole commit is dispatched in one frame the player sees a single
// hit: both prompt characters vanish at once and the shot sounds overlap. This
// queue releases the first code point of a burst immediately and each following
// one after a fixed time interval, so every character gets its own frame, its
// own prompt disappearance and its own hit feedback.
//
// Time-based, not frame-counted: the caller polls once per frame with a
// monotonic millisecond clock, so the feel is the same at any frame rate. The
// release is quantized to frame boundaries (a character due between frames is
// released on the next frame), so the effective interval is the configured
// interval rounded up to whole frames (50 ms at 60 fps = 3 frames = 50 ms;
// 90 ms = 6 frames = 100 ms; 140 ms = 9 frames = 150 ms; 200 ms = 12 frames).
//
// Each push() is one commit segment: its items share a segment id and the
// first item carries the composition time, so the judge can void the rest of
// a segment after its first wrong character and grade by composition speed.
// voidSegment() drops a segment's still-queued items at once (the caller does
// this when the released character turned out wrong), so voided characters
// neither play hit feedback nor delay the next commit. Order is otherwise
// never changed (the U+001B cancel marker keeps its place; it is pushed as
// its own segment), consecutive commits append without loss, and clear()
// drops everything (mode switch / focus loss / menu) so nothing leaks into
// the next scene. Interval 0 disables pacing (release everything, the old
// behaviour; the judge still voids within a segment).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "game/typing_rules.h"

namespace game {

class ImeCommitPacer {
public:
    explicit ImeCommitPacer(int intervalMs = 140) : intervalMs_(std::clamp(intervalMs, 0, 1000)) {}

    int intervalMs() const { return intervalMs_; }
    // Changing the interval mid-queue keeps the already-scheduled next release;
    // the new interval applies from the following character on.
    void setIntervalMs(int intervalMs) { intervalMs_ = std::clamp(intervalMs, 0, 1000); }

    // One commit segment. compositionSeconds is how long the player spent
    // composing it (0 = no record); it rides on the segment's first item.
    void push(std::u32string_view codepoints, double compositionSeconds = 0.0) {
        if (codepoints.empty()) return;
        if (queue_.empty()) nextReleaseMs_ = kImmediate;  // first character of a burst: no wait
        const uint64_t segment = ++nextSegment_;
        bool first = true;
        for (const char32_t cp : codepoints) {
            queue_.push_back({cp, segment, first ? compositionSeconds : 0.0, first});
            first = false;
        }
    }
    void push(char32_t codepoint) { push(std::u32string_view(&codepoint, 1)); }

    // Drop a segment's still-queued items (its released character was wrong;
    // the rest is void). Returns the dropped code points, for logging. If the
    // queue drains, the next burst starts immediately again.
    std::u32string voidSegment(uint64_t segment) {
        std::u32string dropped;
        std::vector<TypingImeCommitItem> kept;
        kept.reserve(queue_.size());
        for (const auto& item : queue_) {
            if (item.segment == segment && segment != 0) dropped += item.codepoint;
            else kept.push_back(item);
        }
        queue_ = std::move(kept);
        if (queue_.empty()) nextReleaseMs_ = kImmediate;
        return dropped;
    }

    void clear() {
        queue_.clear();
        nextReleaseMs_ = kImmediate;
    }
    bool empty() const { return queue_.empty(); }
    size_t size() const { return queue_.size(); }

    // Items to judge this frame (usually zero or one; everything when pacing
    // is off). nowMs is a monotonic millisecond clock.
    std::vector<TypingImeCommitItem> poll(long long nowMs) {
        if (queue_.empty()) return {};
        if (intervalMs_ <= 0) {
            std::vector<TypingImeCommitItem> out = std::move(queue_);
            queue_.clear();
            nextReleaseMs_ = kImmediate;
            return out;
        }
        if (nowMs < nextReleaseMs_) return {};
        std::vector<TypingImeCommitItem> out{queue_.front()};
        queue_.erase(queue_.begin());
        // Schedule from the release moment, not the original due time, so a
        // long frame hitch cannot make the queue catch up in a burst.
        nextReleaseMs_ = queue_.empty() ? kImmediate : nowMs + intervalMs_;
        return out;
    }

private:
    static constexpr long long kImmediate = -(1LL << 60);
    int intervalMs_;
    std::vector<TypingImeCommitItem> queue_;
    uint64_t nextSegment_ = 0;
    long long nextReleaseMs_ = kImmediate;
};

}  // namespace game
