#include "rpg/save/campaign.hpp"

#include "core/hash.hpp"
#include "core/local_file.hpp"
#include "rpg/save/save.hpp"

#include <algorithm>
#include <string>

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

std::optional<Json> decode(std::string_view bytes, std::string_view profile) {
    auto doc = Json::parse(bytes, nullptr, false);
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
    return bytes ? decode(*bytes, profile) : std::nullopt;
}

bool writeCampaign(const std::filesystem::path& file, std::string_view profile, Json document) {
    if (!validProfile(profile) || !document.is_object() || document["version"] != 3) return false;
    document["profile"] = profile;
    document.erase("checksum");
    document["checksum"] = checksum(document);
    const auto bytes = document.dump();
    if (!decode(bytes, profile)) return false;

    // Copy oldest first. Never move the primary out of the way or promote a damaged file.
    // After fallback the good backups stay in place until a new primary is committed.
    if (regular(file)) {
        const auto previous = readLocalText(file);
        if (!previous) return false;
        if (decode(*previous, profile)) {
            const auto first = generationPath(file, 1);
            if (regular(first)) {
                const auto backup = readLocalText(first);
                if (!backup) return false;
                if (decode(*backup, profile) && !writeAtomic(generationPath(file, 2), *backup))
                    return false;
            }
            if (!writeAtomic(first, *previous)) return false;
        } else {
            // Preserve saves from newer games and files belonging to another profile.
            const auto raw = Json::parse(*previous, nullptr, false);
            const auto version = raw.find("version");
            if (version != raw.end() && version->is_number_unsigned() &&
                version->get<std::uint64_t>() > 3)
                return false;
            if (raw.contains("profile") && !matchesProfile(raw.at("profile"), profile))
                return false;
        }
    }
    return writeAtomic(file, bytes);
}
} // namespace obskur::rpg
