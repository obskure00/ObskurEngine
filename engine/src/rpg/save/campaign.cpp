#include "rpg/save/campaign.hpp"

#include "core/hash.hpp"
#include "core/local_file.hpp"
#include "rpg/save/save.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace obskur::rpg {
namespace {
using Json = nlohmann::json;

std::string checksum(const Json& document) {
    const auto text = document.dump();
    return std::to_string(
        fnv1a64({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}));
}

bool regular(const std::filesystem::path& file) {
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::symlink_status(file, ec));
}

bool matchesProfile(const Json& value, std::string_view profile) {
    return value.is_string() && value.get_ref<const std::string&>() == profile;
}

// Even an unsupported document may identify an owner or a newer game.
// Version 1 and 2 slots predate named profiles and belong to the default.
bool protectedSlot(const Json& doc, std::string_view profile) {
    const auto version = doc.find("version");
    if (version != doc.end() && version->is_number() && *version > 3) return true;
    if (doc.contains("profile")) return !matchesProfile(doc.at("profile"), profile);
    return !profile.empty() && version != doc.end() && (*version == 1 || *version == 2);
}

std::optional<Json> decode(Json doc, std::string_view profile) {
    if (!doc.is_object() || !doc.contains("version") || !doc["version"].is_number_integer())
        return {};
    if (doc["version"] == 3) {
        if (!matchesProfile(doc["profile"], profile) || !doc["checksum"].is_string()) return {};
        const auto expected = doc["checksum"].get<std::string>();
        doc.erase("checksum");
        if (checksum(doc) != expected) return {};
    } else if (!profile.empty() || doc.contains("profile") || doc.contains("checksum")) {
        return {};
    }
    if (!SaveFormat().migrate(doc) || !doc["map"].is_string() || !doc["world"].is_string() ||
        !doc["party"].is_array() || !doc["encounters"].is_array())
        return {};
    return doc;
}
} // namespace

bool validProfile(std::string_view id) {
    return id.size() <= 32 && std::ranges::all_of(id, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
           });
}

std::filesystem::path generationPath(std::filesystem::path file, int generation) {
    if (generation > 0) file += ".bak" + std::to_string(generation);
    return file;
}

std::optional<Json> readGeneration(const std::filesystem::path& file, std::string_view profile,
                                   int generation) {
    if (!validProfile(profile) || generation < 0 || generation > kBackupCount) return {};
    const auto path = generationPath(file, generation);
    if (!regular(path)) return {};
    const auto bytes = readLocalText(path);
    return bytes ? decode(Json::parse(*bytes, nullptr, false), profile) : std::nullopt;
}

bool writeCampaign(const std::filesystem::path& file, std::string_view profile, Json document) {
    if (!validProfile(profile) || !document.is_object() || document["version"] != 3) return false;
    document["profile"] = profile;
    document.erase("checksum");
    document["checksum"] = checksum(document);
    const auto bytes = document.dump();
    if (!decode(Json::parse(bytes, nullptr, false), profile)) return false;

    // Inspect only the files this rotation would replace. A missing or
    // damaged generation ends the chain, leaving older backups untouched.
    std::array<std::string, kBackupCount> history;
    int count = 0;
    for (; count <= kBackupCount; ++count) {
        const auto path = generationPath(file, count);
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path, ec);
        if (status.type() == std::filesystem::file_type::not_found &&
            (!ec || ec == std::errc::no_such_file_or_directory))
            break;
        if (ec || !std::filesystem::is_regular_file(status)) return false;
        auto previous = readLocalText(path);
        if (!previous) return false;
        auto raw = Json::parse(*previous, nullptr, false);
        if (protectedSlot(raw, profile)) return false;
        if (count == kBackupCount || !decode(std::move(raw), profile)) break;
        history[static_cast<std::size_t>(count)] = std::move(*previous);
    }
    // Copy oldest first. Never move the primary out of the way.
    for (; count > 0; --count) {
        if (!writeAtomic(generationPath(file, count), history[static_cast<std::size_t>(count - 1)]))
            return false;
    }
    return writeAtomic(file, bytes);
}
} // namespace obskur::rpg
