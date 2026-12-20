#include "ui/widgets.hpp"

#include "sim/data/strings.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>

namespace obskur::ui {
namespace {

IconSet iconSet(const Theme& theme) {
    IconSet icons;
    for (const auto& [name, icon] : theme.icons) icons[name] = {icon.texture, icon.src};
    return icons;
}

// Text written @key shows the key's text in the current locale (M11.4); it is looked up on
// every layout, so a locale switch shows at the next frame.
RichLayout richLayout(const Theme& theme, std::string_view markup, Colour colour, glm::ivec2 pos,
                      int maxWidth = 0) {
    return layoutRichText(theme.font, iconSet(theme), parseRichText(localise(markup), colour), pos,
                          maxWidth);
}

glm::ivec2 textSize(const Theme& theme, std::string_view markup) {
    if (!theme.font) return {0, 0};
    return richLayout(theme, markup, kWhite, {0, 0}).size;
}

void drawText(DrawList& list, const Theme& theme, std::string_view markup, Colour colour,
              glm::ivec2 pos) {
    if (!theme.font) return;
    drawRichText(list, richLayout(theme, markup, colour, pos));
}

// The text colour of a focusable widget in its state.
Colour stateColour(const Theme& theme, const Widget& w, bool focused) {
    if (!w.enabled) return theme.colour("textDisabled", {128, 120, 112, 255});
    if (focused) return theme.colour("textFocused", kWhite);
    return theme.colour("text", {220, 212, 196, 255});
}

// The button background for a state: the slice if the theme has one, else flat colours.
void drawButtonBack(DrawList& list, const Theme& theme, const Widget& w, bool focused) {
    if (!w.enabled) {
        theme.drawSlice(list, theme.slice("button.disabled") ? "button.disabled" : "button",
                        w.rect(), theme.colour("buttonDisabled", {40, 36, 48, 255}));
    } else if (focused) {
        theme.drawSlice(list, "button.focused", w.rect(),
                        theme.colour("buttonFocused", {96, 72, 120, 255}));
    } else {
        theme.drawSlice(list, "button", w.rect(), theme.colour("button", {56, 46, 72, 255}));
    }
}

// The direct child of ancestor on the path to w, or null.
Widget* childOn(Widget* ancestor, Widget* w) {
    for (; w != nullptr; w = w->parent()) {
        if (w->parent() == ancestor) return w;
    }
    return nullptr;
}

} // namespace

glm::ivec2 Widget::measure(const Theme& theme) const {
    const glm::ivec2 content = contentSize(theme);
    return {size.x > 0 ? size.x : content.x, size.y > 0 ? size.y : content.y};
}

void Widget::draw(DrawList&, const Theme&, const Widget*) const {}

void Widget::collectFocusable(std::vector<Widget*>& out) {
    if (visible && enabled && focusable()) out.push_back(this);
}

Widget* Widget::find(std::string_view id) {
    return id_ == id ? this : nullptr;
}

Widget* Widget::hit(glm::ivec2 p) {
    return visible && rect_.contains(p) ? this : nullptr;
}

// ---- Container ----------------------------------------------------------------------------

glm::ivec2 Container::contentSize(const Theme& theme) const {
    const int g = gapOf(theme);
    glm::ivec2 total{0, 0};
    glm::ivec2 cell{0, 0};
    int count = 0;
    for (const auto& c : children_) {
        if (!c->visible) continue;
        const glm::ivec2 s = c->measure(theme);
        cell = glm::max(cell, s);
        if (flow == Flow::Vertical) {
            total = {std::max(total.x, s.x), total.y + s.y + (count > 0 ? g : 0)};
        } else if (flow == Flow::Horizontal) {
            total = {total.x + s.x + (count > 0 ? g : 0), std::max(total.y, s.y)};
        }
        ++count;
    }
    if (flow == Flow::Grid && count > 0) {
        const int cols = std::max(1, std::min(columns, count));
        const int rows = (count + std::max(1, columns) - 1) / std::max(1, columns);
        total = {cols * cell.x + (cols - 1) * g, rows * cell.y + (rows - 1) * g};
    }
    return total + 2 * paddingOf(theme);
}

void Container::layout(const Rect& r, const Theme& theme) {
    rect_ = r;
    const Rect inner = inset(r, Margin::all(paddingOf(theme)));
    const int g = gapOf(theme);
    if (flow == Flow::Grid) {
        glm::ivec2 cell{0, 0};
        for (const auto& c : children_) {
            if (c->visible) cell = glm::max(cell, c->measure(theme));
        }
        const int cols = std::max(1, columns);
        int i = 0;
        for (const auto& c : children_) {
            if (!c->visible) continue;
            const glm::ivec2 at{i % cols, i / cols};
            c->layout({.pos = inner.pos + at * (cell + g), .size = cell}, theme);
            ++i;
        }
        return;
    }
    Stack stack(inner, flow == Flow::Vertical ? Axis::Vertical : Axis::Horizontal, g, align);
    for (const auto& c : children_) {
        if (!c->visible) continue;
        glm::ivec2 s = c->measure(theme);
        if (stretch && flow == Flow::Vertical) s.x = inner.size.x;
        if (stretch && flow == Flow::Horizontal) s.y = inner.size.y;
        c->layout(stack.next(s), theme);
    }
}

void Container::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    if (!visible) return;
    if (!background.empty()) {
        theme.drawSlice(list, background, rect_, theme.colour(background, {24, 20, 34, 235}));
    }
    for (const auto& c : children_) {
        if (c->visible) c->draw(list, theme, focus);
    }
}

