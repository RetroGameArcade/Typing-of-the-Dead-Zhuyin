// Network race: without the foreign lock the second player's first letter selects the word the first player has started (both hold it);
// with the lock (coop) it cannot.
#include <cctype>
#include <cstdio>
#include <vector>

#include "game/typing_mode.h"

using namespace game;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); g_failed = 1; } } while (0)

static std::vector<TypingTarget> Targets() {
    std::vector<TypingTarget> t;
    for (uint32_t i = 1; i <= 4; ++i) { TypingTarget x; x.serial = i; x.token = 1; x.chapter = 1; t.push_back(x); }
    return t;
}

int main() {
    int raced = 0;
    for (int seed = 1; seed <= 300; ++seed) {
        TypingModeController a(seed), b(seed);
        a.setChapter(1); b.setChapter(1);
        a.syncTargets(Targets()); b.syncTargets(Targets());
        const auto prompts = a.prompts();
        if (prompts.size() < 2 || b.prompts().size() != prompts.size()) continue;
        const TypingPrompt& p = prompts[0];
        if (!std::isalpha(static_cast<unsigned char>(p.text[0]))) continue;
        a.typeCharacters(std::string(1, p.text[0]), true);
        CHECK(a.selectedSerial() == p.serial);
        {   // the race: no lock, both hold the word
            TypingModeController r(seed);
            r.setChapter(1); r.syncTargets(Targets());
            r.typeCharacters(std::string(1, p.text[0]), true);
            CHECK(r.selectedSerial() == p.serial);
            ++raced;
        }
        {   // coop: locked out
            TypingModeController l(seed);
            l.setChapter(1); l.syncTargets(Targets());
            l.setForeignSelection(a.selectedSerial());
            l.typeCharacters(std::string(1, p.text[0]), true);
            CHECK(l.selectedSerial() != p.serial);
        }
    }
    CHECK(raced > 100);
    std::printf("typing_race_test %s (%d races)\n", g_failed ? "FAILED" : "ok", raced);
    return g_failed;
}
