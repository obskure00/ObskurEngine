#include "gfx/profile.hpp"

#include "core/log.hpp"
#include "core/profile.hpp"

// Tracy disables OpenGL timestamps on Apple. Keep all CPU zones there.
#ifndef __APPLE__
#include "gfx/gl.hpp"
#include <tracy/TracyOpenGL.hpp>

#include <memory>
#endif

namespace obskur::gfx {
#ifndef __APPLE__
namespace {
// One context on the render thread, just like the engine's GL state cache.
// Tracy's stock macro leaves a thread-local pointer alive until process exit.
// Own the storage here so restarting the engine cannot reuse old GL query IDs.
thread_local std::unique_ptr<tracy::GpuCtx> gpu;
thread_local bool checked = false;
} // namespace
#endif

void beginProfileFrame() {
#ifndef __APPLE__
    if (checked || !TracyIsConnected) return;
    checked = true;
    GLint bits = 0;
    glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    if (bits <= 0 || tracy::GetGpuCtxCounter().load() > 255) {
        log::warn("Tracy GPU timestamps unavailable, recording CPU zones only");
        return;
    }
    gpu = std::make_unique<tracy::GpuCtx>();
    tracy::GetGpuCtx().ptr = gpu.get();
#endif
}

void collectProfileFrame() {
#ifndef __APPLE__
    if (gpu) gpu->Collect();
#endif
}

void closeProfileContext() {
#ifndef __APPLE__
    if (gpu) {
        // Drain the final frame only at shutdown. The GL context owns the queries.
        if (TracyIsConnected) {
            glFinish();
            gpu->Collect();
        }
        tracy::GetGpuCtx().ptr = nullptr;
        gpu.reset();
    }
    checked = false;
#endif
}

void tracePass(const char* name, void (*run)(const void*), const void* data) {
    OBSKUR_NAMED_ZONE(cpuPass, name);
#ifndef __APPLE__
    TracyGpuZoneTransient(gpuPass, profile::label(name), gpu != nullptr);
#endif
    run(data);
}
} // namespace obskur::gfx
