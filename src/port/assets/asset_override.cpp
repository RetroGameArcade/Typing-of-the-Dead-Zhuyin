#include "assets/asset_override.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#ifndef _WIN32
#include <cctype>
#include <dirent.h>
#include <mutex>
#include <unordered_map>
#endif

namespace port {

namespace {

std::string& Dir() {
    static std::string dir;
    static bool init = false;
    if (!init) {
        init = true;
        if (const char* e = getenv("TOD_ASSET_DIR"); e && *e) dir = e;
    }
    return dir;
}

std::atomic<int> g_hits{ 0 };  // AssetStore's prefetch threads look overrides up too

#ifndef _WIN32
// The game's tables use the original Windows capitalisation ("Sound\SE\COMMON\...", "Sound\Voice\..."), and Windows
// does not care. The release ships "sound/SE", "sound/voice", "sound/bgm", so on a case-sensitive file system a path
// that does not exist is matched component by component against the directory listing, ignoring case. Found
// results are cached; paths that exist as written cost one stat. Misses are NOT cached: on the web build
// files arrive after boot (staged download), and a cached miss would make a late file unopenable forever.
bool EqualsNoCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

std::string ResolveCase(const std::string& path) {
    namespace fs = std::filesystem;
    static std::mutex mutex;
    static std::unordered_map<std::string, std::string> cache;
    std::error_code ec;
    if (fs::exists(path, ec)) return path;
    std::lock_guard<std::mutex> lock(mutex);
    if (const auto hit = cache.find(path); hit != cache.end()) return hit->second;
    fs::path resolved;
    bool found = true;
    const fs::path in(path);
    if (in.has_root_path()) resolved = in.root_path();
    for (const fs::path& part : in.relative_path()) {
        if (part.empty()) continue;
        fs::path next = resolved / part;
        if (!fs::exists(next, ec)) {
            found = false;
            // POSIX readdir, not std::filesystem::directory_iterator: the latter does not
            // enumerate Emscripten MEMFS directories, so late-downloaded web files whose
            // table capitalisation differs (Sound\BGM\*.WAV) never resolved.
            const std::string dir = resolved.empty() ? "." : resolved.string();
            if (DIR* d = opendir(dir.c_str())) {
                while (const dirent* entry = readdir(d)) {
                    if (EqualsNoCase(entry->d_name, part.string())) {
                        next = resolved / entry->d_name;
                        found = true;
                        break;
                    }
                }
                closedir(d);
            }
            if (!found) break;
        }
        resolved = next;
    }
    if (!found) {
        return path;  // a miss keeps the original (opening fails as before) and stays uncached
    }
    return cache[path] = resolved.string();
}
#endif

}  // namespace

const std::string& AssetDir() { return Dir(); }
std::string AssetDirSnapshot() { return Dir(); }

void SetAssetDir(const std::string& dir) {
    if (const char* e = getenv("TOD_ASSET_DIR"); e && *e) return;
    Dir() = dir;
}

std::string AssetOverride(const std::string& rel) {
    const std::string& dir = Dir();
    if (dir.empty()) return {};
    std::string r = rel;
    std::replace(r.begin(), r.end(), '\\', '/');
    std::filesystem::path p = std::filesystem::path(dir) / r;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p, ec)) return {};
    ++g_hits;
    return p.string();
}

int AssetOverrideHits() { return g_hits; }

std::string GamePath(const std::string& gameDir, const std::string& rel) {
    std::string p = gameDir;
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    p += rel;
    std::replace(p.begin(), p.end(), '\\', '/');
#ifndef _WIN32
    return ResolveCase(p);
#else
    return p;
#endif
}

std::string SoundPath(const std::string& gameDir, const std::string& rel) {
    if (std::string o = AssetOverride(rel); !o.empty()) return o;
    return GamePath(gameDir, rel);
}

}  // namespace port
