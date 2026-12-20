#pragma once

// The stock RPG HUD (ARCHITECTURE.md §15.12, roadmap M12.9), drawn into the UI target over the
// world while no screen is open: the player's resource bars top-left (health, then each other
// resource stat that HudDesc lists), and the ability bar bottom-right, one box per binding with
// the ability's initial, its key and a shade over the part of its cooldown left, and the boss bar
// along the top while a boss fights (M13.4). Damage numbers
// and the interaction prompt are drawn by the engine itself (M12.7, M12.3).

#include "rpg/ai/enemies.hpp"
#include "ui/draw_list.hpp"
#include "ui/hud_content.hpp"
#include "ui/layout.hpp"
#include <map>

#include <entt/entity/fwd.hpp>
#include <glm/vec2.hpp>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace obskur::input {
struct Bindings;
}

namespace obskur::rpg {
class AbilityLibrary;
}

namespace obskur {
struct Settings;

struct HudBar {
    std::string stat;
    ui::Colour fill;
};

struct HudDesc {
    bool enabled = false;
    std::vector<HudBar> bars{{"hp", {214, 64, 72, 255}}, {"mp", {72, 120, 220, 255}}};
    const rpg::AbilityLibrary* abilities = nullptr; // names the cooldowns; may be null
    // The engaged boss (M13.4, rpg::EnemySystem::bossBar): drawn as a wide bar along the top
    // with the boss's name under it. Null or nothing: no boss bar.
    std::function<std::optional<rpg::BossBar>()> boss;
    // The tracked quest (M14.3): its name and first open objective under the bars,
    // drawn by the engine from Engine::quests().
    bool questLine = true;
    // Optional game-owned image and charge sources, sampled for the active leader.
    std::function<std::string(entt::entity)> portrait{};
    std::function<std::optional<int>(entt::entity, std::string_view)> charges{};
};

// What drawRpgHud drew (for tests): the bars' fill fractions and the ability boxes.
struct HudReport {
    std::vector<float> bars;
    std::vector<ui::Rect> abilityBoxes;
    std::optional<float> boss; // the boss bar's fill
    std::string questLine;     // the tracked quest's line, as drawn
    std::map<std::string, ui::HudContent, std::less<>> bound{}; // by instance ID
    entt::entity leader = entt::null;
};

// Draws the HUD for the first entity with a PlayerController and Stats. `bindings` names the
// keys (may be null).
HudReport drawRpgHud(ui::DrawList& list, const ui::FontFace& font, glm::ivec2 view,
                     const entt::registry& registry, const HudDesc& desc,
                     const input::Bindings* bindings, glm::ivec2 offset = {},
                     const Settings* preferences = nullptr);

} // namespace obskur
