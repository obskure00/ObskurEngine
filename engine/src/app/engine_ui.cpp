// The game UI's resources (textures, fonts, the theme, UI sounds) and the engine's own UI
// drawing: script lines, damage numbers and the interaction prompt. Split from engine.cpp.

#include "app/engine.hpp"

#include "core/log.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/dialogue/npc.hpp"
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
    if (uiTheme_) uiTheme_->highContrast = settings_.highContrast;
    return uiTheme_ ? &*uiTheme_ : nullptr;
}
ui::FontFace Engine::interfaceFont() {
    if (const auto* theme = uiTheme(); theme && theme->font) return theme->font;
    const auto& path = strings_.info(strings_.locale()).font;
    if (!path.empty()) {
        if (auto face = uiFont(path)) return face;
    }
    return defaultUiFont();
}

void Engine::setScriptLine(entt::entity speaker, std::string_view text) {
    scriptLine_ = std::string(text);
    scriptSpeaker_ = text.empty() ? entt::null : speaker;
}

void Engine::drawScriptLine() {
    // A box along the bottom of the view: "Name: text" (the speaker's Name when it has one).
    const ui::FontFace font = interfaceFont();
    std::string line = localise(scriptLine_);
    if (scene_->registry().valid(scriptSpeaker_)) {
        if (const auto* name = scene_->registry().try_get<scene::Name>(scriptSpeaker_)) {
            line = name->name + ": " + line;
        }
    }
    const glm::ivec2 view = uiSafe_.size;
    const ui::Rect box{.pos = uiSafe_.pos + glm::ivec2{4, view.y - 18}, .size = {view.x - 8, 14}};
    uiOverlay_.rect(box, ui::Colour{12, 10, 20, 220});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(
        font, ui::Rect{.pos = box.pos + glm::ivec2{4, 0}, .size = box.size - glm::ivec2{8, 0}},
        ui::Anchor::Left, line);
}

void Engine::bark(entt::entity e, std::string_view text, float seconds) {
    auto& reg = scene_->registry();
    if (!reg.valid(e)) return;
    reg.emplace_or_replace<rpg::Bark>(e, rpg::Bark{.text = std::string(text), .seconds = seconds});
}

std::optional<ui::Icon> Engine::uiImage(std::string_view path) {
    if (const auto it = uiImageIcons_.find(path); it != uiImageIcons_.end()) return it->second;
    std::optional<ui::Icon> icon;
    if (const auto bytes = assets_->vfs().read(path)) {
        if (const auto image = assets::decodePng(*bytes, path)) {
            icon =
                ui::Icon{.texture = uiTexture(*image), .src = {0, 0, image->width, image->height}};
        }
    }
    if (!icon) log::warn("ui image {} did not load", path);
    uiImageIcons_.emplace(std::string(path), icon);
    return icon;
}

namespace {
// Preserve word boundaries when possible, but split long compound words
// before wrapping so captions also fit on a small interface.
ui::RichText caption(const ui::Font& font, const std::string& line, int width) {
    auto parsed = ui::parseRichText(line);
    ui::RichText text;
    int word = 0;
    for (auto& c : parsed.chars) {
        if (c.c == U' ' || c.c == U'\n')
            word = 0;
        else if (const auto* glyph = font.glyph(c.c)) {
            if (word > 0 && word + glyph->advance > width) {
                ui::RichChar br;
                br.c = U'\n';
                text.chars.push_back(br);
                word = 0;
            }
            word += glyph->advance;
        }
        c.colour = ui::kWhite;
        c.wave = 0;
        text.chars.push_back(std::move(c));
    }
    return text;
}
} // namespace

