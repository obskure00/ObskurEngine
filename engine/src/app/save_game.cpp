#include "app/checkpoint.hpp"
#include "app/engine.hpp"
#include "core/log.hpp"
#include "render/output.hpp"
#include "render/ui_renderer.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/save/save.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/inspect.hpp"
#include "ui/widgets.hpp"
#include <cmath>
#include <ctime>
#include <format>
#include <fstream>
namespace obskur {
namespace {
using Json = nlohmann::json;
bool validSlot(std::string_view s) {
    return s == "autosave" || s == "slot1" || s == "slot2" || s == "slot3";
}
Json actorData(Engine& engine, entt::entity e) {
    auto& reg = engine.scene().registry();
    auto& t = reg.get<scene::Transform>(e);
    Json j = {{"position", {t.x, t.y, t.z}},
              {"prefab", scene::prefabToJson(
                             scene::prefabFromEntity(reg, e, "actor.json", &engine.assets()))}};
    if (auto* bag = reg.try_get<rpg::Inventory>(e)) j["inventory"] = bag->toJson();
    if (auto* gear = reg.try_get<rpg::Equipment>(e)) j["gear"] = gear->items;
    if (auto* a = reg.try_get<rpg::Abilities>(e)) j["cooldowns"] = a->cooldowns;
    if (auto* stats = reg.try_get<rpg::Stats>(e); stats && stats->block.sheet()) {
        auto& block = stats->block;
        j["level"] = block.level();
        j["xp"] = block.experience();
        for (std::size_t i = 0; i < block.sheet()->size(); ++i) {
            const auto& id = block.sheet()->def(i).id;
            j["stats"][id] = {block.base(id), block.current(id)};
        }
        for (auto& m : block.modifiers())
            j["mods"].push_back({m.stat, int(m.kind), m.value, m.source, m.duration});
    }
    if (auto* status = reg.try_get<rpg::Statuses>(e)) {
        // An empty collection still owns a status library after load.
        j["effects"] = Json::array();
        for (auto& a : status->effects.active())
            j["effects"].push_back({a.effect->def.id, a.stacks, a.remaining, a.tickTimer, a.order});
    }
    return j;
}
struct Member {
    scene::Prefab prefab;
    glm::vec3 pos{};
    std::optional<rpg::Inventory> bag;
    std::optional<rpg::Equipment> gear;
    std::optional<rpg::Stats> stats;
    std::optional<rpg::Statuses> status;
    decltype(rpg::Abilities::cooldowns) cooldowns;
};
bool decode(const Json& j, Member& m, const data::Records& records) {
    auto prefab = scene::parsePrefab(j.at("prefab").get<std::string>(), "actor.json");
    if (!prefab) return false;
    m.prefab = std::move(*prefab);
    auto& p = j.at("position");
    m.pos = {p.at(0).get<float>(), p.at(1).get<float>(), p.at(2).get<float>()};
    if (j.contains("inventory") && !m.bag.emplace().fromJson(j.at("inventory").get<std::string>()))
        return false;
    if (j.contains("gear")) j.at("gear").get_to(m.gear.emplace().items);
    // A removed item must not leave an unusable stack or equipment slot.
    auto missing = [&](const std::string& id) {
        if (id.empty() || records.find<rpg::ItemDef>(id)) return false;
        log::warn("Save references removed item {}", id);
        return true;
    };
    if (m.bag) {
        auto slots = m.bag->slots();
        for (auto& stack : slots)
            if (missing(stack.item)) m.bag->remove(stack.item, stack.count);
        auto purse = m.bag->purse();
        for (auto& [id, count] : purse)
            if (missing(id)) m.bag->remove(id, m.bag->count(id));
    }
    if (m.gear) std::erase_if(m.gear->items, [&](auto& it) { return missing(it.second); });
    if (j.contains("cooldowns")) j.at("cooldowns").get_to(m.cooldowns);
    if (j.contains("stats")) {
        auto sheet = rpg::StatSheet::fromRecords(records);
        if (!sheet) return false;
        auto& b = m.stats.emplace().block;
        b = rpg::StatBlock(std::make_shared<rpg::StatSheet>(std::move(*sheet)));
        b.setLevel(j.at("level"));
        b.restoreExperience(j.at("xp"));
        for (auto& [key, v] : j.at("stats").items()) b.setBase(key, v.at(0));
        if (j.contains("mods"))
            for (auto& a : j.at("mods"))
                b.addModifier({a.at(0), static_cast<rpg::ModifierKind>(a.at(1).get<int>()), a.at(2),
                               a.at(3), a.at(4)});
        for (auto& [key, v] : j.at("stats").items()) b.setCurrent(key, v.at(1));
        if (j.contains("effects")) {
            auto lib = rpg::StatusLibrary::fromRecords(records, *b.sheet());
            if (!lib) return false;
            auto& fx = m.status.emplace().effects;
            fx = rpg::StatusEffects(std::make_shared<rpg::StatusLibrary>(std::move(*lib)));
            for (auto& a : j.at("effects"))
                fx.restoreActive(a.at(0).get<std::string>(), a.at(1), a.at(2), a.at(3), a.at(4));
        }
    }
    return true;
}
} // namespace
std::string Engine::saveData() {
    auto& reg = scene().registry();
    Json doc = {{"version", 2},
                {"map", tiledMap() ? tiledMap()->path : ""},
                {"world", world_.toJson()},
                {"party", Json::array()},
                {"rng", {scene().rng().state(), scene().rng().increment()}}};
    auto members = players();
    for (auto e : reg.view<rpg::PartyMember>())
        if (std::ranges::find(members, e) == members.end()) members.push_back(e);
    for (auto e : members)
        if (reg.all_of<scene::Transform>(e)) doc["party"].push_back(actorData(*this, e));
    return doc.dump();
}
bool Engine::restoreData(std::string_view bytes) {
    try {
        auto doc = Json::parse(bytes);
        if (!rpg::SaveFormat().migrate(doc) || !doc.at("party").is_array()) return false;
        auto path = doc.at("map").get<std::string>();
        auto state = doc.at("world").get<std::string>();
        rpg::WorldState check;
        if (!check.fromJson(state)) return false;
        std::vector<Member> members;
        for (auto& j : doc.at("party"))
            if (!decode(j, members.emplace_back(), records_)) return false;
        Rng rng = scene().rng();
        if (doc.contains("rng")) rng = Rng::fromState(doc.at("rng").at(0), doc.at("rng").at(1));
        if (path.empty() ||
            assets_->loadNow<world::TiledMap>(path).state() != assets::AssetState::Ready)
            return false;
        // Decode and validate the entire slot before touching the running game.
        dialogue().end();
        cutscene_.command("end", entt::null, "", 0, 0, 0);
        detachScripts();
        auto& reg = scene().registry();
        scene().events().clear();
        reg.clear();
        mapInstance_ = {};
        world_.fromJson(state);
        attachScripts();
        if (!loadMap(path, mapDesc_)) return false;
        world_.fromJson(state); // restoring is not another shop visit
        if (!members.empty())
            for (auto e : players()) reg.destroy(e);
        entt::entity leader = entt::null;
        for (auto& m : members) {
            auto e = scene::instantiate(scene(), m.prefab, m.pos, {.assets = assets_.get()});
            if (m.bag) reg.emplace_or_replace<rpg::Inventory>(e, std::move(*m.bag));
            if (m.gear) reg.emplace_or_replace<rpg::Equipment>(e, std::move(*m.gear));
            if (m.stats) reg.emplace_or_replace<rpg::Stats>(e, std::move(*m.stats));
            if (m.status) reg.emplace_or_replace<rpg::Statuses>(e, std::move(*m.status));
            if (auto* a = reg.try_get<rpg::Abilities>(e)) a->cooldowns = std::move(m.cooldowns);
            if (leader == entt::null) {
                leader = e;
                scene().follow(e, {});
            } else if (reg.all_of<rpg::PartyMember>(e))
                reg.get_or_emplace<rpg::Follower>(e).leader = leader;
        }
        scene().rng() = rng;
        return true;
    } catch (const std::exception& ex) {
        log::error("Load failed: {}", ex.what());
        return false;
    }
}
bool Engine::saveSlot(std::string_view slot) {
    if (!tiledMap() || cutscene_.active() || dialogue().active()) return false;
#if OBSKUR_EDITOR
    if (slot == "quick") {
        quicksave_ = saveData();
        playtest_.restoreQuick = checkpoint(*this);
        return true;
    }
#endif
    if (prefPath_.empty() || !validSlot(slot)) return false;
    auto base = prefPath_ + std::string(slot);
    auto doc = Json::parse(saveData());
    doc["timestamp"] = std::time(nullptr);
    doc["seconds"] = world_.playSeconds();
    if (!rpg::writeAtomic(base + ".json", doc.dump())) return false;
    if (frameCount() > 0) {
        auto image = output_->readTarget();
        if (!image.empty()) {
            assets::Image thumb(32, 18);
            for (int y = 0; y < thumb.height; ++y)
                for (int x = 0; x < thumb.width; ++x)
                    thumb.set(
                        x, y,
                        image.at(x * image.width / thumb.width, y * image.height / thumb.height));
            assets::savePng(thumb, base + ".png");
        }
    }
    return true;
}
bool Engine::loadSlot(std::string_view slot) {
#if OBSKUR_EDITOR
    if (slot == "quick") {
        if (playtest_.restoreQuick && playtest_.restoreQuick()) return true;
        return !quicksave_.empty() && restoreData(quicksave_);
    }
#endif
    if (prefPath_.empty() || !validSlot(slot)) return false;
    std::ifstream file(prefPath_ + std::string(slot) + ".json", std::ios::binary);
    return file && restoreData(std::string(std::istreambuf_iterator<char>(file), {}));
}
void Engine::saveScreen(bool load) {
    auto& s = uiStack().push(load ? "load" : "save");
    s.pausesWorld = true;
    auto& root = s.root();
    root.background = "panel";
    root.add<ui::Label>("title", load ? "@save.load" : "@save.write");
    auto& msg = root.add<ui::Label>("status", "");
    auto armed = std::make_shared<std::string>();
    for (std::string slot : {"slot1", "slot2", "slot3", "autosave"}) {
        if (!load && slot == "autosave") continue;
        std::ifstream f(prefPath_ + slot + ".json");
        auto doc = Json::parse(f, nullptr, false);
        auto& row = root.add<ui::Container>(slot + ".row", ui::Flow::Horizontal);
        auto name = slot;
        if (doc.is_object() && doc.contains("map") && doc["map"].is_string()) {
            name += " " + std::filesystem::path(doc["map"].get<std::string>()).stem().string();
            if (doc["seconds"].is_number())
                name += std::format(" {:.0f}m", std::floor(doc["seconds"].get<double>() / 60));
            if (doc["party"].is_array() && !doc["party"].empty() && doc["party"][0].is_object() &&
                doc["party"][0]["level"].is_number_integer())
                name += std::format(" L{}", doc["party"][0]["level"].get<int>());
            auto file = prefPath_ + slot + ".png";
            if (auto image = assets::loadPng(file);
                image && image->width == 32 && image->height == 18) {
                auto& icon = uiImageIcons_[file];
                if (icon)
                    uiRenderer_->updateTexture(icon->texture, *image);
                else
                    icon = ui::Icon{.texture = uiTexture(*image), .src = {0, 0, 32, 18}};
                row.add<ui::ImageBox>(slot + ".thumb", *icon);
            }
        } else
            name += " -";
        row.add<ui::Button>(slot, name, [this, load, slot, armed, &msg] {
            if (!load && *armed != slot && std::filesystem::exists(prefPath_ + slot + ".json")) {
                *armed = slot;
                msg.setText("@save.overwrite");
                return;
            }
            if (load) {
                transition(Transition{}, [slot](Engine& e) {
                    if (e.loadSlot(slot)) {
                        while (!e.uiStack().empty()) e.uiStack().pop();
                    } else if (auto* top = e.uiStack().top(); top && top->name() == "load") {
                        if (auto* status = dynamic_cast<ui::Label*>(top->root().find("status")))
                            status->setText("@save.load_error");
                    }
                });
            } else
                msg.setText(saveSlot(slot) ? "@save.saved" : "@save.error");
        });
    }
}
} // namespace obskur
