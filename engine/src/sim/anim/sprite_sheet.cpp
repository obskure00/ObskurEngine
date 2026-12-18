#include "sim/anim/sprite_sheet.hpp"

#include "core/log.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <string>

namespace obskur::anim {
namespace {

using nlohmann::json;

constexpr std::array<std::string_view, kDirectionCount> kSuffixes{"e", "ne", "n", "nw",
                                                                  "w", "sw", "s", "se"};

glm::ivec4 readRect(const json& j) {
    return {j.value("x", 0), j.value("y", 0), j.value("w", 0), j.value("h", 0)};
}

std::optional<int> parseInt(std::string_view text) {
    int value = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

std::optional<PlayDirection> parsePlay(std::string_view text) {
    if (text == "forward") return PlayDirection::Forward;
    if (text == "reverse") return PlayDirection::Reverse;
    if (text == "pingpong") return PlayDirection::PingPong;
    if (text == "pingpong_reverse") return PlayDirection::PingPongReverse;
    return std::nullopt;
}

// One cycle in play order. Ping-pong visits each end once: 0 1 2 3 2 1 | 0 1 2 3 2 1 | …
std::vector<int> buildSequence(int from, int to, PlayDirection play) {
    std::vector<int> forward;
    for (int f = from; f <= to; ++f) forward.push_back(f);
    std::vector<int> out;
    switch (play) {
    case PlayDirection::Forward:
        out = forward;
        break;
    case PlayDirection::Reverse:
        out.assign(forward.rbegin(), forward.rend());
        break;
    case PlayDirection::PingPong:
    case PlayDirection::PingPongReverse: {
        out = forward;
        for (int f = to - 1; f > from; --f) out.push_back(f);
        if (play == PlayDirection::PingPongReverse) {
            // to, to−1, …, from, from+1, …, to−1
            std::vector<int> rev;
            for (int f = to; f >= from; --f) rev.push_back(f);
            for (int f = from + 1; f < to; ++f) rev.push_back(f);
            out = rev;
        }
        break;
    }
    }
    return out;
}

// Splits "walk_ne" into ("walk", NE); a name without a known suffix is not directional.
void splitDirection(Clip& clip) {
    clip.base = clip.name;
    const auto underscore = clip.name.rfind('_');
    if (underscore == std::string::npos || underscore == 0) return;
    if (const auto dir = directionFromSuffix(std::string_view(clip.name).substr(underscore + 1))) {
        clip.base = clip.name.substr(0, underscore);
        clip.direction = dir;
    }
}

} // namespace

std::string_view directionSuffix(Direction dir) {
    return kSuffixes[static_cast<std::size_t>(dir)];
}

std::optional<Direction> directionFromSuffix(std::string_view suffix) {
    for (std::size_t i = 0; i < kSuffixes.size(); ++i) {
        if (kSuffixes[i] == suffix) return static_cast<Direction>(i);
    }
    return std::nullopt;
}

Direction mirrored(Direction dir) {
    switch (dir) {
    case Direction::E:
        return Direction::W;
    case Direction::NE:
        return Direction::NW;
    case Direction::NW:
        return Direction::NE;
    case Direction::W:
        return Direction::E;
    case Direction::SW:
        return Direction::SE;
    case Direction::SE:
        return Direction::SW;
    case Direction::N:
    case Direction::S:
        break;
    }
    return dir;
}

std::array<std::optional<Direction>, kDirectionCount> SpriteSheet::defaultMirrors() {
    std::array<std::optional<Direction>, kDirectionCount> m{};
    for (std::size_t i = 0; i < kDirectionCount; ++i) {
        const auto d = static_cast<Direction>(i);
        if (mirrored(d) != d) m[i] = mirrored(d);
    }
    return m;
}

int SpriteSheet::findClip(std::string_view name) const {
    for (std::size_t i = 0; i < clips.size(); ++i) {
        if (clips[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

ClipRef SpriteSheet::findClip(std::string_view base, Direction dir) const {
    const auto exact = [&](Direction d) {
        for (std::size_t i = 0; i < clips.size(); ++i) {
            if (clips[i].direction == d && clips[i].base == base) return static_cast<int>(i);
        }
        return -1;
    };
    // The direction itself, or its mirror flipped.
    const auto direct = [&](Direction d) -> ClipRef {
        if (const int c = exact(d); c >= 0) return {c, false};
        if (const auto m = mirrors[static_cast<std::size_t>(d)]) {
            if (const int c = exact(*m); c >= 0) return {c, true};
        }
        return {};
    };
    if (const ClipRef r = direct(dir); r.clip >= 0) return r;
    // A diagonal on a four-direction set: its east or west part first, then north or south.
    std::optional<Direction> horizontal;
    std::optional<Direction> vertical;
    switch (dir) {
    case Direction::NE:
        horizontal = Direction::E;
        vertical = Direction::N;
        break;
    case Direction::NW:
        horizontal = Direction::W;
        vertical = Direction::N;
        break;
    case Direction::SE:
        horizontal = Direction::E;
        vertical = Direction::S;
        break;
    case Direction::SW:
        horizontal = Direction::W;
        vertical = Direction::S;
        break;
    default:
        break;
    }
    for (const auto d : {horizontal, vertical}) {
        if (!d) continue;
        if (const ClipRef r = direct(*d); r.clip >= 0) return r;
    }
    return {findClip(base), false};
}

std::optional<assets::Image> SpriteSheet::material() const {
    if (!normal && !depth) return std::nullopt;
    assets::Image out(albedo.width, albedo.height, {0, 0, 0, 128});
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            glm::u8vec4 m = out.at(x, y);
            if (normal && x < normal->width && y < normal->height) {
                const glm::u8vec4 n = normal->at(x, y);
                if (assets::isOpaque(n)) m = {n.r, n.g, n.b, m.a};
            }
            if (depth && x < depth->width && y < depth->height) {
                const glm::u8vec4 d = depth->at(x, y);
                if (assets::isOpaque(d)) m.a = d.r;
            }
            out.set(x, y, m);
        }
    }
    return out;
}

std::optional<assets::Image> SpriteSheet::emissiveMap() const {
    if (!emissive) return std::nullopt;
    assets::Image out(albedo.width, albedo.height, {0, 0, 0, 0});
    for (int y = 0; y < std::min(out.height, emissive->height); ++y) {
        for (int x = 0; x < std::min(out.width, emissive->width); ++x) {
            const glm::u8vec4 e = emissive->at(x, y);
            if (assets::isOpaque(e)) out.set(x, y, {e.r, e.g, e.b, 0});
        }
    }
    return out;
}

std::optional<std::vector<FrameEvent>> parseFrameEvents(std::string_view text) {
    std::vector<FrameEvent> events;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' ||
                                   text[i] == '\r' || text[i] == ',')) {
            ++i;
        }
        if (i >= text.size()) break;
        std::size_t end = i;
        while (end < text.size() && text[end] != ' ' && text[end] != '\t' && text[end] != '\n' &&
               text[end] != '\r' && text[end] != ',') {
            ++end;
        }
        const std::string_view item = text.substr(i, end - i);
        const auto colon = item.find(':');
        if (colon == std::string_view::npos || colon + 1 >= item.size()) return std::nullopt;
        const auto frame = parseInt(item.substr(0, colon));
        if (!frame || *frame < 0) return std::nullopt;
        events.push_back({*frame, std::string(item.substr(colon + 1))});
        i = end;
    }
    return events;
}

std::optional<SpriteSheet> parseAseprite(std::string_view text, std::string_view name,
                                         std::string_view eventsSidecar) {
    const json doc = json::parse(text.begin(), text.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        log::error("{}: not JSON", name);
        return std::nullopt;
    }
    const json* framesJson = doc.contains("frames") ? &doc["frames"] : nullptr;
    const json* meta = doc.contains("meta") ? &doc["meta"] : nullptr;
    if (framesJson == nullptr || meta == nullptr || !meta->is_object()) {
        log::error("{}: not an Aseprite sheet (no frames or meta)", name);
        return std::nullopt;
    }

    SpriteSheet sheet;
    sheet.image = meta->value("image", std::string());
    if (sheet.image.empty()) {
        log::error("{}: meta.image is missing", name);
        return std::nullopt;
    }

    // json-array keeps frame order; json-hash is an object keyed by file name, in Aseprite's
    // output order, which nlohmann's ordered parse does not keep, so json-hash frames are sorted
    // by their trailing frame number ("hero 12.aseprite").
    std::vector<const json*> frameList;
    if (framesJson->is_array()) {
        for (const json& f : *framesJson) frameList.push_back(&f);
    } else if (framesJson->is_object()) {
        std::vector<std::pair<int, const json*>> numbered;
        for (auto it = framesJson->begin(); it != framesJson->end(); ++it) {
            const std::string& key = it.key();
            auto dot = key.rfind('.');
            if (dot == std::string::npos) dot = key.size();
            auto start = dot;
            while (start > 0 && key[start - 1] >= '0' && key[start - 1] <= '9') --start;
            const int number =
                parseInt(std::string_view(key).substr(start, dot - start)).value_or(0);
            numbered.emplace_back(number, &it.value());
        }
        std::stable_sort(numbered.begin(), numbered.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [number, f] : numbered) frameList.push_back(f);
    }
    if (frameList.empty()) {
        log::error("{}: no frames", name);
        return std::nullopt;
    }
    for (const json* f : frameList) {
        if (!f->contains("frame")) {
            log::error("{}: a frame has no rectangle", name);
            return std::nullopt;
        }
        if (f->value("rotated", false)) {
            log::error(
                "{}: rotated frames are not supported (export without --sheet-pack rotation)",
                name);
            return std::nullopt;
        }
        if (f->value("trimmed", false)) {
            log::error("{}: trimmed frames are not supported (export without --trim)", name);
            return std::nullopt;
        }
        const glm::ivec4 r = readRect((*f)["frame"]);
        Frame frame;
        frame.pos = {r.x, r.y};
        frame.size = {r.z, r.w};
        frame.durationMs = std::max(1, f->value("duration", 100));
        frame.pivot = {frame.size.x / 2, frame.size.y - 1};
        sheet.frames.push_back(std::move(frame));
    }
    const int frameCount = static_cast<int>(sheet.frames.size());

    // Sidecar events: { "walk_e": "3:footstep 7:footstep" }.
    json sidecar;
    if (!eventsSidecar.empty()) {
        sidecar = json::parse(eventsSidecar.begin(), eventsSidecar.end(), nullptr, false);
        if (sidecar.is_discarded() || !sidecar.is_object()) {
            log::error("{}: the events sidecar is not a JSON object", name);
            return std::nullopt;
        }
    }

    if (meta->contains("frameTags")) {
        for (const json& tag : (*meta)["frameTags"]) {
            Clip clip;
            clip.name = tag.value("name", std::string());
            clip.from = tag.value("from", 0);
            clip.to = tag.value("to", 0);
            if (clip.name.empty() || clip.from < 0 || clip.to < clip.from ||
                clip.to >= frameCount) {
                log::error("{}: tag '{}' has a bad frame range {}..{}", name, clip.name, clip.from,
                           clip.to);
                return std::nullopt;
            }
            const auto play = parsePlay(tag.value("direction", std::string("forward")));
            if (!play) {
                log::error("{}: tag '{}' has an unknown direction", name, clip.name);
                return std::nullopt;
            }
            clip.play = *play;
            if (tag.contains("repeat")) {
                const json& rep = tag["repeat"];
                const std::optional<int> n = rep.is_string() ? parseInt(rep.get<std::string>())
                                             : rep.is_number_integer()
                                                 ? std::optional<int>(rep.get<int>())
                                                 : std::nullopt;
                if (!n || *n < 0) {
                    log::error("{}: tag '{}' has a bad repeat count", name, clip.name);
                    return std::nullopt;
                }
                clip.repeat = *n;
            }
            splitDirection(clip);
            clip.sequence = buildSequence(clip.from, clip.to, clip.play);

            std::string eventText = tag.value("data", std::string());
            if (sidecar.is_object() && sidecar.contains(clip.name) &&
                sidecar[clip.name].is_string()) {
                if (!eventText.empty()) eventText += ' ';
                eventText += sidecar[clip.name].get<std::string>();
            }
            const auto events = parseFrameEvents(eventText);
            if (!events) {
                log::error("{}: tag '{}' has bad frame events '{}'", name, clip.name, eventText);
                return std::nullopt;
            }
            for (const FrameEvent& e : *events) {
                if (e.frame > clip.to - clip.from) {
                    log::error("{}: tag '{}' has an event on frame {}, past its end", name,
                               clip.name, e.frame);
                    return std::nullopt;
                }
            }
            clip.events = *events;
            sheet.clips.push_back(std::move(clip));
        }
    }

    // Slices: each key applies from its frame until the next key.
    if (meta->contains("slices")) {
        for (const json& slice : (*meta)["slices"]) {
            const std::string sliceName = slice.value("name", std::string());
            const std::string data = slice.value("data", std::string());
            if (!slice.contains("keys") || !slice["keys"].is_array()) continue;
            const json& keys = slice["keys"];
            for (std::size_t k = 0; k < keys.size(); ++k) {
                const int first = keys[k].value("frame", 0);
                const int last = k + 1 < keys.size() ? keys[k + 1].value("frame", frameCount) - 1
                                                     : frameCount - 1;
                if (!keys[k].contains("bounds")) continue;
                const glm::ivec4 bounds = readRect(keys[k]["bounds"]);
                glm::ivec2 pivot{bounds.x + bounds.z / 2, bounds.y + bounds.w / 2};
                if (keys[k].contains("pivot")) {
                    const json& p = keys[k]["pivot"];
                    pivot = {bounds.x + p.value("x", 0), bounds.y + p.value("y", 0)};
                }
                for (int f = std::max(first, 0); f <= std::min(last, frameCount - 1); ++f) {
                    Frame& frame = sheet.frames[static_cast<std::size_t>(f)];
                    if (sliceName == "pivot") {
                        frame.pivot = pivot;
                    } else if (sliceName.starts_with("hit:") || sliceName.starts_with("attach:") ||
                               sliceName.starts_with("light:")) {
                        frame.slices.push_back({sliceName, bounds, pivot, data});
                    }
                }
            }
        }
    }
    return sheet;
}

} // namespace obskur::anim

