#pragma once

namespace obskur::gfx {

#ifdef OBSKUR_TRACY
void beginProfileFrame();
void collectProfileFrame();
void closeProfileContext();
void tracePass(const char* name, void (*run)(const void*), const void* data);

// Call the pass synchronously without allocating a std::function or exposing GL.
template <class Fn>
void profilePass(const char* name, const Fn& run) {
    tracePass(name, [](const void* p) { (*static_cast<const Fn*>(p))(); }, &run);
}
#else
inline void beginProfileFrame() {}
inline void collectProfileFrame() {}
inline void closeProfileContext() {}
template <class Fn>
void profilePass(const char*, const Fn& run) {
    run();
}
#endif

} // namespace obskur::gfx
