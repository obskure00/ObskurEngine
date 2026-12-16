// The game UI's resources (textures, fonts, the theme, UI sounds) and the engine's own UI
// drawing: script lines, damage numbers and the interaction prompt. Split from engine.cpp.

#include "app/engine.hpp"

#include "core/log.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace obskur {

ui::TextureId Engine::uiTexture(const assets::Image& image) {
    return uiRenderer_->addTexture(image);
}

ui::FontFace Engine::uiFont(std::string_view path) {
    if (const auto it = uiFonts_.find(path); it != uiFonts_.end()) return it->second;
    const assets::Vfs& vfs = assets_->vfs();
    const auto text = vfs.readText(path);
    if (!text) return {};
    const std::string folder = [&] {
        const std::size_t slash = path.rfind('/');
        return slash == std::string_view::npos ? std::string{}
                                               : std::string(path.substr(0, slash + 1));
    }();
    const auto loadImage = [&](const std::string& name) -> std::optional<assets::Image> {
        const auto bytes = vfs.read(folder + name);
        if (!bytes) return std::nullopt;
        return assets::decodePng(*bytes, folder + name);
    };
    std::string error;
    std::optional<ui::Font> font;
    std::optional<assets::Image> page;
    if (path.ends_with(".json")) {
        page = loadImage(ui::gridFontImage(*text));
        if (page) font = ui::parseGridFont(*text, *page, &error);
    } else {
        font = ui::parseBmFont(*text, &error);
        if (font) page = loadImage(font->image);
    }
    if (!font || !page) {
        log::warn("ui font {}: {}", path, error.empty() ? "its page image did not load" : error);
        return {};
    }
    ui::FontFace face{.font = std::make_shared<const ui::Font>(std::move(*font)),
                      .texture = uiRenderer_->addTexture(*page, "ui font")};
    uiFonts_.emplace(std::string(path), face);
    return face;
}

std::optional<ui::Theme> Engine::loadUiTheme(std::string_view path) {
    const auto text = assets_->vfs().readText(path);
    if (!text) return std::nullopt;
    std::string error;
    auto theme = ui::parseTheme(*text, &error);
    if (!theme) {
        log::warn("ui theme {}: {}", path, error);
        return std::nullopt;
    }
    const auto texture = [this](const std::string& image) -> ui::TextureId {
        if (const auto it = uiImages_.find(image); it != uiImages_.end()) return it->second;
        const auto bytes = assets_->vfs().read(image);
        const auto decoded = bytes ? assets::decodePng(*bytes, image) : std::nullopt;
        if (!decoded) {
            log::warn("ui theme: cannot load {}", image);
            return ui::kWhiteTexture;
        }
        const ui::TextureId id = uiRenderer_->addTexture(*decoded, "ui theme");
        uiImages_.emplace(image, id);
        return id;
    };
    ui::resolveTheme(*theme, texture,
                     uiFont(theme->fontPath.empty() ? kDefaultUiFont : theme->fontPath));
    return theme;
}

void Engine::playUiSounds(std::span<const std::string> paths) {
    for (const std::string& path : paths) playSound(path, scene::AudioBus::Ui);
}

void Engine::playSound(std::string_view pathView, scene::AudioBus bus) {
    if (!audio_) return;
    const std::string path(pathView);
    auto it = uiSounds_.find(path);
    if (it == uiSounds_.end()) {
        auto bytes = assets_->vfs().read(path);
        it = uiSounds_
                 .emplace(path, bytes ? std::make_shared<const std::vector<std::uint8_t>>(
                                            std::move(*bytes))
                                      : nullptr)
                 .first;
    }
    if (!it->second) return;
    audio_->send(audio::Play{.voice = audio_->newVoice(), .data = it->second, .bus = bus});
}

const ui::Theme* Engine::uiTheme() {
    syncStrings(); // folders mounted after start bring their tables
    if (!uiTheme_ && !uiThemeTried_) {
        uiThemeTried_ = true;
        uiTheme_ = loadUiTheme(kDefaultUiTheme);
        uiFontLocale_.clear();
        applyLocale();
    }
    return uiTheme_ ? &*uiTheme_ : nullptr;
}
void Engine::setScriptLine(entt::entity speaker, std::string_view text) {
    scriptLine_ = std::string(text);
    scriptSpeaker_ = text.empty() ? entt::null : speaker;
}

