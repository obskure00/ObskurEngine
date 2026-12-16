#pragma once

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::log {

enum class Level { Info, Warn, Error };

void write(Level level, std::string_view message);

// The log's history (the editor's Console, §17, roadmap M10.1): the last kHistory messages, each
// numbered from 1 in the order written. Thread-safe.
inline constexpr std::size_t kHistory = 2000;
struct Entry {
    Level level = Level::Info;
    std::uint64_t seq = 0;
    std::string text;
};
// The kept messages numbered above `after`, oldest first.
std::vector<Entry> history(std::uint64_t after = 0);
// The number of the last message written (0 before the first).
std::uint64_t lastSeq();
// Forgets the kept messages (the Console's Clear); numbering goes on.
void clearHistory();

// The Console's filter: levels to show and a text that must appear (case-insensitive; empty
// matches everything).
struct Filter {
    bool info = true;
    bool warn = true;
    bool error = true;
    std::string text;
    bool matches(const Entry& e) const;
};

template <class... Args>
void info(std::format_string<Args...> fmt, Args&&... args) {
    write(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) {
    write(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void error(std::format_string<Args...> fmt, Args&&... args) {
    write(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace obskur::log
