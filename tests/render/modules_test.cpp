#include "app/engine_mounts.hpp"
#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/stats/skills.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/scene/state_hash.hpp"
#include "support/module_project.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace {
using namespace obskur;
namespace fs = std::filesystem;

const fs::path source(OBSKUR_SOURCE_DIR);

entt::entity owner(Engine& engine) {
    const auto players = engine.players();
    REQUIRE(players.size() == 1);
    return players.front();
}

rpg::StatBlock& stats(Engine& engine) {
    return engine.scene().registry().get<rpg::Stats>(owner(engine)).block;
}

// A native game's action, deliberately outside the engine. The recording
// drives this same input edge in a fresh runtime during playback.
void guildJob(Engine& engine) {
    REQUIRE(stats(engine).addExperience(400, rpg::Progression{}) == 4);
    REQUIRE(engine.skills()->learn(stats(engine), "aim") == rpg::SkillResult::Changed);
    REQUIRE(engine.changeStanding("guild", 10));
    auto& bag = engine.scene().registry().emplace<rpg::Inventory>(owner(engine), 2);
    for (auto node : {"west_bank", "towpath"})
        REQUIRE(engine.crafting()->gather(bag, engine.world(), node) == rpg::Gather::Harvested);
    REQUIRE(engine.crafting()->craft(bag, "weave") == rpg::Exchange::Applied);
}

enum class Retire { None, Skills, Reputation, Crafting, Mount };