void Engine::drawScriptLine() {
    // A box along the bottom of the view: "Name: text" (the speaker's Name when it has one).
    const std::string localeFont = strings_.info(strings_.locale()).font;
    const ui::FontFace font = localeFont.empty() ? defaultUiFont() : uiFont(localeFont);
    std::string line = localise(scriptLine_);
    if (scene_->registry().valid(scriptSpeaker_)) {
        if (const auto* name = scene_->registry().try_get<scene::Name>(scriptSpeaker_)) {
            line = name->name + ": " + line;
        }
    }
    const glm::ivec2 view = layout_.targetSize;
    const ui::Rect box{.pos = {4, view.y - 18}, .size = {view.x - 8, 14}};
    uiOverlay_.rect(box, ui::Colour{12, 10, 20, 220});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(
        font, ui::Rect{.pos = box.pos + glm::ivec2{4, 0}, .size = box.size - glm::ivec2{8, 0}},
        ui::Anchor::Left, line);
}

void Engine::drawDamageNumbers() {
    // Damage numbers (M12.7): centred over their entity, fading over the last third of their life.
    const auto& reg = scene_->registry();
    auto view = reg.view<rpg::DamageNumber, scene::Transform>();
    if (view.begin() == view.end()) return;
    const ui::FontFace font = defaultUiFont();
    const glm::vec2 shift = glm::vec2(cameraView_.origin + cameraView_.margin);
    for (const auto [e, n, t] : view.each()) {
        const glm::vec2 s = project(glm::vec3{t.x, t.y, t.z}) - shift;
        const glm::ivec2 size =
            font ? ui::measureText(*font.font, n.text) : glm::ivec2{int(n.text.size()) * 6, 8};
        const glm::ivec2 pos{static_cast<int>(std::lround(s.x)) - size.x / 2,
                             static_cast<int>(std::lround(s.y)) - size.y};
        const float left = n.life > 0.0f ? 1.0f - n.age / n.life : 0.0f;
        const float alpha = std::clamp(left * 3.0f, 0.0f, 1.0f);
        ui::Colour colour = n.colour;
        colour.a = static_cast<std::uint8_t>(std::lround(float(colour.a) * alpha));
        ui::Colour shadow{0, 0, 0, colour.a};
        uiOverlay_.text(font, pos + glm::ivec2{1, 1}, n.text, shadow);
        uiOverlay_.text(font, pos, n.text, colour);
    }
}

void Engine::drawInteractPrompt() {
    // The HUD prompt (M12.3): "E  Open" in a small box above the bottom edge, for the first
    // player controller (in entity order) whose focus is an interactable.
    const auto& reg = scene_->registry();
    const rpg::Interactable* target = nullptr;
    for (const auto [e, c] : reg.view<rpg::PlayerController>().each()) {
        if (c.focus == entt::null || !reg.valid(c.focus)) continue;
        target = reg.try_get<rpg::Interactable>(c.focus);
        if (target != nullptr) break;
    }
    if (target == nullptr || target->prompt.empty()) return;
    std::string key;
    for (const input::ActionBinding& a : scene_->input().bindings().actions) {
        if (a.name != "interact" || a.sources.empty()) continue;
        key = input::sourceName(a.sources.front());
        if (const std::size_t colon = key.find(':'); colon != std::string::npos) {
            key = key.substr(colon + 1);
        }
        break;
    }
    const std::string localeFont = strings_.info(strings_.locale()).font;
    const ui::FontFace font = localeFont.empty() ? defaultUiFont() : uiFont(localeFont);
    const std::string text =
        key.empty() ? localise(target->prompt) : key + "  " + localise(target->prompt);
    const glm::ivec2 view = layout_.targetSize;
    const int textWidth =
        font ? ui::measureText(*font.font, text).x : static_cast<int>(text.size()) * 6;
    const int width = std::min(view.x - 8, textWidth + 10);
    const ui::Rect box{.pos = {(view.x - width) / 2, view.y - 16}, .size = {width, 12}};
    uiOverlay_.rect(box, ui::Colour{12, 10, 20, 200});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(font, box, ui::Anchor::Centre, text);
}

} // namespace obskur
