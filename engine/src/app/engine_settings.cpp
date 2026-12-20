// Settings, the string tables and the locale, and input bindings. Split from engine.cpp.

#include "app/engine.hpp"
#include "core/local_file.hpp"

#include "core/log.hpp"
#include "rpg/record_links.hpp"
#include "rpg/save/save.hpp"

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

namespace obskur {

void Engine::setSettings(const Settings& s) {
    if (settings_.vibration && !s.vibration) rumble_.stop();
    settings_ = s;
    if (uiTheme_) uiTheme_->highContrast = s.highContrast;
    settings_.uiScale = std::clamp(s.uiScale, 0, render::kMaxUiScale);
    settings_.uiSafeInset = std::clamp(s.uiSafeInset, 0, render::kMaxUiInset);
    settings_.flashIntensity =
        std::isfinite(s.flashIntensity) ? std::clamp(s.flashIntensity, 0.0f, 1.0f) : 0.0f;
    if (audio_) {
        audio_->send(audio::SetMasterVolume{.volume = s.masterVolume});
        for (const auto& [bus, volume] : {std::pair{scene::AudioBus::Music, s.musicVolume},
                                          std::pair{scene::AudioBus::Sfx, s.sfxVolume},
                                          std::pair{scene::AudioBus::Ambience, s.ambienceVolume},
                                          std::pair{scene::AudioBus::Ui, s.uiVolume}}) {
            audio_->send(audio::SetBusVolume{.bus = bus, .volume = volume});
        }
    }
    if (!options_.scaleMode) scaleMode_ = s.scaleMode;
    if (!options_.hidden) {
        if (window_->fullscreen() != s.fullscreen) window_->setFullscreen(s.fullscreen);
        window_->setVsync(s.vsync);
    }
    applyLocale();
}

data::RecordDb& Engine::recordDb() {
    if (!recordDb_ || recordDb_->types().size() != records_.types().size()) {
        const auto& mounts = assets_->vfs().mounts();
        recordDb_ = std::make_unique<data::RecordDb>(
            records_, assets_->vfs(), mounts.empty() ? std::filesystem::path(".") : mounts.back(),
            rpg::recordGrammar());
        recordDb_->validate();
    }
    return *recordDb_;
}

void Engine::syncStrings() {
    if (stringsRead_ && assets_->vfs().mounts() == stringsMounts_) return;
    stringsRead_ = true;
    stringsMounts_ = assets_->vfs().mounts();
    strings_.load(assets_->vfs());
    uiFontLocale_.clear();
    applyLocale();
}

bool Engine::setLocale(std::string_view locale) {
    syncStrings();
    if (!strings_.hasLocale(locale)) {
        log::warn("strings: no locale {}", locale);
        return false;
    }
    Settings s = settings_;
    s.locale = std::string(locale);
    setSettings(s);
    return true;
}

void Engine::applyLocale() {
    if (!settings_.locale.empty() && !strings_.setLocale(settings_.locale)) {
        strings_.setLocale(strings_.fallbackLocale());
    }
    // The locale's own UI font, or the theme's.
    if (!uiTheme_ || uiFontLocale_ == strings_.locale()) return;
    uiFontLocale_ = strings_.locale();
    const std::string font = strings_.info(strings_.locale()).font;
    uiTheme_->font = font.empty() ? ui::FontFace{} : uiFont(font);
    if (!uiTheme_->font && !uiTheme_->fontPath.empty()) uiTheme_->font = uiFont(uiTheme_->fontPath);
    if (!uiTheme_->font) uiTheme_->font = defaultUiFont();
    // The font's coverage against the locale's text: a missing glyph is skipped when drawn.
    if (!uiTheme_->font) return;
    std::u32string missing;
    std::string firstKey;
    for (const std::string& key : strings_.keys()) {
        const std::string* text = strings_.find(strings_.locale(), key);
        if (text == nullptr) continue;
        const std::u32string m = ui::missingGlyphs(*uiTheme_->font.font, *text);
        for (const char32_t c : m) {
            if (missing.find(c) != std::u32string::npos) continue;
            if (missing.empty()) firstKey = key;
            missing += c;
        }
    }
    if (!missing.empty()) {
        log::warn("strings: the {} font lacks {} character(s) of locale {} (first in {}); name a "
                  "font for it in strings/locales.json",
                  font.empty() ? "UI" : font, missing.size(), strings_.locale(), firstKey);
    }
}

void Engine::setBindings(input::Bindings b) {
    bindings_ = std::move(b);
    scene_->input().setBindings(bindings_);
}

bool Engine::saveSettings() const {
    if (prefPath_.empty()) return false;
    const std::filesystem::path root(prefPath_);
    // Each file is replaced only after its complete contents have been written and closed.
    const bool ok = rpg::writeAtomic(root / "settings.json", settingsToJson(settings_)) &&
                    rpg::writeAtomic(root / "bindings.json", bindings_.toJson());
    if (!ok) log::warn("could not save settings to {}", prefPath_);
    return ok;
}

bool Engine::loadSettings() {
    if (prefPath_.empty()) return true;
    bool ok = true;
    const auto read = [&](const char* name) {
        bool missing = false;
        auto text = readLocalText(std::filesystem::path(prefPath_) / name, &missing);
        if (!text && !missing) {
            log::warn("could not read {}{}", prefPath_, name);
            ok = false;
        }
        return text;
    };
    if (const auto text = read("settings.json")) {
        std::string error;
        if (const auto s = settingsFromJson(*text, &error)) {
            setSettings(*s);
        } else {
            log::warn("{}settings.json: {}", prefPath_, error);
            ok = false;
        }
    }
    if (const auto text = read("bindings.json")) {
        std::string error;
        if (auto b = input::Bindings::fromJson(*text, &error)) {
            // Actions the engine added since the file was written keep their defaults.
            for (const input::ActionBinding& d : input::defaultBindings().actions) {
                const bool known = std::any_of(b->actions.begin(), b->actions.end(),
                                               [&](const auto& a) { return a.name == d.name; });
                if (!known) b->actions.push_back(d);
            }
            setBindings(std::move(*b));
        } else {
            log::warn("{}bindings.json: {}", prefPath_, error);
            ok = false;
        }
    }
    return ok;
}

} // namespace obskur
