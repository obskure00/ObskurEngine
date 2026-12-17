#pragma once

// The retained widget toolkit (ARCHITECTURE.md §12, D20, roadmap M9.5). Headless: widgets hold
// state and lay themselves out in whole pixels; draw() extracts them into a DrawList.
//
// - Widget: id, visibility, enabled state, an optional fixed size and explicit focus neighbours.
// - Container (Panel): children stacked vertically, horizontally or in a grid, with padding,
//   gap and alignment, and an optional themed background. A grid is an inventory.
// - Label (rich text), ImageBox, Button, Toggle, Slider.
// - ScrollView: a vertical list of children in a fixed-height viewport; it scrolls to keep the
//   focused child in view and draws only the children that fit.
// - Tabs: a row of focusable headers and one page per header; focusing a header shows its page.
//   Tabs nest; the screen's prev/next-tab input switches the outermost tabs.
// Focus, input routing, screens and modals live in ui/screen.hpp.

#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/rich_text.hpp"
#include "ui/theme.hpp"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::ui {

enum class Dir { Up, Down, Left, Right };

class Widget {
public:
    explicit Widget(std::string id = {}) : id_(std::move(id)) {}
    virtual ~Widget() = default;
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    const std::string& id() const { return id_; }
    const Rect& rect() const { return rect_; }
    Widget* parent() const { return parent_; }

    bool visible = true;
    bool enabled = true;
    // A fixed size; a zero component is measured.
    glm::ivec2 size{0, 0};
    // Explicit focus neighbours by id, overriding the spatial search (empty: spatial).
    std::array<std::string, 4> neighbours{};

    virtual bool focusable() const { return false; }
    // The size it wants: `size` where set, the content's size elsewhere.
    glm::ivec2 measure(const Theme& theme) const;
    // Places the widget (and its children) in r.
    virtual void layout(const Rect& r, const Theme& theme) {
        rect_ = r;
        (void)theme;
    }
    virtual void draw(DrawList& list, const Theme& theme, const Widget* focus) const;

    // Focus moved by a direction while this widget has it: true if the widget used it (a slider
    // moves its value) instead of moving focus.
    virtual bool navigate(Dir dir) {
        (void)dir;
        return false;
    }
    // Confirm (or a click) on this widget.
    virtual void activate() {}
    // A click at p (UI pixels) inside rect().
    virtual void click(glm::ivec2 p) {
        (void)p;
        activate();
    }
    // Focus arrived on this widget.
    virtual void focused() {}

    // Appends the focusable widgets that can be reached now (visible, enabled, on shown pages).
    virtual void collectFocusable(std::vector<Widget*>& out);
    // The widget with this id in this subtree (shown or not), or null.
    virtual Widget* find(std::string_view id);
    // The deepest visible widget at p, or null.
    virtual Widget* hit(glm::ivec2 p);
    // Makes sure child (a descendant) is shown: switches tabs and scrolls lists.
    virtual void reveal(Widget* child) { (void)child; }

protected:
    virtual glm::ivec2 contentSize(const Theme& theme) const {
        (void)theme;
        return {0, 0};
    }

    std::string id_;
    Rect rect_;
    Widget* parent_ = nullptr;
    friend class Container;
    friend class ScrollView;
    friend class Tabs;
};

enum class Flow { Vertical, Horizontal, Grid };

class Container : public Widget {
public:
    explicit Container(std::string id = {}, Flow kind = Flow::Vertical)
        : Widget(std::move(id)), flow(kind) {}

    Flow flow;
    int columns = 1; // for Flow::Grid
    int gap = -1; // −1: the theme's gap
    int padding = -1; // −1: the theme's padding when there is a background, else 0
    Align align = Align::Start; // across the flow
    std::string background; // a theme slice name; empty: none
    bool stretch = false; // children take the full width across a vertical flow

    template <class T, class... Args>
    T& add(Args&&... args) {
        auto w = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *w;
        w->parent_ = this;
        children_.push_back(std::move(w));
        return ref;
    }
    const std::vector<std::unique_ptr<Widget>>& children() const { return children_; }

