#include "app/rpg_hud.hpp"
#include "app/settings.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/strings.hpp"
#include "sim/input/actions.hpp"
#include "ui/font.hpp"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cctype>

namespace obskur {

namespace {

constexpr ui::Colour kBack{12, 10, 20, 200};
constexpr ui::Colour kEdge{200, 190, 160, 255};
constexpr int kBarWidth = 48;
constexpr int kBarHeight = 4;
constexpr int kBox = 13;
constexpr int kBossWidth = 100;

std::string keyOf(const input::Bindings* bindings, std::string_view action) {
    if (bindings == nullptr) return {};
    for (const input::ActionBinding& a : bindings->actions) {
        if (a.name != action || a.sources.empty()) continue;
        std::string key = input::sourceName(a.sources.front());
        if (const std::size_t colon = key.find(':'); colon != std::string::npos) {
            key = key.substr(colon + 1);
        }
        return key;
    }
    return {};
}

} // namespace

HudReport drawRpgHud(ui::DrawList& list, const ui::FontFace& font, glm::ivec2 view,
                     const entt::registry& registry, const HudDesc& desc,
                     const input::Bindings* bindings, glm::ivec2 offset,
                     const Settings* preferences) {
    const bool contrast = preferences && preferences->highContrast;
    const auto background = contrast ? ui::Colour{0, 0, 0, 255} : kBack;
    HudReport report;
    // The boss bar, top centre, with the name under it.
    if (desc.boss) {
        if (const std::optional<rpg::BossBar> boss = desc.boss()) {
            const int width = std::min(kBossWidth, view.x - 2 * (kBarWidth + 12));
            const int x = offset.x + (view.x - width) / 2;
            const float fraction = std::clamp(boss->fraction, 0.0f, 1.0f);
            list.rect({.pos = {x - 1, offset.y + 3}, .size = {width + 2, kBarHeight + 2}},
                      background);
            list.bar({.pos = {x, offset.y + 4}, .size = {width, kBarHeight}}, fraction,
                     ui::Colour{196, 48, 64, 255}, ui::Colour{40, 32, 48, 255});
            if (font) {
                const ui::Rect nameBox{{x, offset.y + 9}, {width, 8}};
                if (contrast) {
                    const ui::Rect backing{nameBox.pos, {width, font.font->lineHeight}};
                    list.rect(backing, background);
                    list.text(font, backing, ui::Anchor::Centre,
                              ui::fitHudText(*font.font, backing, localise(boss->name)),
                              ui::kWhite);
                } else
                    list.text(font, nameBox, ui::Anchor::Centre, localise(boss->name), kEdge);
            }
            report.boss = fraction;
        }
    }
    entt::entity player = entt::null;
    for (const auto [e, c, s] : registry.view<rpg::PlayerController, rpg::Stats>().each()) {
        player = e;
        break;
    }
    if (player == entt::null) return report;
    const rpg::StatBlock& stats = registry.get<rpg::Stats>(player).block;

    // Resource bars, top-left.
    int y = offset.y + 4;
    for (const HudBar& bar : desc.bars) {
        if (!stats.has(bar.stat)) continue;
        const double max = stats.get(bar.stat);
        const float fraction =
            max > 0.0 ? static_cast<float>(std::clamp(stats.current(bar.stat) / max, 0.0, 1.0))
                      : 0.0f;
        const ui::Rect r{.pos = {offset.x + 4, y}, .size = {kBarWidth + 2, kBarHeight + 2}};
        list.rect(r, background);
        list.bar({.pos = {offset.x + 5, y + 1}, .size = {kBarWidth, kBarHeight}}, fraction,
                 bar.fill, ui::Colour{40, 32, 48, 255});
        report.bars.push_back(fraction);
        y += kBarHeight + 4;
    }

    // The ability bar, bottom-right: one box per binding.
    const auto* abilities = registry.try_get<rpg::Abilities>(player);
    if (abilities == nullptr || abilities->bindings.empty()) return report;
    const std::vector<std::string> parts = rpg::splitList(abilities->bindings);
    const int count = static_cast<int>(parts.size() / 2);
    int x = offset.x + view.x - 4 - count * (kBox + 2) + 2;
    const int top = offset.y + view.y - 4 - kBox;
    for (std::size_t i = 0; i + 1 < parts.size(); i += 2) {
        const std::string& action = parts[i];
        const std::string& id = parts[i + 1];
        const ui::Rect box{.pos = {x, top}, .size = {kBox, kBox}};
        const bool running = abilities->current == id;
        list.rect(box, background);
        list.frame(box, running ? ui::Colour{255, 220, 96, 255} : kEdge);
        // The initial of the ability.
        std::string initial = id.empty() ? std::string("?") : id.substr(0, 1);
        initial[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(initial[0])));
        if (preferences && preferences->numberedSlots) initial = std::to_string(i / 2 + 1);
        if (font) list.text(font, box, ui::Anchor::Centre, initial);
        // The cooldown left, shaded from the top.
        if (const auto it = abilities->cooldowns.find(id); it != abilities->cooldowns.end()) {
            double total = 0.0;
            if (desc.abilities != nullptr) {
                if (const auto* a = desc.abilities->find(id)) total = a->def.cooldown;
            }
            const float left =
                total > 0.0 ? std::clamp(it->second / static_cast<float>(total), 0.0f, 1.0f) : 1.0f;
            const int h = static_cast<int>(static_cast<float>(kBox - 2) * left + 0.5f);
            if (h > 0) {
                list.rect({.pos = {x + 1, top + 1}, .size = {kBox - 2, h}},
                          ui::Colour{0, 0, 0, 150});
            }
        }
        // Its key, small, above the box.
        const std::string key = keyOf(bindings, action);
        if (font && !key.empty() && key.size() <= 2) {
            if (contrast) list.rect({{x, top - 11}, {kBox, 11}}, background);
            list.text(font, {.pos = {x, top - 9}, .size = {kBox, 8}}, ui::Anchor::Centre, key,
                      ui::Colour{200, 190, 160, 255});
        }
        report.abilityBoxes.push_back(box);
        x += kBox + 2;
    }
    return report;
}

} // namespace obskur
