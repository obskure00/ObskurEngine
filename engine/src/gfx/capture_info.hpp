#pragma once

#include <string>

namespace obskur::gfx {
struct CaptureInfo {
    std::string renderer, vendor, version;
    int timerBits = 0;
};
// Requires the active engine GL context.
CaptureInfo captureInfo();
} // namespace obskur::gfx