    void layout(const Rect& r, const Theme& theme) override;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;
    void collectFocusable(std::vector<Widget*>& out) override;
    Widget* find(std::string_view id) override;
    Widget* hit(glm::ivec2 p) override;
    void reveal(Widget* child) override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;
    int gapOf(const Theme& theme) const { return gap >= 0 ? gap : theme.gap; }
    int paddingOf(const Theme& theme) const {
        return padding >= 0 ? padding : background.empty() ? 0 : theme.padding;
    }

    std::vector<std::unique_ptr<Widget>> children_;
};
using Panel = Container;

class Label : public Widget {
public:
    Label(std::string id, std::string markup) : Widget(std::move(id)) {
        setText(std::move(markup));
    }
    void setText(std::string markup);
    const std::string& text() const { return markup_; }
    std::string colour = "text"; // a theme colour name
    Anchor align = Anchor::Left;
    int wrapWidth = 0; // wrap at spaces to this many pixels; 0: one line
    std::size_t reveal = SIZE_MAX; // draw only the first characters (a typewriter)
    float waveSeconds = 0.0f; // the time [wave] text bobs at

    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;

    std::string markup_;
    RichText rich_;
};

class ImageBox : public Widget {
public:
    ImageBox(std::string id, Icon image) : Widget(std::move(id)), icon(image) {}
    Icon icon;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;

protected:
    glm::ivec2 contentSize(const Theme&) const override { return {icon.src.z, icon.src.w}; }
};

class Button : public Widget {
public:
    Button(std::string id, std::string label, std::function<void()> click = {})
        : Widget(std::move(id)), text(std::move(label)), onClick(std::move(click)) {}
    std::string text;
    std::function<void()> onClick;

    bool focusable() const override { return true; }
    void activate() override {
        if (onClick) onClick();
    }
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;
};

class Toggle : public Button {
public:
    Toggle(std::string id, std::string label, bool initial = false,
           std::function<void(bool)> change = {})
        : Button(std::move(id), std::move(label)), value(initial), onChange(std::move(change)) {}
    bool value;
    std::function<void(bool)> onChange;

    void activate() override;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;
};

class Slider : public Button {
public:
    Slider(std::string id, std::string label, float initial, float lo = 0.0f, float hi = 1.0f,
           float increment = 0.1f, std::function<void(float)> change = {})
        : Button(std::move(id), std::move(label)),
          value(initial),
          min(lo),
          max(hi),
          step(increment),
          onChange(std::move(change)) {}
    float value, min, max, step;
    int trackWidth = 40;
    std::function<void(float)> onChange;

    bool navigate(Dir dir) override;
    void activate() override {}
    void click(glm::ivec2 p) override;
    void set(float v);
    Rect track() const;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;
};

class ScrollView : public Container {
public:
    explicit ScrollView(std::string id = {}) : Container(std::move(id), Flow::Vertical) {}
    int scroll = 0; // pixels the content is moved up

    void layout(const Rect& r, const Theme& theme) override;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;
    void collectFocusable(std::vector<Widget*>& out) override;
    Widget* hit(glm::ivec2 p) override;
    void reveal(Widget* child) override;
    int contentHeight() const { return contentHeight_; }

private:
    bool shows(const Widget& child) const;
    int contentHeight_ = 0;
    Rect viewport_;
    const Theme* theme_ = nullptr;
};

class Tabs : public Widget {
public:
    explicit Tabs(std::string id = {}) : Widget(std::move(id)) {}

    // Adds a page with a header; returns the page to fill.
    Container& addPage(std::string title, Flow flow = Flow::Vertical);
    std::size_t pageCount() const { return pages_.size(); }
    Container& page(std::size_t i) { return *pages_[i]; }
    Widget& header(std::size_t i) { return *headers_[i]; }
    std::size_t active() const { return active_; }
    void select(std::size_t i);
    // The next or previous page, wrapping.
    void cycle(int delta);

    void layout(const Rect& r, const Theme& theme) override;
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override;
    void collectFocusable(std::vector<Widget*>& out) override;
    Widget* find(std::string_view id) override;
    Widget* hit(glm::ivec2 p) override;
    void reveal(Widget* child) override;

protected:
    glm::ivec2 contentSize(const Theme& theme) const override;

private:
    class Header;
    std::vector<std::unique_ptr<Widget>> headers_;
    std::vector<std::unique_ptr<Container>> pages_;
    std::size_t active_ = 0;
};

} // namespace obskur::ui
