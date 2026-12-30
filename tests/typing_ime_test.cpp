// IME-commit judging (ime_commit languages, zh-TW Zhuyin): TypingModeController::typeCodepoints against a
// fake language pack written to a temp directory (one placeholder cell per hanzi, "@ glyph:i:i+1" spans, a
// .map tying glyphs to code points, a blank atlas). Composition (Editing) never reaches the controller --
// play.cpp only queues commits -- so "composing does not judge" is checked here as: no commit, no judgement.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include "game/typing_language.h"
#include "game/typing_mode.h"

using namespace game;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

namespace {
// Glyph ids of the fake pack, in .map order.
enum { G_ZAO, G_AN, G_NI, G_HAO, G_CAN, G_DIAN, G_SHAN, G_JIANG, G_SHI };
constexpr char32_t kZao = 0x65E9, kAn = 0x5B89, kNi = 0x4F60, kHao = 0x597D, kCan = 0x9910,
                   kDian = 0x5E97, kShan = 0x5C71, kCuo = 0x932F;  // 早安你好餐店山 / 錯 (not in any word)

void Write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary);
    f << text;
    CHECK(f.good());
}

std::string MakePack() {
    const auto dir = std::filesystem::temp_directory_path() / "todi18n-ime-test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir);
    Write(dir / "zzime.lang",
          "name IME test\nmenu IME test\nglyphs 52 64 56 1\nreference_only 1\nime_commit 1\n");
    Write(dir / "zzime.bank",
          "bank TEST 7\n"
          "20 0 aa\n@ 0:0:1 1:1:2\n"        // 早安
          "20 0 aa\n@ 2:0:1 3:1:2\n"        // 你好 (same placeholder text, other spans)
          "30 0 aaa\n@ 0:0:1 4:1:2 5:2:3\n" // 早餐店
          "20 0 a a\n@ 0:0:1 1:2:3\n"       // 早 安 (blank cell between)
          "10 0 a\n@ 6:0:1\n"               // 山
          "20 0 aa\n@ 7:0:1 8:1:2\n"        // 殭屍
          "10 0 hi\n");                      // no spans: an English fallback word
    {
        std::string bank = "bank Z000L010 81\n";
        for (int i = 0; i < 9; ++i)
            for (int j = 0; j < 9; ++j)
                bank += "20 0 aa\n@ " + std::to_string(i) + ":0:1 " + std::to_string(j) + ":1:2\n";
        Write(dir / "zzime.bank", std::string(
          "bank TEST 7\n"
          "20 0 aa\n@ 0:0:1 1:1:2\n"
          "20 0 aa\n@ 2:0:1 3:1:2\n"
          "30 0 aaa\n@ 0:0:1 4:1:2 5:2:3\n"
          "20 0 a a\n@ 0:0:1 1:2:3\n"
          "10 0 a\n@ 6:0:1\n"
          "20 0 aa\n@ 7:0:1 8:1:2\n"
          "10 0 hi\n") + bank);
    }
    std::string map = "glyphs 52 64 56 1\n";
    const char32_t cps[] = {kZao, kAn, kNi, kHao, kCan, kDian, kShan, 0x6B6D, 0x5C4D};
    for (int i = 0; i < 9; ++i) map += std::to_string(unsigned(cps[i])) + " " + std::to_string(i) + "\n";
    Write(dir / "zzime.map", map);
    std::string atlas = "HGL2";
    const auto u32 = [&](uint32_t v) { atlas.append(reinterpret_cast<const char*>(&v), 4); };
    u32(64); u32(64); u32(9);
    for (int i = 0; i < 9; ++i) {
        const uint16_t rect[4] = {uint16_t((i % 8) * 8), uint16_t((i / 8) * 8), 8, 8};
        atlas.append(reinterpret_cast<const char*>(rect), 8);
    }
    atlas.append(32, char(0xFF));  // RLE: 32 runs of 128 zero alpha bytes = 64x64
    Write(dir / "zzime.atlas", atlas);
    // A second pack without the flag, for the on/off parsing.
    Write(dir / "zzno.lang", "name No IME\nmenu No IME\nime_commit 0\n");
    Write(dir / "zzno.bank", "bank TEST 1\n10 0 hi\n");
    return dir.string();
}

