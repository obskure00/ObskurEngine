// Map travel (ARCHITECTURE.md §15.10, roadmap M13.5): warps, spawn placement, map metadata,
// the world clock across maps and fast-travel locations. Split from engine.cpp.

#include "app/engine.hpp"
#include "app/engine_mounts.hpp"
#include "app/engine_schedules.hpp"
#include "app/travel_spawn.hpp"
#include "core/profile.hpp"

#include "core/log.hpp"
#include "render/output.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/party/party.hpp"
#include "rpg/quests/quests.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace obskur {

namespace {

constexpr double kTravelBudgetMs = 500.0; // §19: a map transition's load
constexpr std::string_view kDiscovered = "discovered.";

std::optional<Engine::Transition> warpTransition(std::string_view kind) {
    Engine::Transition t;
    if (kind == "none") return std::nullopt;
    if (kind == "dither") t.kind = Engine::TransitionKind::Dither;
    if (kind == "dissolve") t.kind = Engine::TransitionKind::Dissolve;
    if (!kind.empty() && kind != "fade" && kind != "dither" && kind != "dissolve") {
        log::warn("warp: unknown transition '{}', fading", kind);
    }
    return t;
}

} // namespace

std::vector<entt::entity> Engine::players() const {
    const auto& reg = scene_->registry();
    std::vector<entt::entity> out;
    for (const auto e : reg.view<scene::PlayerControl>()) out.push_back(e);
    for (const auto e : reg.view<rpg::PlayerController>()) {
        if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
    }
    return out;
}

bool Engine::placeParty(std::string_view spawn) {
    if (mapInstance_.spawns.empty()) return false;
    const scene::SpawnPoint* at =
        spawn.empty() ? &mapInstance_.spawns.front() : mapInstance_.spawn(spawn);
    if (at == nullptr) {
        log::warn("{}: no spawn point '{}'", mapAsset_.valid() ? mapAsset_->path : "", spawn);
        return false;
    }
    auto& reg = scene_->registry();
    const std::vector<entt::entity> party = players();
    for (const entt::entity p : party) scene_->teleport(p, at->pos);
    // Followers arrive with their leader, a little behind it, their trail forgotten.
    for (const auto [e, follower] : reg.view<rpg::Follower>().each()) {
        if (std::find(party.begin(), party.end(), follower.leader) == party.end()) continue;
        scene_->teleport(e, at->pos + glm::vec3(-6.0f, -6.0f, 0.0f));
        follower.crumbs.clear();
        follower.hasLast = false;
        if (auto* mover = reg.try_get<rpg::NavMover>(e)) rpg::clearPath(*mover);
    }
    return true;
}

bool Engine::travel(std::string_view map, std::string_view spawn,
                    std::optional<Transition> transition) {
    const auto go = [map = std::string(map), spawn = std::string(spawn)](Engine& e) {
        OBSKUR_ZONE("Travel");
        const auto start = std::chrono::steady_clock::now();
        const std::string from = e.mapAsset_.valid() ? e.mapAsset_->path : std::string();
        // Pin the decoded map through loadMap so the asset manager reuses
        // exactly the map we checked. A fade still does its work at midpoint.
        const auto destination = e.assets_->loadNow<world::TiledMap>(map);
        if (!destination.ready()) {
            log::error("travel: cannot load map {}", map);
            return false;
        }
        if (!std::ranges::any_of(destination->objects, [&](const auto& object) {
                return isTravelSpawn(object, spawn);
            })) {
            log::error("travel: {} has no matching spawn '{}'", map, spawn);
            return false;
        }
        if (!e.loadMap(map, e.mapDesc_) || !e.placeParty(spawn)) {
            log::error("travel: cannot enter map {}", map);
            return false;
        }
        e.refreshWarps();
        if (e.autosave_) e.saveSlot("autosave");
        e.lastTravelMs_ =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        if (e.lastTravelMs_ > kTravelBudgetMs) {
            log::warn("travel {} -> {}: {:.1f} ms, over the {:.0f} ms budget", from, map,
                      e.lastTravelMs_, kTravelBudgetMs);
        } else {
            log::info("travel {} -> {}: {:.1f} ms", from, map, e.lastTravelMs_);
        }
        return true;
    };
    if (!transition) return go(*this);
    if (!assets_->vfs().exists(map)) {
        log::error("travel: no map {}", map);
        return false;
    }
    this->transition(*transition, [go](Engine& e) { go(e); });
    return true;
}

bool Engine::travel(std::string_view map, std::string_view spawn) {
    return travel(map, spawn, Transition{});
}

