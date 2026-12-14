#pragma once

#include <format>
#include <string>
#include <string_view>

// Assertions (ARCHITECTURE.md §6.4 core).
//
//   OBSKUR_ASSERT(cond)                  checked in Debug and development (editor) builds only
//   OBSKUR_ASSERT(cond, "fmt {}", args)  the same with a std::format message
//   OBSKUR_VERIFY(cond, ...)             always checked, also in shipping builds
//
// A failed check calls the assert handler. The default handler logs the condition, file, line
// and message, then aborts. Tests install their own handler to observe failures.
//
// OBSKUR_ASSERTS is 1 when OBSKUR_ASSERT is checked. Builds can force it with
// -DOBSKUR_ASSERTS=0 or 1.
#ifndef OBSKUR_ASSERTS
#if !defined(NDEBUG) || (defined(OBSKUR_EDITOR) && OBSKUR_EDITOR)
#define OBSKUR_ASSERTS 1
#else
#define OBSKUR_ASSERTS 0
#endif
#endif

namespace obskur {

struct AssertInfo {
    std::string_view condition; // the source text of the failed condition
    std::string_view file;
    int line = 0;
    std::string_view message; // empty without a message
};

using AssertHandler = void (*)(const AssertInfo&);

// Installs a handler and returns the previous one. nullptr restores the default handler.
AssertHandler setAssertHandler(AssertHandler handler);

namespace detail {

[[nodiscard]] inline std::string assertMessage() {
    return {};
}

template <class... Args>
[[nodiscard]] std::string assertMessage(std::format_string<Args...> fmt, Args&&... args) {
    return std::format(fmt, std::forward<Args>(args)...);
}

void assertFailed(const char* condition, const char* file, int line, const std::string& message);

} // namespace detail

} // namespace obskur

#define OBSKUR_VERIFY(cond, ...)                                                                   \
    ((cond) ? static_cast<void>(0)                                                                 \
            : ::obskur::detail::assertFailed(#cond, __FILE__, __LINE__,                            \
                                             ::obskur::detail::assertMessage(__VA_ARGS__)))

#if OBSKUR_ASSERTS
#define OBSKUR_ASSERT(cond, ...) OBSKUR_VERIFY(cond, __VA_ARGS__)
#else
// Not evaluated, but still compiled, so the condition cannot rot.
#define OBSKUR_ASSERT(cond, ...) static_cast<void>(sizeof(!(cond)))
#endif
