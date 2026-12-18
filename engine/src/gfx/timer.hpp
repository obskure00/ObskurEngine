#pragma once

// GPU timings with GL_TIME_ELAPSED queries (ARCHITECTURE.md §9.12, §17 Render; roadmap M5.8).
// A GpuTimers set times up to `slots` named regions per frame. Queries are kept for three
// frames, and a result is read only once the GPU has it, so reading never stalls: the times
// shown lag the frame by one or two.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::gfx {

class GpuTimers {
public:
    GpuTimers() = default;
    explicit GpuTimers(std::size_t slots);
    ~GpuTimers();
    GpuTimers(GpuTimers&& other) noexcept;
    GpuTimers& operator=(GpuTimers&& other) noexcept;
    GpuTimers(const GpuTimers&) = delete;
    GpuTimers& operator=(const GpuTimers&) = delete;

    std::size_t slots() const { return slots_; }

    // Starts a frame: collects the results of earlier frames that are ready.
    void beginFrame();
    // Times the GL commands between begin(slot) and end(). One region at a time.
    void begin(std::size_t slot);
    void end();

    // The latest time measured for a slot, in milliseconds; negative before the first.
    double milliseconds(std::size_t slot) const;
    // Blocking read for a controlled capture. Never reuse a previous sample.
    std::vector<double> finishFrame();

private:
    void release();

    static constexpr std::size_t kFrames = 3;
    std::size_t slots_ = 0;
    std::size_t frame_ = 0;
    std::vector<std::uint32_t> queries_; // kFrames × slots_
    std::vector<bool> pending_;          // issued, result not read yet
    std::vector<double> ms_;
    bool active_ = false;
};

} // namespace obskur::gfx
