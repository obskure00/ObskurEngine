#include "ui/hud_layout.hpp"
#include "ui/hud_content.hpp"

#include <glm/common.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <set>

namespace obskur::ui {
namespace {
using Json = nlohmann::json;

bool key(std::string_view s) {
    return !s.empty() && s.size() <= 48 &&
           s.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") ==
               std::string_view::npos;
}
bool within(glm::ivec2 p, int lo, int hi) {
    return p.x >= lo && p.y >= lo && p.x <= hi && p.y <= hi;
}
Json pair(glm::ivec2 v) {
    return {v.x, v.y};
}
glm::ivec2 readPair(const Json& values) {
    return {values.at(0).get<int>(), values.at(1).get<int>()};
}
Json tree(const HudLayout& hud) {
    Json components = Json::array(), nodes = Json::array();
    for (const auto& c : hud.components)
        components.push_back({{"name", c.name},
                              {"size", pair(c.size)},
                              {"min", pair(c.minimum)},
                              {"max", pair(c.maximum)},
                              {"flow", int(c.flow)},
                              {"padding", c.padding},
                              {"gap", c.gap},
                              {"frame", c.frame},
                              {"colour", c.colour}});
    for (const auto& n : hud.nodes) {
        nodes.push_back({{"name", n.name},
                         {"component", n.component},
                         {"parent", n.parent},
                         {"anchor", int(n.anchor)},
                         {"offset", pair(n.offset)},
                         {"label", n.label}});
        if (!n.binding.empty()) nodes.back()["binding"] = n.binding;
    }
    return {{"version", 1},
            {"palette", int(hud.palette)},
            {"components", std::move(components)},
            {"nodes", std::move(nodes)}};
}
} // namespace

bool validHud(const HudLayout& hud) {
    if (hud.palette < HudLayout::Palette::Project || hud.palette > HudLayout::Palette::Frost ||
        hud.components.size() > 32 || hud.nodes.size() > 128)
        return false;
    std::set<std::string_view> names;
    for (const auto& c : hud.components) {
        if (!key(c.name) || !names.insert(c.name).second || !key(c.frame) || !key(c.colour) ||
            !within(c.minimum, 1, 4096) || !within(c.maximum, 1, 4096) ||
            !within(c.size, 1, 4096) || c.minimum.x > c.maximum.x || c.minimum.y > c.maximum.y ||
            c.flow < HudFlow::Free || c.flow > HudFlow::Column || c.padding < 0 || c.padding > 64 ||
            c.gap < 0 || c.gap > 64)
            return false;
    }
    names.clear();
    int index = 0;
    for (const auto& n : hud.nodes) {
        if (!key(n.name) || !names.insert(n.name).second || n.component < 0 ||
            std::size_t(n.component) >= hud.components.size() || n.parent < -1 ||
            n.parent >= index || n.anchor < Anchor::TopLeft || n.anchor > Anchor::BottomRight ||
            (!n.binding.empty() &&
             std::ranges::find(kHudBindings, n.binding) == kHudBindings.end()) ||
            !within(n.offset, -4096, 4096) || n.label.size() > 128 ||
            n.label.find_first_of("\r\n\0", 0, 3) != std::string::npos)
            return false;
        ++index;
    }
    return true;
}

std::optional<std::string> serializeHud(const HudLayout& hud) {
    if (!validHud(hud)) return {};
    try {
        return tree(hud).dump(2) + "\n";
    } catch (const Json::exception&) {
        return {}; // malformed UTF-8 from an editor field
    }
}

std::optional<HudLayout> parseHud(std::string_view bytes) {
    if (bytes.size() > 256 * 1024 || bytes.find('\0') != std::string_view::npos) return {};
    // Format v1 has shallow objects and small integers only. Reject duplicate
    // keys before the parser can discard a prior value.
    struct Invalid {};
    std::vector<std::set<std::string>> keys;
    const auto check = [&](int depth, Json::parse_event_t event, Json& value) {
        using Event = Json::parse_event_t;
        if (depth > 6) throw Invalid{};
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::key && !keys.back().insert(value.get<std::string>()).second)
            throw Invalid{};
        if (event == Event::object_end) keys.pop_back();
        if (event == Event::value && value.is_number() &&
            (value.is_number_float() ||
             (value.is_number_unsigned() ? value.get<std::uint64_t>() > 4096
                                         : value.get<std::int64_t>() < -4096)))
            throw Invalid{};
        return true;
    };
    try {
        const auto j = Json::parse(bytes, check);
        HudLayout hud;
        hud.palette = HudLayout::Palette(j.at("palette").get<int>());
        for (const auto& c : j.at("components")) {
            hud.components.push_back({c.at("name").get<std::string>(), readPair(c.at("size")),
                                      readPair(c.at("min")), readPair(c.at("max")),
                                      HudFlow(c.at("flow").get<int>()), c.at("padding").get<int>(),
                                      c.at("gap").get<int>(), c.at("frame").get<std::string>(),
                                      c.at("colour").get<std::string>()});
        }
        for (const auto& n : j.at("nodes")) {
            hud.nodes.push_back({n.at("name").get<std::string>(), n.at("component").get<int>(),
                                 n.at("parent").get<int>(), Anchor(n.at("anchor").get<int>()),
                                 readPair(n.at("offset")), n.at("label").get<std::string>(),
                                 n.value("binding", std::string{})});
        }
        // Never silently strip a new field or coerce a differently shaped value on save.
        if (validHud(hud) && tree(hud) == j) return hud;
    } catch (const Invalid&) {
        return {};
    } catch (const Json::exception&) {
        return {};
    }
    return {};
}