void Container::collectFocusable(std::vector<Widget*>& out) {
    if (!visible || !enabled) return;
    for (const auto& c : children_) c->collectFocusable(out);
}

Widget* Container::find(std::string_view id) {
    if (id_ == id) return this;
    for (const auto& c : children_) {
        if (Widget* w = c->find(id)) return w;
    }
    return nullptr;
}

Widget* Container::hit(glm::ivec2 p) {
    if (!visible || !rect_.contains(p)) return nullptr;
    for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
        if (Widget* w = (*it)->hit(p)) return w;
    }
    return this;
}

void Container::reveal(Widget*) {}

// ---- Label and image ----------------------------------------------------------------------

void Label::setText(std::string markup) {
    markup_ = std::move(markup);
}

glm::ivec2 Label::contentSize(const Theme& theme) const {
    if (!theme.font) return {0, 0};
    const glm::ivec2 s = richLayout(theme, markup_, kWhite, {0, 0}, wrapWidth).size;
    return wrapWidth > 0 ? glm::ivec2{wrapWidth, s.y} : s;
}

void Label::draw(DrawList& list, const Theme& theme, const Widget*) const {
    if (!theme.font) return;
    const Colour c = theme.colour(colour, {220, 212, 196, 255});
    const glm::ivec2 s = richLayout(theme, markup_, c, {0, 0}, wrapWidth).size;
    const glm::ivec2 pos = anchored(rect_, s, align).pos;
    drawRichText(list, richLayout(theme, markup_, c, pos, wrapWidth), reveal, waveSeconds);
}

void ImageBox::draw(DrawList& list, const Theme&, const Widget*) const {
    list.image(icon.texture, icon.src, anchored(rect_, {icon.src.z, icon.src.w}, Anchor::Centre));
}

// ---- Buttons ------------------------------------------------------------------------------

glm::ivec2 Button::contentSize(const Theme& theme) const {
    const glm::ivec2 t = textSize(theme, text);
    return {t.x + 2 * theme.padding, t.y + theme.padding};
}

void Button::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    const bool f = focus == this;
    drawButtonBack(list, theme, *this, f);
    const glm::ivec2 t = textSize(theme, text);
    drawText(list, theme, text, stateColour(theme, *this, f),
             anchored(rect_, t, Anchor::Centre, {.top = 1}).pos);
}

namespace {
glm::ivec2 checkSize(const Theme& theme) {
    if (const ThemeIcon* i = theme.icon("check.on")) return {i->src.z, i->src.w};
    return {7, 7};
}
} // namespace

