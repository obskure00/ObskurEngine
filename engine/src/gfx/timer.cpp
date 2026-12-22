#include "gfx/timer.hpp"
#include "core/profile.hpp"

#include "gfx/gl.hpp"

#include <utility>

namespace obskur::gfx {

GpuTimers::GpuTimers(std::size_t slots)
    : slots_(slots),
      queries_(kFrames * slots, 0),
      pending_(kFrames * slots, false),
      ms_(slots, -1.0) {
    if (!queries_.empty()) {
        glGenQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
    }
}

GpuTimers::~GpuTimers() {
    release();
}

GpuTimers::GpuTimers(GpuTimers&& other) noexcept {
    *this = std::move(other);
}

GpuTimers& GpuTimers::operator=(GpuTimers&& other) noexcept {
    if (this != &other) {
        release();
        slots_ = std::exchange(other.slots_, 0);
        frame_ = std::exchange(other.frame_, 0);
        queries_ = std::move(other.queries_);
        pending_ = std::move(other.pending_);
        ms_ = std::move(other.ms_);
        active_ = std::exchange(other.active_, false);
        other.queries_.clear();
        other.pending_.clear();
        other.ms_.clear();
    }
    return *this;
}

void GpuTimers::release() {
    if (active_) glEndQuery(GL_TIME_ELAPSED);
    active_ = false;
    if (!queries_.empty()) {
        glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
    }
    queries_.clear();
}

void GpuTimers::beginFrame() {
    if (slots_ == 0) return;
    if (active_) end();
    frame_ = (frame_ + 1) % kFrames;
    // Read every frame's finished queries, oldest first, before this frame reuses its set.
    for (std::size_t k = 0; k < kFrames; ++k) {
        const std::size_t f = (frame_ + k) % kFrames;
        for (std::size_t s = 0; s < slots_; ++s) {
            const std::size_t i = f * slots_ + s;
            if (!pending_[i]) continue;
            GLuint available = 0;
            glGetQueryObjectuiv(queries_[i], GL_QUERY_RESULT_AVAILABLE, &available);
            if (available == 0 && f != frame_) continue;
            // The set about to be reused must be read even if that waits (three frames old).
            OBSKUR_WAIT("Wait for GPU timer", available == 0);
            GLuint64 ns = 0;
            glGetQueryObjectui64v(queries_[i], GL_QUERY_RESULT, &ns);
            ms_[s] = static_cast<double>(ns) * 1e-6;
            pending_[i] = false;
        }
    }
}

void GpuTimers::begin(std::size_t slot) {
    if (slot >= slots_ || active_) return;
    const std::size_t i = frame_ * slots_ + slot;
    glBeginQuery(GL_TIME_ELAPSED, queries_[i]);
    pending_[i] = true;
    active_ = true;
}

void GpuTimers::end() {
    if (!active_) return;
    glEndQuery(GL_TIME_ELAPSED);
    active_ = false;
}

std::vector<double> GpuTimers::finishFrame() {
    if (active_) end();
    std::vector<double> values(slots_, -1.0);
    for (std::size_t slot = 0; slot < slots_; ++slot) {
        const auto i = frame_ * slots_ + slot;
        if (!pending_[i]) continue;
        GLuint64 ns = 0;
        glGetQueryObjectui64v(queries_[i], GL_QUERY_RESULT, &ns);
        values[slot] = ms_[slot] = static_cast<double>(ns) * 1e-6;
        pending_[i] = false;
    }
    return values;
}

double GpuTimers::milliseconds(std::size_t slot) const {
    return slot < ms_.size() ? ms_[slot] : -1.0;
}

} // namespace obskur::gfx
