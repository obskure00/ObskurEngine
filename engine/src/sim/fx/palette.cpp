#include "sim/fx/palette.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace obskur::fx {

namespace {
// Revisions are unique across every table set, so a renderer that switches scenes notices.
std::uint64_t nextRevision() {
    static std::atomic<std::uint64_t> counter{0};
    return ++counter;
}
} // namespace

void PaletteTables::setCycle(std::size_t index, PaletteCycle cycle) {
    if (index == 0 || index > kMaxCycleTables) return;
    if (cycle.keys.size() > kMaxPaletteKeys) cycle.keys.resize(kMaxPaletteKeys);
    if (cycles_.size() < index) cycles_.resize(index);
    cycles_[index - 1] = std::move(cycle);
    revision_ = nextRevision();
}

void PaletteTables::setSwap(std::size_t index, PaletteSwap swap) {
    if (index == 0 || index > kMaxSwapTables) return;
    if (swap.pairs.size() > kMaxPaletteKeys) swap.pairs.resize(kMaxPaletteKeys);
    if (swaps_.size() < index) swaps_.resize(index);
    swaps_[index - 1] = std::move(swap);
    revision_ = nextRevision();
}

const PaletteCycle* PaletteTables::cycle(std::size_t index) const {
    return index >= 1 && index <= cycles_.size() ? &cycles_[index - 1] : nullptr;
}

const PaletteSwap* PaletteTables::swap(std::size_t index) const {
    return index >= 1 && index <= swaps_.size() ? &swaps_[index - 1] : nullptr;
}

int cycleStep(const PaletteCycle& cycle, double seconds) {
    const auto n = static_cast<long long>(std::min(cycle.keys.size(), kMaxPaletteKeys));
    if (n == 0 || cycle.stepSeconds <= 0.0f || seconds <= 0.0) return 0;
    const auto steps = static_cast<long long>(std::floor(seconds / double(cycle.stepSeconds)));
    return static_cast<int>(steps % n);
}

glm::u8vec3 applyPalette(glm::u8vec3 colour, const PaletteCycle* cycle, int step,
                         const PaletteSwap* swap) {
    if (cycle != nullptr) {
        const std::size_t n = std::min(cycle->keys.size(), kMaxPaletteKeys);
        for (std::size_t i = 0; i < n; ++i) {
            if (cycle->keys[i] == colour) {
                colour = cycle->keys[(i + static_cast<std::size_t>(std::max(step, 0))) % n];
                break;
            }
        }
    }
    if (swap != nullptr) {
        const std::size_t n = std::min(swap->pairs.size(), kMaxPaletteKeys);
        for (std::size_t i = 0; i < n; ++i) {
            if (swap->pairs[i].first == colour) return swap->pairs[i].second;
        }
    }
    return colour;
}

} // namespace obskur::fx