std::vector<Rect> arrangeHud(const HudLayout& hud, Rect safe) {
    if (!validHud(hud) || !within(safe.size, 1, 4096) || !within(safe.pos, 0, 4096)) return {};
    std::vector<Rect> boxes;
    std::vector<int> cursors(hud.nodes.size());
    for (const auto& node : hud.nodes) {
        const auto& c = hud.components[std::size_t(node.component)];
        auto area = safe;
        const HudComponent* parent = nullptr;
        if (node.parent >= 0) {
            const auto p = std::size_t(node.parent);
            parent = &hud.components[std::size_t(hud.nodes[p].component)];
            area = inset(boxes[p], Margin::all(parent->padding));
        }
        const auto size = glm::min(area.size, glm::clamp(c.size, c.minimum, c.maximum));
        auto box = anchored(area, size, node.anchor);
        if (parent && parent->flow != HudFlow::Free) {
            const int axis = parent->flow == HudFlow::Row ? 0 : 1;
            auto& cursor = cursors[std::size_t(node.parent)];
            box.pos[axis] = area.pos[axis] + cursor;
            cursor += size[axis] + parent->gap;
        }
        box.pos += node.offset;
        boxes.push_back(box);
    }
    return boxes;
}

void drawHudFrame(DrawList& list, const Theme& theme, const HudComponent& style, Rect box,
                  HudLayout::Palette palette, HudState state, std::string_view label) {
    if (box.size.x <= 0 || box.size.y <= 0) return;
    auto tint = kWhite;
    if (palette == HudLayout::Palette::Amber) tint = {255, 196, 126, 255};
    if (palette == HudLayout::Palette::Frost) tint = {158, 213, 255, 255};
    const auto suffix = state == HudState::Focused    ? ".focused"
                        : state == HudState::Disabled ? ".disabled"
                                                      : "";
    const auto* slice = theme.slice(style.frame + suffix);
    if (!slice) slice = theme.slice(style.frame);
    if (style.frame != "none") {
        if (slice)
            list.nineSlice(slice->texture, slice->slice, box, tint);
        else
            list.rect(box, {28, 24, 36, 228});
        if (!slice || state == HudState::Focused) list.frame(box, tint);
        if (state == HudState::Disabled) list.rect(box, {16, 14, 24, 130});
    }
    if (!label.empty() && theme.font)
        list.text(theme.font, box, Anchor::Centre, label,
                  theme.colour(state == HudState::Disabled ? "textDisabled" : style.colour, tint));
}
} // namespace obskur::ui
