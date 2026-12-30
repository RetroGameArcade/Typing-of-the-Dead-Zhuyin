#include "game/world_digest.h"

#include <cstring>

#include "game/world.h"

namespace game {
namespace {

constexpr uint64_t kBasis = 14695981039346656037ull;
void Mix(uint64_t& h, uint64_t v) { for (int i = 0; i < 8; ++i) { h ^= (v >> (8 * i)) & 0xFF; h *= 1099511628211ull; } }
void MixFloats(uint64_t& h, const float* f, int n) { for (int i = 0; i < n; ++i) { uint32_t b; std::memcpy(&b, f + i, 4); Mix(h, b); } }

}  // namespace

WorldDigestParts WorldDigestOf(const World& world) {
    WorldDigestParts p;
    p.tasks = p.draws = p.sprites = kBasis;
    for (const auto& t : world.Tasks()) { Mix(p.tasks, t.serial); Mix(p.tasks, t.fn); }
    for (const auto& d : world.Draws()) {
        Mix(p.draws, uint64_t(d.model)); Mix(p.draws, d.task); MixFloats(p.draws, d.world.m, 16); MixFloats(p.draws, &d.alpha, 1);
        for (int k = 0; k < d.skinCount; ++k) MixFloats(p.draws, d.skin[k].m, 16);
    }
    // The pause screen's labels are the machine's own ("F9" on Android, "Esc" elsewhere): its sprites are no game state.
    if (!world.Hud().paused)
    for (const auto& sp : world.Hud().sprites) { Mix(p.sprites, uint64_t(sp.id)); MixFloats(p.sprites, &sp.x, 1); MixFloats(p.sprites, &sp.y, 1); MixFloats(p.sprites, &sp.alpha, 1); }
    return p;
}

uint64_t WorldDigest(const World& world) {
    const WorldDigestParts p = WorldDigestOf(world);
    const auto& hud = world.Hud();
    uint64_t h = kBasis;
    Mix(h, uint64_t(uint32_t(world.Frame())));
    Mix(h, uint64_t(uint32_t(world.GameMode())));
    Mix(h, uint64_t(uint32_t(world.RandState())));
    for (int i = 0; i < 2; ++i) {
        Mix(h, uint64_t(uint32_t(hud.player[i].state)));
        Mix(h, uint64_t(uint32_t(hud.player[i].lives)));
        Mix(h, uint64_t(uint32_t(hud.player[i].score)));
    }
    Mix(h, p.tasks);
    Mix(h, p.draws);
    Mix(h, p.sprites);
    return h;
}

}  // namespace game