void Engine::drawBarks() {
    // Barks (M14.2): a line in a small box over the entity's head, wrapped to a third of the
    // view, fading over the last half second.
    const auto& reg = scene_->registry();
    auto view = reg.view<rpg::Bark, scene::Transform>();
    if (view.begin() == view.end()) return;
    const ui::FontFace font = interfaceFont();
    if (!font) return;
    const glm::ivec2 target = uiSafe_.size;
    if (settings_.subtitles) {
        if (!uiStack_.empty() || !scriptLine_.empty()) return;
        // Reserve the bottom strip for the prompt and ability bar. Keep
        // recent speakers first, with stable order for simultaneous lines.
        std::vector<entt::entity> speakers(view.begin(), view.end());
        std::stable_sort(speakers.begin(), speakers.end(), [&](auto a, auto b) {
            return reg.get<rpg::Bark>(a).age < reg.get<rpg::Bark>(b).age;
        });
        int bottom = uiSafe_.bottom() - 32;
        const int width = target.x - 18;
        if (width < 1) return;
        for (auto actor : speakers) {
            const auto& bark = reg.get<rpg::Bark>(actor);
            auto line = localise(bark.text);
            if (auto* speaker = reg.try_get<scene::Name>(actor); speaker && !speaker->name.empty())
                line = localise(speaker->name) + ": " + line;
            auto rich = caption(*font.font, line, width);
            auto layout = ui::layoutRichText(font, {}, rich, {0, 0}, width);
            if (layout.glyphs.empty()) continue;
            const int available = bottom - uiSafe_.pos.y - 6;
            if (available < font.font->lineHeight) break;
            const auto height =
                std::min(layout.size.y, available - available % font.font->lineHeight);
            auto size = glm::ivec2{std::min(layout.size.x, width) + 8, height + 4};
            const auto pos = glm::ivec2{uiSafe_.pos.x + (target.x - size.x) / 2, bottom - size.y};
            const ui::Rect box{pos, size};
            uiOverlay_.rect(box, {0, 0, 0, 255});
            uiOverlay_.frame(box, {255, 231, 96, 255});
            for (auto& g : layout.glyphs) {
                g.dst.x += pos.x + 4;
                g.dst.y += pos.y + 2;
            }
            std::erase_if(layout.glyphs, [&](const auto& g) {
                return g.dst.x < pos.x || g.dst.x + g.dst.z > box.right() || g.dst.y < pos.y ||
                       g.dst.y + g.dst.w > bottom;
            });
            ui::drawRichText(uiOverlay_, layout);
            bottom = pos.y - 2;
        }
        return;
    }
    const int maxWidth = std::max(48, target.x / 3);
    for (const auto [e, bark, t] : view.each()) {
        const float left = bark.seconds - bark.age;
        const float alpha = std::clamp(left / 0.5f, 0.0f, 1.0f);
        const auto fade = [alpha](ui::Colour c) {
            c.a = static_cast<std::uint8_t>(std::lround(float(c.a) * alpha));
            return c;
        };
        const ui::RichText rich =
            ui::parseRichText(localise(bark.text), fade(ui::Colour{240, 236, 220, 255}));
        const glm::ivec2 textSize = ui::layoutRichText(font, {}, rich, {0, 0}, maxWidth).size;
        const glm::ivec2 size = textSize + glm::ivec2{6, 4};
        // Over the head: about a character's height above the foot point, kept in the view.
        const glm::vec2 s = render::windowToTarget(
            uiLayout_, render::worldToWindow(worldLayout_, cameraView_, {t.x, t.y, t.z}));
        glm::ivec2 pos{
            static_cast<int>(std::lround(s.x)) - size.x / 2,
            static_cast<int>(std::lround(s.y - 28.0f * float(worldLayout_.artPixelsPerUnit) *
                                                   worldLayout_.scale.y / uiLayout_.scale.y)) -
                size.y};
        pos = uiSafe_.pos + glm::clamp(pos - uiSafe_.pos, glm::ivec2{1, 1},
                                       glm::max(glm::ivec2{1, 1}, target - size - 1));
        const ui::Rect box{.pos = pos, .size = size};
        uiOverlay_.rect(box, fade(ui::Colour{12, 10, 20, 220}));
        uiOverlay_.frame(box, fade(ui::Colour{200, 190, 160, 255}));
        ui::drawRichText(uiOverlay_,
                         ui::layoutRichText(font, {}, rich, pos + glm::ivec2{3, 2}, maxWidth));
    }
}

