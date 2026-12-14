#pragma once

// GL debug output through KHR_debug (ARCHITECTURE.md §6.4, §9.1): a message callback that logs
// what the driver reports, object labels and debug groups for RenderDoc and apitrace.
//
// Development-only (§9.1): compiled in when OBSKUR_GL_DEBUG is 1 (builds with the editor, and
// Debug builds), and switched on at runtime only when the context exposes KHR_debug. macOS
// (GL 4.1, no debug output) skips it; every function here is then a no-op.

#include "gfx/handle.hpp"

#include <cstdint>
#include <string>
#include <string_view>

#ifndef OBSKUR_GL_DEBUG
#define OBSKUR_GL_DEBUG 0
#endif

namespace obskur::gfx {

// Whether this build asks for a debug context and installs the callback.
inline constexpr bool kGlDebugBuild = OBSKUR_GL_DEBUG != 0;

// What the debug callback has received since the last reset. Notifications are not counted.
struct DebugCounters {
    std::uint64_t errors = 0;   // GL_DEBUG_TYPE_ERROR
    std::uint64_t warnings = 0; // every other type at medium or high severity
    std::uint64_t messages = 0; // everything counted, errors and warnings included
};

// True once gfx::init has installed the callback on the current context.
bool debugOutputEnabled();

DebugCounters debugCounters();
void resetDebugCounters();

// Names a GL object in debugger captures and in debug messages. No-op without debug output.
void setObjectLabel(ObjectKind kind, std::uint32_t id, std::string_view label);
// The label set on an object; empty without debug output.
std::string objectLabel(ObjectKind kind, std::uint32_t id);

// Sends an application message through the debug output, as the driver would (tests, markers).
// It reaches the callback like any other message.
void insertDebugMessage(std::string_view text, bool asError);

// A named, nested region in debugger captures (glPushDebugGroup / glPopDebugGroup).
class DebugGroup {
public:
    explicit DebugGroup(std::string_view name);
    ~DebugGroup();

    DebugGroup(const DebugGroup&) = delete;
    DebugGroup& operator=(const DebugGroup&) = delete;

private:
    bool pushed_ = false;
};

namespace detail {
// Installs the callback if this build and the current context support it. Called by init.
void initDebugOutput();
} // namespace detail

} // namespace obskur::gfx
