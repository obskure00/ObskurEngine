#include "ui/hud_content.hpp"
#include <doctest/doctest.h>
#include <limits>

namespace {
using namespace obskur::ui;
TEST_CASE("HUD v1 keeps captions and resolves automatic, manual and rejected bindings") {
    HudLayout h;
    h.components.push_back({.name = "panel"});
    h.nodes.push_back({.name = "slot1", .label = "sample"});
    auto& node = h.nodes[0];
    const auto old = serializeHud(h);
    REQUIRE(old);
    CHECK(old->find("binding") == std::string::npos);
    CHECK(parseHud(*old) == h);
    CHECK(hudBinding(node) == "slot1");
    node.name = "slot9";
    CHECK(hudBinding(node) == "caption");
    for (auto key : kHudBindings) {
        node.binding = key;
        CHECK(hudBinding(node) == key);
        const auto text = serializeHud(h);
        REQUIRE(text);
        CHECK(parseHud(*text) == h);
    }
    node.binding = "party";
    CHECK_FALSE(serializeHud(h));
    auto broken = *old;
    broken.insert(broken.find("\"label\""), "\"binding\":\"slot0\",");
    CHECK_FALSE(parseHud(broken));
}
TEST_CASE("HUD data previews distinguish missing art, empty slots, long labels and full bars") {
    Theme theme;
    theme.icons["check.on"].texture = 12;
    HudNode node{.name = "slot4", .label = "4"};
    auto sample = [&](HudPreview preview) { return previewHud(node, theme, preview); };
    CHECK(sample(HudPreview::Captions).label == "4");
    auto empty = sample(HudPreview::Empty);
    CHECK_FALSE(empty.icon);
    CHECK_FALSE(empty.charges);
    CHECK(empty.label.empty());
    auto full = sample(HudPreview::Full);
    REQUIRE(full.icon);
    CHECK(full.icon->texture == 12);
    CHECK(full.charges == 3);
    CHECK(full.cooldown == .5f);
    auto missing = sample(HudPreview::MissingIcon);
    CHECK_FALSE(missing.icon);
    CHECK(missing.label == "?");
    node.binding = "quest";
    CHECK(sample(HudPreview::LongText).label.size() > sample(HudPreview::Full).label.size());
    for (const auto* key : {"hp", "mp", "target"}) {
        node.binding = key;
        CHECK(sample(HudPreview::Empty).fraction == 0.f);
        CHECK(sample(HudPreview::Full).fraction == 1.f);
    }
    node.binding = "caption";
    CHECK(sample(HudPreview::Empty).label == "4");
}

TEST_CASE("radial HUD cooldown covers clockwise quarters and bounds draw work") {
    const Rect box{{10, 20}, {16, 16}};
    DrawList list;
    for (float f : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::quiet_NaN()})
        drawCooldown(list, box, f);
    CHECK(list.empty());
    for (int q = 1; q <= 4; ++q) {
        list.clear();
        drawCooldown(list, box, float(q) / 4);
        int pixels = 0;
        for (const auto& quad : list.quads()) {
            const auto d = quad.dst;
            pixels += d.z * d.w;
            for (int y = d.y; y < d.y + d.w; ++y)
                for (int x = d.x; x < d.x + d.z; ++x) {
                    REQUIRE(box.contains({x, y}));
                    const int quadrant = x >= 18 ? (y < 28 ? 1 : 2) : (y < 28 ? 4 : 3);
                    CHECK(quadrant <= q);
                }
        }
        CHECK(pixels == q * 64);
    }
    list.clear();
    drawCooldown(list, {{}, {4096, 4096}}, .72f);
    CHECK(list.quads().size() <= 192);
    list.clear();
    drawCooldown(list, box, 2);
    REQUIRE(list.quads().size() == 1);
    CHECK(list.quads()[0].dst == glm::ivec4{10, 20, 16, 16});
}

TEST_CASE("HUD elides long UTF-8 labels and hides absent or undersized data") {
    Theme theme;
    auto font = std::make_shared<Font>();
    font->lineHeight = 5;
    for (char32_t c : {U'X', U'.', U'\u00fc'}) font->glyphs[c] = {{0, 0, 3, 5}, {0, 0}, 4};
    theme.font.font = font;
    theme.font.texture = 11;
    const HudComponent style{.name = "title", .frame = "none"};
    const Rect box{{7, 13}, {28, 10}};
    HudContent data;
    data.label = "X\xc3\xbcXXXXXXXXXXXX";
    DrawList list;
    const auto draw = [&](Rect area) {
        list.clear();
        drawHudContent(list, theme, style, area, HudLayout::Palette::Project, HudState::Normal,
                       data);
    };
    draw(box);
    REQUIRE(list.quads().size() == 6);
    for (const auto& q : list.quads()) {
        CHECK(q.dst.x >= 9);
        CHECK(q.dst.x + q.dst.z <= box.right() - 2);
    }
    draw({{}, {10, 10}});
    CHECK(list.empty());
    draw({{}, {10, 4}});
    CHECK(list.empty());
    data.visible = false;
    data.fraction = 1.f;
    draw(box);
    CHECK(list.empty());
    data.visible = true;
    data.fraction = std::numeric_limits<float>::quiet_NaN();
    data.label.clear();
    draw(box);
    REQUIRE(list.quads().size() == 1);
    CHECK(list.quads().front().colour != data.fill);
}
} // namespace
