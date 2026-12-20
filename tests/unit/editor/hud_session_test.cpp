#include "editor/hud_session.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
using namespace obskur;
using namespace obskur::editor;
namespace fs = std::filesystem;
using Json = nlohmann::json;

struct HudFolder {
    fs::path root = fs::temp_directory_path() /
                    ("obskur-hud-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = root / "hud.json";
    HudFolder() { REQUIRE(fs::create_directory(root)); }
    ~HudFolder() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

TEST_CASE("HUD components place a portrait, quest and four shared slots on each safe grid") {
    auto h = exampleHud();
    const auto bytes = ui::serializeHud(h);
    REQUIRE(bytes);
    REQUIRE(ui::parseHud(*bytes) == h);
    for (const auto size : {glm::ivec2{320, 180}, {240, 135}, {640, 360}}) {
        const ui::Rect safe{{8, 11}, size};
        const auto boxes = ui::arrangeHud(h, safe);
        REQUIRE(boxes.size() == 10);
        CHECK(boxes[0] == ui::Rect{{12, 15}, {32, 32}});
        CHECK(boxes[1].right() == safe.right() - 4);
        CHECK(boxes[1].pos.y == 15);
        for (std::size_t i = 3; i < 7; ++i) {
            CHECK(boxes[i].bottom() == safe.bottom() - 6);
            CHECK(boxes[i].size == glm::ivec2{24, 24});
            if (i > 3) CHECK(boxes[i].pos.x == boxes[i - 1].right() + 2);
        }
        CHECK(boxes[6].right() == safe.right() - 6);
        CHECK(boxes[7].pos == safe.pos + glm::ivec2{40, 7});
        CHECK(boxes[8].pos == safe.pos + glm::ivec2{40, 19});
        CHECK(boxes[9].pos.x + boxes[9].size.x / 2 == safe.pos.x + safe.size.x / 2);
    }
    const ui::Rect safe{{}, {320, 180}};
    h.components[3].size = {1, 128};
    h.components[3].minimum = {16, 8};
    h.components[3].maximum = {48, 12};
    h.components[2].flow = ui::HudFlow::Column;
    h.components[2].size = {30, 64};
    auto boxes = ui::arrangeHud(h, safe);
    REQUIRE(boxes.size() == 10);
    for (std::size_t i = 3; i < 7; ++i) {
        CHECK(boxes[i].size == glm::ivec2{16, 12});
        CHECK(boxes[i].pos.x == boxes[2].pos.x + 7);
        if (i > 3) CHECK(boxes[i].pos.y == boxes[i - 1].bottom() + 2);
    }
    h.components[2].flow = ui::HudFlow::Free;
    h.nodes[3].anchor = ui::Anchor::BottomLeft;
    h.nodes[3].offset = {1, -1};
    boxes = ui::arrangeHud(h, safe);
    CHECK(boxes[3].pos.x == boxes[2].pos.x + 3);
    CHECK(boxes[3].bottom() == boxes[2].bottom() - 3);
    CHECK(ui::arrangeHud(h, {}).empty());
}

TEST_CASE("HUD parser preserves only complete unambiguous versioned layouts") {
    auto h = exampleHud();
    const auto bytes = *ui::serializeHud(h);
    const auto tree = Json::parse(bytes);
    for (const auto& text : {std::string("{}"), std::string("{"), std::string(256 * 1024 + 1, ' '),
                             std::string(50, '[') + std::string(50, ']'), bytes + '\0',
                             "{\"version\":1," + bytes.substr(1)}) {
        CHECK_FALSE(ui::parseHud(text));
    }
    auto invalid = [&](const char* path, Json value) {
        CAPTURE(path);
        auto copy = tree;
        copy[Json::json_pointer(path)] = std::move(value);
        CHECK_FALSE(ui::parseHud(copy.dump()));
    };
    invalid("/version", 2);
    invalid("/unknown", "data");
    invalid("/palette", false);
    invalid("/palette", 3);
    invalid("/components/0/size", {1, 2, 3});
    invalid("/components/0/size", {16.0, 12});
    invalid("/components/0/size", {1, 0});
    invalid("/components/0/min", {513, 8});
    invalid("/components/0/frame", "bad/name");
    invalid("/components/0/gap", 65);
    invalid("/components/0/flow", -1);
    invalid("/components/0/name", "Belt");
    invalid("/nodes/0/anchor", 9);
    invalid("/nodes/0/name", "slot1");
    invalid("/nodes/0/parent", 0);
    invalid("/nodes/3/parent", 4);
    invalid("/nodes/2/component", 6);
    invalid("/nodes/1/offset", {0, -4097});
    invalid("/nodes/1/component", 18446744073709551615ULL);
    invalid("/nodes/0/label", "line\nbreak");
    invalid("/nodes/0/label", std::string(129, 'x'));
    h.nodes[0].label = "\xff";
    CHECK_FALSE(ui::serializeHud(h));
    h.nodes[0].label.clear();
    h.nodes[0].component = -1;
    CHECK_FALSE(ui::serializeHud(h));
    CHECK(ui::arrangeHud(h, {{}, {320, 180}}).empty());
    h = exampleHud();
    h.nodes.resize(129);
    CHECK_FALSE(ui::validHud(h));
    h = exampleHud();
    h.components.resize(33);
    CHECK_FALSE(ui::validHud(h));
}

TEST_CASE("HUD state previews use the project's nine slices and a reversible palette") {
    ui::Theme theme;
    for (const auto& [key, id] :
         {std::pair{"button", 1u}, {"button.focused", 2u}, {"button.disabled", 3u}}) {
        auto& s = theme.slices[key];
        s.texture = id;
        s.slice.src = {0, 0, 9, 9};
        s.slice.border = {3, 3, 3, 3};
    }
    auto c = exampleHud().components[3];
    const ui::Rect box{{}, {24, 24}};
    for (const auto state : {ui::HudState::Normal, ui::HudState::Focused, ui::HudState::Disabled}) {
        ui::DrawList list;
        ui::drawHudFrame(list, theme, c, box, ui::HudLayout::Palette::Frost, state, "");
        REQUIRE(list.quads().size() >= 9);
        CHECK(list.quads()[0].texture == unsigned(state) + 1);
        CHECK(list.quads()[0].colour.b > list.quads()[0].colour.r);
        CHECK(list.quads()[0].dst == glm::ivec4{0, 0, 3, 3});
    }
    ui::DrawList list;
    c.frame = "none";
    ui::drawHudFrame(list, theme, c, box, ui::HudLayout::Palette::Amber, ui::HudState::Normal, "");
    CHECK(list.empty());
    c.frame = "missing";
    ui::drawHudFrame(list, theme, c, box, ui::HudLayout::Palette::Amber, ui::HudState::Normal, "");
    REQUIRE_FALSE(list.empty());
    CHECK(list.quads().back().colour.r > list.quads().back().colour.b);
}

TEST_CASE("HUD history handles component edits, reparenting, theme undo, save and reopen") {
    HudFolder dir;
    HudSession s(dir.root);
    REQUIRE(s.editable());
    CHECK(s.save() == MapSave::Unchanged);
    CHECK_FALSE(s.undo());
    CHECK_FALSE(s.redo());
    auto h = exampleHud();
    REQUIRE(s.replace(h));
    CHECK_FALSE(s.replace(h));
    CHECK_FALSE(s.removeNode(2));
    CHECK_FALSE(s.removeNode(-1));
    CHECK_FALSE(s.removeNode(10));
    REQUIRE(s.removeNode(1));
    CHECK(s.layout().nodes[2].parent == 1);
    REQUIRE(s.undo());
    CHECK(s.layout() == h);
    h.palette = ui::HudLayout::Palette::Amber;
    REQUIRE(s.replace(h));
    CHECK_FALSE(s.redo());
    REQUIRE(s.undo());
    REQUIRE(s.save() == MapSave::Saved);
    CHECK_FALSE(s.dirty());
    CHECK(HudSession(dir.root).layout() == exampleHud());
    REQUIRE(s.redo());
    CHECK(s.dirty());
    REQUIRE(s.save() == MapSave::Saved);
    CHECK(HudSession(dir.root).layout() == h);
    CHECK(s.undo());
    CHECK(s.dirty());
    CHECK(s.redo());
    CHECK_FALSE(s.dirty());
    h.nodes[0].parent = 0;
    CHECK_FALSE(s.replace(h));
    CHECK_FALSE(s.dirty());
    auto changed = s.layout();
    for (int i = 1; i <= 70; ++i) {
        changed.nodes[0].offset.x = 100 + i;
        REQUIRE(s.replace(changed));
    }
    for (int i = 0; i < 64; ++i) REQUIRE(s.undo());
    CHECK_FALSE(s.undo());
}

TEST_CASE("HUD transactions protect pending saves, rival writers and read-only documents") {
    HudFolder dir;
    const auto example = exampleHud();
    SUBCASE("interrupted creation") {
        HudSession s(dir.root);
        REQUIRE(s.replace(example));
        REQUIRE(s.stage() == MapSave::Staged);
        CHECK_FALSE(fs::exists(dir.file));
        const DocumentStorage storage{dir.root, "hud.json", std::nullopt};
        CHECK_FALSE(storage.recover(4));
        CHECK(storage.recover(256 * 1024) == ui::serializeHud(example));
        HudSession fresh(dir.root);
        REQUIRE(fresh.recover());
        CHECK_FALSE(fresh.recover());
        CHECK(fresh.save() == MapSave::RecoveryPending);
        REQUIRE(fresh.publish() == MapSave::Saved);
        CHECK(HudSession(dir.root).layout() == example);
    }
    SUBCASE("rival first save") {
        HudSession s(dir.root);
        REQUIRE(s.replace(example));
        REQUIRE(s.stage() == MapSave::Staged);
        std::ofstream(dir.file) << "other";
        CHECK(s.publish() == MapSave::Conflict);
        CHECK(s.dirty());
        std::string word;
        std::ifstream(dir.file) >> word;
        CHECK(word == "other");
    }
    SUBCASE("outside edit to an existing HUD") {
        std::ofstream(dir.file, std::ios::binary) << *ui::serializeHud(example);
        HudSession s(dir.root);
        REQUIRE(s.removeNode(6));
        REQUIRE(s.stage() == MapSave::Staged);
        HudSession fresh(dir.root);
        REQUIRE(fresh.recover());
        std::ofstream(dir.file) << "external";
        CHECK(fresh.publish() == MapSave::Conflict);
        CHECK(fs::exists(dir.root / "hud.json.obskur-pending" / "edited"));
        CHECK(fs::file_size(dir.file) == 8);
    }
    SUBCASE("malformed original or recovery") {
        std::ofstream(dir.file) << "invalid";
        HudSession bad(dir.root);
        CHECK_FALSE(bad.editable());
        CHECK_FALSE(bad.replace(example));
        CHECK(bad.save() == MapSave::Invalid);
        CHECK(bad.publish() == MapSave::Invalid);
        std::ofstream(dir.file, std::ios::binary) << *ui::serializeHud(example);
        HudSession s(dir.root);
        REQUIRE(s.removeNode(6));
        REQUIRE(s.stage() == MapSave::Staged);
        std::ofstream(dir.root / "hud.json.obskur-pending" / "edited") << "bad";
        HudSession fresh(dir.root);
        CHECK_FALSE(fresh.recover());
        CHECK(s.publish() == MapSave::Invalid);
        CHECK(fresh.layout() == example);
    }
    SUBCASE("unsupported target") {
        fs::create_directory(dir.file);
        CHECK_FALSE(HudSession(dir.root).editable());
        CHECK_FALSE(HudSession({}).editable());
        const DocumentStorage storage{dir.root, "../hud.json", std::nullopt};
        CHECK(storage.stage("other") == MapSave::Invalid);
    }
}
} // namespace
