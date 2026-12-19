#include "app/game_project.hpp"
#include "app/world_view.hpp"
#include "editor/geometry.hpp"
#include "editor/preview.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/items/items.hpp"
#include <chrono>
#include <fstream>

namespace {
using namespace obskur;
using namespace obskur::editor;
namespace fs = std::filesystem;
struct Project {
    fs::path base = fs::temp_directory_path() /
                    ("obskur play " +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assets::Vfs files;
    WorldView view;
    Project() {
        REQUIRE(fs::create_directory(base));
        fs::copy(fs::path(OBSKUR_SOURCE_DIR) / "games/sample", base / "source",
                 fs::copy_options::recursive);
        REQUIRE(files.mount(base / "source"));
        view.files = &files;
        view.path = "maps/crypt.tmj";
        view.folder = "prefabs";
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(base, ec);
    }
};
TEST_CASE("isolated preview keeps the cursor spawn and unsaved edits private") {
    Project p;
    WorldWorkspace w(p.view);
    Preview play;
    CHECK_FALSE(play.launch());
    CHECK_FALSE(play.prepare(w, false));
    CHECK_FALSE(play.prepare(w, true));
    w.cursor = glm::vec2(-1, 0);
    CHECK_FALSE(play.prepare(w, true));
    w.cursor = glm::vec2(42.5f, 80);
    const auto original = p.files.readText(p.view.path);
    REQUIRE(w.place("Chest", {32, 64}));
    const auto source = w.session.document().serialize();
    REQUIRE(play.prepare(w, true));
    CHECK_FALSE(play.prepare(w, true));
    assets::Vfs files;
    REQUIRE(files.mount(play.project()));
    auto manifest = parseManifest(*files.readText("game.json"));
    REQUIRE(manifest);
    CHECK(manifest->titleScreen);
    CHECK(manifest->startSpawn == "__preview");
    CHECK(manifest->startMap == p.view.path);
    auto doc = MapDocument::open(p.view.path, *files.readText(p.view.path));
    REQUIRE(doc.editable());
    const int last = doc.root().at("nextobjectid").get<int>() - 1;
    REQUIRE(doc.object(last));
    CHECK(doc.object(last)->at("x") == 42.5);
    CHECK(doc.object(last)->at("name") == "__preview");
    REQUIRE(doc.object(last - 1));
    CHECK(doc.object(last - 1)->at("type") == "Chest");
    auto view = p.view;
    view.files = &files;
    WorldWorkspace copy(view);
    Preview nested;
    copy.spawn = "start";
    CHECK_FALSE(nested.prepare(copy, false));
    const auto dir = play.project();
    REQUIRE(play.stop());
    CHECK_FALSE(fs::exists(dir));
    CHECK(w.session.document().serialize() == source);
    CHECK(p.files.readText(p.view.path) == original);
    CHECK(w.session.dirty());
    CHECK_FALSE(play.apply(w));
}

TEST_CASE("isolated preview rejects invalid project input and stale or malformed lamp edits") {
    Project p;
    WorldWorkspace w(p.view);
    w.spawn = "start";
    Geometry g;
    g.brush = Brush::Light;
    REQUIRE(g.refresh(w.session.document(), p.files));
    REQUIRE(g.apply(w.session, p.files, 0, {2, 2}));
    const auto id = w.session.selection().front();
    Preview play;
    SUBCASE("native module") {
        fs::create_directory(w.project / "native");
        CHECK_FALSE(play.prepare(w, false));
    }
    SUBCASE("invalid manifest") {
        std::ofstream(w.project / "game.json") << "{";
        CHECK_FALSE(play.prepare(w, false));
    }
#ifndef _WIN32
    SUBCASE("symlink") {
        fs::create_directory_symlink(w.project, w.project / "loop");
        CHECK_FALSE(play.prepare(w, false));
    }
#endif
    SUBCASE("lamp proposal") {
        REQUIRE(play.prepare(w, false));
        assets::Vfs files;
        REQUIRE(files.mount(play.project()));
        auto view = p.view;
        view.files = &files;
        WorldWorkspace copy(view);
        CHECK_FALSE(Preview::propose(w, id, 2));
        CHECK_FALSE(Preview::propose(copy, id, -1));
        CHECK_FALSE(Preview::propose(copy, id + 1, 2));
        CHECK_FALSE(Preview::propose(copy, 2, 4));
        REQUIRE(Preview::propose(copy, id, 3));
        SUBCASE("stale source") {
            REQUIRE(w.session.transform(1, 0));
        }
        SUBCASE("torn proposal") {
            std::ofstream(play.project() / ".obskur-lamp.json") << "{";
        }
        REQUIRE(play.stop());
        const auto before = w.session.document().serialize();
        CHECK_FALSE(play.apply(w));
        CHECK(w.session.document().serialize() == before);
    }
}

#if OBSKUR_SCRIPTING
struct GuardLog {
    bool defeated = false;
    void onDefeat(const rpg::EnemyDefeated& d) {
        if (d.enemy == "guardian") defeated = true;
    }
};
TEST_CASE("isolated preview opens a chest, defeats the guardian and returns only lamp intensity") {
    Project p;
    WorldWorkspace w(p.view);
    w.spawn = "start";
    const auto original = p.files.readText(p.view.path);
    const auto prefs = p.base / "prefs";
    fs::create_directory(prefs);
    std::ofstream(prefs / "slot1.json") << "original";
    Geometry g;
    g.brush = Brush::Light;
    g.name = "lamp";
    REQUIRE(g.refresh(w.session.document(), p.files));
    REQUIRE(g.apply(w.session, p.files, 0, {3, 4}));
    int id = w.session.selection().front();
    const auto baseline = w.session.document().serialize();
    Preview play;
    REQUIRE(play.prepare(w, false));
    const auto dir = play.project();
    const auto privatePrefs = play.prefs();
    GuardLog log;
    {
        auto e = test::makeRenderEngine(
            {.window = {480, 270}, .resolution = {240, 135}, .prefPath = privatePrefs.string()});
        REQUIRE(e->assets().vfs().mount(fs::path(OBSKUR_SOURCE_DIR) / "assets"));
        REQUIRE(e->assets().vfs().mount(dir));
        auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
        REQUIRE(manifest);
        REQUIRE(startProject(*e, *manifest));
        e->scene().events().sink<rpg::EnemyDefeated>().connect<&GuardLog::onDefeat>(log);
        auto press = [&](SDL_Scancode code, int n = 1) {
            e->inputDevices().keyDown(static_cast<std::uint16_t>(code));
            REQUIRE(e->step(n));
            e->inputDevices().keyUp(static_cast<std::uint16_t>(code));
            REQUIRE(e->step(1));
        };
        REQUIRE(e->step(2));
        press(SDL_SCANCODE_RETURN);
        press(SDL_SCANCODE_BACKSPACE);
        auto view = worldView(*e, "prefabs");
        WorldWorkspace copy(view);
        auto* light = view.lamp(id);
        REQUIRE(light);
        *light = 3.5f;
        REQUIRE(Preview::propose(copy, id, *light));
        press(SDL_SCANCODE_E);
        REQUIRE(e->step(3));
        REQUIRE(e->players().size() == 1);
        auto& reg = e->scene().registry();
        REQUIRE(reg.all_of<rpg::Inventory>(e->players().front()));
        CHECK(reg.get<rpg::Inventory>(e->players().front()).count("key") == 1);
        press(SDL_SCANCODE_D, 22);
        press(SDL_SCANCODE_E);
        REQUIRE(e->step(4));
        CHECK(e->world().flag("crypt.lever"));
        press(SDL_SCANCODE_D, 20);
        auto strike = [&] {
            press(SDL_SCANCODE_J);
            REQUIRE(e->step(12));
        };
        strike();
        strike();
        CHECK(e->world().integer("crypt.slimes") == 2);
        press(SDL_SCANCODE_D, 22);
        REQUIRE(e->step(65));
        CHECK(e->world().flag("guardian.awake"));
        for (int i = 0; i < 4; ++i) strike();
        CHECK(log.defeated);
        REQUIRE(e->saveSlot("slot1"));
        CHECK(fs::exists(privatePrefs / "slot1.json"));
        REQUIRE(e->saveSettings());
        CHECK(fs::exists(privatePrefs / "settings.json"));
        CHECK(fs::exists(privatePrefs / "bindings.json"));
    }
    REQUIRE(play.stop());
    CHECK_FALSE(fs::exists(dir));
    CHECK_FALSE(fs::exists(privatePrefs));
    std::string text;
    std::ifstream(prefs / "slot1.json") >> text;
    CHECK(text == "original");
    CHECK_FALSE(fs::exists(prefs / "settings.json"));
    CHECK_FALSE(fs::exists(prefs / "bindings.json"));
    CHECK(p.files.readText(p.view.path) == original);
    CHECK(w.session.document().serialize() == baseline);
    REQUIRE(play.lamp() == id);
    REQUIRE(play.apply(w));
    CHECK_FALSE(play.apply(w));
    CHECK(*w.property(*w.session.document().object(id), "intensity") == 3.5);
    REQUIRE(w.session.undo());
    CHECK(w.session.document().serialize() == baseline);
    REQUIRE(w.session.redo());
    REQUIRE(w.session.save(w.project) == MapSave::Saved);
    WorldWorkspace reopened(p.view);
    CHECK(*w.property(*reopened.session.document().object(id), "intensity") == 3.5);
}
#endif
} // namespace

#if defined(OBSKUR_TEST_PLAYER) && OBSKUR_SCRIPTING
TEST_CASE("isolated preview launches and reaps the sibling player") {
    // The parent only manages a process. The child owns its window and video driver.
    Project p;
    p.view.path = "maps/town.tmj";
    WorldWorkspace w(p.view);
    w.spawn = "start";
    Preview play;
    REQUIRE(play.prepare(w, false));
    const auto root = play.project();
    REQUIRE(play.launch(true));
    CHECK_FALSE(play.launch(true));
    SDL_Delay(350);
    CHECK(play.running());
    REQUIRE(play.stop());
    CHECK_FALSE(play.running());
    CHECK_FALSE(fs::exists(root));
}
#endif
