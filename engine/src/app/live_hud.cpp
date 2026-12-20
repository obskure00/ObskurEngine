#include "app/engine.hpp"

#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/components.hpp"

#include <algorithm>
#include <cmath>

namespace obskur {
namespace {

struct Picture {
    std::string path;
    std::optional<std::int64_t> stamp;
    ui::TextureId texture = ui::kWhiteTexture;
    std::optional<ui::Icon> icon;
    bool refresh(const assets::Vfs& vfs, render::UiRenderer& renderer, std::string_view next,
                 bool force) {
        const auto modified = next.empty() ? std::nullopt : vfs.modifiedTime(next);
        if (!force && path == next && modified == stamp) return false;
        path = next;
        stamp = modified;
        icon.reset();
        if (stamp) {
            if (const auto bytes = vfs.read(path)) {
                if (const auto image = assets::decodePng(*bytes, path)) {
                    if (texture == ui::kWhiteTexture)
                        texture = renderer.addTexture(*image, "HUD image");
                    else
                        renderer.updateTexture(texture, *image);
                    icon = ui::Icon{texture, {0, 0, image->width, image->height}};
                }
            }
        }
        return true;
    }
};

std::optional<std::string> source(const assets::Vfs& vfs) {
    const auto path = vfs.resolve("hud.json");
    if (!path) return {};
    std::error_code ec;
    if (std::filesystem::file_size(*path, ec) > 256 * 1024 || ec) return std::string{};
    return vfs.readText("hud.json");
}

} // namespace

// Keep just the document and one reusable image per semantic binding. Values
// and entity handles are resolved again for every frame, including step(0).
struct Engine::LiveHud {
    std::optional<std::string> bytes;
    std::optional<ui::HudLayout> layout;
    std::map<std::string, Picture, std::less<>> pictures;
    bool refresh(const assets::Vfs& vfs, render::UiRenderer& renderer, bool force) {
        auto updated = source(vfs);
        bool changed = updated != bytes;
        if (force || changed) {
            bytes = std::move(updated);
            layout = bytes ? ui::parseHud(*bytes) : std::nullopt;
            if (bytes && !layout) log::warn("Invalid hud.json. Using the stock HUD.");
        }
        for (auto& [key, picture] : pictures) {
            const auto path = picture.path;
            if (picture.refresh(vfs, renderer, path, force)) changed = true;
        }
        return changed;
    }
};

bool Engine::reloadHud() {
    if (!liveHud_) liveHud_ = std::make_shared<LiveHud>();
    liveHud_->refresh(assets_->vfs(), *uiRenderer_, true);
    return liveHud_->layout.has_value();
}
bool Engine::pollHud() {
    return liveHud_ && liveHud_->refresh(assets_->vfs(), *uiRenderer_, false);
}

void Engine::drawGameHud() {
    const auto line = hud_.questLine ? trackedQuestLine() : std::string{};
    const auto& reg = scene_->registry();
    const auto* theme = uiTheme();
    if (!liveHud_ || !liveHud_->layout || !theme) {
        lastHud_ = drawRpgHud(uiOverlay_, interfaceFont(), uiSafe_.size, reg, hud_,
                              &scene_->input().bindings(), uiSafe_.pos, &settings_);
        lastHud_.questLine = line;
        if (!line.empty()) {
            const auto font = interfaceFont();
            if (!font) return;
            const auto pos = uiSafe_.pos + glm::ivec2{4, 22};
            const auto limited =
                ui::fitHudText(*font.font, {pos, uiSafe_.size - glm::ivec2{8, 22}}, line);
            if (settings_.highContrast) {
                uiOverlay_.rect({pos, ui::measureText(*font.font, limited)}, {0, 0, 0, 255});
                uiOverlay_.text(font, pos, limited, ui::kWhite);
            } else {
                uiOverlay_.text(font, pos + glm::ivec2{1, 1}, limited, ui::Colour{0, 0, 0, 200});
                uiOverlay_.text(font, pos, limited, ui::Colour{236, 220, 160, 255});
            }
        }
        return;
    }
    const auto& layout = *liveHud_->layout;
    const auto boxes = ui::arrangeHud(layout, uiSafe_);
    if (boxes.empty()) return;
    const auto* actors = projectActors();
    auto leader = actors ? actors->party.leader() : entt::null;
    if (!reg.valid(leader)) {
        const auto controlled = players();
        if (!controlled.empty()) leader = controlled.front();
    }
    lastHud_.leader = reg.valid(leader) ? leader : entt::null;
    const auto* stats = reg.valid(leader) ? reg.try_get<rpg::Stats>(leader) : nullptr;
    const auto* abilities = reg.valid(leader) ? reg.try_get<rpg::Abilities>(leader) : nullptr;
    const auto slots = abilities ? rpg::splitList(abilities->bindings) : std::vector<std::string>{};
    const auto target = hud_.boss ? hud_.boss() : std::nullopt;
    const auto picture = [&](std::string_view binding, std::string_view path) {
        auto& p = liveHud_->pictures[std::string(binding)];
        if (p.path != path) p.refresh(assets_->vfs(), *uiRenderer_, path, true);
        return p.icon;
    };

    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const auto& node = layout.nodes[i];
        const auto binding = ui::hudBinding(node);
        auto& data = lastHud_.bound[node.name];
        if (node.parent >= 0 &&
            !lastHud_.bound.at(layout.nodes[std::size_t(node.parent)].name).visible) {
            data.visible = false;
            continue;
        }
        if (binding == "caption")
            data.label = node.label;
        else if (binding == "quest") {
            lastHud_.questLine = data.label = line;
            data.visible = !line.empty();
        } else if (binding == "target") {
            data.visible = target && (target->entity == entt::null || reg.valid(target->entity));
            if (data.visible) {
                data.label = localise(target->name);
                data.fraction =
                    std::isfinite(target->fraction) ? std::clamp(target->fraction, 0.f, 1.f) : 0.f;
                lastHud_.boss = data.fraction;
            }
        } else if (binding == "portrait") {
            data.visible = reg.valid(leader);
            if (data.visible) {
                const auto* member = reg.try_get<rpg::PartyMember>(leader);
                std::string path;
                if (hud_.portrait)
                    path = hud_.portrait(leader);
                else if (member && !member->key.empty())
                    path = "portraits/" + member->key + ".png";
                data.icon = picture(binding, path);
                if (!data.icon) {
                    if (member && !member->name.empty())
                        data.label = localise(member->name);
                    else if (const auto* name = reg.try_get<scene::Name>(leader))
                        data.label = localise(name->name);
                    if (data.label.empty()) data.label = "?";
                }
            }
        } else if (binding == "hp" || binding == "mp") {
            data.visible = stats && stats->block.has(binding);
            if (data.visible) {
                const auto maximum = stats->block.get(binding);
                const auto value = maximum > 0 ? stats->block.current(binding) / maximum : 0.;
                data.fraction = std::isfinite(value) ? float(std::clamp(value, 0., 1.)) : 0.f;
                if (binding == "mp") data.fill = {72, 120, 220, 255};
                for (const auto& bar : hud_.bars)
                    if (bar.stat == binding) data.fill = bar.fill;
                lastHud_.bars.push_back(*data.fraction);
            }
        } else if (binding.starts_with("slot")) {
            const auto pos = std::size_t(binding.back() - '1') * 2 + 1;
            lastHud_.abilityBoxes.push_back(boxes[i]);
            if (abilities && pos < slots.size()) {
                const auto& id = slots[pos];
                const auto* ability = hud_.abilities ? hud_.abilities->find(id) : nullptr;
                data.active = abilities->current == id;
                if (settings_.numberedSlots)
                    data.label = std::string(1, binding.back());
                else if (ability)
                    data.icon = picture(binding, ability->def.icon);
                if (!settings_.numberedSlots && !data.icon) {
                    if (ability && ability->def.icon.empty())
                        data.label = ability->def.name.empty() ? id : localise(ability->def.name);
                    else
                        data.label = "?";
                }
                const auto it = abilities->cooldowns.find(id);
                if (it != abilities->cooldowns.end() && it->second > 0 &&
                    std::isfinite(it->second)) {
                    const auto total = ability ? ability->def.cooldown : 0.;
                    data.cooldown =
                        total > 0 ? float(std::clamp(double(it->second) / total, 0., 1.)) : 1.f;
                }
                data.charges = hud_.charges ? hud_.charges(leader, id)
                                            : std::optional<int>{data.cooldown > 0 ? 0 : 1};
                if (data.charges) data.charges = std::max(0, *data.charges);
            }
        }
        ui::drawHudContent(uiOverlay_, *theme, layout.components[std::size_t(node.component)],
                           boxes[i], layout.palette, ui::HudState::Normal, data);
    }
}
} // namespace obskur
