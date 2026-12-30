// A network game plays with the host's word lists: install them in memory, leave the player's own file alone, give them back afterwards.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "game/typing_dictionary.h"
#include "game/typing_language.h"

using namespace game;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

// True if a word is in the bank as the game reads it (the words the typing game draws from)
static bool Has(const std::string& bank, const char* word) {
    for (size_t i = 0; i < DictionaryBankSize(bank); ++i) { DictRecord r; if (DictionaryEntry(bank, i, r) && r.text == word) return true; }
    return false;
}
static std::string Slurp(const std::string& path) { std::ifstream in(path, std::ios::binary); std::ostringstream s; s << in.rdbuf(); return s.str(); }

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : "lang";
    CHECK(TypingLanguageSet("de", dir));
    DictionaryInstallHook();
    const auto tmp = std::filesystem::temp_directory_path() / "dictnet-test";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);
    DictionarySetUserPrefix((tmp / "save").string());
    DictionaryResetAll();
    CHECK(DictionaryUserJson().empty());

    std::string bank;
    for (const auto& b : DictionaryAllBanks()) if (DictionaryBankGrows(b) && DictionaryBankSize(b) > 0) { bank = b; break; }
    CHECK(!bank.empty());

    // the host: one added word
    std::string problem;
    CHECK(DictionaryAddEntry(bank, "qwxz", problem) >= 0);
    CHECK(DictionarySaveUser());
    const std::string host = DictionaryUserJson();
    CHECK(!host.empty());

    if (argc > 2) { std::ofstream(argv[2], std::ios::binary) << host; }   // a sample for the end-to-end run (tools/check_network.sh)

    // the guest has other edits of its own (here: none) and a file on disk
    DictionaryResetAll();
    CHECK(DictionaryUserJson().empty() && !DictionaryEdited(bank));
    const std::string file = DictionaryUserFile("de");
    CHECK(DictionaryAddEntry(bank, "yxcv", problem) >= 0);
    CHECK(DictionarySaveUser());
    const std::string own = DictionaryUserJson(), ownFile = Slurp(file);
    CHECK(!own.empty() && own != host && ownFile.size() > 10);

    // the host's lists replace them in memory; the file does not change
    CHECK(DictionaryNetworkInstall(host, problem));
    CHECK(DictionaryUserJson() == host);
    CHECK(Has(bank, "qwxz") && !Has(bank, "yxcv"));   // the game's words are the host's
    CHECK(DictionarySaveUser());              // a no-op while installed
    CHECK(Slurp(file) == ownFile);
    CHECK(TypingLanguageSet("de", dir));      // reloading the language reads nothing either
    CHECK(DictionaryUserJson() == host);
    CHECK(Slurp(file) == ownFile);

    // afterwards the player's own come back
    DictionaryNetworkEnd();
    CHECK(DictionaryUserJson() == own);
    CHECK(Has(bank, "yxcv") && !Has(bank, "qwxz"));   // and the player's own again
    CHECK(Slurp(file) == ownFile);

    // a host without edits: the shipped words, still nothing written
    CHECK(DictionaryNetworkInstall("", problem));
    CHECK(DictionaryUserJson().empty() && !DictionaryEdited(bank));
    CHECK(DictionarySaveUser() && Slurp(file) == ownFile);
    DictionaryNetworkEnd();
    CHECK(DictionaryUserJson() == own);

    // text that is not a dictionary file is refused and the host's lists are not half-installed
    CHECK(!DictionaryNetworkInstall("not json", problem) && !problem.empty());
    DictionaryNetworkEnd();
    CHECK(DictionaryUserJson() == own);
    std::filesystem::remove_all(tmp);
    std::printf("dictionary_network_test ok\n");
    return 0;
}
