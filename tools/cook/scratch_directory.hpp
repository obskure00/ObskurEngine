#pragma once

#include "core/log.hpp"

#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

namespace obskur::cook {

// Each invocation owns its outputs, even when two projects use the same names.
class ScratchDirectory {
public:
    ScratchDirectory() = default;
    ScratchDirectory(const ScratchDirectory&) = delete;
    ScratchDirectory& operator=(const ScratchDirectory&) = delete;

    ~ScratchDirectory() {
        if (path_.empty()) return;
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
        if (ec) log::warn("cook: cannot clean up {}", path_.string());
    }

    bool create() {
        if (!path_.empty()) return false;
        std::error_code ec;
        auto base = std::filesystem::temp_directory_path(ec);
        if (!ec) base = std::filesystem::absolute(base, ec);
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; !ec && attempt < 64; ++attempt) {
            auto candidate =
                base / ("obskur-check-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            // Only an atomic creation gives us ownership. Never clear a pre-existing directory.
            if (std::filesystem::create_directory(candidate, ec)) {
                path_.swap(candidate);
                return true;
            }
        }
        log::error("cook: cannot create a temporary directory");
        return false;
    }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace obskur::cook
