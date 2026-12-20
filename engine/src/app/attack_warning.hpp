#pragma once

#include "render/output_scale.hpp"
#include "ui/draw_list.hpp"

#include <entt/entity/fwd.hpp>

namespace obskur {

// Project world-space attack warnings into the same UI target as the stock HUD.
void drawAttackWarnings(ui::DrawList& list, const entt::registry& reg,
                        const render::OutputLayout& world, const render::CameraView& camera,
                        const render::OutputLayout& uiLayout);

} // namespace obskur