namespace obskur::assets {

namespace {
// "sprites/hero.png" → "sprites/hero@normal.png".
std::string materialPath(std::string_view image, std::string_view suffix) {
    const auto dot = image.rfind('.');
    const auto slash = image.rfind('/');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
        return std::string(image) + std::string(suffix);
    }
    return std::string(image.substr(0, dot)) + std::string(suffix) + std::string(image.substr(dot));
}

std::string stripExtension(std::string_view path) {
    const auto dot = path.rfind('.');
    const auto slash = path.rfind('/');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
        return std::string(path);
    }
    return std::string(path.substr(0, dot));
}

std::string fileName(std::string_view path) {
    const auto slash = path.rfind('/');
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}
} // namespace

std::optional<anim::SpriteSheet> AssetTraits<anim::SpriteSheet>::decode(LoadContext& ctx) {
    const std::string text(ctx.bytes.begin(), ctx.bytes.end());
    std::string sidecar;
    if (const auto bytes = ctx.tryRead(fileName(stripExtension(ctx.path)) + ".events.json")) {
        sidecar.assign(bytes->begin(), bytes->end());
    }
    auto sheet = anim::parseAseprite(text, ctx.path, sidecar);
    if (!sheet) return std::nullopt;

    const auto png = ctx.read(sheet->image);
    if (!png) return std::nullopt;
    auto albedo = decodePng(*png, sheet->image);
    if (!albedo) return std::nullopt;
    sheet->albedo = std::move(*albedo);
    for (const anim::Frame& f : sheet->frames) {
        if (f.pos.x < 0 || f.pos.y < 0 || f.size.x <= 0 || f.size.y <= 0 ||
            f.pos.x > sheet->albedo.width - f.size.x || f.pos.y > sheet->albedo.height - f.size.y) {
            log::error("{}: a frame lies outside {}", ctx.path, sheet->image);
            return std::nullopt;
        }
    }
    // The sheet's own virtual path, for logs and the engine.
    const std::string imageRelative = sheet->image;
    if (const auto resolved = ctx.resolve(sheet->image)) sheet->image = *resolved;

    const auto loadMaterial = [&](std::string_view suffix) -> std::optional<Image> {
        const std::string path = materialPath(imageRelative, suffix);
        const auto bytes = ctx.tryRead(path);
        if (!bytes) return std::nullopt;
        auto image = decodePng(*bytes, path);
        if (image &&
            (image->width != sheet->albedo.width || image->height != sheet->albedo.height)) {
            log::error("{}: {} is {}x{}, not the sheet's {}x{}; ignored", ctx.path, path,
                       image->width, image->height, sheet->albedo.width, sheet->albedo.height);
            return std::nullopt;
        }
        return image;
    };
    sheet->normal = loadMaterial("@normal");
    sheet->emissive = loadMaterial("@emissive");
    sheet->depth = loadMaterial("@depth");
    return sheet;
}

anim::SpriteSheet AssetTraits<anim::SpriteSheet>::placeholder() {
    anim::SpriteSheet sheet;
    sheet.albedo = placeholderImage();
    anim::Frame frame;
    frame.size = {sheet.albedo.width, sheet.albedo.height};
    frame.pivot = {frame.size.x / 2, frame.size.y - 1};
    sheet.frames.push_back(frame);
    return sheet;
}

} // namespace obskur::assets