glm::ivec2 Toggle::contentSize(const Theme& theme) const {
    const glm::ivec2 t = textSize(theme, text);
    const glm::ivec2 box = checkSize(theme);
    return {t.x + theme.gap * 3 + box.x + 2 * theme.padding, std::max(t.y, box.y) + theme.padding};
}

void Toggle::activate() {
    value = !value;
    if (onChange) onChange(value);
}

void Toggle::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    const bool f = focus == this;
    drawButtonBack(list, theme, *this, f);
    const Rect inner = inset(rect_, Margin::symmetric(theme.padding, 0));
    const glm::ivec2 t = textSize(theme, text);
    drawText(list, theme, text, stateColour(theme, *this, f),
             anchored(inner, t, Anchor::Left, {.top = 1}).pos);
    const glm::ivec2 box = checkSize(theme);
    const Rect b = anchored(inner, box, Anchor::Right);
    if (const ThemeIcon* i = theme.icon(value ? "check.on" : "check.off");
        i && !theme.highContrast) {
        list.icon(i->texture, i->src, b.pos);
        return;
    }
    list.frame(b, stateColour(theme, *this, f));
    if (value) list.rect(inset(b, Margin::all(2)), theme.colour("accent", {214, 182, 120, 255}));
}

glm::ivec2 Slider::contentSize(const Theme& theme) const {
    const glm::ivec2 t = textSize(theme, text);
    return {t.x + theme.gap * 3 + trackWidth + 2 * theme.padding, t.y + theme.padding};
}

Rect Slider::track() const {
    // The track's whole width is the value range; the theme's padding is not known here, so
    // the track keeps 4 pixels from the right edge.
    const Rect inner = inset(rect_, Margin::symmetric(4, 0));
    return anchored(inner, {trackWidth, 3}, Anchor::Right);
}

void Slider::set(float v) {
    float snapped = std::clamp(v, min, max);
    if (step > 0.0f) snapped = min + std::round((snapped - min) / step) * step;
    snapped = std::clamp(snapped, min, max);
    if (snapped == value) return;
    value = snapped;
    if (onChange) onChange(value);
}

bool Slider::navigate(Dir dir) {
    if (dir == Dir::Left) {
        set(value - step);
        return true;
    }
    if (dir == Dir::Right) {
        set(value + step);
        return true;
    }
    return false;
}

void Slider::click(glm::ivec2 p) {
    const Rect t = track();
    if (t.size.x <= 1) return;
    const float f = float(std::clamp(p.x - t.pos.x, 0, t.size.x - 1)) / float(t.size.x - 1);
    set(min + f * (max - min));
}

void Slider::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    const bool f = focus == this;
    drawButtonBack(list, theme, *this, f);
    const Rect inner = inset(rect_, Margin::symmetric(theme.padding, 0));
    const glm::ivec2 t = textSize(theme, text);
    drawText(list, theme, text, stateColour(theme, *this, f),
             anchored(inner, t, Anchor::Left, {.top = 1}).pos);
    const Rect tr = track();
    const float frac = max > min ? (value - min) / (max - min) : 0.0f;
    theme.drawSlice(list, "track", tr, theme.colour("track", {20, 16, 28, 255}));
    const Rect fill = DrawList::barFill(tr, frac, BarFill::LeftToRight);
    if (fill.size.x > 0)
        theme.drawSlice(list, "fill", fill, theme.colour("accent", {214, 182, 120, 255}));
    const int x = tr.pos.x + static_cast<int>(std::lround(frac * float(tr.size.x - 1)));
    const char* knob = f && theme.icon("knob.focused") ? "knob.focused" : "knob";
    if (const ThemeIcon* i = theme.icon(knob); i && !theme.highContrast) {
        list.icon(i->texture, i->src, {x - i->src.z / 2, tr.pos.y + 1 - i->src.w / 2});
    } else {
        list.rect({.pos = {x - 1, tr.pos.y - 2}, .size = {3, 7}}, stateColour(theme, *this, f));
    }
}

// ---- ScrollView ---------------------------------------------------------------------------

