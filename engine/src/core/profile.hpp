#pragma once

// Private to instrumented translation units. Disabled builds never evaluate labels
// or depend on Tracy headers. Use a literal for a fixed site, a transient label
// for registered systems and passes (Tracy copies those names while connected).
#ifdef OBSKUR_TRACY
#include <tracy/Tracy.hpp>

#include <cstring>

namespace obskur::profile {
// Transient Tracy source records have a 16-bit size, including file and function.
// Custom systems and passes can supply arbitrary names.
inline const char* label(const char* name) {
    return std::strlen(name) <= 1024 ? name : "(long name)";
}
} // namespace obskur::profile

#define OBSKUR_ZONE(label) ZoneScopedN(label)
#define OBSKUR_NAMED_ZONE(variable, name)                                                          \
    ZoneTransientN(variable, ::obskur::profile::label(name), true)
#define OBSKUR_WAIT(label, active) ZoneNamedN(waitZone, label, active)
#define OBSKUR_PLOT(label, value) TracyPlot(label, value)
#define OBSKUR_FRAME() FrameMark
#else
#define OBSKUR_ZONE(label)
#define OBSKUR_NAMED_ZONE(variable, label)
#define OBSKUR_WAIT(label, active)
#define OBSKUR_PLOT(label, value)
#define OBSKUR_FRAME()
#endif
