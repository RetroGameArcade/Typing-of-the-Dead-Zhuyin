// ImeCommitPacer: a multi-character IME commit is released one character at a
// time (first immediately, then one per interval) so each character gets its
// own frame/hit feedback, without changing order or dropping input.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "game/ime_commit_pacer.h"

using namespace game;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

namespace {
constexpr char32_t kYi = 0x91AB, kYuan = 0x9662, kZao = 0x65E9, kAn = 0x5B89;  // 醫院早安
constexpr char32_t kCancel = 0x1B;
std::u32string Cps(const std::vector<TypingImeCommitItem>& items) {
    std::u32string out;
    for (const auto& item : items) out += item.codepoint;
    return out;
}
}  // namespace

int main() {
    // 醫院 at 50 ms: 醫 immediately, 院 only after the interval.
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kYi, kYuan});
        CHECK(Cps(p.poll(1000)) == std::u32string(1, kYi));
        CHECK(p.poll(1000).empty());
        CHECK(p.poll(1049).empty());
        CHECK(Cps(p.poll(1050)) == std::u32string(1, kYuan));
        CHECK(p.empty());
        CHECK(p.poll(2000).empty());
    }
    // Frame quantization at 60 fps (16.67 ms frames): 90 ms releases on the
    // 6th frame (100 ms), never two characters in one frame.
    {
        ImeCommitPacer p(90);
        p.push(std::u32string{kZao, kAn, kYi, kYuan});
        long long t = 0;
        std::u32string got;
        int releases = 0;
        for (int frame = 0; frame < 40 && got.size() < 4; ++frame, t += 17) {
            auto out = Cps(p.poll(t));
            CHECK(out.size() <= 1);
            if (!out.empty()) ++releases;
            got += out;
        }
        CHECK(got == std::u32string({kZao, kAn, kYi, kYuan}));
        CHECK(releases == 4);
    }
    // Consecutive commits while the queue is busy append in order, no loss;
    // a commit after the queue drained is immediate again (new burst).
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kYi, kYuan});
        CHECK(Cps(p.poll(0)) == std::u32string(1, kYi));
        p.push(std::u32string{kZao, kAn});  // committed during the wait
        CHECK(p.poll(25).empty());
        CHECK(Cps(p.poll(50)) == std::u32string(1, kYuan));
        CHECK(Cps(p.poll(100)) == std::u32string(1, kZao));
        CHECK(Cps(p.poll(150)) == std::u32string(1, kAn));
        p.push(std::u32string(1, kYi));  // queue was empty: immediate
        CHECK(Cps(p.poll(160)) == std::u32string(1, kYi));
    }
    // The cancel marker keeps its place in the order.
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kYi, kCancel, kYuan});
        CHECK(Cps(p.poll(0)) == std::u32string(1, kYi));
        CHECK(Cps(p.poll(50)) == std::u32string(1, kCancel));
        CHECK(Cps(p.poll(100)) == std::u32string(1, kYuan));
    }
    // clear() drops the queue and the next burst starts immediately
    // (mode switch / focus loss must not leak into the next scene).
    {
        ImeCommitPacer p(140);
        p.push(std::u32string{kYi, kYuan, kZao});
        CHECK(Cps(p.poll(0)) == std::u32string(1, kYi));
        p.clear();
        CHECK(p.empty() && p.size() == 0);
        CHECK(p.poll(1000).empty());
        p.push(std::u32string(1, kAn));
        CHECK(Cps(p.poll(1010)) == std::u32string(1, kAn));
    }
    // A long hitch does not burst: after a late release the next character
    // still waits a full interval.
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kYi, kYuan, kZao});
        CHECK(Cps(p.poll(0)) == std::u32string(1, kYi));
        CHECK(Cps(p.poll(5000)) == std::u32string(1, kYuan));  // 5 s late, one only
        CHECK(p.poll(5049).empty());
        CHECK(Cps(p.poll(5050)) == std::u32string(1, kZao));
    }
    // Interval 0 = pacing off (old behaviour: everything at once).
    {
        ImeCommitPacer p(0);
        p.push(std::u32string{kYi, kYuan});
        CHECK(Cps(p.poll(0)) == std::u32string({kYi, kYuan}));
        CHECK(p.empty());
    }
    // Switching interval mid-queue applies from the following character.
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kYi, kYuan, kZao});
        CHECK(Cps(p.poll(0)) == std::u32string(1, kYi));
        p.setIntervalMs(140);
        CHECK(Cps(p.poll(50)) == std::u32string(1, kYuan));  // already scheduled
        CHECK(p.poll(189).empty());
        CHECK(Cps(p.poll(190)) == std::u32string(1, kZao));  // 50 + 140
        CHECK(p.intervalMs() == 140);
    }
    // Clamping and empty pushes.
    {
        ImeCommitPacer p(-5);
        CHECK(p.intervalMs() == 0);
        p.setIntervalMs(5000);
        CHECK(p.intervalMs() == 1000);
        p.push(std::u32string{});
        CHECK(p.empty());
    }
    // Default interval is 140 ms (the user's pick for hit feel).
    {
        ImeCommitPacer p;
        CHECK(p.intervalMs() == 140);
    }
    // Segments: items of one push share a segment id, the first carries the
    // composition time; the next push is a different segment.
    {
        ImeCommitPacer p(50);
        p.push(std::u32string{kZao, kAn}, 1.6);
        p.push(std::u32string{kYi, kYuan}, 0.9);
        const auto a = p.poll(0);
        CHECK(a.size() == 1 && a[0].segmentStart && a[0].compositionSeconds == 1.6);
        const auto b = p.poll(50);
        CHECK(b.size() == 1 && !b[0].segmentStart && b[0].segment == a[0].segment);
        const auto c = p.poll(100);
        CHECK(c.size() == 1 && c[0].segmentStart && c[0].segment != a[0].segment &&
              c[0].compositionSeconds == 0.9);
    }
    // voidSegment drops only that segment's queued rest, immediately (the
    // next commit is not delayed by voided characters).
    {
        ImeCommitPacer p(140);
        p.push(std::u32string{kZao, kAn, kYi});   // segment 1: wrong char released, rest void
        p.push(std::u32string{kYuan});            // segment 2: unaffected
        const auto first = p.poll(0);
        CHECK(first.size() == 1 && first[0].codepoint == kZao);
        CHECK(p.voidSegment(first[0].segment) == std::u32string({kAn, kYi}));
        CHECK(p.size() == 1);
        CHECK(Cps(p.poll(140)) == std::u32string(1, kYuan));  // on schedule, no void delay
        CHECK(p.empty());
        // Voiding an unknown / drained segment drops nothing; a drained queue
        // makes the next burst immediate again.
        CHECK(p.voidSegment(999).empty());
        p.push(std::u32string{kZao, kAn});
        const auto again = p.poll(200);
        CHECK(again.size() == 1);
        CHECK(p.voidSegment(again[0].segment) == std::u32string(1, kAn));
        p.push(std::u32string(1, kYi));
        CHECK(Cps(p.poll(210)) == std::u32string(1, kYi));  // immediate, not +140
    }
    std::printf("ime_commit_pacer_test: all checks passed\n");
    return 0;
}