void ScrollView::layout(const Rect& r, const Theme& theme) {
    rect_ = r;
    theme_ = &theme;
    viewport_ = inset(r, Margin::all(paddingOf(theme)));
    const int g = gapOf(theme);
    contentHeight_ = 0;
    int count = 0;
    for (const auto& c : children_) {
        if (!c->visible) continue;
        contentHeight_ += c->measure(theme).y + (count++ > 0 ? g : 0);
    }
    scroll = std::clamp(scroll, 0, std::max(0, contentHeight_ - viewport_.size.y));
    // Leave 2 pixels for the scroll bar when the content overflows.
    const int barSpace = contentHeight_ > viewport_.size.y ? 3 : 0;
    int y = viewport_.pos.y - scroll;
    for (const auto& c : children_) {
        if (!c->visible) continue;
        const glm::ivec2 s = c->measure(theme);
        c->layout({.pos = {viewport_.pos.x, y}, .size = {viewport_.size.x - barSpace, s.y}}, theme);
        y += s.y + g;
    }
}

bool ScrollView::shows(const Widget& c) const {
    return c.rect().pos.y >= viewport_.pos.y && c.rect().bottom() <= viewport_.bottom();
}

void ScrollView::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    if (!visible) return;
    if (!background.empty()) {
        theme.drawSlice(list, background, rect_, theme.colour(background, {24, 20, 34, 235}));
    }
    for (const auto& c : children_) {
        if (c->visible && shows(*c)) c->draw(list, theme, focus);
    }
    if (contentHeight_ > viewport_.size.y && viewport_.size.y > 0) {
        const Rect bar{.pos = {viewport_.right() - 1, viewport_.pos.y},
                       .size = {1, viewport_.size.y}};
        list.rect(bar, theme.colour("track", {20, 16, 28, 255}));
        const int thumb = std::max(3, viewport_.size.y * viewport_.size.y / contentHeight_);
        const int travel = viewport_.size.y - thumb;
        const int range = contentHeight_ - viewport_.size.y;
        const int at = range > 0 ? travel * scroll / range : 0;
        list.rect({.pos = {bar.pos.x, bar.pos.y + at}, .size = {1, thumb}},
                  theme.colour("accent", {214, 182, 120, 255}));
    }
}

void ScrollView::collectFocusable(std::vector<Widget*>& out) {
    // Every item, shown or not: moving focus past the edge scrolls (reveal).
    Container::collectFocusable(out);
}

Widget* ScrollView::hit(glm::ivec2 p) {
    if (!visible || !rect_.contains(p)) return nullptr;
    for (const auto& c : children_) {
        if (c->visible && shows(*c)) {
            if (Widget* w = c->hit(p)) return w;
        }
    }
    return this;
}

void ScrollView::reveal(Widget* target) {
    const Widget* c = childOn(this, target);
    if (c == nullptr) return;
    if (c->rect().pos.y < viewport_.pos.y) scroll -= viewport_.pos.y - c->rect().pos.y;
    if (c->rect().bottom() > viewport_.bottom()) scroll += c->rect().bottom() - viewport_.bottom();
    if (theme_ != nullptr) layout(rect_, *theme_);
}

// ---- Tabs ---------------------------------------------------------------------------------

class Tabs::Header : public Widget {
public:
    Header(Tabs& tabs, std::size_t index, std::string title)
        : Widget(tabs.id() + ".tab" + std::to_string(index)),
          tabs_(tabs),
          index_(index),
          title_(std::move(title)) {}
    bool focusable() const override { return true; }
    void focused() override { tabs_.select(index_); }
    void activate() override { tabs_.select(index_); }
    void draw(DrawList& list, const Theme& theme, const Widget* focus) const override {
        const bool f = focus == this;
        const bool active = tabs_.active() == index_;
        const char* slice = f ? "tab.focused" : active ? "tab.active" : "tab";
        const Colour fallback = f        ? theme.colour("buttonFocused", {96, 72, 120, 255})
                                : active ? theme.colour("tabActive", {72, 58, 92, 255})
                                         : theme.colour("button", {56, 46, 72, 255});
        theme.drawSlice(
            list,
            (theme.highContrast || theme.slice(slice)) ? slice : (active ? "tab.active" : "tab"),
            rect_, fallback);
        const glm::ivec2 t = textSize(theme, title_);
        drawText(list, theme, title_, stateColour(theme, *this, f || active),
                 anchored(rect_, t, Anchor::Centre, {.top = 1}).pos);
    }

protected:
    glm::ivec2 contentSize(const Theme& theme) const override {
        const glm::ivec2 t = textSize(theme, title_);
        return {t.x + 2 * theme.padding, t.y + theme.padding};
    }

private:
    Tabs& tabs_;
    std::size_t index_;
    std::string title_;
};

