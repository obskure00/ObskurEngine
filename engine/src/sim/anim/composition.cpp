#include "sim/anim/composition.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <glm/common.hpp>

namespace obskur::anim {
namespace {
std::string_view word(std::string_view& text) {
    const auto at = text.find_first_not_of(" \t");
    if (at == text.npos) {
        text = {};
        return {};
    }
    text.remove_prefix(at);
    const auto result = text.substr(0, text.find_first_of(" \t"));
    text.remove_prefix(result.size());
    return result;
}

bool inside(glm::ivec2 p, glm::ivec2 size) {
    return p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y;
}

glm::ivec2 flipped(glm::ivec2 p, glm::ivec2 size, std::uint8_t flip) {
    if (flip & 1) p.x = size.x - 1 - p.x;
    if (flip & 2) p.y = size.y - 1 - p.y;
    return p;
}
} // namespace

LayerPlacement placeLayer(const Frame& body, const Frame& part, const scene::SpriteLayer& layer,
                          Direction facing, std::uint8_t flip) {
    LayerPlacement out{.order = layer.order};
    if (part.pos != body.pos || part.size != body.size) {
        out.warning = "frame layout differs from body";
        return out;
    }
    for (const auto& anchor : part.slices) {
        if (!anchor.name.starts_with("attach:")) continue;
        std::string_view data = anchor.data;
        if (word(data) != layer.name || layer.name.empty()) continue;
        if (!out.socket.empty()) {
            out.warning = "multiple attachment slices for slot";
            return out;
        }
        out.socket = anchor.name;
        const auto target = std::ranges::find(body.slices, anchor.name, &SliceRect::name);
        if (target == body.slices.end()) {
            out.warning = "missing body attachment";
            return out;
        }
        if (!inside(target->pivot, body.size) || !inside(anchor.pivot, part.size)) {
            out.warning = "attachment outside frame";
            return out;
        }
        out.offset =
            flipped(target->pivot, body.size, flip) - flipped(anchor.pivot, part.size, flip);
        unsigned seen = 0;
        while (!data.empty()) {
            const auto token = word(data);
            if (token.empty()) break;
            const auto eq = token.find('=');
            const auto dir = directionFromSuffix(token.substr(0, eq));
            if (!dir || eq == token.npos || (seen & (1u << static_cast<unsigned>(*dir)))) {
                out.warning = "expected unique direction=order pairs";
                return out;
            }
            seen |= 1u << static_cast<unsigned>(*dir);
            const auto number = token.substr(eq + 1);
            int order = 0;
            const auto [end, ec] =
                std::from_chars(number.data(), number.data() + number.size(), order);
            if (ec != std::errc{} || end != number.data() + number.size() || order < -127 ||
                order > 127) {
                out.warning = "layer order outside -127..127";
                return out;
            }
            if (*dir == facing) out.order = order;
        }
    }
    return out;
}

PaperDoll paperDoll(const assets::AssetManager& assets, const SpriteSheet& body, int frame,
                    Direction facing, const scene::Sprite& sprite,
                    const scene::SpriteLayers& layers, const fx::PaletteTables& palette) {
    PaperDoll out;
    if (frame < 0 || static_cast<std::size_t>(frame) >= body.frames.size()) return out;
    const auto index = static_cast<std::size_t>(frame);
    const auto& f = body.frames[index];
    const auto fits = [&](const assets::Image& image) {
        return f.size.x > 0 && f.size.y > 0 && f.pos.x >= 0 && f.pos.y >= 0 &&
               f.size.x <= image.width - f.pos.x && f.size.y <= image.height - f.pos.y;
    };
    if (!fits(body.albedo) || f.size.x > 512 || f.size.y > 512) {
        out.warnings.emplace_back("Body preview needs a valid frame up to 512 x 512");
        return out;
    }
    struct Part {
        std::string name;
        const assets::Image* image;
        glm::ivec2 offset;
        int order;
        glm::u8vec4 tint;
        std::uint8_t swap;
    };
    std::vector<Part> parts{{"base", &body.albedo, {}, 0, sprite.tint, sprite.swap}};
    glm::ivec2 lo{}, hi = f.size;
    for (const auto& layer : layers.layers) {
        if (!layer.visible) continue;
        const assets::Image* image = nullptr;
        LayerPlacement pose{.order = layer.order};
        if (assets.state(layer.image) == assets::AssetState::Ready) {
            if (std::string_view(assets.kind(layer.image)) ==
                assets::AssetTraits<SpriteSheet>::kName) {
                const auto& sheet = assets.get<SpriteSheet>(layer.image);
                if (index < sheet.frames.size()) {
                    image = &sheet.albedo;
                    pose = placeLayer(f, sheet.frames[index], layer, facing, sprite.flip);
                }
            } else
                image = &assets.get<assets::Image>(layer.image);
        }
        if (!image || !fits(*image)) pose.warning = "layer image or frame unavailable";
        if (!pose.warning.empty()) {
            out.warnings.push_back(std::format("{} ({}), frame {}: {} {}", layer.name, layer.path,
                                               frame, pose.warning, pose.socket));
            continue;
        }
        lo = glm::min(lo, pose.offset);
        hi = glm::max(hi, pose.offset + f.size);
        parts.push_back({layer.name, image, pose.offset, pose.order, layer.tint,
                         layer.swap ? layer.swap : sprite.swap});
    }
    std::stable_sort(parts.begin(), parts.end(),
                     [](const auto& a, const auto& b) { return a.order < b.order; });
    out.pivot = flipped(f.pivot, f.size, sprite.flip) - lo;
    out.image = assets::Image(hi.x - lo.x, hi.y - lo.y);
    for (const auto& part : parts) {
        out.order.push_back(part.name);
        const auto* swap = palette.swap(part.swap);
        for (int y = 0; y < f.size.y; ++y)
            for (int x = 0; x < f.size.x; ++x) {
                const auto pixel = f.pos + flipped({x, y}, f.size, sprite.flip);
                auto t = part.image->at(pixel.x, pixel.y);
                if (!assets::isOpaque(t)) continue;
                const auto c = fx::applyPalette({t.r, t.g, t.b}, nullptr, 0, swap);
                out.image.set(x + part.offset.x - lo.x, y + part.offset.y - lo.y,
                              {static_cast<std::uint8_t>((int(c.r) * part.tint.r + 127) / 255),
                               static_cast<std::uint8_t>((int(c.g) * part.tint.g + 127) / 255),
                               static_cast<std::uint8_t>((int(c.b) * part.tint.b + 127) / 255),
                               255});
            }
    }
    return out;
}
} // namespace obskur::anim