std::span<const TypingWordRecord> g_words;
TypingModeController Controller(std::initializer_list<int> records) {
    TypingModeController mode(12345);
    std::vector<TypingTarget> targets;
    uint32_t serial = 1;
    for (int record : records) {
        TypingTarget target;
        target.serial = serial++;
        target.token = 1;
        target.forcedWord = &g_words[size_t(record)];
        targets.push_back(target);
    }
    mode.syncTargets(targets);
    CHECK(mode.prompts().size() == targets.size());
    return mode;
}
std::vector<TypingImeCommitItem> Segment(std::u32string_view cps, uint64_t segment, double seconds = 0.0) {
    std::vector<TypingImeCommitItem> items;
    bool first = true;
    for (const char32_t cp : cps) {
        items.push_back({cp, segment, first ? seconds : 0.0, first});
        first = false;
    }
    return items;
}
size_t Progress(const TypingModeController& mode, uint32_t serial) {
    for (const auto& p : mode.prompts()) if (p.serial == serial) return p.progress;
    return size_t(-1);
}
}  // namespace

int main() {
    const std::string dir = MakePack();
    CHECK(TypingLanguageSet("zzime", dir));
    CHECK(TypingLanguageImeCommit());
    CHECK(TypingLanguageGlyphSymbol(G_ZAO) == kZao && TypingLanguageSymbolGlyph(kHao) == G_HAO);
    // The flag is per language: off for ime_commit 0 and for English, back on for zzime.
    CHECK(TypingLanguageSet("zzno", dir) && !TypingLanguageImeCommit());
    CHECK(TypingLanguageSet("", dir) && !TypingLanguageImeCommit() && !TypingLanguageActive());
    CHECK(TypingLanguageSet("zzime", dir) && TypingLanguageImeCommit());
    g_words = TypingLanguageBank("TEST");
    CHECK(g_words.size() == 7);
    CHECK(TypingLanguageAksharas(g_words[0].text, g_words[0].text.data()).size() == 2);
    CHECK(TypingLanguageAksharas(g_words[1].text, g_words[1].text.data())[0].glyph == G_NI);

    // First character locks its word; each correct commit advances one hanzi; the last completes it.
    {
        auto mode = Controller({0, 1});
        CHECK(mode.typeCodepoints(U"早").empty());
        CHECK(mode.selectedSerial() == 1 && Progress(mode, 1) == 1);
        CHECK(mode.stats().correctCharacters == 1 && mode.stats().errors == 0);
        const auto done = mode.typeCodepoints(U"安");
        CHECK(done.size() == 1 && done[0].serial == 1 && mode.selectedSerial() == 0);
        CHECK(mode.stats().completedWords == 1 && mode.stats().perfectStreak == 1);
    }
    // A first character matching no word is a miss: error counted, perfect streak broken, nothing locked.
    {
        auto mode = Controller({0});
        std::vector<std::pair<unsigned char, bool>> keys;
        mode.setKeyObserver([&](unsigned char expected, bool mistake) { keys.emplace_back(expected, mistake); });
        CHECK(mode.typeCodepoints(U"早安").size() == 1 && mode.stats().perfectStreak == 1);
        TypingTarget target; target.serial = 2; target.token = 1; target.forcedWord = &g_words[1];
        mode.syncTargets({target});
        CHECK(mode.typeCodepoints(std::u32string(1, kCuo)).empty());
        CHECK(mode.stats().errors == 1 && mode.stats().perfectStreak == 0 && mode.selectedSerial() == 0);
        CHECK(Progress(mode, 2) == 0);
        CHECK(!keys.empty() && keys.back().first == 0 && keys.back().second);
    }
    // Locked, a wrong candidate misses without advancing; the word then completes but is not perfect.
    {
        auto mode = Controller({0, 1});
        mode.typeCodepoints(U"早");
        CHECK(mode.typeCodepoints(std::u32string(1, kCuo)).empty());
        CHECK(mode.stats().errors == 1 && mode.selectedSerial() == 1 && Progress(mode, 1) == 1);
        CHECK(mode.lastMistypeSerial() == 1);
        CHECK(mode.typeCodepoints(U"安").size() == 1 && mode.stats().perfectStreak == 0);
    }
    // One commit of several characters: judged one by one, completing one word locks the next.
    {
        auto mode = Controller({0, 1});
        const auto done = mode.typeCodepoints(U"早安你好");
        CHECK(done.size() == 2 && done[0].serial == 1 && done[1].serial == 2);
        CHECK(mode.stats().correctCharacters == 4 && mode.stats().errors == 0);
    }
    // A wrong character inside a commit voids the rest of that commit: one
    // MISS, the remainder is retyped (早餐店, commit 早錯餐店 -> only 早 lands).
    {
        auto mode = Controller({2});  // 早餐店
        std::u32string commit = U"早";
        commit += kCuo;
        commit += U"餐店";
        CHECK(mode.typeCodepoints(commit).empty());
        CHECK(mode.stats().errors == 1 && mode.stats().correctCharacters == 1);
        CHECK(mode.selectedSerial() == 1 && Progress(mode, 1) == 1);
        CHECK(mode.typeCodepoints(U"餐店").size() == 1);  // retype the remainder
        CHECK(mode.stats().errors == 1 && mode.stats().correctCharacters == 3);
    }
    // Voiding is per segment, even when the segment arrives one character per
    // call (the pacer): the next segment judges afresh.
    {
        auto mode = Controller({2});  // 早餐店
        CHECK(mode.typeCodepoints(Segment(U"早", 41)).empty());
        std::u32string wrong(1, kCuo);
        CHECK(mode.typeCodepoints(Segment(wrong, 41)).empty());
        CHECK(mode.stats().errors == 1);
        CHECK(mode.typeCodepoints(Segment(U"餐", 41)).empty());  // void, not judged
        CHECK(mode.typeCodepoints(Segment(U"店", 41)).empty());
        CHECK(mode.stats().correctCharacters == 1 && Progress(mode, 1) == 1);
        CHECK(mode.typeCodepoints(Segment(U"餐店", 42)).size() == 1);  // next commit unaffected
        CHECK(mode.stats().errors == 1);
    }
    // A wrong first character voids the rest of its segment too (one MISS,
    // even though later characters would have matched a word).
    {
        auto mode = Controller({0, 1});  // 早安 你好
        std::u32string commit(1, kCuo);
        commit += U"早安";
        CHECK(mode.typeCodepoints(commit).empty());
        CHECK(mode.stats().errors == 1 && mode.stats().correctCharacters == 0);
        CHECK(mode.selectedSerial() == 0);
        CHECK(mode.typeCodepoints(U"早安").size() == 1);
    }
    // Completing a word leaves the next commit free to lock another enemy by its first hanzi.
    {
        auto mode = Controller({0, 1});
        mode.typeCodepoints(U"早安");
        mode.typeCodepoints(U"你");
        CHECK(mode.selectedSerial() == 2 && Progress(mode, 2) == 1);
    }
    // Composing does not judge: only commits reach the controller, and an empty / space / control commit
    // changes nothing.
    {
        auto mode = Controller({0});
        CHECK(mode.typeCodepoints(U"").empty());
        CHECK(mode.typeCodepoints(std::u32string{U' ', 0x01, 0x7F}).empty());
        CHECK(mode.stats().errors == 0 && mode.stats().correctCharacters == 0 && mode.selectedSerial() == 0);
    }
    // Esc (U+001B, sent only outside composition) cancels the lock and resets progress.
    {
        auto mode = Controller({0, 1});
        mode.typeCodepoints(U"早");
        CHECK(mode.selectedSerial() == 1);
        mode.typeCodepoints(std::u32string(1, char32_t(0x1B)));
        CHECK(mode.selectedSerial() == 0 && Progress(mode, 1) == 0);
        CHECK(mode.typeCodepoints(U"你好").size() == 1);  // another word can be locked right away
        CHECK(mode.typeCodepoints(U"早安").size() == 1);
    }
    // Blank cells are skipped, never committed.
    {
        auto mode = Controller({3});  // 早 安
        CHECK(mode.typeCodepoints(U"早安").size() == 1 && mode.stats().errors == 0);
    }
    // A word without spans (English fallback bank) is typed by its ASCII commits; a wrong first letter misses.
    {
        auto mode = Controller({6});  // hi
        CHECK(mode.typeCodepoints(U"x").empty() && mode.stats().errors == 1);
        CHECK(mode.typeCodepoints(U"hi").size() == 1);
    }
    // RANK from composition time: thresholds are seconds per hanzi
    // (A<=0.8 B<=1.05 C<=1.3 D<=1.6, else E), boundaries inclusive.
    {
        CHECK(TypingRankForImeComposition(2.4, 3) == TypingRank::A);   // 大家好 in 2.4 s
        CHECK(TypingRankForImeComposition(3.0, 3) == TypingRank::B);   // 1.0 s/char
        CHECK(TypingRankForImeComposition(9.0, 3) == TypingRank::E);   // 3.0 s/char
        CHECK(TypingRankForImeComposition(1.6, 2) == TypingRank::A);
        CHECK(TypingRankForImeComposition(2.1, 2) == TypingRank::B);
        CHECK(TypingRankForImeComposition(2.6, 2) == TypingRank::C);
        CHECK(TypingRankForImeComposition(3.2, 2) == TypingRank::D);
        CHECK(TypingRankForImeComposition(3.21, 2) == TypingRank::E);
        CHECK(TypingRankBonus(TypingRank::A) == 35 && TypingRankBonus(TypingRank::E) == 5);
    }
    // A whole-word commit composed in 1.6 s grades A for 早安 (0.8 s/char),
    // and the completion carries the calibration-log fields.
    {
        auto mode = Controller({0});
        const auto done = mode.typeCodepoints(Segment(U"早安", 51, 1.6));
        CHECK(done.size() == 1 && done[0].rank == TypingRank::A && done[0].visualRank == TypingRank::A);
        CHECK(done[0].imeCharacters == 2 && done[0].imeSeconds == 1.6);
        CHECK(done[0].imeWord == "早安");
    }
    // Segmented commits accumulate composition time on the same word:
    // 0.9 + 0.9 = 1.8 s for two hanzi = 0.9 s/char = B (not A).
    {
        auto mode = Controller({0});
        CHECK(mode.typeCodepoints(Segment(U"早", 52, 0.9)).empty());
        const auto done = mode.typeCodepoints(Segment(U"安", 53, 0.9));
        CHECK(done.size() == 1 && done[0].rank == TypingRank::B);
        CHECK(done[0].imeSeconds == 1.8);
    }
    // Wrong-then-retype composition time counts, plus the 0.5 s MISS
    // penalty: 1.0 + 1.0 + 0.5 = 2.5 s for 早安 = 1.25 s/char = C.
    {
        auto mode = Controller({0});
        std::u32string wrong = U"早";
        wrong += kCuo;
        wrong += U"安";
        CHECK(mode.typeCodepoints(Segment(wrong, 54, 1.0)).empty());
        CHECK(mode.stats().errors == 1 && Progress(mode, 1) == 1);
        const auto done = mode.typeCodepoints(Segment(U"安", 55, 1.0));
        CHECK(done.size() == 1 && done[0].rank == TypingRank::C && done[0].imeSeconds == 2.0);
        CHECK(done[0].imeMisses == 1 && done[0].imeRankSeconds == 2.5);
    }
    // A wrong first character's composition time also counts toward the word
    // eventually completed (pending seconds are not discarded).
    {
        auto mode = Controller({0});
        CHECK(mode.typeCodepoints(Segment(std::u32string(1, kCuo), 56, 1.0)).empty());
        const auto done = mode.typeCodepoints(Segment(U"早安", 57, 1.0));
        CHECK(done.size() == 1 && done[0].imeSeconds == 2.0 && done[0].rank == TypingRank::C && done[0].imeMisses == 1);
    }
    // No composition record (commit without Editing): the original post-lock
    // grade stands (locked and completed in the same frame = A), log fields
    // still report the word with zero seconds.
    {
        auto mode = Controller({0});
        const auto done = mode.typeCodepoints(U"早安");
        CHECK(done.size() == 1 && done[0].rank == TypingRank::A);
        CHECK(done[0].imeCharacters == 2 && done[0].imeSeconds == 0.0 && done[0].imeWord == "早安");
    }
    // Slow composition grades down even though the commit itself is instant:
    // 4.0 s for 早安 = 2.0 s/char = E, bonus drops accordingly.
    {
        auto fast = Controller({0});
        auto slow = Controller({0});
        const auto a = fast.typeCodepoints(Segment(U"早安", 58, 1.6));
        const auto e = slow.typeCodepoints(Segment(U"早安", 59, 4.0));
        CHECK(e.size() == 1 && e[0].rank == TypingRank::E);
        CHECK(a[0].points - e[0].points == 30);  // A bonus 35 vs E bonus 5, same base
    }
    // The old entry is unchanged: a stray first key is no error, and placeholder cells still type the word
    // (automatic typing: items, acid, autotype).
    {
        auto mode = Controller({0});
        CHECK(mode.typeCharacters("z").empty() && mode.stats().errors == 0);
        const auto done = mode.typeCharacters("aa");
        CHECK(done.size() == 1 && done[0].rank == TypingRank::A && done[0].imeCharacters == 0);
    }
    // MISS penalty boundary: 1.1 s composition for 早安 would be A
    // (0.55 s/char); one MISS adds 0.5 s -> 1.6 s = 0.8 s/char, still A
    // (inclusive); two MISSes -> 2.1 s = 1.05 s/char = B (inclusive).
    {
        auto mode = Controller({0});
        CHECK(mode.typeCodepoints(Segment(U"早", 60, 0.55)).empty());
        CHECK(mode.typeCodepoints(Segment(std::u32string(1, kCuo), 61, 0.0)).empty());
        const auto done = mode.typeCodepoints(Segment(U"安", 62, 0.55));
        CHECK(done.size() == 1 && done[0].rank == TypingRank::A && done[0].imeMisses == 1);
        CHECK(done[0].imeRankSeconds == 1.6);
    }
    {
        auto mode = Controller({0});
        CHECK(mode.typeCodepoints(Segment(U"早", 63, 0.55)).empty());
        CHECK(mode.typeCodepoints(Segment(std::u32string(1, kCuo), 64, 0.0)).empty());
        CHECK(mode.typeCodepoints(Segment(std::u32string(1, kCuo), 65, 0.0)).empty());
        const auto done = mode.typeCodepoints(Segment(U"安", 66, 0.55));
        CHECK(done.size() == 1 && done[0].rank == TypingRank::B && done[0].imeMisses == 2);
        CHECK(done[0].imeRankSeconds == 2.1);
    }
    // Same-chapter no-repeat: sequential assignments from Z000L010 (81
    // two-glyph words) never repeat within the chapter; after the pool is
    // exhausted assignment still returns a word (oldest-first fallback);
    // a chapter change resets the used set.
    {
        TypingModeController mode(999);
        mode.setWordSelection(0, -1);
        std::vector<std::string> seen;
        for (uint32_t serial = 1; serial <= 90; ++serial) {
            TypingTarget target; target.serial = serial; target.token = 1;
            CHECK(mode.syncTargets({target}) == 1);
            const auto prompts = mode.prompts();
            CHECK(prompts.size() == 1);
            std::string identity;
            for (const auto& span : TypingLanguageAksharas(prompts[0].text, prompts[0].source))
                identity += std::to_string(span.glyph) + ",";
            if (serial <= 81) {
                CHECK(std::find(seen.begin(), seen.end(), identity) == seen.end());
                seen.push_back(identity);
            }
        }
        CHECK(seen.size() == 81);
        mode.setChapter(2);
        TypingTarget target; target.serial = 200; target.token = 1;
        CHECK(mode.syncTargets({target}) == 1 && mode.prompts().size() == 1);
    }
    std::puts("typing_ime_test passed");
    return 0;
}
