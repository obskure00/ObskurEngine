#pragma once

// Focus, input routing, screens and the modal stack of the widget toolkit (ARCHITECTURE.md §12,
// D20, roadmap M9.5).
//
// Focus moves along an explicit graph: a widget's `neighbours` name its neighbours by id, and
// where they are empty the nearest focusable widget in that direction is found from the
// widgets' rectangles (spatial neighbours). Focus wraps to the far end of the same row or column.
// Every menu therefore works with a gamepad, keys, or the mouse (hover focuses, click
// activates). Screens push and pop; a modal screen draws over the ones below, dimmed, and takes
// all input. Each screen remembers its focus. Moves, confirms and cancels ask for the theme's
// sounds, which the caller plays.

#include "sim/input/actions.hpp"
#include "ui/widgets.hpp"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::ui {

// One step of menu input, already edge-detected (and repeated while held, see NavRepeat).
struct UiInput {
    std::array<bool, 4> move{}; // by Dir
    bool confirm = false;
    bool cancel = false;
    int tab = 0;                         // −1 previous, +1 next (shoulder buttons)
    std::optional<glm::ivec2> mouse;     // UI pixels, when the mouse is over the view
    bool click = false;
    bool pointerHeld = false;

    static UiInput press(Dir d) {
        UiInput in;
        in.move[static_cast<std::size_t>(d)] = true;
        return in;
    }
};

// Turns held directions into presses that repeat: the first at once, the next after `delay`
// seconds, then every `rate` seconds.
struct NavRepeat {
    float delay = 0.35f;
    float rate = 0.09f;
    std::array<float, 4> held{-1.0f, -1.0f, -1.0f, -1.0f};

    std::array<bool, 4> step(const std::array<bool, 4>& down, float dt);
};

// The action names a menu reads from the game's bindings.
struct UiActions {
    std::string move = "move";
    std::string confirm = "confirm";
    std::string cancel = "cancel";
    std::string tabPrev = "tab_prev";
    std::string tabNext = "tab_next";
    std::string click = "attack"; // mouse left in the default bindings
};
UiInput uiInputFrom(const input::Input& input, NavRepeat& repeat, float dt,
                    const UiActions& actions = {});

// The spatial neighbour of from among candidates in a direction, or null. With wrap, a miss
// wraps to the farthest candidate on the other side in the same row or column.
Widget* spatialNeighbour(const std::vector<Widget*>& candidates, const Widget* from, Dir dir,
                         bool wrap = true);

class Screen {
public:
    explicit Screen(std::string name) : name_(std::move(name)), root_(name_ + ".root") {}

    const std::string& name() const { return name_; }
    Container& root() { return root_; }
    const Container& root() const { return root_; }

    bool modal = false;         // draws over the screens below, dimmed
    bool pausesWorld = false;   // the world stops while it is open
    bool closeOnCancel = true;  // cancel pops it
    Anchor anchor = Anchor::Centre; // where the root sits in the view, at its measured size
    Margin margin{};
    std::function<void()> onCancel;
    // Runs first in every update while this screen is on top; returning true takes the step's
    // input (a rebinding prompt waits for any control this way).
    std::function<bool()> onUpdate;
    // After hover, before activation. A drag owner may consume this step,
    // including release outside the interactive region (null widget).
    std::function<bool(const UiInput&, Widget*)> onInput;

    Widget* focus() const { return focus_; }
    void setFocus(Widget* w);
    bool setFocus(std::string_view id);
    std::vector<Widget*> focusables();

private:
    friend class UiStack;
    std::string name_;
    Container root_;
    Widget* focus_ = nullptr;
};

class UiStack {
public:
    Screen& push(std::unique_ptr<Screen> screen);
    template <class... Args>
    Screen& push(Args&&... args) {
        return push(std::make_unique<Screen>(std::forward<Args>(args)...));
    }
    void pop();
    // Pops the top screen at the end of the current update (safe from a widget's callback or a
    // screen's onUpdate, which would otherwise destroy themselves while running).
    void popLater() { ++pendingPops_; }
    // Removes a screen wherever it is in the stack: now, or at the end of the update when one
    // is running (from a callback). Nothing when it is not in the stack.
    void close(const Screen* screen);
    bool contains(const Screen* screen) const;
    Screen* top() { return screens_.empty() ? nullptr : screens_.back().get(); }
    std::size_t size() const { return screens_.size(); }
    bool empty() const { return screens_.empty(); }
    bool worldPaused() const;

    // Reflow without consuming input or running callbacks (e.g. a resize between ticks).
    void reflow(const Theme& theme, const Rect& bounds);
    // Lays out the screens in bounds and applies one step of input to the top screen. The
    // theme's sounds it asked for are in sounds() until the next update.
    void update(const UiInput& input, const Theme& theme, const Rect& bounds);
    const std::vector<std::string>& sounds() const { return sounds_; }

    // Extracts the visible screens into the list: the top one and, below a modal, the ones it
    // covers, with the theme's "dim" colour between them.
    void draw(DrawList& list, const Theme& theme, std::optional<Rect> backdrop = {}) const;

private:
    void layout(Screen& s, const Theme& theme);
    void sound(const Theme& theme, std::string_view name);

    std::vector<std::unique_ptr<Screen>> screens_;
    std::vector<std::string> sounds_;
    Rect bounds_;
    std::optional<glm::ivec2> lastMouse_;
    int pendingPops_ = 0;
    std::vector<const Screen*> pendingCloses_;
    bool updating_ = false;
    void applyPops();
};

} // namespace obskur::ui
