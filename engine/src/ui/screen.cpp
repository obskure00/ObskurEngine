#include "ui/screen.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <climits>
#include <cmath>

namespace obskur::ui {
namespace {

// Distance between two spans [a0, a1) and [b0, b1); 0 when they overlap.
int spanGap(int a0, int a1, int b0, int b1) {
    if (a1 <= b0) return b0 - a1;
    if (b1 <= a0) return a0 - b1;
    return 0;
}

Tabs* firstTabs(Widget& w) {
    if (auto* t = dynamic_cast<Tabs*>(&w)) return t;
    if (auto* c = dynamic_cast<Container*>(&w)) {
        for (const auto& child : c->children()) {
            if (child->visible) {
                if (Tabs* t = firstTabs(*child)) return t;
            }
        }
    }
    return nullptr;
}

void revealPath(Widget* w) {
    for (Widget* a = w ? w->parent() : nullptr; a != nullptr; a = a->parent()) a->reveal(w);
}

} // namespace

std::array<bool, 4> NavRepeat::step(const std::array<bool, 4>& down, float dt) {
    std::array<bool, 4> fire{};
    for (std::size_t i = 0; i < 4; ++i) {
        if (!down[i]) {
            held[i] = -1.0f;
            continue;
        }
        if (held[i] < 0.0f) {
            held[i] = 0.0f;
            fire[i] = true;
            continue;
        }
        const float before = held[i];
        held[i] += dt;
        // Fire each time the hold crosses delay, delay + rate, delay + 2·rate, ...
        const auto ticks = [this](float t) {
            return t < delay ? 0 : 1 + static_cast<int>(std::floor((t - delay) / rate + 1e-4f));
        };
        if (ticks(held[i]) > ticks(before)) fire[i] = true;
    }
    return fire;
}

UiInput uiInputFrom(const input::Input& input, NavRepeat& repeat, float dt,
                    const UiActions& actions) {
    const glm::vec2 a = input.axis(actions.move);
    const std::array<bool, 4> down{a.y < -0.5f, a.y > 0.5f, a.x < -0.5f, a.x > 0.5f};
    UiInput in;
    in.move = repeat.step(down, dt);
    in.confirm = input.pressed(actions.confirm);
    in.cancel = input.pressed(actions.cancel);
    in.tab = (input.pressed(actions.tabNext) ? 1 : 0) - (input.pressed(actions.tabPrev) ? 1 : 0);
    return in;
}

Widget* spatialNeighbour(const std::vector<Widget*>& candidates, const Widget* from, Dir dir,
                         bool wrap) {
    if (from == nullptr) return candidates.empty() ? nullptr : candidates.front();
    const Rect& a = from->rect();
    const bool horizontal = dir == Dir::Left || dir == Dir::Right;
    const int sign = dir == Dir::Right || dir == Dir::Down ? 1 : -1;
    const auto centre2 = [](const Rect& r) { return r.pos * 2 + r.size; }; // twice the centre
    const glm::ivec2 ca = centre2(a);

    Widget* best = nullptr;
    long long bestScore = LLONG_MAX;
    Widget* far = nullptr;
    long long farScore = LLONG_MAX;
    for (Widget* w : candidates) {
        if (w == from) continue;
        const Rect& b = w->rect();
        const glm::ivec2 cb = centre2(b);
        const int primary = (horizontal ? cb.x - ca.x : cb.y - ca.y) * sign; // twice the distance
        const int ortho = horizontal ? spanGap(a.pos.y, a.bottom(), b.pos.y, b.bottom())
                                     : spanGap(a.pos.x, a.right(), b.pos.x, b.right());
        const int orthoCentre = std::abs(horizontal ? cb.y - ca.y : cb.x - ca.x);
        if (primary > 0) {
            // Nearest ahead; being out of line costs much more than being far.
            const long long score =
                (long long)ortho * 1000000 + (long long)primary * 100 + orthoCentre;
            if (score < bestScore) {
                bestScore = score;
                best = w;
            }
        } else if (wrap && primary < 0 && ortho == 0) {
            // Farthest behind in the same row or column.
            const long long score = (long long)primary * 100 + orthoCentre;
            if (score < farScore) {
                farScore = score;
                far = w;
            }
        }
    }
    // Prefer an in-line neighbour ahead; otherwise wrap if anything is in line behind; only then
    // take an out-of-line one ahead.
    if (best != nullptr && bestScore < 1000000) return best;
    if (far != nullptr) return far;
    return best;
}

void Screen::setFocus(Widget* w) {
    if (w == focus_) return;
    focus_ = w;
    revealPath(w);
    if (w != nullptr) w->focused();
}

bool Screen::setFocus(std::string_view id) {
    Widget* w = root_.find(id);
    if (w == nullptr || !w->focusable()) return false;
    setFocus(w);
    return true;
}

std::vector<Widget*> Screen::focusables() {
    std::vector<Widget*> out;
    root_.collectFocusable(out);
    return out;
}

Screen& UiStack::push(std::unique_ptr<Screen> screen) {
    screens_.push_back(std::move(screen));
    return *screens_.back();
}

void UiStack::pop() {
    if (!screens_.empty()) screens_.pop_back();
}

bool UiStack::worldPaused() const {
    return std::any_of(screens_.begin(), screens_.end(),
                       [](const auto& s) { return s->pausesWorld; });
}

void UiStack::layout(Screen& s, const Theme& theme) {
    const glm::ivec2 size = glm::min(s.root_.measure(theme), bounds_.size);
    s.root_.layout(anchored(bounds_, size, s.anchor, s.margin), theme);
}

void UiStack::sound(const Theme& theme, std::string_view name) {
    if (const auto it = theme.sounds.find(name); it != theme.sounds.end()) {
        sounds_.push_back(it->second);
    }
}

void UiStack::close(const Screen* screen) {
    if (updating_) {
        pendingCloses_.push_back(screen);
        return;
    }
    std::erase_if(screens_, [screen](const auto& s) { return s.get() == screen; });
}

bool UiStack::contains(const Screen* screen) const {
    return std::any_of(screens_.begin(), screens_.end(),
                       [screen](const auto& s) { return s.get() == screen; });
}

void UiStack::reflow(const Theme& theme, const Rect& bounds) {
    bounds_ = bounds;
    for (auto& s : screens_) layout(*s, theme);
}

void UiStack::update(const UiInput& in, const Theme& theme, const Rect& bounds) {
    updating_ = true;
    struct Done {
        UiStack& stack;
        ~Done() { stack.updating_ = false; }
    } done{*this};
    sounds_.clear();
    reflow(theme, bounds);
    if (screens_.empty()) {
        applyPops();
        return;
    }
    Screen& s = *screens_.back();

    if (s.onUpdate && s.onUpdate()) {
        applyPops();
        for (auto& screen : screens_) layout(*screen, theme);
        return;
    }

    // Keep focus on something reachable.
    auto focusables = s.focusables();
    if (s.focus_ == nullptr ||
        std::find(focusables.begin(), focusables.end(), s.focus_) == focusables.end()) {
        s.focus_ = nullptr;
        if (!focusables.empty()) s.setFocus(focusables.front());
        layout(s, theme);
        focusables = s.focusables();
    }

    // The mouse: hovering focuses, clicking activates.
    Widget* under = nullptr;
    if (in.mouse) {
        under = s.root_.hit(*in.mouse);
        while (under != nullptr && !(under->focusable() && under->enabled)) under = under->parent();
        if (under != nullptr && in.mouse != lastMouse_ && under != s.focus_) {
            s.setFocus(under);
            sound(theme, "move");
        }
    }
    lastMouse_ = in.mouse;
    if (s.onInput && s.onInput(in, under)) {
        applyPops();
        reflow(theme, bounds);
        return;
    }
    if (under != nullptr && in.click) {
        under->click(*in.mouse);
        sound(theme, "confirm");
    }

    for (std::size_t d = 0; d < 4; ++d) {
        if (!in.move[d] || s.focus_ == nullptr) continue;
        const Dir dir = static_cast<Dir>(d);
        if (s.focus_->navigate(dir)) {
            sound(theme, "move");
            continue;
        }
        Widget* next = nullptr;
        if (const std::string& id = s.focus_->neighbours[d]; !id.empty()) {
            next = s.root_.find(id);
        }
        if (next == nullptr) next = spatialNeighbour(focusables, s.focus_, dir);
        if (next != nullptr && next != s.focus_) {
            s.setFocus(next);
            layout(s, theme);
            focusables = s.focusables();
            sound(theme, "move");
        }
    }

    if (in.tab != 0) {
        if (Tabs* tabs = firstTabs(s.root_)) {
            tabs->cycle(in.tab);
            s.setFocus(&tabs->header(tabs->active()));
            layout(s, theme);
            sound(theme, "move");
        }
    }

    if (in.confirm && s.focus_ != nullptr) {
        s.focus_->activate();
        sound(theme, "confirm");
    }

    if (in.cancel) {
        sound(theme, "cancel");
        const bool close = s.closeOnCancel;
        if (s.onCancel) s.onCancel(); // may push or pop screens itself
        if (close && !screens_.empty() && screens_.back().get() == &s) pop();
    }
    applyPops();
    for (auto& screen : screens_) layout(*screen, theme);
}

void UiStack::applyPops() {
    for (; pendingPops_ > 0; --pendingPops_) pop();
    for (const Screen* screen : pendingCloses_) {
        std::erase_if(screens_, [screen](const auto& s) { return s.get() == screen; });
    }
    pendingCloses_.clear();
}

void UiStack::draw(DrawList& list, const Theme& theme, std::optional<Rect> backdrop) const {
    if (screens_.empty()) return;
    std::size_t first = screens_.size() - 1;
    while (first > 0 && screens_[first]->modal) --first;
    for (std::size_t i = first; i < screens_.size(); ++i) {
        const Screen& s = *screens_[i];
        if (i > first && s.modal)
            list.rect(backdrop.value_or(bounds_), theme.colour("dim", {0, 0, 0, 128}));
        const Widget* focus = i + 1 == screens_.size() ? s.focus() : nullptr;
        s.root().draw(list, theme, focus);
    }
}

} // namespace obskur::ui
