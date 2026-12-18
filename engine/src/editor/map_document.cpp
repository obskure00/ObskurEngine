#include "editor/map_document.hpp"

#include "sim/assets/vfs.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <vector>

namespace obskur::editor {
namespace {
using Json = MapDocument::Json;

// Static null on a missing field, including on malformed non-object nodes.
const Json& field(const Json& node, const char* key) {
    static const Json missing;
    auto it = node.find(key);
    return it == node.end() ? missing : *it;
}

int positive(const Json& node, const char* key) {
    const auto& value = field(node, key);
    if (!value.is_number_integer() || value <= 0 || value > std::numeric_limits<int>::max())
        return 0;
    return value.get<int>();
}

bool propertiesValid(const Json& node, const MapDocument& doc) {
    if (!node.contains("properties")) return true;
    const auto& props = node.at("properties");
    if (!props.is_array()) return false;
    std::set<std::string> names;
    for (const auto& prop : props) {
        const auto& name = field(prop, "name");
        if (!name.is_string() || !names.insert(name.get<std::string>()).second ||
            !prop.contains("value"))
            return false;
        const auto& value = prop.at("value");
        if (field(prop, "type") == "file" &&
            (!value.is_string() || (value != "" && !doc.resolve(value.get<std::string>()))))
            return false;
    }
    return true;
}
} // namespace

MapDocument MapDocument::open(std::string_view path, std::string_view bytes) {
    MapDocument doc;
    doc.source_ = bytes;
    doc.path_ = assets::normalizePath(path).value_or("");
    // JSON normally keeps only the last occurrence of a repeated key.
    std::vector<std::set<std::string>> keys;
    bool duplicate = false;
    bool unsafeNumber = false;
    const auto check = [&](int, Json::parse_event_t event, Json& node) {
        using Event = Json::parse_event_t;
        // Integer tokens beyond 64 bits fall back to double in the parser.
        if (event == Event::value && node.is_number_float() &&
            std::abs(node.get<double>()) >= 9007199254740992.0)
            unsafeNumber = true;
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::key && !keys.back().insert(node.get<std::string>()).second)
            duplicate = true;
        if (event == Event::object_end) keys.pop_back();
        return true;
    };
    doc.root_ = Json::parse(bytes, check, false);
    if (doc.root_.is_discarded() || bytes.find('\0') != std::string_view::npos)
        doc.problem_ = "Invalid JSON";
    else if (unsafeNumber)
        doc.problem_ = "Number outside the safe floating-point range";
    else if (duplicate)
        doc.problem_ = "Duplicate JSON key";
    else
        doc.problem_ = doc.validate();
    return doc;
}

std::optional<std::string> MapDocument::resolve(std::string_view reference) const {
    if (path_.empty() || reference.empty() ||
        reference.find_first_of(":\0", 0, 2) != std::string_view::npos)
        return std::nullopt;
    return assets::resolveRelative(path_, reference);
}

std::string MapDocument::validate() const {
    if (!path_.ends_with(".tmj") || path_.find_first_of(":\0", 0, 2) != std::string::npos)
        return "Expected a project-relative .tmj path";
    if (field(root_, "type") != "map" || field(root_, "orientation") != "isometric" ||
        field(root_, "infinite") != false || field(root_, "version") != "1.10")
        return "Expected a finite isometric Tiled 1.10 format map";
    if (!positive(root_, "width") || !positive(root_, "height") ||
        field(root_, "tilewidth") != 32 || field(root_, "tileheight") != 16)
        return "Expected positive map size and 32 by 16 tiles";
    if (!propertiesValid(root_, *this)) return "Invalid map properties";
    const auto& sets = field(root_, "tilesets");
    if (!sets.is_array()) return "Missing tileset list";
    int last = 0;
    for (const auto& ts : sets) {
        const auto& source = field(ts, "source");
        const int first = positive(ts, "firstgid");
        if (first <= last || !source.is_string() ||
            !source.get_ref<const std::string&>().ends_with(".tsj") ||
            !resolve(source.get<std::string>()))
            return "Expected ordered external .tsj references inside the project";
        last = first;
    }
    const auto& layers = field(root_, "layers");
    if (!layers.is_array()) return "Missing layer list";
    const int nextLayer = positive(root_, "nextlayerid"),
              nextObject = positive(root_, "nextobjectid");
    if (!nextLayer || !nextObject) return "Invalid next layer or object ID";
    std::set<int> layerIds, objectIds;
    for (const auto& item : layers) {
        const int id = positive(item, "id");
        if (!id || id >= nextLayer || !layerIds.insert(id).second)
            return "Invalid or duplicate layer ID";
        if (!propertiesValid(item, *this)) return "Invalid layer properties";
        if (field(item, "type") == "tilelayer") {
            const auto& data = field(item, "data");
            const int w = positive(item, "width"), h = positive(item, "height");
            if (!w || !h || item.contains("chunks") || item.contains("compression") ||
                item.contains("encoding") || !data.is_array() ||
                data.size() != static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h))
                return "Expected a finite uncompressed tile array";
            for (const auto& gid : data)
                if (!gid.is_number_unsigned() || gid > std::numeric_limits<std::uint32_t>::max())
                    return "Invalid tile GID";
        } else if (field(item, "type") == "objectgroup") {
            const auto& objects = field(item, "objects");
            if (!objects.is_array()) return "Missing objects";
            for (const auto& obj : objects) {
                const int oid = positive(obj, "id");
                if (!oid || oid >= nextObject || !objectIds.insert(oid).second)
                    return "Invalid or duplicate object ID";
                if (obj.contains("template") || obj.contains("text") || obj.contains("gid") ||
                    !field(obj, "x").is_number() || !field(obj, "y").is_number() ||
                    !propertiesValid(obj, *this))
                    return "Unsupported object or invalid properties";
            }
        } else
            return "Unsupported layer type";
    }
    return {};
}

const Json* MapDocument::layer(int id) const {
    if (editable())
        for (const auto& l : root_.at("layers"))
            if (l.at("id") == id) return &l;
    return nullptr;
}

const Json* MapDocument::object(int id) const {
    if (editable())
        for (const auto& l : root_.at("layers"))
            if (l.at("type") == "objectgroup")
                for (const auto& o : l.at("objects"))
                    if (o.at("id") == id) return &o;
    return nullptr;
}

std::optional<std::string> MapDocument::serialize() const {
    if (!editable()) return std::nullopt;
    return root_.dump(2) + "\n";
}
} // namespace obskur::editor
