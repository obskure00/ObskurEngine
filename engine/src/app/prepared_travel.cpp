// M25.2. The asset manager owns the workers and hands results to the render thread.
// Only the fixed-step commit below may touch the running scene.
#include "app/engine.hpp"
#include "app/travel_spawn.hpp"
#include "core/profile.hpp"

#include "core/log.hpp"
#include "render/atlas.hpp"
#include "sim/assets/sound.hpp"
#include "sim/scene/reflect.hpp"

#include <span>
#include <utility>

namespace obskur {
namespace {
// Use the same reflected file fields, path resolution and typed loads as instantiateMap.
// Staging must never create a temporary entity or invoke component construction hooks.
bool stageFields(const scene::PrefabContext& ctx,
                 std::span<const scene::PrefabComponent> components) {
    for (const auto& c : components) {
        const auto type = scene::findComponent(c.type);
        for (const auto& f : c.fields) {
            if (!scene::isAssetField(type, f.name) || f.value.kind != scene::FieldValue::Kind::Text)
                continue;
            const auto field = type.data(entt::hashed_string::value(f.name.c_str()));
            if (!field || !scene::convertField(field.type(), f.value, c.base, ctx)) return false;
        }
    }
    return true;
}
// Even a successful decode can leave an image without a drawable atlas region.
bool uploaded(Engine& engine, const assets::AnyHandle& field) {
    if (assets::isSoundPath(field.path())) return true;
    const auto id = field.id();
    const auto& images = engine.spriteImages();
    return (id < images.size() && images[id].size.x > 0) || engine.atlas().sheets().contains(id);
}
} // namespace

bool Engine::prepareTravel(std::string_view map, std::string_view spawn) {
    if (transitioning() || (mapDesc_.assets && mapDesc_.assets != assets_.get())) return false;
    PreparedTravel request;
    request.state = TravelState::Loading;
    request.spawn = spawn;
    request.map = assets_->load<world::TiledMap>(map);
    // Acquire the new reference before releasing the old one, even for the same map.
    prepared_ = std::move(request);
    return true;
}

void Engine::cancelPreparedTravel() {
    prepared_ = {};
}

void Engine::failPreparedTravel(std::string_view reason) {
    log::error("travel: cannot prepare {} ({})", prepared_.map.path(), reason);
    cancelPreparedTravel();
    prepared_.state = TravelState::Failed;
}

void Engine::checkPreparedReload(assets::AssetId id) {
    // A replacement may name different dependencies. Never commit an obsolete scan.
    if (prepared_.scannedMap && prepared_.map.id() == id) return failPreparedTravel("map changed");
    if (prepared_.scannedPrefabs) {
        for (const auto& [name, prefab] : prepared_.prefabs)
            if (prefab.id() == id) return failPreparedTravel(name);
    }
}

void Engine::updatePreparedTravel() {
    auto& p = prepared_;
    if (p.state != TravelState::Loading || p.map.loading()) return;
    OBSKUR_ZONE("Prepare travel");
    if (p.map.failed()) return failPreparedTravel("map load failed");
    const scene::PrefabContext ctx{assets_.get(), &p.fields};
    if (!p.scannedMap) {
        bool found = false;
        const auto& folder = mapDesc_.prefabFolder;
        for (const auto& o : p.map->objects) {
            const bool entity = o.layerClass == "Entities";
            const bool segment = o.layerClass == "Segment" && o.points.size() >= 2;
            if (isTravelSpawn(o, p.spawn)) found = true;
            if ((entity && !scene::isStoredOnlyClass(o.cls)) || segment) {
                if (o.cls.empty()) continue;
                if (!p.prefabs.contains(o.cls)) {
                    const auto path = (folder.empty() ? "" : folder + "/") + o.cls + ".json";
                    p.prefabs.emplace(o.cls, assets_->load<scene::Prefab>(path));
                }
            } else if (o.layerClass != "Lights") {
                continue;
            }
            if (!stageFields(ctx, scene::propertyOverrides(o.properties, p.map->path)))
                return failPreparedTravel("invalid object asset");
        }
        if (!found) return failPreparedTravel("missing spawn");
        p.scannedMap = true;
    }
    if (!p.scannedPrefabs) {
        for (const auto& [name, prefab] : p.prefabs) {
            if (prefab.failed()) return failPreparedTravel(name);
            if (prefab.loading()) return;
        }
        for (const auto& [name, prefab] : p.prefabs)
            if (!stageFields(ctx, prefab->components)) return failPreparedTravel(name);
        p.scannedPrefabs = true;
    }
    for (const auto& field : p.fields) {
        if (field.failed()) return failPreparedTravel(field.path());
        if (field.loading()) return;
        if (!uploaded(*this, field)) return failPreparedTravel(field.path());
    }
    p.state = TravelState::Ready;
}

bool Engine::queuePreparedTravel() {
    if (prepared_.state != TravelState::Ready) return false;
    prepared_.state = TravelState::Queued;
    return true;
}

void Engine::activatePreparedTravel() {
    if (prepared_.state != TravelState::Queued) return;
    OBSKUR_ZONE("Activate prepared travel");
    // instantiateMap checks file presence even for resident prefabs.
    for (const auto& [name, prefab] : prepared_.prefabs)
        if (!assets_->vfs().exists(prefab.path())) return failPreparedTravel(name);
    // A sprite may also have been hot reloaded since the queue request.
    for (const auto& field : prepared_.fields)
        if (!uploaded(*this, field)) return failPreparedTravel(field.path());
    // Keep every dependency pinned across the old map's teardown until the new map owns it.
    auto pins = std::exchange(prepared_, {});
    if (!travel(pins.map.path(), pins.spawn, std::nullopt)) prepared_.state = TravelState::Failed;
}
} // namespace obskur