void Engine::applyMapInfo() {
    const scene::MapInfo& info = mapInstance_.info;
    scene::Environment& env = scene_->environment();
    // The clock runs on across maps (§15.1): a map's environment never resets the hour.
    if (const auto hour = world_.hour()) env.timeOfDay = static_cast<float>(*hour);
    // Music and ambience: a map that names them sets the scene's base; the next map that does
    // not clears what the previous one set (and leaves a game's own choice alone).
    if (!info.music.empty() || !mapMusic_.empty()) env.music = info.music;
    if (!info.ambience.empty() || !mapAmbience_.empty()) env.ambience = info.ambience;
    mapMusic_ = info.music;
    mapAmbience_ = info.ambience;
    // Indoors no weather falls; it comes back outside.
    if (info.indoor && !mapIndoor_) {
        outdoorWeather_ = {env.rain, env.snow, env.leaves, env.cloudCover};
        env.rain = env.snow = env.leaves = env.cloudCover = 0.0f;
    } else if (!info.indoor && mapIndoor_) {
        env.rain = outdoorWeather_.rain;
        env.snow = outdoorWeather_.snow;
        env.leaves = outdoorWeather_.leaves;
        env.cloudCover = outdoorWeather_.cloudCover;
    }
    mapIndoor_ = info.indoor;
    refreshWarps();
}

void Engine::refreshWarps() {
    const auto& reg = scene_->registry();
    const std::vector<entt::entity> party = players();
    warpOccupied_.assign(mapInstance_.warps.size(), false);
    for (std::size_t i = 0; i < mapInstance_.warps.size(); ++i) {
        for (const entt::entity p : party) {
            const auto* t = reg.try_get<scene::Transform>(p);
            if (t && scene::insideWarp(mapInstance_.warps[i], {t->x, t->y, t->z})) {
                warpOccupied_[i] = true;
            }
        }
    }
}

void Engine::stepTravel() {
    stepMounts(*this);
    const double now = scene_->environment().timeOfDay;
    auto before = world_.hour();
    world_.setHour(now);
    if (before && int(*before) != int(now)) {
        if (*before > 18 && now < 6) world_.add("clock.day");
        updateSchedules(false);
    }
    if (standingsChanged_ && !dialogue().active()) {
        syncRegionalNpcs(*this, mapInstance_);
        standingsChanged_ = false;
    }
    quests().expireDeadlines();
    if (!mapAsset_.valid()) return;
    const auto& reg = scene_->registry();
    const std::vector<entt::entity> party = players();

    // Discovery of fast-travel locations.
    for (const scene::SpawnPoint& s : mapInstance_.spawns) {
        if (s.location.empty()) continue;
        const std::string key = std::string(kDiscovered) + mapAsset_->path + "#" + s.name;
        if (world_.get(key)) continue;
        for (const entt::entity p : party) {
            const auto* t = reg.try_get<scene::Transform>(p);
            if (t && glm::distance(glm::vec2(t->x, t->y), glm::vec2(s.pos)) <= kDiscoverRadius) {
                world_.set(key, s.location);
                break;
            }
        }
    }

    // Warps fire when a player walks into one, not while one stands in it.
    if (transitioning()) return;
    if (warpOccupied_.size() != mapInstance_.warps.size()) refreshWarps();
    for (std::size_t i = 0; i < mapInstance_.warps.size(); ++i) {
        const scene::Warp& w = mapInstance_.warps[i];
        bool inside = false;
        for (const entt::entity p : party) {
            const auto* t = reg.try_get<scene::Transform>(p);
            if (t && scene::insideWarp(w, {t->x, t->y, t->z})) inside = true;
        }
        const bool entered = inside && !warpOccupied_[i];
        warpOccupied_[i] = inside;
        if (!entered || w.targetMap.empty()) continue;
        const scene::Warp warp = w; // travel() may replace the map at once
        travel(warp.targetMap, warp.targetSpawn, warpTransition(warp.transition));
        return;
    }
}

