#pragma once

#include "core/log.hpp"
#include "core/profile.hpp"

#include <SDL3/SDL_stdinc.h>
#include <charconv>
#include <chrono>
#include <string_view>
#include <thread>

namespace obskur {

inline bool waitForProfiler() {
    // A short-lived automated route can otherwise finish before the viewer connects.
    if (const char* wait = SDL_getenv("OBSKUR_TRACY_WAIT_MS"); wait && *wait) {
        const std::string_view text(wait);
        int ms = 0;
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, ms);
        if (result.ec != std::errc{} || result.ptr != end || ms < 0 || ms > 30000) {
            log::error("OBSKUR_TRACY_WAIT_MS must be between 0 and 30000");
            return false;
        }
        if (ms > 0) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
            while (!TracyIsConnected) {
                if (std::chrono::steady_clock::now() >= deadline) {
                    log::error("Timed out waiting for a local Tracy connection");
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    }
    return true;
}

} // namespace obskur
