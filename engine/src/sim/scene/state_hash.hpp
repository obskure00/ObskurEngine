#pragma once

// A hash of the simulation state (ARCHITECTURE.md §18.2 "Replays"; roadmap M3.9): what a replay
// compares besides frame hashes. It covers the step count, the scene's RNG, the world clock
// (Environment::timeOfDay), every entity's
// Transform (by entity id) and its Body's motion, and the camera rig. Floats are hashed by their
// bits, so any divergence shows.

#include <cstdint>

namespace obskur::scene {

class Scene;

std::uint64_t stateHash(const Scene& scene);

} // namespace obskur::scene