void Engine::drawMinimapOverlay() {
    const world::TileMap* map = terrainMap();
    if (map == nullptr || map->width() <= 0 || map->height() <= 0) return;
    if (minimapDirty_) {
        const assets::Image image = minimapImage(*map);
        if (minimapTexture_ == ui::kWhiteTexture) {
            minimapTexture_ = uiRenderer_->addTexture(image, "minimap");
        } else {
            uiRenderer_->updateTexture(minimapTexture_, image);
        }
        minimapSize_ = {image.width, image.height};
        minimapDirty_ = false;
    }
    const auto& reg = scene_->registry();
    const std::vector<entt::entity> party = players();
    if (party.empty()) return;
    const auto* lead = reg.try_get<scene::Transform>(party.front());
    if (lead == nullptr) return;
    const glm::vec2 focus{lead->x, lead->y};

    std::vector<MinimapMarker> markers;
    for (const scene::Warp& w : mapInstance_.warps) {
        glm::vec2 c{0.0f};
        for (const glm::vec2 p : w.polygon) c += p;
        if (!w.polygon.empty()) markers.push_back({c / float(w.polygon.size()), kMinimapWarp, 2});
    }
    for (const auto [e, enemy, t] : reg.view<rpg::Enemy, scene::Transform>().each()) {
        if (enemy.defeated || reg.all_of<rpg::Dead>(e)) continue;
        if (glm::distance(glm::vec2(t.x, t.y), focus) > minimap_.enemyRange) continue;
        markers.push_back({{t.x, t.y},
                           reg.all_of<rpg::Boss>(e) ? kMinimapBoss : kMinimapEnemy,
                           reg.all_of<rpg::Boss>(e) ? 3 : 2});
    }
    for (const auto [e, member, t] : reg.view<rpg::PartyMember, scene::Transform>().each()) {
        if (std::find(party.begin(), party.end(), e) != party.end()) continue;
        markers.push_back({{t.x, t.y}, kMinimapParty, 2});
    }
    for (const entt::entity p : party) {
        if (const auto* t = reg.try_get<scene::Transform>(p)) {
            markers.push_back({{t->x, t->y}, kMinimapPlayer, 2});
        }
    }
    lastMinimap_ = drawMinimap(uiOverlay_, minimapTexture_, minimapSize_, *map, uiSafe_.size, focus,
                               markers, minimap_, uiSafe_.pos);
}

std::vector<Engine::Location> Engine::discoveredLocations() const {
    std::vector<Location> out;
    for (const auto& [key, value] : world_.values()) {
        if (!key.starts_with(kDiscovered)) continue;
        const std::string_view rest = std::string_view(key).substr(kDiscovered.size());
        const std::size_t hash = rest.rfind('#');
        if (hash == std::string_view::npos) continue;
        const auto* name = std::get_if<std::string>(&value);
        out.push_back({std::string(rest.substr(0, hash)), std::string(rest.substr(hash + 1)),
                       name ? *name : std::string()});
    }
    return out;
}

void Engine::transition(const Transition& t, std::function<void(Engine&)> midpoint) {
    cancelPreparedTravel();
    transition_ = {};
    transition_.active = true;
    transition_.spec = t;
    transition_.midpoint = std::move(midpoint);
    if (t.kind == TransitionKind::Dissolve) {
        // The last rendered frame, cut to the view (the smooth camera's margin left out).
        const assets::Image full = output_->readTarget();
        const glm::ivec2 view = layout_.targetSize;
        const glm::ivec2 offset{cameraView_.margin, cameraView_.margin};
        assets::Image snap(view.x, view.y, {0, 0, 0, 255});
        for (int y = 0; y < view.y; ++y) {
            for (int x = 0; x < view.x; ++x) {
                const glm::ivec2 source =
                    offset + glm::ivec2((glm::vec2(x, y) + 0.5f) *
                                        glm::vec2(worldLayout_.targetSize) / glm::vec2(view));
                if (source.x < full.width && source.y < full.height) {
                    snap.set(x, y, full.at(source.x, source.y));
                }
            }
        }
        uiRenderer_->setSnapshot(snap);
        transition_.amount = 1.0f;
        transition_.midpointPending = true;
    }
}

void Engine::stepTransition(float dt) {
    TransitionState& s = transition_;
    if (!s.active) return;
    const float total = std::max(s.spec.seconds, 1e-3f);
    s.elapsed += dt;
    if (s.spec.kind == TransitionKind::Dissolve) {
        // Covered by the snapshot at the start, uncovered at the end.
        s.amount = std::clamp(1.0f - s.elapsed / total, 0.0f, 1.0f);
    } else {
        const float half = total * 0.5f;
        if (s.elapsed < half) {
            s.amount = s.elapsed / half;
        } else {
            if (!s.midpointDone && !s.midpointPending) {
                s.midpointPending = true; // runs at the start of the next step, fully covered
                s.amount = 1.0f;
                return;
            }
            s.amount = std::clamp(1.0f - (s.elapsed - half) / half, 0.0f, 1.0f);
        }
    }
    if (s.elapsed >= total + 1e-5f && !s.midpointPending) {
        s.active = false;
        s.amount = 0.0f;
    }
}

std::optional<glm::vec3> Engine::spawnPoint(std::string_view name) const {
    if (const scene::SpawnPoint* s = mapInstance_.spawn(name)) return s->pos;
    return std::nullopt;
}

bool Engine::placeAtSpawn(entt::entity e, std::string_view name) {
    const auto p = spawnPoint(name);
    if (!p || !scene_->registry().valid(e)) return false;
    scene_->teleport(e, *p);
    return true;
}

} // namespace obskur
