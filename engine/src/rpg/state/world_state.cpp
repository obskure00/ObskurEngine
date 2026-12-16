#include "rpg/state/world_state.hpp"

#include "sim/scene/inspect.hpp"
#include "sim/scene/scene.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <vector>

namespace obskur::rpg {
namespace {

using Json = nlohmann::ordered_json;

Json valueToJson(const StateValue& v) {
    return std::visit([](const auto& x) { return Json(x); }, v);
}

std::optional<StateValue> valueFromJson(const Json& j) {
    if (j.is_boolean()) return StateValue{j.get<bool>()};
    if (j.is_number_integer()) return StateValue{j.get<std::int64_t>()};
    if (j.is_number()) return StateValue{j.get<double>()};
    if (j.is_string()) return StateValue{j.get<std::string>()};
    return std::nullopt;
}

Json fieldToJson(const scene::FieldValue& v) {
    switch (v.kind) {
    case scene::FieldValue::Kind::Bool:
        return v.flag;
    case scene::FieldValue::Kind::Number:
        return v.number;
    case scene::FieldValue::Kind::Text:
        return v.text;
    case scene::FieldValue::Kind::List:
        return v.list;
    }
    return nullptr;
}

std::optional<scene::FieldValue> fieldFromJson(const Json& j) {
    if (j.is_boolean()) return scene::FieldValue::ofBool(j.get<bool>());
    if (j.is_number()) return scene::FieldValue::ofNumber(j.get<double>());
    if (j.is_string()) return scene::FieldValue::ofText(j.get<std::string>());
    if (j.is_array()) {
        std::vector<double> list;
        for (const auto& x : j) {
            if (!x.is_number()) return std::nullopt;
            list.push_back(x.get<double>());
        }
        return scene::FieldValue::ofList(std::move(list));
    }
    return std::nullopt;
}

} // namespace

std::optional<StateValue> WorldState::get(std::string_view key) const {
    const auto it = values_.find(key);
    if (it == values_.end()) return std::nullopt;
    return it->second;
}

void WorldState::set(std::string_view key, StateValue value) {
    auto it = values_.find(key);
    std::optional<StateValue> before;
    if (it != values_.end()) {
        if (it->second == value) return; // no change, no event
        before = it->second;
        it->second = value;
    } else {
        values_.emplace(std::string(key), value);
    }
    changed(key, std::move(before), value);
}

bool WorldState::flag(std::string_view key) const {
    const auto v = get(key);
    const bool* b = v ? std::get_if<bool>(&*v) : nullptr;
    return b != nullptr && *b;
}

std::int64_t WorldState::integer(std::string_view key) const {
    const auto v = get(key);
    if (!v) return 0;
    if (const auto* i = std::get_if<std::int64_t>(&*v)) return *i;
    if (const auto* d = std::get_if<double>(&*v)) return static_cast<std::int64_t>(*d);
    return 0;
}

double WorldState::number(std::string_view key) const {
    const auto v = get(key);
    if (!v) return 0.0;
    if (const auto* d = std::get_if<double>(&*v)) return *d;
    if (const auto* i = std::get_if<std::int64_t>(&*v)) return static_cast<double>(*i);
    return 0.0;
}

std::string WorldState::text(std::string_view key) const {
    const auto v = get(key);
    const std::string* s = v ? std::get_if<std::string>(&*v) : nullptr;
    return s != nullptr ? *s : std::string();
}

std::int64_t WorldState::add(std::string_view key, std::int64_t by) {
    const std::int64_t n = integer(key) + by;
    set(key, n);
    return n;
}

void WorldState::erase(std::string_view key) {
    const auto it = values_.find(key);
    if (it != values_.end()) values_.erase(it);
}

std::uint64_t WorldState::listen(Listener listener) {
    const std::uint64_t id = nextListener_++;
    listeners_.emplace(id, std::move(listener));
    return id;
}

void WorldState::unlisten(std::uint64_t id) {
    listeners_.erase(id);
}

void WorldState::changed(std::string_view key, std::optional<StateValue> before,
                         const StateValue& after) {
    if (listeners_.empty()) return;
    const WorldStateChanged event{
        .key = std::string(key), .before = std::move(before), .after = after};
    // A copy: a listener may add or remove listeners.
    const auto listeners = listeners_;
    for (const auto& [id, fn] : listeners) fn(event);
}

bool WorldState::removeForGood(scene::Scene& scene, entt::entity e) {
    auto& reg = scene.registry();
    if (!reg.valid(e)) return false;
    const auto* id = reg.try_get<scene::PersistentId>(e);
    const bool persistent = id != nullptr && id->map != 0;
    if (persistent) deltas_[id->map].removed.insert(id->object);
    scene.destroyLater(e);
    return persistent;
}

bool WorldState::takeFromMap(entt::registry& registry, entt::entity e) {
    if (!registry.valid(e)) return false;
    const auto* id = registry.try_get<scene::PersistentId>(e);
    if (id == nullptr || id->map == 0) return false;
    deltas_[id->map].removed.insert(id->object);
    registry.remove<scene::PersistentId>(e);
    return true;
}

bool WorldState::setPersistentField(entt::registry& registry, entt::entity e,
                                    std::string_view component, std::string_view field,
                                    const scene::FieldValue& value,
                                    const scene::PrefabContext& ctx) {
    if (!scene::setField(registry, e, component, field, value, ctx)) return false;
    const auto* id = registry.try_get<scene::PersistentId>(e);
    if (id == nullptr || id->map == 0) return true;
    auto& list = deltas_[id->map].changed[id->object];
    for (auto& change : list) {
        if (change.component == component && change.field == field) {
            change.value = value; // the latest write wins
            return true;
        }
    }
    list.push_back({std::string(component), std::string(field), value});
    return true;
}

void WorldState::recordSpawn(std::uint32_t map, std::string prefab, glm::vec3 pos) {
    deltas_[map].spawned.push_back({std::move(prefab), pos});
}

const MapDelta* WorldState::delta(std::uint32_t map) const {
    const auto it = deltas_.find(map);
    return it != deltas_.end() ? &it->second : nullptr;
}

std::size_t WorldState::applyDelta(scene::Scene& scene, std::uint32_t map,
                                   const scene::PrefabContext& ctx) const {
    const MapDelta* d = delta(map);
    if (d == nullptr) return 0;
    auto& reg = scene.registry();
    std::vector<std::pair<entt::entity, std::uint32_t>> objects;
    for (const auto [e, id] : reg.view<scene::PersistentId>().each()) {
        if (id.map == map) objects.emplace_back(e, id.object);
    }
    std::size_t n = 0;
    for (const auto& [e, object] : objects) {
        if (d->removed.contains(object)) {
            reg.destroy(e); // before the first step: never seen
            ++n;
            continue;
        }
        const auto it = d->changed.find(object);
        if (it == d->changed.end()) continue;
        for (const auto& change : it->second) {
            scene::setField(reg, e, change.component, change.field, change.value, ctx);
        }
        ++n;
    }
    return n;
}

std::string WorldState::toJson() const {
    Json doc;
    Json values = Json::object();
    for (const auto& [k, v] : values_) values[k] = valueToJson(v);
    doc["values"] = std::move(values);
    Json maps = Json::object();
    for (const auto& [map, d] : deltas_) {
        if (d.empty()) continue;
        Json m;
        m["removed"] = Json(std::vector<std::uint32_t>(d.removed.begin(), d.removed.end()));
        Json changed = Json::object();
        for (const auto& [object, list] : d.changed) {
            Json fields = Json::array();
            for (const auto& c : list) {
                fields.push_back({{"component", c.component},
                                  {"field", c.field},
                                  {"value", fieldToJson(c.value)}});
            }
            changed[std::to_string(object)] = std::move(fields);
        }
        m["changed"] = std::move(changed);
        Json spawned = Json::array();
        for (const auto& s : d.spawned) {
            spawned.push_back({{"prefab", s.prefab}, {"pos", {s.pos.x, s.pos.y, s.pos.z}}});
        }
        m["spawned"] = std::move(spawned);
        maps[std::to_string(map)] = std::move(m);
    }
    doc["maps"] = std::move(maps);
    doc["playSeconds"] = playSeconds_;
    if (hour_) doc["hour"] = *hour_;
    return doc.dump(2);
}

bool WorldState::fromJson(std::string_view json, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    const Json doc = Json::parse(json, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return fail("not a JSON object");
    std::map<std::string, StateValue, std::less<>> values;
    if (const auto it = doc.find("values"); it != doc.end()) {
        if (!it->is_object()) return fail("values: not an object");
        for (const auto& [k, v] : it->items()) {
            const auto value = valueFromJson(v);
            if (!value) return fail("values: a value is not a bool, number or string");
            values.emplace(k, *value);
        }
    }
    std::map<std::uint32_t, MapDelta> deltas;
    if (const auto it = doc.find("maps"); it != doc.end()) {
        if (!it->is_object()) return fail("maps: not an object");
        for (const auto& [key, m] : it->items()) {
            MapDelta d;
            const auto map = static_cast<std::uint32_t>(std::stoul(key));
            // Named copies: a range-for over a temporary's items() would read freed memory.
            const Json removed = m.value("removed", Json::array());
            const Json changed = m.value("changed", Json::object());
            const Json spawned = m.value("spawned", Json::array());
            for (const auto& r : removed) {
                if (r.is_number_unsigned()) d.removed.insert(r.get<std::uint32_t>());
            }
            for (const auto& [object, list] : changed.items()) {
                auto& out = d.changed[static_cast<std::uint32_t>(std::stoul(object))];
                for (const auto& c : list) {
                    const auto v = fieldFromJson(c.value("value", Json()));
                    if (!v) return fail("maps: a changed field has no value");
                    out.push_back({c.value("component", ""), c.value("field", ""), *v});
                }
            }
            for (const auto& s : spawned) {
                const auto pos = s.value("pos", Json::array({0, 0, 0}));
                if (!pos.is_array() || pos.size() != 3) return fail("maps: a spawn has no pos");
                d.spawned.push_back(
                    {s.value("prefab", ""),
                     {pos[0].get<float>(), pos[1].get<float>(), pos[2].get<float>()}});
            }
            deltas.emplace(map, std::move(d));
        }
    }
    values_ = std::move(values);
    deltas_ = std::move(deltas);
    playSeconds_ = doc.value("playSeconds", 0.0);
    hour_.reset();
    if (const auto it = doc.find("hour"); it != doc.end() && it->is_number()) {
        hour_ = it->get<double>();
    }
    return true;
}

} // namespace obskur::rpg