std::unique_ptr<Engine> start(const fs::path& project, const fs::path& prefs,
                              Retire retire = Retire::None) {
    auto engine = test::makeRenderEngine(
        {.window = {240, 135}, .resolution = {240, 135}, .prefPath = prefs.string()});
    REQUIRE(engine->assets().vfs().mount(source / "assets"));
    REQUIRE(engine->assets().vfs().mount(project));
    auto manifest = parseManifest(*engine->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    if (retire == Retire::Skills) manifest->systems.skills = false;
    if (retire == Retire::Reputation) manifest->systems.reputation = false;
    if (retire == Retire::Crafting) manifest->systems.crafting = false;
    if (retire == Retire::Mount) manifest->player = "prefabs/Walker.json";
    std::string why;
    REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
    engine->assets().waitAll();
    CHECK_FALSE(engine->projectActors());
    if (engine->skills() && engine->crafting() && engine->reputation()) {
        engine->setFixedUpdateHook([e = engine.get()](double) {
            if (e->scene().input().pressed("quick1")) guildJob(*e);
        });
    }
    return engine;
}

void checkJob(Engine& engine, Retire retire = Retire::None) {
    auto& reg = engine.scene().registry();
    const auto player = owner(engine);
    CHECK(stats(engine).level() == 5);
    CHECK(stats(engine).get("attack") == (retire == Retire::Skills ? 8 : 10));
    REQUIRE(bool(engine.skills()) == (retire != Retire::Skills));
    if (engine.skills()) CHECK(engine.skills()->learned(stats(engine), "aim"));
    REQUIRE(bool(engine.reputation()) == (retire != Retire::Reputation));
    if (engine.reputation()) {
        CHECK(engine.reputation()->standing(engine.world(), "guild").value() == 10);
        CHECK(engine.world().flag("modules.reputation.met.endorsed"));
    } else
        CHECK_FALSE(rpg::Reputation::hasState(engine.world()));
    auto& bag = reg.get<rpg::Inventory>(player);
    CHECK(bag.count("basket") == 1);
    CHECK(bag.count("reed") == 0);
    CHECK(bag.count("flax") == 0);
    REQUIRE(bool(engine.crafting()) == (retire != Retire::Crafting));
    if (engine.crafting()) {
        CHECK(engine.crafting()->gather(bag, engine.world(), "west_bank") == rpg::Gather::Depleted);
        CHECK(engine.crafting()->craft(bag, "weave") == rpg::Exchange::Missing);
    } else
        CHECK_FALSE(rpg::Crafting::hasState(engine.world()));
    if (retire == Retire::Mount) {
        CHECK_FALSE(reg.any_of<anim::PersonalMount, anim::Saddle>(player));
        CHECK(reg.view<HorseVisual>().empty());
    } else {
        REQUIRE(reg.view<HorseVisual>().size() == 1);
        const auto& mount = reg.get<anim::PersonalMount>(player);
        CHECK(mount.id == "millrace");
        CHECK(mount.parkedMap == "maps/river.tmj");
        CHECK(reg.get<HorseVisual>(*reg.view<HorseVisual>().begin()).owner == player);
    }
}

void play(Engine& engine) {
    auto& keys = engine.inputDevices();
    keys.keyDown(SDL_SCANCODE_1);
    REQUIRE(engine.step(1));
    keys.keyUp(SDL_SCANCODE_1);
    keys.keyDown(SDL_SCANCODE_E);
    REQUIRE(engine.step(1));
    keys.keyUp(SDL_SCANCODE_E);
    REQUIRE(engine.step(28));
    keys.keyDown(SDL_SCANCODE_A);
    REQUIRE(engine.step(12));
    keys.keyUp(SDL_SCANCODE_A);
    REQUIRE(engine.step(18));
}

TEST_CASE("module compatibility: replay Courtyard and Millrace in clean profiles and reload the "
          "same party") {
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "module-replay";
    fs::remove_all(root);
    test::stageModuleProject(source, root / "guild");
    for (bool guild : {false, true}) {
        CAPTURE(guild);
        const auto project = guild ? root / "guild" : source / "games/courtyard";
        const auto prefs = root / (guild ? "enabled" : "base");
        auto e = start(project, prefs);
        if (!guild) {
            CHECK_FALSE(e->skills());
            CHECK_FALSE(e->reputation());
            CHECK_FALSE(e->crafting());
            CHECK_FALSE(e->scene().registry().any_of<anim::PersonalMount, rpg::Stats>(owner(*e)));
        }
        const auto initial = e->scene().registry().get<scene::Transform>(owner(*e));
        e->startRecording();
        play(*e);
        auto recording = e->stopRecording();
        REQUIRE(recording.size() == 60);
        REQUIRE(recording.save(root / "input.json"));
        CHECK(e->scene().registry().get<scene::Transform>(owner(*e)).x < initial.x);
        if (guild) checkJob(*e);
        const auto state = scene::stateHash(e->scene());
        const auto snapshot = e->saveData();
        REQUIRE(e->saveSlot("slot1"));
        e.reset();
        auto replay = start(project, prefs / "replay");
        std::string why;
        auto recorded = input::InputRecording::load(root / "input.json", &why);
        REQUIRE_MESSAGE(recorded, why);
        replay->playRecording(std::move(*recorded));
        REQUIRE(replay->step(60));
        CHECK(replay->replayPosition() == 60);
        CHECK(scene::stateHash(replay->scene()) == state);
        CHECK(replay->saveData() == snapshot);
        replay.reset();
        auto restored = start(project, prefs);
        for (int pass = 0; pass < 2; ++pass) {
            REQUIRE(restored->loadSlot("slot1"));
            restored->assets().waitAll();
            REQUIRE(restored->step(2));
            if (guild)
                checkJob(*restored);
            else
                CHECK_FALSE(restored->scene().registry().any_of<anim::PersonalMount, rpg::Stats>(
                    owner(*restored)));
        }
    }
}

// Demonstrate an intentional conversion in the old runtime. Never edit
// checksummed slot files or silently strip an unknown namespace on load.
TEST_CASE("module compatibility: retire one feature without discarding other saved progress") {
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "module-retire";
    fs::remove_all(root);
    test::stageModuleProject(source, root / "guild");
    for (auto retire : {Retire::Skills, Retire::Reputation, Retire::Crafting, Retire::Mount}) {
        CAPTURE(static_cast<int>(retire));
        auto e = start(root / "guild", root / "old");
        play(*e);
        checkJob(*e);
        const auto original = e->saveData();
        if (retire == Retire::Skills) {
            REQUIRE(e->skills()->refund(stats(*e), "aim") == rpg::SkillResult::Changed);
        } else if (retire == Retire::Mount) {
            REQUIRE(anim::onFoot(e->scene().registry(), owner(*e)));
            e->scene().registry().remove<anim::PersonalMount, anim::Saddle>(owner(*e));
        } else {
            const auto prefix =
                retire == Retire::Crafting ? rpg::Crafting::prefix : rpg::Reputation::prefix;
            std::vector<std::string> keys;
            for (const auto& [key, v] : e->world().values())
                if (key.starts_with(prefix)) keys.push_back(key);
            REQUIRE_FALSE(keys.empty());
            for (const auto& key : keys) e->world().erase(key);
        }
        const auto converted = e->saveData();
        e.reset();
        const auto next = root / std::to_string(static_cast<int>(retire));
        fs::copy(root / "guild", next, fs::copy_options::recursive);
        if (retire == Retire::Mount) {
            // New games use Walker. Remove the old mount pack from this VFS
            // so a stale rider hidden in a party snapshot cannot go unnoticed.
            fs::rename(next / "prefabs/Rider.json", root / "Rider.json");
            for (auto file : {"mounted.json", "mounted.png", "mare.json", "mare.png"})
                fs::rename(next / "sprites" / file, root / file);
        }
        auto updated = start(next, next / "prefs", retire);
        const auto before = updated->saveData();
        REQUIRE_FALSE(updated->restoreData(original));
        CHECK(updated->saveData() == before);
        REQUIRE(updated->restoreData(converted));
        updated->assets().waitAll();
        REQUIRE(updated->step(2));
        checkJob(*updated, retire);
        REQUIRE(updated->saveSlot("slot2"));
        REQUIRE(updated->loadSlot("slot2"));
        checkJob(*updated, retire);
    }
}
} // namespace
