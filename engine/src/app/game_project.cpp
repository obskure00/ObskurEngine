#include "app/game_project.hpp"

#include "app/engine.hpp"
#include "app/engine_mounts.hpp"
#include "app/engine_schedules.hpp"
#include "core/local_file.hpp"
#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/state/reputation.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/inspect.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <nlohmann/json.hpp>

#include <filesystem>
#include <memory>
#include <vector>

namespace obskur {

rpg::ProjectActors* Engine::projectActors() {
    return projectCombat_ ? projectCombat_->actors.get() : nullptr;
}

void Engine::installProjectCombat(const rpg::ProjectRuntime& runtime) {
    if (projectCombat_) return;
    projectSystems_ = runtime.systems;
    skills_ = runtime.skills;
    crafting_ = runtime.crafting;
    reputation_ = runtime.reputation;
    if (reputation_) {
        reputation_->initialize(world_);
        syncRegionalNpcs(*this, mapInstance_);
        standingsChanged_ = false;
    }
    if (!runtime.damage) return;
    projectCombat_ = std::make_shared<rpg::ProjectCombat>(scene(), runtime);
    projectCombat_->abilities.spawnPrefab = [this](std::string_view file, glm::vec3 at) {
        return spawnPrefab(file, at);
    };
    hud_.abilities = &projectCombat_->abilities.library();
    hud_.enabled = true;
    if (runtime.enemies) {
        auto& combat = *projectCombat_;
        combat.actors =
            std::make_unique<rpg::ProjectActors>(scene(), runtime, combat.abilities, world());
        combat.actors->enemies.spawnPrefab = combat.abilities.spawnPrefab;
        for (auto player : players()) combat.actors->party.join(player);
        if (tiledMap())
            combat.actors->rebuild(
                scene::colliderWalls(world::buildTileMap(*tiledMap()).colliders));
        hud_.boss = [this] {
            return projectActors() ? projectActors()->enemies.bossBar() : std::nullopt;
        };
    }
}

bool startProject(Engine& engine, const GameManifest& manifest, std::string* error) {
    const auto fail = [&](std::string why) {
        log::error("{}: {}", manifest.title, why);
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    if (auto why = manifest.systems.problem()) return fail(*why);
    auto& scene = engine.scene();
    if (manifest.systems.stats) {
        const auto names = scene.systems().names(scene::Phase::Gameplay);
        if (std::ranges::find(names, "stats") != names.end())
            return fail("systems.stats conflicts with an existing gameplay system: stats");
        if (manifest.systems.statuses && std::ranges::find(names, "status") != names.end())
            return fail("systems.statuses conflicts with an existing gameplay system: status");
        if (manifest.systems.combat) {
            for (auto name : {"abilities", "combat"})
                if (std::ranges::find(names, name) != names.end())
                    return fail(std::string("systems.combat conflicts with existing system: ") +
                                name);
            const auto combat = scene.systems().names(scene::Phase::Combat);
            if (std::ranges::find(combat, "hitboxes") != combat.end())
                return fail("systems.combat conflicts with existing system: hitboxes");
        }
    }
    if (manifest.systems.actors) {
        for (auto phase : {scene::Phase::Gameplay, scene::Phase::Ai, scene::Phase::PostPhysics})
            for (auto name : scene.systems().names(phase))
                if (name == "perception" || name == "brains" || name == "followers" ||
                    name == "steering" || name == "spawners" || name == "enemies" ||
                    name == "footsteps")
                    return fail("systems.actors conflicts with existing system: " +
                                std::string(name));
    }
    // The project's records (M12), typed by the RPG record types the engine registers. Load
    // logs any problems; the records without one still load.
    (void)engine.strings();
    const auto issues = engine.records().load(engine.assets().vfs(), &engine.assets());
    if (manifest.systems.usesRecords() && !issues.empty()) return fail(issues.front().text());
    std::string reason;
    auto runtime = rpg::ProjectRuntime::build(manifest.systems, engine.records(), reason);
    if (!runtime) return fail(reason);
    if (runtime->crafting && !runtime->crafting->compatible(engine.world()))
        return fail("systems.crafting: incompatible gathering state");
    if (runtime->reputation && !runtime->reputation->compatible(engine.world()))
        return fail("systems.reputation: incompatible campaign standing");
    if (runtime->abilities) {
        for (const auto& id : engine.records().ids<rpg::ProjectileDef>()) {
            const auto& file = runtime->abilities->projectile(id)->prefab;
            if (!file.empty() && !engine.assets().vfs().exists(file))
                return fail("projectiles." + id + ": missing prefab " + file);
        }
    }
    if (runtime->enemies) {
        for (const auto& id : engine.records().ids<rpg::EnemyDef>()) {
            const auto& file = runtime->enemies->enemy(id)->def.prefab;
            if (!file.empty() && !engine.assets().vfs().exists(file))
                return fail("enemies." + id + ": missing prefab " + file);
        }
    }
    if (!engine.loadMap(manifest.startMap, {.assets = nullptr,
                                            .prefabFolder = manifest.prefabs,
                                            .terrainSeed = manifest.terrainSeed})) {
        return fail(manifest.startMap + ": the map did not load");
    }
    auto& reg = scene.registry();
    if (!manifest.environment.empty()) {
        std::string why;
        if (!engine.loadEnvironment(manifest.environment, &why)) return fail(why);
    }

    // The player: the map's PlayerController (or older PlayerControl) entity, else the
    // manifest's prefab at the spawn.
    entt::entity player = entt::null;
    for (const entt::entity e : reg.view<rpg::PlayerController>()) {
        if (player == entt::null || e < player) player = e;
    }
    for (const entt::entity e : reg.view<scene::PlayerControl>()) {
        if (player == entt::null || e < player) player = e;
    }
    if (!manifest.startSpawn.empty()) {
        const auto at = engine.spawnPoint(manifest.startSpawn);
        if (!at) return fail(manifest.startMap + ": no spawn named " + manifest.startSpawn);
        if (player == entt::null && !manifest.player.empty()) {
            std::string why;
            player = engine.spawnPrefab(manifest.player, *at, &why);
            if (player == entt::null) return fail(why);
        }
        if (player != entt::null) engine.placeAtSpawn(player, manifest.startSpawn);
    }
    std::set<std::string> mountIds;
    for (auto e : reg.view<anim::PersonalMount>()) {
        const auto data = scene::prefabFromEntity(reg, e, "actor.json", &engine.assets());
        if (auto issue = checkMount(engine, data, *engine.tiledMap(), mountIds); !issue.empty())
            return fail(issue);
    }
    syncMounts(engine);
    if (runtime->enemies && (player == entt::null || !reg.all_of<rpg::PlayerController>(player)))
        return fail("systems.actors requires a PlayerController leader");
    if (runtime->enemies) {
        const auto* leader = reg.try_get<rpg::Faction>(player);
        if (!leader || !engine.records().find<rpg::FactionDef>(leader->id))
            return fail("systems.actors requires a leader with a declared Faction");
        for (auto e : reg.view<rpg::PartyMember>()) {
            const auto& id = reg.get<rpg::PartyMember>(e).brain;
            if (!id.empty() && !runtime->brains->find(id))
                return fail("PartyMember.brain: unknown brain " + id);
        }
    }
    if (runtime->abilities) {
        for (auto actor : engine.players()) {
            const auto* slots = reg.try_get<rpg::Abilities>(actor);
            if (!slots) continue;
            if (!slots->bindings.empty() && !reg.all_of<rpg::PlayerController>(actor))
                return fail("Abilities.bindings requires PlayerController");
            if (auto why = runtime->checkBindings(slots->known, slots->bindings)) return fail(*why);
            const auto parts = rpg::splitList(slots->bindings);
            const auto& actions = scene.input().bindings().actions;
            for (std::size_t i = 0; i < parts.size(); i += 2)
                if (std::ranges::find(actions, parts[i], &input::ActionBinding::name) ==
                    actions.end())
                    return fail("Abilities.bindings: unknown action " + parts[i]);
            for (const auto& id : rpg::splitList(slots->known)) {
                if (runtime->abilities->find(id)->hitbox &&
                    !reg.all_of<rpg::Attacker, anim::Animator, scene::Sprite>(actor))
                    return fail(id + " requires Attacker, Animator and Sprite for hitboxes");
            }
            const auto* faction = reg.try_get<rpg::Faction>(actor);
            if (!faction || !engine.records().find<rpg::FactionDef>(faction->id))
                return fail("systems.combat: player requires a Faction from data/factions");
        }
    }
    if (runtime->stats) {
        for (auto actor : engine.players()) {
            (void)reg.get_or_emplace<rpg::Stats>(actor, rpg::Stats{rpg::StatBlock(runtime->stats)});
            if (runtime->statuses)
                (void)reg.get_or_emplace<rpg::Statuses>(
                    actor, rpg::Statuses{rpg::StatusEffects(runtime->statuses)});
        }
        // A lethal status tick must be visible to depletion handling in this step.
        if (runtime->statuses) rpg::addStatusSystems(scene);
        rpg::addStatSystems(scene);
    }
    if (player != entt::null) {
        if (!reg.all_of<scene::Name>(player))
            reg.emplace<scene::Name>(player, scene::Name{"player"});
        if (reg.all_of<rpg::PlayerController>(player)) {
            rpg::addPlayerController(scene);
        } else {
            scene.systems().add(scene::Phase::Gameplay, "player control", scene::playerControl);
        }
        scene.follow(player, {});
    }
    if (runtime->systems.usesRecords()) engine.installProjectCombat(*runtime);
    if (manifest.titleScreen)
        engine.startFlow(manifest);
    else if (!manifest.startScript.empty()) {
#if OBSKUR_SCRIPTING
        const auto code = engine.assets().vfs().readText(manifest.startScript);
        if (!code) return fail(manifest.startScript + ": not found");
        std::string why;
        if (engine.scripts() == nullptr ||
            !engine.scripts()->startChunk(*code, "@" + manifest.startScript, &why)) {
            return fail(manifest.startScript + ": " + why);
        }
#else
        return fail("startScript needs a build with OBSKUR_SCRIPTING");
#endif
    }
    if (engine.reloadHud() && !engine.hud().enabled) {
        auto hud = engine.hud();
        hud.enabled = true;
        engine.setHud(std::move(hud));
    }
    log::info("{} {}: started on {}", manifest.title, manifest.version, manifest.startMap);
    return true;
}

AppDesc playerMain(std::span<char*> args, GameModuleEntry module, std::string defaultProject,
                   std::string engineAssets) {
    AppDesc desc;
    desc.title = "obskur_player";
    desc.startupFailed = true;
    std::string project = std::move(defaultProject);
    for (std::size_t i = 1; i < args.size(); ++i) { // args[0] is the program
        const std::string_view a = args[i];
        if (a == "--engine-assets") {
            if (i + 1 == args.size() || std::string_view(args[i + 1]).starts_with("--")) {
                log::error("--engine-assets requires a directory");
                return desc;
            }
            engineAssets = args[++i];
        } else if (!a.starts_with("--")) {
            project = std::string(a);
        }
    }
    if (project.empty()) {
        log::error("usage: obskur_player <project folder> [--engine-assets DIR]");
        return desc;
    }
    bool missing = false;
    const auto text = readLocalText(std::filesystem::path(project) / "game.json", &missing);
    if (!text) {
        if (missing)
            log::error("{}: no game.json. Check the project folder and working directory.",
                       project);
        else
            log::error("{}: cannot read game.json", project);
        return desc;
    }
    std::string why;
    auto manifest = parseManifest(*text, &why);
    if (!manifest) {
        log::error("{}/game.json: {}", project, why);
        return desc;
    }
    desc.startupFailed = false;
    auto title = std::make_shared<std::string>(manifest->title);
    desc.title = title->c_str();
    desc.render.resolution = manifest->resolution;
    desc.render.worldViewWidth = manifest->worldViewWidth;
    desc.render.artPixelsPerUnit = manifest->artPixelsPerUnit;
    // The engine's built-in assets first, the project over them (later mounts win, §16.1).
    if (!engineAssets.empty()) desc.assets.folders.push_back(engineAssets);
    desc.assets.folders.push_back(project);

    auto moduleState = std::make_shared<GameModule>();
    if (module != nullptr) module(*moduleState);
    desc.start = [m = *manifest, moduleState, title](Engine& engine) {
        if (moduleState->start) moduleState->start(engine);
        if (engine.startupFailed()) return;
        if (!startProject(engine, m)) {
            engine.failStartup();
            return;
        }
        if (moduleState->sceneReady) moduleState->sceneReady(engine);
        if (engine.startupFailed()) return;
        log::info("obskur_player: {} running{}", m.title,
                  moduleState->start || moduleState->sceneReady
                      ? " with the native module " + moduleState->name
                      : std::string());
    };
    return desc;
}

} // namespace obskur
