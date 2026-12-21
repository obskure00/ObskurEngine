#pragma once

#include "core/pool.hpp"
#include "sim/world/terrain_walls.hpp"

#include <glm/vec2.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace obskur::physics {

// 1 world unit = 1 art pixel; Box2D treats 16 units as one metre (§4.1, §8.1).
inline constexpr float kLengthUnitsPerMeter = 16.0f;

// Opaque copies of Box2D ids (b2StoreBodyId / b2StoreShapeId), so Box2D stays inside this module
// (§5.2). 0 is never a valid id.
using BodyHandle = std::uint64_t;
using ShapeHandle = std::uint64_t;

// The vertical extent [bottom, top) in which a static shape is solid (§8.1). ledge: its top is
// a floor edge, which the block ledge policy guards (§8.2).
struct ZSpan {
    float bottom = 0.0f;
    float top = 0.0f;
    bool ledge = false;
};

// What a body does at a ledge (§8.2): walk off and fall, or be held at the edge.
enum class LedgePolicy : std::uint8_t { Fall, Block };

// The vertical state of a body that the contact rule reads (§8.2). Written between steps only,
// so the pre-solve callback can read it from any thread.
struct BodyHeight {
    float z = 0.0f;
    float height = 24.0f;
    float stepUp = 4.0f;
    bool onGround = true;
    LedgePolicy ledge = LedgePolicy::Fall;
};

// The height-aware contact rule of §8.2 for a body against a static span:
//   blocks = (top > z + stepUp && bottom < z + height)                      solid in its extent
//         || (ledge && policy == Block && onGround && top − bottom > stepUp  standing on top of
//             && z ≥ top − stepUp)                                           an edge it may not
//                                                                            walk off
bool blocks(const BodyHeight& body, const ZSpan& span);
// Two bodies collide only when their vertical extents [z, z + height) overlap.
bool overlaps(const BodyHeight& a, const BodyHeight& b);

enum class FootprintShape : std::uint8_t { Circle, Box };

struct BodyDesc {
    glm::vec2 position{0.0f, 0.0f}; // the foot point in xy
    FootprintShape shape = FootprintShape::Circle;
    float radius = 4.0f; // Circle
    glm::vec2 halfExtents{4.0f, 4.0f}; // Box
    bool dynamic = true; // false: a static body (a crate that never moves)
    std::uint32_t entity = 0; // reported back with move events
    BodyHeight height{};
};

// Owns the Box2D world for the xy plane (§8). Holds dynamic bodies for entities and one static
// body per terrain chunk carrying that chunk's wall segments, each with a z-span in a side table
// keyed by shape id. A pre-solve callback applies the height rule (§8.2) to every contact of a
// body, so walls below its step height, above its head or on another floor do not stop it.
class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    void step(float dt, int subSteps = 4);
#if OBSKUR_EDITOR
    // Restore only into the original world while its body and shape ids still match.
    std::function<bool()> checkpoint(std::span<const BodyHandle> handles);
