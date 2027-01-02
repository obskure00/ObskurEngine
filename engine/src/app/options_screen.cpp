#include "app/options_screen.hpp"

#include "app/engine.hpp"
#include "render/output_scale.hpp"
#include "sim/data/strings.hpp"

#include <format>
#include <memory>

namespace obskur {
namespace {

constexpr ScaleMode kModes[] = {ScaleMode::IntegerExpand, ScaleMode::IntegerLetterbox,
                                ScaleMode::Fit};

void preference(Engine& engine, ui::Container& page, const char* id, const char* label,
                bool Settings::*field) {
    page.add<ui::Toggle>(id, label, engine.settings().*field, [&engine, field](bool v) {
        auto s = engine.settings();
        s.*field = v;
        engine.setSettings(s);
    });
}

std::string scaleLabel(ScaleMode m) {
    return tr("options.scale", {{"mode", std::string(render::scaleModeName(m))}});
}

// The controls screen's state, shared by its buttons and the prompt.
struct ControlsState {
    std::vector<std::pair<std::string, std::string>> slots;
    std::vector<std::string> names;          // the slot names, for conflict checks
    std::vector<ui::Button*> buttons;        // one per slot
    ui::Label* status = nullptr;
};

std::string slotText(const input::Bindings& b, const std::pair<std::string, std::string>& slot) {
    const auto key = input::slotControl(b, slot.first, input::ControlKind::KeyboardMouse);
    const auto pad = input::slotControl(b, slot.first, input::ControlKind::Gamepad);
    return std::format("{:<9}{:<7}{}", localise(slot.second), key ? controlLabel(*key) : "-",
                       pad ? controlLabel(*pad) : "-");
}

void refresh(Engine& engine, ControlsState& st) {
    for (std::size_t i = 0; i < st.buttons.size(); ++i) {
        st.buttons[i]->text = slotText(engine.bindings(), st.slots[i]);
    }
}

void pushPrompt(Engine& engine, std::shared_ptr<ControlsState> st, std::size_t index) {
    ui::Screen& prompt = engine.uiStack().push("rebind");
    prompt.modal = true;
    prompt.pausesWorld = true;
    prompt.root().background = "modal";
    prompt.root().align = ui::Align::Centre;
    prompt.root().add<ui::Label>(
        "ask", tr("options.rebind.ask", {{"action", localise(st->slots[index].second)}}));
    prompt.root().add<ui::Label>("hint", "@options.rebind.hint").colour = "textDisabled";
    prompt.onUpdate = [&engine, st, index] {
        const auto pressed = engine.scene().input().lastPressed();
        if (!pressed) return true; // waiting
        const input::Source escape{.device = input::Device::Keyboard, .code = 41};
        const input::Source start{.device = input::Device::Gamepad, .code = 6};
        if (*pressed == escape || *pressed == start) {
            st->status->setText("");
            engine.uiStack().popLater();
            return true;
        }
        if (pressed->device == input::Device::Mouse) return true; // keys and gamepads only
        input::Bindings b = engine.bindings();
        const input::Rebind r = input::rebind(b, st->slots[index].first, *pressed, st->names);
        if (r.result == input::RebindResult::Rejected) {
            st->status->setText(tr("options.rebind.rejected"));
            engine.uiStack().popLater();
            return true;
        }
        engine.setBindings(std::move(b));
        refresh(engine, *st);
        const std::string action = localise(st->slots[index].second);
        std::string note =
            tr("options.rebind.set", {{"action", action}, {"control", controlLabel(*pressed)}});
        if (r.result == input::RebindResult::Swapped) {
            for (const auto& [slot, label] : st->slots) {
                if (slot != r.other) continue;
                note = tr("options.rebind.swapped", {{"action", action},
                                                     {"control", controlLabel(*pressed)},
                                                     {"other", localise(label)}});
            }
        }
        st->status->setText(note);
        engine.uiStack().popLater();
        return true;
    };
}

} // namespace

std::string controlLabel(const input::Source& s) {
    std::string name = input::sourceName(s);
    const std::size_t colon = name.find(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

ui::Screen& pushOptionsScreen(Engine& engine, OptionsScreenDesc desc) {
    ui::Screen& screen = engine.uiStack().push("options");
    screen.pausesWorld = true;
    screen.modal = true;
    ui::Container& root = screen.root();
    root.background = "panel";
    root.add<ui::Label>("options.title", "@options.title").colour = "title";
    ui::Tabs& tabs = root.add<ui::Tabs>("options.tabs");

    // Sound: one slider per bus.
    ui::Container& sound = tabs.addPage("@options.sound");
    sound.stretch = true;
    const auto volume = [&engine, &sound](const char* id, const char* label,
                                          float Settings::*field) {
        auto& slider = sound.add<ui::Slider>(id, label, engine.settings().*field, 0.0f, 1.0f, 0.1f,
                                             [&engine, field](float v) {
                                                 Settings s = engine.settings();
                                                 s.*field = v;
                                                 engine.setSettings(s);
                                             });
        slider.trackWidth = 50;
    };
    volume("options.master", "@options.master", &Settings::masterVolume);
    volume("options.music", "@options.music", &Settings::musicVolume);
    volume("options.sfx", "@options.effects", &Settings::sfxVolume);
    volume("options.ambience", "@options.ambience", &Settings::ambienceVolume);
    volume("options.ui", "@options.menus", &Settings::uiVolume);

    // Video: the scale mode cycles; fullscreen and vsync toggle.
    ui::Container& video = tabs.addPage("@options.video");
    video.stretch = true;
    auto& scale = video.add<ui::Button>("options.scale", scaleLabel(engine.settings().scaleMode));
    scale.onClick = [&engine, &scale] {
        Settings s = engine.settings();
        std::size_t i = 0;
        while (i < std::size(kModes) && kModes[i] != s.scaleMode) ++i;
        s.scaleMode = kModes[(i + 1) % std::size(kModes)];
        engine.setSettings(s);
        scale.text = scaleLabel(s.scaleMode);
    };
    video.add<ui::Toggle>("options.fullscreen", "@options.fullscreen", engine.settings().fullscreen,
                          [&engine](bool v) {
                              Settings s = engine.settings();
                              s.fullscreen = v;
                              engine.setSettings(s);
                          });
    video.add<ui::Toggle>("options.vsync", "@options.vsync", engine.settings().vsync,
                          [&engine](bool v) {
                              Settings s = engine.settings();
                              s.vsync = v;
                              engine.setSettings(s);
                          });

    video.add<ui::Button>("options.feedback", "@options.feedback", [&engine] {
        auto& panel = engine.uiStack().push("feedback");
        panel.modal = true;
        panel.pausesWorld = true;
        auto& page = panel.root();
        page.background = "panel";
        page.add<ui::Label>("feedback.title", "@options.feedback").colour = "title";
        preference(engine, page, "feedback.motion", "@feedback.motion", &Settings::reducedMotion);
        preference(engine, page, "feedback.sounds", "@feedback.sounds", &Settings::impactSounds);
        preference(engine, page, "feedback.vibration", "@feedback.vibration", &Settings::vibration);
        auto& flash = page.add<ui::Slider>("feedback.flash", "@feedback.flash",
                                           engine.settings().flashIntensity, 0.0f, 1.0f, 0.1f,
                                           [&engine](float v) {
                                               Settings s = engine.settings();
                                               s.flashIntensity = v;
                                               engine.setSettings(s);
                                           });
        flash.trackWidth = 50;
        page.add<ui::Button>("feedback.back", "@options.back",
                             [&engine] { engine.uiStack().popLater(); });
    });

    video.add<ui::Button>("options.interface", "@options.interface", [&engine] {
        auto& panel = engine.uiStack().push("interface");
        panel.modal = true;
        panel.pausesWorld = true;
        auto& page = panel.root();
        page.background = "panel";
        page.stretch = true;
        page.add<ui::Label>("interface.title", "@options.interface").colour = "title";
        const auto slider = [&](const char* id, int Settings::*field, int max) {
            const auto label = [field](int value) {
                const auto number = field == &Settings::uiScale && value == 0
                                        ? localise("@interface.auto")
                                        : std::to_string(value);
                return field == &Settings::uiScale ? tr("interface.scale", {{"value", number}})
                                                   : tr("interface.inset", {{"value", number}});
            };
            const int initial = engine.settings().*field;
            auto& control =
                page.add<ui::Slider>(id, label(initial), float(initial), 0.f, float(max), 1.f);
            control.trackWidth = 66;
            control.onChange = [&engine, &control, field, label](float value) {
                auto s = engine.settings();
                s.*field = int(value);
                engine.setSettings(s);
                control.text = label(int(value));
            };
            return [&control, label] { control.text = label(int(control.value)); };
        };
        auto refreshScale = slider("interface.scale", &Settings::uiScale, render::kMaxUiScale);
        auto refreshInset = slider("interface.inset", &Settings::uiSafeInset, render::kMaxUiInset);
        panel.onUpdate = [&engine, locale = engine.strings().locale(), refreshScale,
                          refreshInset]() mutable {
            if (locale != engine.strings().locale()) {
                locale = engine.strings().locale();
                refreshScale();
                refreshInset();
            }
            return false;
        };
        preference(engine, page, "interface.contrast", "@interface.contrast",
                   &Settings::highContrast);
        preference(engine, page, "interface.numbers", "@interface.numbers",
                   &Settings::numberedSlots);
        preference(engine, page, "interface.subtitles", "@interface.subtitles",
                   &Settings::subtitles);
        page.add<ui::Label>("interface.hint", "@interface.hint").colour = "textDisabled";
        page.add<ui::Button>("interface.back", "@options.back",
                             [&engine] { engine.uiStack().popLater(); });
    });

    // Controls: a list of slots; confirming one asks for a control.
    ui::Container& controls = tabs.addPage("@options.controls");
    controls.stretch = true;
    auto st = std::make_shared<ControlsState>();
    st->slots = std::move(desc.slots);
    for (const auto& [slot, label] : st->slots) st->names.push_back(slot);
    ui::ScrollView& list = controls.add<ui::ScrollView>("options.controls");
    list.size = {0, 4 * 11 + 3};
    for (std::size_t i = 0; i < st->slots.size(); ++i) {
        auto& b = list.add<ui::Button>("options.slot." + st->slots[i].first, "",
                                       [&engine, st, i] { pushPrompt(engine, st, i); });
        st->buttons.push_back(&b);
    }
    st->status = &controls.add<ui::Label>("options.status", "");
    st->status->colour = "accent";
    refresh(engine, *st);

    // Language: one button per locale of the string tables; choosing one switches every text
    // at once (the @key labels resolve again at the next layout; the composed ones here are
    // written again).
    ui::Container& language = tabs.addPage("@options.language");
    language.stretch = true;
    auto localeButtons = std::make_shared<std::vector<std::pair<std::string, ui::Button*>>>();
    const auto localeText = [&engine](const std::string& locale) {
        const std::string name = engine.strings().info(locale).name;
        return (engine.strings().locale() == locale ? "> " : "  ") + name;
    };
    for (const std::string& locale : engine.strings().locales()) {
        auto& b = language.add<ui::Button>("options.locale." + locale, localeText(locale));
        localeButtons->emplace_back(locale, &b);
        b.onClick = [&engine, locale, localeButtons, localeText, st, &scale] {
            engine.setLocale(locale);
            for (auto& [l, button] : *localeButtons) button->text = localeText(l);
            scale.text = scaleLabel(engine.settings().scaleMode);
            refresh(engine, *st);
            st->status->setText("");
        };
    }

    // Closing saves.
    auto close = [&engine, onClose = std::move(desc.onClose)] {
        engine.saveSettings();
        if (onClose) onClose();
    };
    root.add<ui::Button>("options.back", "@options.back", [&engine, close] {
        close();
        engine.uiStack().popLater();
    });
    screen.onCancel = close;
    return screen;
}

} // namespace obskur
