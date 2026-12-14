#include "render/output_scale.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::render {
namespace {

// Rounds toward negative infinity, unlike C++'s / which truncates toward zero.
int floorDiv(int a, int b) {
    const int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int ceilDiv(int a, int b) {
    return -floorDiv(-a, b);
}

// Centres a span of `size` in `room`; the odd pixel goes to the far side.
int centre(int room, int size) {
    return floorDiv(room - size, 2);
}

WindowRect centred(glm::ivec2 window, glm::ivec2 size) {
    return {.pos = {centre(window.x, size.x), centre(window.y, size.y)}, .size = size};
}

} // namespace

OutputLayout computeOutputLayout(glm::ivec2 base, glm::ivec2 window, ScaleMode mode) {
    base = glm::clamp(base, glm::ivec2(1), glm::ivec2(kMaxTargetSize));

    OutputLayout layout;
    layout.targetSize = base;
    if (window.x <= 0 || window.y <= 0) return layout; // minimised: nothing is visible

    const int s = std::max(1, std::min(window.x / base.x, window.y / base.y));
    layout.integerScale = s;
    layout.scale = glm::vec2(float(s));

    switch (mode) {
    case ScaleMode::IntegerLetterbox:
        layout.dest = centred(window, base * s);
        break;
    case ScaleMode::IntegerExpand: {
        const glm::ivec2 grown{ceilDiv(window.x, s), ceilDiv(window.y, s)};
        layout.targetSize = glm::clamp(grown, base, glm::ivec2(kMaxTargetSize));
        layout.dest = centred(window, layout.targetSize * s);
        break;
    }
    case ScaleMode::Fit: {
        const double real = std::min(double(window.x) / base.x, double(window.y) / base.y);
        glm::ivec2 size{int(std::lround(base.x * real)), int(std::lround(base.y * real))};
        size = glm::clamp(size, glm::ivec2(1), window);
        layout.dest = centred(window, size);
        layout.scale = glm::vec2(size) / glm::vec2(base);
        layout.integerScale = std::max(1, int(std::floor(real)));
        break;
    }
    }
    return layout;
}

glm::vec2 windowToTarget(const OutputLayout& layout, glm::vec2 windowPos) {
    return (windowPos - glm::vec2(layout.dest.pos)) / layout.scale;
}

std::string_view scaleModeName(ScaleMode mode) {
    switch (mode) {
    case ScaleMode::IntegerLetterbox:
        return "integer-letterbox";
    case ScaleMode::IntegerExpand:
        return "integer-expand";
    case ScaleMode::Fit:
        return "fit";
    }
    return "unknown";
}

std::optional<ScaleMode> parseScaleMode(std::string_view name) {
    for (ScaleMode mode : {ScaleMode::IntegerLetterbox, ScaleMode::IntegerExpand, ScaleMode::Fit}) {
        if (scaleModeName(mode) == name) return mode;
    }
    return std::nullopt;
}

} // namespace obskur::render
