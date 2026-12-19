#include "app/game_project.hpp"
#include "app/world_view.hpp"
#include "render_fixture.hpp"
#include "sim/scene/light.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
struct ScratchGame {
    fs::path dir = fs::temp_directory_path() /
                   ("obskur-world-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    explicit ScratchGame(const fs::path& game) {
        REQUIRE(fs::create_directory(dir));
        fs::copy(game, dir, fs::copy_options::recursive);
    }
    ~ScratchGame() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};
TEST_CASE(
    "world workspace reopens linked gate, lamp and actor and picks through both art profiles") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const fs::path src(OBSKUR_SOURCE_DIR);
    for (int density : {1, 4}) {
        CAPTURE(density);
        ScratchGame game(src / (density == 1 ? "games/courtyard" : "games/courtyard-dusk"));
        assets::Vfs files;
        REQUIRE(files.mount(game.dir));
        editor::WorldView source;
        source.files = &files;
        source.path = "maps/garden.tmj";
        source.folder = "prefabs";
        editor::WorldWorkspace w(source);
        REQUIRE(w.session.document().editable());
        REQUIRE(w.place("Chapel", {103, 120}));
        const auto gate = w.session.selection().front();
        REQUIRE(w.place("DoorGlow", {110, 122}));
        const auto lamp = w.session.selection().front();
        REQUIRE(w.edit("Light.intensity", 4.25));
        REQUIRE(w.place("Warden", {141, 177}));
        const auto actor = w.session.selection().front();
        REQUIRE(w.session.save(w.project) == editor::MapSave::Saved);
        std::ofstream out(game.dir / "prefabs/DoorGlow.json");
        out << R"({"components":{"Light":{"radius":37,"intensity":9}}})";
        out.close();
        REQUIRE(out.good());
        auto desc = playerMain({}, nullptr, game.dir.string(), (src / "assets").string());
        desc.render.resolution = {1280, 720};
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        desc.window.width = 1280;
        desc.window.height = 720;
        auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
        REQUIRE(engine);
        REQUIRE(desc.start);
        desc.start(*engine);
        engine->assets().waitAll();
        engine->scene().camera().stopFollowing();
        engine->camera().position = {0, 132};
        REQUIRE(engine->step(3));
        auto view = editor::worldView(*engine, "prefabs");
        CHECK(view.density == float(density));
        editor::WorldWorkspace reopened(view);
        REQUIRE(reopened.session.select({lamp}));
        REQUIRE(reopened.fields());
        CHECK(reopened.fields()->at("Light.intensity") == 9);
        auto& reg = engine->scene().registry();
        entt::entity warden = entt::null;
        int found = 0;
        for (auto [e, id] : reg.view<scene::PersistentId>().each()) {
            const int key = static_cast<int>(id.object);
            if (key == lamp) {
                auto& light = reg.get<scene::Light>(e);
                CHECK(light.radius == 37);
                CHECK(light.intensity == 4.25f);
                ++found;
            }
            if (key == gate || key == actor) {
                CAPTURE(key);
                if (key == actor) warden = e;
                const auto& t = reg.get<scene::Transform>(e);
                auto at = render::worldToWindow(engine->worldLayout(), engine->cameraView(),
                                                {t.x, t.y, t.z + 14});
                auto pixel = render::windowToFramebuffer(engine->worldLayout(),
                                                         engine->cameraView(), at + .5f);
                REQUIRE(pixel);
                reopened.selectVisible(view, *pixel);
                CHECK(reopened.session.selection() == editor::MapSession::Selection{key});
                ++found;
            }
        }
        REQUIRE(found == 3);
        REQUIRE(reg.valid(warden));
        // A runtime player can hide an authored object. Picking through the
        // player to the nearest anchor would select the wrong object.
        auto& foot = reg.get<scene::Transform>(warden);
        for (bool front : {false, true}) {
            foot.x = foot.y = front ? 164.f : 156.f;
            REQUIRE(engine->step(1));
            const auto& layout = engine->worldLayout();
            const auto& camera = engine->cameraView();
            auto at = render::worldToWindow(layout, camera, {160, 160, 30});
            auto pixel = render::windowToFramebuffer(layout, camera, at + .5f);
            REQUIRE(pixel);
            REQUIRE(engine->pickEntity(*pixel) == (front ? warden : engine->players().front()));
            reopened.selectVisible(view, *pixel);
            if (front)
                CHECK(reopened.session.selection() == editor::MapSession::Selection{actor});
            else
                CHECK(reopened.session.selection().empty());
        }
    }
}
} // namespace
