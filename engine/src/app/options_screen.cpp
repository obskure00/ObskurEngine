#include "app/options_screen.hpp"

#include "app/engine.hpp"
#include "render/output_scale.hpp"

#include <format>
#include <memory>

namespace obskur {
namespace {

constexpr ScaleMode kModes[] = {ScaleMode::IntegerExpand, ScaleMode::IntegerLetterbox,
                                ScaleMode::Fit};

std::string scaleLabel(ScaleMode m) {
    return "Scale: " + std::string(render::scaleModeName(m));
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
    return std::format("{:<9}{:<7}{}", slot.second, key ? controlLabel(*key) : "-",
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
    prompt.root().add<ui::Label>("ask", "Press a key or button for " + st->slots[index].second);
    prompt.root().add<ui::Label>("hint", "Escape or Start cancels").colour = "textDisabled";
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
        engine.setBindings(std::move(b));
        refresh(engine, *st);
        std::string note = st->slots[index].second + ": " + controlLabel(*pressed);
        if (r.result == input::RebindResult::Swapped) {
            for (const auto& [slot, label] : st->slots) {
                if (slot == r.other) note += " (swapped with " + label + ")";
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
    root.add<ui::Label>("options.title", "Options").colour = "title";
    ui::Tabs& tabs = root.add<ui::Tabs>("options.tabs");

    // Sound: one slider per bus.
    ui::Container& sound = tabs.addPage("Sound");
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
    volume("options.master", "Master", &Settings::masterVolume);
    volume("options.music", "Music", &Settings::musicVolume);
    volume("options.sfx", "Effects", &Settings::sfxVolume);
    volume("options.ambience", "Ambience", &Settings::ambienceVolume);
    volume("options.ui", "Menus", &Settings::uiVolume);

    // Video: the scale mode cycles; fullscreen and vsync toggle.
    ui::Container& video = tabs.addPage("Video");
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
    video.add<ui::Toggle>("options.fullscreen", "Fullscreen", engine.settings().fullscreen,
                          [&engine](bool v) {
                              Settings s = engine.settings();
                              s.fullscreen = v;
                              engine.setSettings(s);
                          });
    video.add<ui::Toggle>("options.vsync", "VSync", engine.settings().vsync, [&engine](bool v) {
        Settings s = engine.settings();
        s.vsync = v;
        engine.setSettings(s);
    });

    // Controls: a list of slots; confirming one asks for a control.
    ui::Container& controls = tabs.addPage("Controls");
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

    // Closing saves.
    auto close = [&engine, onClose = std::move(desc.onClose)] {
        engine.saveSettings();
        if (onClose) onClose();
    };
    root.add<ui::Button>("options.back", "Back", [&engine, close] {
        close();
        engine.uiStack().popLater();
    });
    screen.onCancel = close;
    return screen;
}

} // namespace obskur