Container& Tabs::addPage(std::string title, Flow flow) {
    auto header = std::make_unique<Header>(*this, headers_.size(), std::move(title));
    header->parent_ = this;
    headers_.push_back(std::move(header));
    auto page = std::make_unique<Container>(id_ + ".page" + std::to_string(pages_.size()), flow);
    page->parent_ = this;
    pages_.push_back(std::move(page));
    return *pages_.back();
}

void Tabs::select(std::size_t i) {
    if (i < pages_.size()) active_ = i;
}

void Tabs::cycle(int delta) {
    if (pages_.empty()) return;
    const auto n = static_cast<int>(pages_.size());
    select(static_cast<std::size_t>(((static_cast<int>(active_) + delta) % n + n) % n));
}

glm::ivec2 Tabs::contentSize(const Theme& theme) const {
    glm::ivec2 row{0, 0};
    for (std::size_t i = 0; i < headers_.size(); ++i) {
        const glm::ivec2 s = headers_[i]->measure(theme);
        row = {row.x + s.x + (i > 0 ? 1 : 0), std::max(row.y, s.y)};
    }
    glm::ivec2 page{0, 0};
    for (const auto& p : pages_) page = glm::max(page, p->measure(theme));
    return {std::max(row.x, page.x), row.y + theme.gap + page.y};
}

void Tabs::layout(const Rect& r, const Theme& theme) {
    rect_ = r;
    int x = r.pos.x;
    int rowHeight = 0;
    for (const auto& h : headers_) rowHeight = std::max(rowHeight, h->measure(theme).y);
    for (const auto& h : headers_) {
        const glm::ivec2 s = h->measure(theme);
        h->layout({.pos = {x, r.pos.y}, .size = {s.x, rowHeight}}, theme);
        x += s.x + 1;
    }
    const int top = rowHeight + theme.gap;
    const Rect area{.pos = {r.pos.x, r.pos.y + top},
                    .size = {r.size.x, std::max(0, r.size.y - top)}};
    for (const auto& p : pages_) p->layout(area, theme);
}

void Tabs::draw(DrawList& list, const Theme& theme, const Widget* focus) const {
    if (!visible) return;
    for (const auto& h : headers_) h->draw(list, theme, focus);
    if (active_ < pages_.size()) pages_[active_]->draw(list, theme, focus);
}

void Tabs::collectFocusable(std::vector<Widget*>& out) {
    if (!visible || !enabled) return;
    for (const auto& h : headers_) h->collectFocusable(out);
    if (active_ < pages_.size()) pages_[active_]->collectFocusable(out);
}

Widget* Tabs::find(std::string_view id) {
    if (id_ == id) return this;
    for (const auto& h : headers_) {
        if (Widget* w = h->find(id)) return w;
    }
    for (const auto& p : pages_) {
        if (Widget* w = p->find(id)) return w;
    }
    return nullptr;
}

Widget* Tabs::hit(glm::ivec2 p) {
    if (!visible || !rect_.contains(p)) return nullptr;
    for (const auto& h : headers_) {
        if (Widget* w = h->hit(p)) return w;
    }
    if (active_ < pages_.size()) {
        if (Widget* w = pages_[active_]->hit(p)) return w;
    }
    return this;
}

void Tabs::reveal(Widget* target) {
    const Widget* c = childOn(this, target);
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        if (pages_[i].get() == c) select(i);
    }
}

} // namespace obskur::ui
