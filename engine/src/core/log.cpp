#include "core/log.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <deque>
#include <mutex>

namespace obskur::log {
namespace {

struct History {
    std::mutex mutex;
    std::deque<Entry> entries;
    std::uint64_t seq = 0;
};
History& state() {
    static History h;
    return h;
}

char lower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

} // namespace

std::vector<Entry> history(std::uint64_t after) {
    History& h = state();
    const std::lock_guard lock(h.mutex);
    std::vector<Entry> out;
    for (const Entry& e : h.entries) {
        if (e.seq > after) out.push_back(e);
    }
    return out;
}

std::uint64_t lastSeq() {
    History& h = state();
    const std::lock_guard lock(h.mutex);
    return h.seq;
}

void clearHistory() {
    History& h = state();
    const std::lock_guard lock(h.mutex);
    h.entries.clear();
}

bool Filter::matches(const Entry& e) const {
    const bool level = (e.level == Level::Info && info) || (e.level == Level::Warn && warn) ||
                       (e.level == Level::Error && error);
    if (!level) return false;
    if (text.empty()) return true;
    const auto it = std::search(e.text.begin(), e.text.end(), text.begin(), text.end(),
                                [](char a, char b) { return lower(a) == lower(b); });
    return it != e.text.end();
}

void write(Level level, std::string_view message) {
    {
        History& h = state();
        const std::lock_guard lock(h.mutex);
        h.entries.push_back({.level = level, .seq = ++h.seq, .text = std::string(message)});
        while (h.entries.size() > kHistory) h.entries.pop_front();
    }
    const char* tag = "info";
    std::FILE* out = stdout;
    switch (level) {
    case Level::Info:
        break;
    case Level::Warn:
        tag = "warn";
        out = stderr;
        break;
    case Level::Error:
        tag = "error";
        out = stderr;
        break;
    }
    std::fprintf(out, "[obskur:%s] %.*s\n", tag, static_cast<int>(message.size()), message.data());
    std::fflush(out);
}

} // namespace obskur::log