#endif

    // True while the Box2D world behind this object exists.
    [[nodiscard]] bool isValid() const;

    // World gravity in the xy plane, in world units per second squared. Always zero:
    // the engine applies gravity on z in its height layer (§8).
    [[nodiscard]] glm::vec2 gravity() const;

    // The length scale Box2D is running with (world units per metre). Box2D keeps this
    // process-wide; every PhysicsWorld sets it to kLengthUnitsPerMeter.
    [[nodiscard]] static float lengthUnitsPerMeter();

    // --- bodies ---------------------------------------------------------------------------
    // Dynamic bodies have their rotation locked and no friction, so they slide along walls; their
    // velocity is set by gameplay every step (§8.1).
    BodyHandle createBody(const BodyDesc& desc);
    void destroyBody(BodyHandle body);
    [[nodiscard]] bool bodyValid(BodyHandle body) const;
    void setVelocity(BodyHandle body, glm::vec2 velocity);
    [[nodiscard]] glm::vec2 velocity(BodyHandle body) const;
    void setPosition(BodyHandle body, glm::vec2 position);
    // The vertical state the contact rule uses in the next step (§8.2).
    void setHeight(BodyHandle body, const BodyHeight& height);
    [[nodiscard]] BodyHeight height(BodyHandle body) const;
    [[nodiscard]] glm::vec2 position(BodyHandle body) const;
    [[nodiscard]] std::size_t bodyCount() const { return bodies_; }

    struct Move {
        std::uint32_t entity;
        glm::vec2 position;
    };
    // The bodies that moved in the last step (Box2D body move events), in Box2D's order.
    [[nodiscard]] std::vector<Move> moves() const;
    // The same without allocating: calls f(entity, position) for each.
    template <class F>
    void forEachMove(F&& f) const {
        const std::size_t n = moveCount();
        for (std::size_t i = 0; i < n; ++i) {
            const Move m = move(i);
            f(m.entity, m.position);
        }
    }

    // --- sensors (§8.4) --------------------------------------------------------------------
    // A static sensor shape that reports 2D overlaps with bodies; the scene filters them by
    // height into trigger events.
    ShapeHandle createSensor(const BodyDesc& desc);
    void destroySensor(ShapeHandle sensor);
    [[nodiscard]] std::size_t sensorCount() const { return sensors_.size(); }
    // The sensor overlaps that began (begin = true) or ended in the last step, as (sensor entity,
    // body entity), in Box2D's order. Overlaps with shapes destroyed since are skipped.
    template <class F>
    void forEachSensorEvent(F&& f) const {
        const std::size_t n = sensorEventCount();
        for (std::size_t i = 0; i < n; ++i) {
            if (const auto e = sensorEvent(i)) f(e->sensor, e->body, e->begin);
        }
    }

    // --- queries (§8.4) ----------------------------------------------------------------------
    // Hits of queries: the point, normal and fraction along the cast, and the entity of the body
    // that was hit (nothing for terrain walls).
    struct Hit {
        glm::vec2 point{0.0f, 0.0f};
        glm::vec2 normal{0.0f, 0.0f};
        float fraction = 0.0f;
        std::optional<std::uint32_t> entity;
    };
    // The closest shape along from → to that is solid at height z: a wall whose span contains z,
    // or a body whose extent [z, z + height) does. Sensors are ignored.
    [[nodiscard]] std::optional<Hit> castRay(glm::vec2 from, glm::vec2 to, float z) const;
    // The same for a circle of the given radius swept from → to, against shapes solid anywhere
    // in [zMin, zMax). Optionally skip one owner, e.g. for a sweep starting
    // inside its own body. Terrain has no owner and is always considered.
    [[nodiscard]] std::optional<Hit>
    castCircle(glm::vec2 from, glm::vec2 to, float radius, float zMin, float zMax,
               std::optional<std::uint32_t> ignore = std::nullopt) const;
    // Includes unowned map walls and initial overlaps which a sweep can miss.
    [[nodiscard]] bool blockedCircle(glm::vec2 centre, float radius, float zMin, float zMax,
                                     std::optional<std::uint32_t> ignore = std::nullopt) const;
    // The entities of bodies overlapping a circle whose extent overlaps [zMin, zMax), sorted.
    [[nodiscard]] std::vector<std::uint32_t> overlapCircle(glm::vec2 centre, float radius,
                                                           float zMin, float zMax) const;
    // The same for a convex polygon of up to 8 points (counter-clockwise or not), M12.6.
    [[nodiscard]] std::vector<std::uint32_t> overlapPolygon(std::span<const glm::vec2> points,
                                                            float zMin, float zMax) const;

    // --- debug draw (§17 Physics panel) ---------------------------------------------------------
    // Every shape whose bounds overlap the box [min, max] in xy, with its height: walls with
    // their z-span, bodies with their extent [z, z + height), sensors with no height (the scene
    // adds the trigger's span). Appends to out; for the editor and tests, not for gameplay.
    struct DebugShape {
        enum class Kind : std::uint8_t { Wall, Body, Sensor };
        Kind kind = Kind::Wall;
        glm::vec2 a{0.0f, 0.0f}; // Wall: the segment a → b
        glm::vec2 b{0.0f, 0.0f};
        glm::vec2 centre{0.0f, 0.0f}; // Body, Sensor: the footprint
        FootprintShape footprint = FootprintShape::Circle;
        float radius = 0.0f;
        glm::vec2 halfExtents{0.0f, 0.0f};
        float bottom = 0.0f;
        float top = 0.0f;
        bool ledge = false;
        bool active = false; // Sensor: a body is inside it (the scene fills this in)
        std::uint32_t entity = 0; // Body, Sensor
    };
    void debugShapes(glm::vec2 min, glm::vec2 max, std::vector<DebugShape>& out) const;

    // --- static geometry ------------------------------------------------------------------
    // Replaces the walls of one terrain chunk: its static body is destroyed and rebuilt from the
    // segments. An empty list removes the chunk's body.
    void setTerrainChunk(glm::ivec2 chunk, std::span<const world::WallSegment> walls);
    void clearTerrain();
    // Wall segments currently in the world for a chunk (0 when it has none).
    [[nodiscard]] std::size_t terrainSegmentCount(glm::ivec2 chunk) const;
    // Extra static segments with z-spans that are not terrain: a map's Collision objects and
    // per-tile collision (§13.1). Each group replaces its earlier segments; an empty list removes
    // the group. clearTerrain leaves groups alone.
    void setStaticSegments(std::uint32_t group, std::span<const world::WallSegment> segments);
    [[nodiscard]] std::size_t staticSegmentCount(std::uint32_t group) const;
    // Wall shapes across all chunks.
    [[nodiscard]] std::size_t wallShapeCount() const { return spans_.size(); }
    [[nodiscard]] std::size_t terrainChunkCount() const { return chunks_.size(); }
    // The z-span of a static shape, if it has one (§8.1 side table).
    [[nodiscard]] std::optional<ZSpan> zSpan(ShapeHandle shape) const;
    [[nodiscard]] std::size_t zSpanCount() const { return spans_.size(); }

