// Digest of the simulation state, for lock-step play: two machines that ran the same inputs must produce the same value (docs/NETWORK-DETERMINISM.md).
// The network layer exchanges Combined() every few seconds (net::Session::ReportDigest); tools/play's TOD_STATE_LOG writes the parts.
#pragma once
#include <cstdint>

namespace game {
class World;

struct WorldDigestParts {
    uint64_t tasks = 0;    // the task list (serial, function)
    uint64_t draws = 0;    // the draw list with every matrix bit
    uint64_t sprites = 0;  // the HUD sprites
};

WorldDigestParts WorldDigestOf(const World& world);
// One value for the whole state: frame, game mode, random state, per-player state / lives / score and the three parts.
uint64_t WorldDigest(const World& world);

}  // namespace game
