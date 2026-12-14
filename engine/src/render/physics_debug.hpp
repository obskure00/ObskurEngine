#pragma once

// The physics debug draw (ARCHITECTURE.md §17 Physics panel; roadmap M3.8): Box2D's shapes drawn
// in the isometric view with their heights, so the z-spans that decide every contact (§8.2) can
// be seen. Headless: it turns the scene's debug shapes into world-space lines and labels, and the
// editor overlay projects and draws them over the frame.

#include "core/projection.hpp"
#include "sim/physics/physics_world.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace obskur::render {

enum class DebugColour : std::uint8_t {
    Wall,          // a terrain wall that blocks bodies coming from either side
    Ledge,         // a floor edge: what LedgePolicy::Block holds walkers at
    Boundary,      // the map boundary (unbounded height)
    Body,          // a physics body's extent
    Trigger,       // a trigger's span with no body inside
    TriggerActive, // a trigger with a body inside
};

struct DebugLine {
    glm::vec3 a{0.0f};
    glm::vec3 b{0.0f};
    DebugColour colour = DebugColour::Wall;
};

struct DebugLabel {
    glm::vec3 at{0.0f};
    std::string text; // the z-span, "z 16..40"
    DebugColour colour = DebugColour::Wall;
};

struct PhysicsDebugDraw {
    std::vector<DebugLine> lines;
    std::vector<DebugLabel> labels;
    void clear() {
        lines.clear();
        labels.clear();
    }
};

// Appends the outline of every shape: walls as a vertical quad from their bottom to their top,
// footprints (circles as 16-gons) at the bottom and top of their span joined at the corners.
// Spans are clamped to zRange, so unbounded boundary walls stay on screen. Walls are labelled
// only when there are at most maxWallLabels of them.
void buildPhysicsDebugDraw(std::span<const physics::PhysicsWorld::DebugShape> shapes,
                           glm::vec2 zRange, PhysicsDebugDraw& out, std::size_t maxWallLabels = 48);

// The world box in xy that can appear in a view whose framebuffer shows projected pixels
// [origin, origin + size), for heights in zRange: what to ask the physics world for.
void viewWorldBounds(glm::ivec2 origin, glm::ivec2 size, glm::vec2 zRange, glm::vec2& min,
                     glm::vec2& max);

} // namespace obskur::render
