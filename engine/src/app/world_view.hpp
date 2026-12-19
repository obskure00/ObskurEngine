#pragma once
#include "app/engine.hpp"
#include "editor/world_workspace.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

namespace obskur::editor {
// The viewport and World panel share the renderer's depth and alpha tests.
// Runtime-only entities can obscure a map object but cannot select one.
inline WorldView worldView(Engine& engine, const std::string& folder) {
    const auto pick = [&engine](glm::ivec2 pixel, int floor) {
        const auto e = engine.pickEntity(pixel, floor);
        auto& reg = engine.scene().registry();
        if (!e || !engine.tiledMap() || !reg.valid(*e)) return 0;
        const auto* id = reg.try_get<scene::PersistentId>(*e);
        return id && id->map == scene::mapIdOf(engine.tiledMap()->path)
                   ? static_cast<int>(id->object)
                   : 0;
    };
    return {
        .files = &engine.assets().vfs(),
        .terrain = &engine.scene().map(),
        .path = engine.tiledMap() ? engine.tiledMap()->path : std::string{},
        .folder = folder,
        .origin = glm::vec2(engine.cameraView().origin),
        .density = float(engine.worldLayout().artPixelsPerUnit),
        .pick = [pick](glm::ivec2 pixel) { return pick(pixel, -1); },
        .pickFloor = pick,
        .lamp = [&engine](int object) -> float* {
            if (!engine.tiledMap()) return nullptr;
            const auto map = scene::mapIdOf(engine.tiledMap()->path);
            for (auto [entity, id, light] :
                 engine.scene().registry().view<const scene::PersistentId, scene::Light>().each()) {
                if (id.map == map && id.object == static_cast<std::uint32_t>(object))
                    return &light.intensity;
            }
            return nullptr;
        }};
}
} // namespace obskur::editor
