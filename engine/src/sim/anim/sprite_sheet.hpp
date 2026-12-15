#pragma once

// Sprite sheets imported from Aseprite (ARCHITECTURE.md §11, §13.2; roadmap M4.2). `obskur_cook
// aseprite` (M4.3) exports each .aseprite file as a PNG sheet plus a JSON description
// (`--format json-array --list-tags --list-slices --list-layers`), and both are committed. This
// reads them:
//
// - frames: their rectangles in the sheet and durations;
// - tags: animation clips. A tag named `name_dir` (dir = e, ne, n, nw, w, sw, s, se) belongs to
//   the directional set `name`; a missing direction falls back by the sheet's mirror rules
//   (west = east flipped, and so on). The tag's direction (forward, reverse, pingpong,
//   pingpong_reverse) and repeat count (0 = loop forever) set how it plays;
// - frame events: the tag's user data, "3:footstep 7:footstep" (frame numbers counted from the
//   tag's first frame), or the same text per tag in a sidecar `<sheet>.events.json`;
// - slices: `pivot` sets each frame's foot point (the slice's pivot), `hit:*` are hitboxes,
//   `attach:*` attach points and `light:*` emitter lights (with their user data);
// - material layers: Aseprite exports `@normal`, `@emissive` and `@depth` as sheets of the same
//   layout next to the albedo, `<image>@normal.png` and so on; each is optional.

#include "sim/assets/asset_manager.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::anim {

// The eight facing directions of a directional set, counter-clockwise from east on screen.
enum class Direction : std::uint8_t { E, NE, N, NW, W, SW, S, SE };
inline constexpr std::size_t kDirectionCount = 8;
// The tag suffix of a direction: "e", "ne", …
std::string_view directionSuffix(Direction dir);
std::optional<Direction> directionFromSuffix(std::string_view suffix);
// The direction a sprite flipped horizontally shows: E ↔ W, NE ↔ NW, SE ↔ SW; N and S stay.
Direction mirrored(Direction dir);

// How a clip plays once through (Aseprite's tag direction).
enum class PlayDirection : std::uint8_t { Forward, Reverse, PingPong, PingPongReverse };

// A named rectangle on a frame, from a slice: rect is (x, y, w, h) in frame pixels; pivot is in
// frame pixels too (the slice's pivot, or its centre when it has none).
struct SliceRect {
    std::string name; // the slice's full name: "hit:body", "attach:hand", "light:torch"
    glm::ivec4 rect{0, 0, 0, 0};
    glm::ivec2 pivot{0, 0};
    std::string data; // the slice's user data
};

struct Frame {
    glm::ivec2 pos{0, 0};  // top-left corner in the sheet
    glm::ivec2 size{0, 0}; // in the sheet (and on screen)
    int durationMs = 100;
    // The foot point in frame pixels: the `pivot` slice's pivot, else the bottom-centre texel.
    glm::ivec2 pivot{0, 0};
    std::vector<SliceRect> slices; // hit:*, attach:*, light:* (pivot is not repeated here)
};

struct FrameEvent {
    int frame = 0; // counted from the tag's first frame
    std::string name;
};

struct Clip {
    std::string name;  // the tag's name: "walk_e"
    std::string base;  // without the direction suffix: "walk"
    std::optional<Direction> direction;
    int from = 0; // first and last sheet frame of the tag
    int to = 0;
    PlayDirection play = PlayDirection::Forward;
    int repeat = 0; // cycles to play, 0 = loop forever
    // One cycle in play order, as sheet frame indices (pingpong does not repeat its ends).
    std::vector<int> sequence;
    std::vector<FrameEvent> events;
};

// A clip chosen for a direction: which clip, and whether to draw it flipped horizontally.
struct ClipRef {
    int clip = -1;
    bool flip = false;
    friend bool operator==(const ClipRef&, const ClipRef&) = default;
};

struct SpriteSheet {
    std::string image; // the albedo PNG's virtual path
    assets::Image albedo;
    std::optional<assets::Image> normal;   // @normal: RGB normal
    std::optional<assets::Image> emissive; // @emissive
    std::optional<assets::Image> depth;    // @depth: red = 128 + depth offset Δ (§4.6)
    std::vector<Frame> frames;
    std::vector<Clip> clips;
    // mirrors[d] is the direction whose clip, flipped, stands in for d when d has none. The
    // default mirrors west and east (and the diagonals); a sheet may change it.
    std::array<std::optional<Direction>, kDirectionCount> mirrors = defaultMirrors();

    static std::array<std::optional<Direction>, kDirectionCount> defaultMirrors();

    // A clip by its full tag name.
    int findClip(std::string_view name) const;
    // The clip for a directional set in a direction: `base_dir` itself; else the mirror's clip
    // flipped; else, for a diagonal, its east or west neighbour (directly or mirrored), then its
    // north or south one; else a tag named just `base`. clip = -1 when nothing fits.
    ClipRef findClip(std::string_view base, Direction dir) const;

    // The material sheet for Atlas::setMaterial (§9.4): RGB from @normal (0, 0, 0 where it has
    // no opaque texel: the analytic normal), alpha the depth offset 128 + Δ from @depth's red
    // channel (128 without it). nullopt when the sheet has neither.
    std::optional<assets::Image> material() const;
    // The emissive sheet for Atlas::setEmissive: @emissive's opaque texels, 0 elsewhere, no
    // specular. nullopt without @emissive.
    std::optional<assets::Image> emissiveMap() const;
};

// Parses an Aseprite JSON export (json-array or json-hash frames). `name` labels errors;
// `eventsSidecar` is the optional `<sheet>.events.json` text. Images are not loaded here.
// nullopt (logged) when the JSON is not a sheet this can read.
std::optional<SpriteSheet> parseAseprite(std::string_view json, std::string_view name,
                                         std::string_view eventsSidecar = {});

// Parses frame events: whitespace-separated "<frame>:<event>" items, as in "3:footstep 7:footstep";
// an event name may itself contain ':' ("2:hitbox:on"). nullopt for an item without a frame.
std::optional<std::vector<FrameEvent>> parseFrameEvents(std::string_view text);

} // namespace obskur::anim

namespace obskur::assets {
// Sprite sheets load from their JSON path; the PNG it names (and the material sheets beside it)
// are read as dependencies. The placeholder is the magenta checker as one 16×16 frame and an
// empty clip list.
template <>
struct AssetTraits<anim::SpriteSheet> {
    static constexpr const char* kName = "sprite sheet";
    static std::optional<anim::SpriteSheet> decode(LoadContext& ctx);
    static anim::SpriteSheet placeholder();
};
} // namespace obskur::assets
