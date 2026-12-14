#include "core/log.hpp"

#include <cstdio>

namespace obskur::log {

void write(Level level, std::string_view message) {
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