private:
    struct SensorEvent {
        std::uint32_t sensor;
        std::uint32_t body;
        bool begin;
    };
    [[nodiscard]] std::size_t sensorEventCount() const;
    [[nodiscard]] std::optional<SensorEvent> sensorEvent(std::size_t i) const;
    // Whether a shape (wall, body, or neither) is solid anywhere in [zMin, zMax); sensors never.
    [[nodiscard]] bool solidIn(std::uint64_t shape, float zMin, float zMax) const;
    [[nodiscard]] std::optional<std::uint32_t> entityOfShape(std::uint64_t shape) const;
    friend struct QueryAccess;
    [[nodiscard]] DebugShape debugShape(std::uint64_t shape) const;

    [[nodiscard]] std::size_t moveCount() const;
    [[nodiscard]] Move move(std::size_t i) const;

    struct BodyData {
        std::uint32_t entity = 0;
        BodyHeight height{};
    };
    static BodyData* data(BodyHandle body);
    friend struct PreSolveAccess;
    bool allows(std::uint64_t shapeA, std::uint64_t shapeB) const;

    struct Chunk {
        BodyHandle body = 0;
        std::vector<ShapeHandle> shapes;
    };
    struct ChunkKey {
        bool operator()(glm::ivec2 a, glm::ivec2 b) const {
            return a.y != b.y ? a.y < b.y : a.x < b.x;
        }
    };

#if OBSKUR_EDITOR
    std::uint64_t topology_ = 0;
#endif
    std::uint32_t worldId_ = 0; // b2StoreWorldId
    ObjectPool<BodyData, 256> bodyData_; // Box2D body user data: stable addresses
    std::size_t bodies_ = 0;
    Chunk makeStatic(std::span<const world::WallSegment> walls);
    void destroyStatic(const Chunk& c);

    std::map<glm::ivec2, Chunk, ChunkKey> chunks_;
    std::map<std::uint32_t, Chunk> groups_;
    std::unordered_map<ShapeHandle, ZSpan> spans_;
    std::unordered_map<ShapeHandle, std::uint32_t> sensors_; // sensor shape → entity
};

} // namespace obskur::physics
