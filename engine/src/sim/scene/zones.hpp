#pragma once

// Zones (ARCHITECTURE.md §10.5, roadmap M8.8): polygons in world xy that override the scene's
// environment. A zone's weight at a point rises from 0 on its edge to 1 at `fade` world units
// inside (a smoothstep; 1 everywhere inside when fade is 0, 0 outside). Zones apply in priority
// order, lowest first, ties in map order: each blends the environment so far toward itself
// (the environment so far with its overrides) by its weight, so where zones overlap the higher
// priority one wins as far as its weight goes. Walking into a zone fades its light, fog,
// grading and weather in over its fade distance.
//
// In Tiled (§13.1): an object layer of class `Zones`, with rectangles, ellipses or polygons.
// Properties: `priority` (int), `fade` (world units), `environment` (a preset file, relative to
// the map, applied first) and any Environment field by its preset name (colours as Tiled
// colours, without alpha).

#include "sim/scene/environment.hpp"

#include <glm/vec2.hpp>

#include <span>
#include <string>
#include <vector>

namespace obskur::scene {

struct Zone {
    std::string name;
    std::vector<glm::vec2> polygon; // world xy, closed (the last point joins the first)
    int priority = 0;
    float fade = 0.0f;
    // The overrides, as an environment preset (environmentFromJson) without a cycle.
    std::string environment;
};

// The zone's weight at p, 0–1.
float zoneWeight(const Zone& zone, glm::vec2 p);

// base with every zone blended in at p. Overrides that do not parse are skipped.
Environment zonedEnvironment(const Environment& base, std::span<const Zone> zones, glm::vec2 p);

} // namespace obskur::scene