std::string Engine::trackedQuestLine() {
    // The tracked quest (M14.3): "Name: first open objective n/m" under the bars, top left.
    const std::string tracked = quests_->tracked();
    if (tracked.empty()) return {};
    const auto view = quests_->view(tracked);
    if (!view || view->state != rpg::QuestState::Active) return {};
    std::string line = localise(view->name);
    for (const auto& o : view->objectives) {
        if (o.done) continue;
        line += ": " + localise(o.text);
        if (o.needed > 1) line += " " + std::to_string(o.count) + "/" + std::to_string(o.needed);
        break;
    }
    return line;
}

void Engine::drawDamageNumbers() {
    // Damage numbers (M12.7): centred over their entity, fading over the last third of their life.
    const auto& reg = scene_->registry();
    auto view = reg.view<rpg::DamageNumber, scene::Transform>();
    if (view.begin() == view.end()) return;
    const ui::FontFace font = interfaceFont();
    for (const auto [e, n, t] : view.each()) {
        const glm::vec2 s = render::windowToTarget(
            uiLayout_, render::worldToWindow(worldLayout_, cameraView_, {t.x, t.y, t.z}));
        const glm::ivec2 size =
            font ? ui::measureText(*font.font, n.text) : glm::ivec2{int(n.text.size()) * 6, 8};
        const glm::ivec2 pos{static_cast<int>(std::lround(s.x)) - size.x / 2,
                             static_cast<int>(std::lround(s.y)) - size.y};
        const float left = n.life > 0.0f ? 1.0f - n.age / n.life : 0.0f;
        const float alpha = std::clamp(left * 3.0f, 0.0f, 1.0f);
        ui::Colour colour = n.colour;
        colour.a = static_cast<std::uint8_t>(std::lround(float(colour.a) * alpha));
        const auto focus = scene_->camera().target();
        if (focus && (*focus == n.target || *focus == n.attacker)) {
            const bool hurt = *focus == n.target;
            // Keep the number readable on bright scenery. A minus marks damage
            // taken, two small side ticks confirm a hit. No additional flash.
            uiOverlay_.rect({pos - glm::ivec2{5, 1}, size + glm::ivec2{10, 3}},
                            {21, 14, 28, std::uint8_t(alpha * 190.f)});
            const ui::Colour ink =
                hurt ? ui::Colour{255, 125, 107, colour.a} : ui::Colour{255, 218, 125, colour.a};
            const int mid = pos.y + size.y / 2;
            if (hurt) {
                uiOverlay_.rect({{pos.x - 4, mid}, {3, 1}}, ink);
                colour = ink;
            } else {
                for (const int x : {pos.x - 3, pos.x + size.x + 1})
                    uiOverlay_.rect({{x, mid - 1}, {2, 3}}, ink);
            }
        }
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
    const ui::FontFace font = interfaceFont();
    std::string text =
        key.empty() ? localise(target->prompt) : key + "  " + localise(target->prompt);
    const glm::ivec2 view = uiSafe_.size;
    if (font) text = ui::fitHudText(*font.font, {{0, 0}, {view.x - 18, 12}}, text);
    const int textWidth =
        font ? ui::measureText(*font.font, text).x : static_cast<int>(text.size()) * 6;
    const int width = std::min(view.x - 8, textWidth + 10);
    const ui::Rect box{.pos = uiSafe_.pos + glm::ivec2{(view.x - width) / 2, view.y - 16},
                       .size = {width, 12}};
    uiOverlay_.rect(box, settings_.highContrast ? ui::Colour{0, 0, 0, 255}
                                                : ui::Colour{12, 10, 20, 200});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(font, box, ui::Anchor::Centre, text);
}

} // namespace obskur
