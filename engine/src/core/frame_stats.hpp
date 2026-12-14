#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace obskur {

// A rolling history of displayed frames: real time per frame and fixed steps per frame. The
// engine records one entry per presented frame; the debug overlay reads it (§17). Plain data in
// core, so it is unit-testable and has no ImGui dependency (§5.2).
class FrameStats {
public:
    // Frames kept for the graphs: four seconds at 60 Hz.
    static constexpr std::size_t kCapacity = 240;
    // Frames averaged for the FPS readout: the most recent second at 60 Hz.
    static constexpr std::size_t kFpsWindow = 60;

    // Adds one frame. Negative or NaN times are stored as 0, negative step counts as 0.
    void record(double frameSeconds, int steps);

    void clear();

    // Frames currently held, at most kCapacity.
    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    // Frames ever recorded, including those that fell out of the history.
    std::uint64_t totalFrames() const { return total_; }

    // Frame i of the history, oldest first (i < size()).
    double frameSeconds(std::size_t i) const { return frames_[index(i)].seconds; }
    int steps(std::size_t i) const { return frames_[index(i)].steps; }

    // The most recent frame, or 0 when empty.
    double lastFrameSeconds() const { return empty() ? 0.0 : frameSeconds(size_ - 1); }
    int lastSteps() const { return empty() ? 0 : steps(size_ - 1); }

    // Frames per second over the last kFpsWindow frames (fewer when fewer are held): frames
    // divided by their total time. 0 when empty or when that time is 0.
    double fps() const;

    // Over the whole history; 0 when empty.
    double averageFrameSeconds() const;
    double maxFrameSeconds() const;
    int maxSteps() const;

private:
    struct Frame {
        double seconds = 0.0;
        int steps = 0;
    };

    std::size_t index(std::size_t i) const { return (head_ + i) % kCapacity; }

    std::array<Frame, kCapacity> frames_{};
    std::size_t head_ = 0; // index of the oldest frame
    std::size_t size_ = 0;
    std::uint64_t total_ = 0;
};

} // namespace obskur
