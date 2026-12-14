#include "core/assert.hpp"

#include "core/log.hpp"

#include <atomic>
#include <cstdlib>

namespace obskur {

namespace {

void defaultHandler(const AssertInfo& info) {
    if (info.message.empty()) {
        log::error("assertion failed: {} ({}:{})", info.condition, info.file, info.line);
    } else {
        log::error("assertion failed: {} ({}:{}): {}", info.condition, info.file, info.line,
                   info.message);
    }
    std::abort();
}

std::atomic<AssertHandler> gHandler{&defaultHandler};

} // namespace

AssertHandler setAssertHandler(AssertHandler handler) {
    return gHandler.exchange(handler != nullptr ? handler : &defaultHandler);
}

namespace detail {

void assertFailed(const char* condition, const char* file, int line, const std::string& message) {
    const AssertInfo info{condition, file, line, message};
    gHandler.load()(info);
}

} // namespace detail

} // namespace obskur
