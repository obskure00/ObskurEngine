// The native game module of the sample project (roadmap M11.1, ARCHITECTURE.md §16.2): one
// component and one system, registered from the module's entry function. Its scripts reach the
// component through meta like any engine component.

#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "core/log.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"

#include <cmath>

namespace native_game {

// Turns at speed degrees per second.
struct Spin {
    float speed = 90.0f;
    float angle = 0.0f;
};
OBSKUR_COMPONENT(Spin, speed, angle)

void spin(obskur::scene::SystemContext& ctx) {
    for (auto [e, s] : ctx.registry.view<Spin>().each()) {
        s.angle = std::fmod(s.angle + s.speed * ctx.dt, 360.0f);
    }
}

} // namespace native_game

void obskur_game_module(obskur::GameModule& module) {
    module.name = "native_game";
    // Components are registered before the start map loads, so its prefabs can use them.
    obskur::scene::registerComponent<native_game::Spin>();
    module.sceneReady = [](obskur::Engine& engine) {
        engine.scene().systems().add(obskur::scene::Phase::Gameplay, "spin", native_game::spin);
        obskur::log::info("native: module ready");
    };
}
