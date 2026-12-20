#include "app/attack_warning.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "sim/physics/body.hpp"

#include <entt/entity/registry.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace obskur {

void drawAttackWarnings(ui::DrawList& list, const entt::registry& reg,
                        const render::OutputLayout& world, const render::CameraView& camera,
                        const render::OutputLayout& uiLayout) {
    const auto pixel = [&](glm::vec3 p) {
        return render::windowToTarget(uiLayout, render::worldToWindow(world, camera, p));
    };
    for (auto [actor, intent, action] : reg.view<rpg::AttackIntent, rpg::Abilities>().each()) {
        const bool winding = action.phase == rpg::AbilityPhase::Startup;
        if (!winding && action.phase != rpg::AbilityPhase::Active) continue;
        const ui::Colour ink =
            winding ? ui::Colour{255, 193, 87, 240} : ui::Colour{255, 245, 225, 255};
        const auto mark = [&](glm::vec2 p) {
            if (!(p.x >= -2 && p.x <= float(uiLayout.targetSize.x) && p.y >= -2 &&
                  p.y <= float(uiLayout.targetSize.y)))
                return;
            const glm::ivec2 xy{glm::round(p)};
            list.rect({xy + glm::ivec2{0, 1}, {2, 2}}, {52, 18, 35, 210});
            list.rect({xy, {2, 2}}, ink);
        };
        if (intent.area) {
            // The hit test expands by the hurtbox radius. Mark where the selected
            // actor's feet must cross to be clear, even when the camera scrolls.
            const auto* body =
                reg.valid(intent.target) ? reg.try_get<physics::Body>(intent.target) : nullptr;
            const float radius = intent.radius + (body ? body->radius : 0.0f);
            const auto c = pixel(intent.center);
            const auto x = pixel(intent.center + glm::vec3{radius, 0, 0}) - c;
            const auto y = pixel(intent.center + glm::vec3{0, radius, 0}) - c;
            const float length = glm::length(x) + glm::length(y);
            if (std::isfinite(length) && radius > 0) {
                const int samples = int(std::clamp(length * 3.0f, 24.0f, 512.0f));
                for (int i = 0; i < samples; ++i) {
                    if (winding && (i * 24 / samples) % 2 == 1) continue;
                    const float angle =
                        2.0f * std::numbers::pi_v<float> * float(i) / float(samples);
                    mark(c + x * std::cos(angle) + y * std::sin(angle));
                }
            }
        }
        if (intent.melee || intent.projectile) {
            // A direction cue, not a prediction of terrain contacts or bounces.
            const auto from = pixel(intent.origin);
            const auto to = pixel(intent.aim);
            const auto length = glm::length(to - from);
            if (!std::isfinite(length)) continue;
            const int count = int(std::clamp(length / (winding ? 4.0f : 1.0f), 1.0f, 256.0f));
            for (int i = 0; i < count; ++i) mark(glm::mix(from, to, float(i) / float(count)));
            for (int d = -3; d <= 3; ++d) {
                mark(to + glm::vec2{float(d), 0});
                mark(to + glm::vec2{0, float(d)});
            }
        }
    }
}

} // namespace obskur
