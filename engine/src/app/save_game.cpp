#include "app/checkpoint.hpp"
#include "app/encounter_save.hpp"
#include "app/engine.hpp"
#include "app/engine_mounts.hpp"
#include "app/engine_schedules.hpp"
#include "core/log.hpp"
#include "core/profile.hpp"
#include "render/output.hpp"
#include "render/ui_renderer.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/save/campaign.hpp"
#include "rpg/save/save.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/stats/skills.hpp"
#include "rpg/stats/status.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/inspect.hpp"
#include "ui/widgets.hpp"
#include <cmath>
#include <cstdint>
#include <ctime>
#include <format>
#include <set>
#include <utility>
namespace obskur {
namespace {
using Json = nlohmann::json;
bool validSlot(std::string_view s) {
    return s == "autosave" || s == "slot1" || s == "slot2" || s == "slot3";
}
Json actorData(Engine& engine, entt::entity e) {
    auto& reg = engine.scene().registry();
    auto& t = reg.get<scene::Transform>(e);
    auto prefab = scene::prefabFromEntity(reg, e, "actor.json", &engine.assets());
    // The mount action commits the horse position and dimensions on entry.
    // A portable save resumes riding rather than replaying the remaining frames.
    if (auto* m = reg.try_get<anim::PersonalMount>(e); m && !m->parked())
        for (auto& c : prefab.components)
            if (c.type == "Saddle")
                for (auto& f : c.fields)
                    if (f.name == "mounted") f.value = scene::FieldValue::ofBool(true);
    // A follower's entity handle belongs to the old registry. Party::join reconnects it.
    if (engine.projectActors())
        std::erase_if(prefab.components, [](const auto& c) { return c.type == "Follower"; });
    if (const auto* a = reg.try_get<rpg::Abilities>(e); a && !a->current.empty()) {
        // The current swing ends on load. Do not turn temporary attack overrides into base values.
        for (auto& c : prefab.components) {
            if (c.type == "Animator") {
                const auto* def = engine.records().find<rpg::AbilityDef>(a->current);
                if (def && !def->clip.empty())
                    for (auto& field : c.fields)
                        if (field.name == "clip" && field.value.text == def->clip)
                            field.value = scene::FieldValue::ofText("");
            }
            if (c.type != "Attacker") continue;
            for (auto& field : c.fields) {
                if (field.name == "power") field.value = scene::FieldValue::ofNumber(a->basePower);
                if (field.name == "element")
                    field.value = scene::FieldValue::ofText(a->baseElement);
            }
        }
    }
    Json j = {{"position", {t.x, t.y, t.z}}, {"prefab", scene::prefabToJson(prefab)}};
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
        for (const auto& m : block.modifiers()) {
            if (m.source.starts_with(rpg::SkillTree::sourcePrefix)) {
                j["modules"]["skills"].push_back(
                    m.source.substr(rpg::SkillTree::sourcePrefix.size()));
            } else {
                j["mods"].push_back({m.stat, int(m.kind), m.value, m.source, m.duration});
            }
        }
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
    std::string key;
    bool player = false;
    glm::vec3 pos{};
    std::optional<rpg::Inventory> bag;
    std::optional<rpg::Equipment> gear;
    scene::SpriteLayers layers;
    std::optional<rpg::Stats> stats;
    std::optional<rpg::Statuses> status;
    decltype(rpg::Abilities::cooldowns) cooldowns;
};
bool restoreModifiers(const Json& mods, rpg::StatBlock& block) {
    if (!mods.is_array()) return false;
    for (const auto& a : mods) {
        if (!a.is_array() || a.size() != 5 || !a[0].is_string() || !a[1].is_number_unsigned() ||
            !a[2].is_number() || !a[3].is_string() || !a[4].is_number())
            return false;
        if (a[3].get_ref<const std::string&>().starts_with(rpg::SkillTree::sourcePrefix))
            return false;
        const auto kind = a[1].get<std::uint64_t>();
        if (kind > static_cast<std::uint64_t>(rpg::ModifierKind::Multiply)) return false;
        if (!block.addModifier({a[0], static_cast<rpg::ModifierKind>(kind), a[2], a[3], a[4]}))
            return false;
    }
    return true;
}

// Refuse to discard purchases from a disabled or unrecognized module.
bool restoreModules(const Json& modules, const rpg::ProjectRuntime& runtime,
                    rpg::StatBlock& actor) {
    if (!modules.is_object()) return false;
    for (const auto& [name, value] : modules.items()) {
        if (name != "skills" || !runtime.skills || !value.is_array()) return false;
        const auto ids = value.get<std::vector<std::string>>();
        if (!runtime.skills->restore(actor, ids)) return false;
    }
    return true;
}

bool restoreEffects(const Json& effects, rpg::StatusEffects& statuses) {
    if (!effects.is_array()) return false;
    for (const auto& a : effects) {
        if (!a.is_array() || a.size() != 5 || !a[0].is_string() || !a[1].is_number_unsigned() ||
            !a[2].is_number() || !a[3].is_number() || !a[4].is_number_unsigned())
            return false;
        const auto stacks = a[1].get<std::uint64_t>();
        if (!std::in_range<int>(stacks) ||
            !statuses.restoreActive(a[0].get_ref<const std::string&>(), static_cast<int>(stacks),
                                    a[2], a[3], a[4]))
            return false;
    }
    return true;
}

bool decode(const Json& j, Member& m, const data::Records& records,
            const rpg::ProjectRuntime& runtime) {
    auto prefab = scene::parsePrefab(j.at("prefab").get<std::string>(), "actor.json");
    if (!prefab) return false;
    m.prefab = std::move(*prefab);
    for (const auto& c : m.prefab.components) {
        auto field = [&](std::string_view name) -> std::string {
            for (const auto& f : c.fields)
                if (f.name == name) return f.value.text;
            return {};
        };
        if (c.type == "PlayerController") m.player = true;
        if (c.type == "PartyMember") m.key = field("key");
        if (runtime.brains && c.type == "Brain" && !runtime.brains->find(field("def")))
            return false;
        if (runtime.factions && c.type == "Faction" && !records.find<rpg::FactionDef>(field("id")))
            return false;
        if (runtime.abilities && c.type == "Abilities" &&
            runtime.checkBindings(field("known"), field("bindings")))
            return false;
    }
    const auto position = rpg::savedPosition(j.at("position"));
    if (!position) return false;
    m.pos = *position;
    if (j.contains("inventory") && !m.bag.emplace().fromJson(j.at("inventory").get<std::string>()))
        return false;
    if (j.contains("gear")) j.at("gear").get_to(m.gear.emplace().items);
    if (m.bag) {
        if (!runtime.stats && !runtime.crafting) m.bag->discardMissing(records);
        if (auto issue = m.bag->checkRecords(records)) {
            log::warn("Save references {}", *issue);
            return false;
        }
    }
    if (m.gear) {
        const auto removed = std::erase_if(m.gear->items, [&](const auto& entry) {
            const auto& id = entry.second;
            if (id.empty() || records.find<rpg::ItemDef>(id)) return false;
            log::warn("Save references removed item {}", id);
            return true;
        });
        if (removed && (runtime.stats || runtime.crafting)) return false;
    }
    if (j.contains("cooldowns")) j.at("cooldowns").get_to(m.cooldowns);
    for (const auto& [id, seconds] : m.cooldowns)
        if (!std::isfinite(seconds) || seconds < 0 ||
            (runtime.abilities && !runtime.abilities->find(id)))
            return false;
    // Gear is authoritative. Rebuild the visuals from current item records,
    // including on actors with no stat block. Never serialize asset handles.
    std::optional<rpg::ItemLibrary> compiledItems;
    const auto* items = runtime.items.get();
    if (m.gear && (!m.gear->items.empty() || runtime.stats)) {
        if (!items) {
            compiledItems =
                rpg::ItemLibrary::fromRecords(records, runtime.stats.get(), runtime.statuses.get());
            if (!compiledItems) return false;
            items = &*compiledItems;
        }
        for (const auto& [slot, id] : m.gear->items) {
            if (id.empty()) continue;
            const auto* item = items->item(id);
            if (!item || !m.gear->slot(slot) || item->def.slot != slot) return false;
        }
        rpg::refreshEquipment(*items, *m.gear, nullptr, &m.layers);
    }
    if (j.contains("stats")) {
        auto sheet = runtime.stats;
        if (!sheet) {
            auto compiled = rpg::StatSheet::fromRecords(records);
            if (!compiled) return false;
            sheet = std::make_shared<rpg::StatSheet>(std::move(*compiled));
        }
        auto& b = m.stats.emplace().block;
        b = rpg::StatBlock(sheet);
        const auto& level = j.at("level");
        const auto& xp = j.at("xp");
        if (!level.is_number_unsigned() || !xp.is_number_unsigned()) return false;
        const auto savedLevel = level.get<std::uint64_t>();
        const auto savedXp = xp.get<std::uint64_t>();
        if (savedLevel == 0 || !std::in_range<int>(savedLevel) ||
            !std::in_range<std::int64_t>(savedXp))
            return false;
        b.setLevel(static_cast<int>(savedLevel));
        b.restoreExperience(static_cast<std::int64_t>(savedXp));
        const auto& stats = j.at("stats");
        if (!stats.is_object()) return false;
        for (const auto& [key, v] : stats.items()) {
            if ((runtime.stats && !b.has(key)) || !v.is_array() || v.size() != 2 ||
                !v[0].is_number() || !v[1].is_number())
                return false;
            b.setBase(key, v.at(0));
        }
        if (j.contains("mods") && !restoreModifiers(j.at("mods"), b)) return false;
        if (j.contains("modules") && !restoreModules(j.at("modules"), runtime, b)) return false;
        if (m.gear && runtime.stats && items) rpg::refreshEquipment(*items, *m.gear, &b);
        for (const auto& [key, v] : stats.items()) b.setCurrent(key, v[1]);
        if (j.contains("effects")) {
            auto library = runtime.statuses;
            if (!library && !runtime.stats) {
                auto compiled = rpg::StatusLibrary::fromRecords(records, *sheet);
                if (!compiled) return false;
                library = std::make_shared<rpg::StatusLibrary>(std::move(*compiled));
            }
            auto& fx = m.status.emplace().effects;
            fx = rpg::StatusEffects(std::move(library));
            if (!restoreEffects(j.at("effects"), fx)) return false;
        }
    } else if (j.contains("mods") || j.contains("effects") || j.contains("modules")) {
        return false;
    }
    return true;
}
} // namespace
bool Engine::setSaveProfile(std::string_view id) {
    if (!rpg::validProfile(id)) return false;
    if (id == saveProfile_) return true;
    saveProfile_ = id;
    quicksave_.clear();
#if OBSKUR_EDITOR
    playtest_.restoreQuick = {};
#endif
    return true;
}

std::string Engine::savePrefix() const {
    return saveProfile_.empty() ? prefPath_ : prefPath_ + "profile-" + saveProfile_ + "-";
}

void Engine::setScriptResume(std::string marker) {
    if (marker.empty())
        world_.erase("campaign.resume");
    else
        world_.set("campaign.resume", std::move(marker));
}

std::string Engine::saveData() {
    OBSKUR_ZONE("Serialize campaign");
    auto& reg = scene().registry();
    Json doc = {{"version", 3},
                {"encounters", saveEncounters(*this)},
                {"map", tiledMap() ? tiledMap()->path : ""},
                {"world", world_.toJson()},
                {"party", Json::array()},
                {"rng", {scene().rng().state(), scene().rng().increment()}}};
    auto members = players();
    if (auto* actors = projectActors()) {
        if (auto leader = actors->party.leader(); reg.valid(leader))
            doc["leader"] = reg.get<rpg::PartyMember>(leader).key;
    }
    for (auto e : reg.view<rpg::PartyMember>())
        if (std::ranges::find(members, e) == members.end()) members.push_back(e);
    for (auto e : members)
        if (reg.all_of<scene::Transform>(e)) doc["party"].push_back(actorData(*this, e));
    return doc.dump();
}
bool Engine::restoreData(std::string_view bytes) {
    OBSKUR_ZONE("Restore campaign");
    try {
        auto doc = Json::parse(bytes);
        if (!rpg::SaveFormat().migrate(doc) || !doc.at("party").is_array()) return false;
        auto path = doc.at("map").get<std::string>();
        auto state = doc.at("world").get<std::string>();
        rpg::WorldState check;
        if (!check.fromJson(state)) return false;
        std::vector<Member> members;
        std::string why;
        auto runtime = rpg::ProjectRuntime::build(projectSystems_, records_, why);
        if (!runtime) return false;
        if (runtime->crafting ? !runtime->crafting->compatible(check)
                              : rpg::Crafting::hasState(check))
            return false;
        if (runtime->reputation) {
            if (!runtime->reputation->compatible(check)) return false;
            runtime->reputation->initialize(check);
            state = check.toJson();
        } else if (rpg::Reputation::hasState(check))
            return false;
        for (auto& j : doc.at("party"))
            if (!decode(j, members.emplace_back(), records_, *runtime)) return false;
        if (projectSystems_.actors) {
            const auto key = doc.at("leader").get<std::string>();
            std::set<std::string> seen;
            for (const auto& member : members) {
                if (member.key.empty() || !seen.insert(member.key).second ||
                    member.player != (member.key == key))
                    return false;
            }
            if (!seen.contains(key)) return false;
            auto at = std::ranges::find(members, key, &Member::key);
            std::iter_swap(members.begin(), at);
        }
        Rng rng = scene().rng();
        if (const auto snapshot = doc.find("rng"); snapshot != doc.end()) {
            if (!snapshot->is_array() || snapshot->size() != 2 ||
                !snapshot->at(0).is_number_unsigned() || !snapshot->at(1).is_number_unsigned())
                return false;
            const auto increment = snapshot->at(1).get<std::uint64_t>();
            if ((increment & 1u) == 0) return false; // PCG streams have odd increments.
            rng = Rng::fromState(snapshot->at(0).get<std::uint64_t>(), increment);
        }
        if (path.empty()) return false;
        // Hold the validated asset through loadMap. Dropping the last handle here would
        // force a second disk read after the old scene has already been cleared.
        const auto targetMap = assets_->loadNow<world::TiledMap>(path);
        if (!targetMap.ready()) return false;
        std::set<std::string> mounts;
        for (const auto& member : members) {
            if (auto issue = checkMount(*this, member.prefab, *targetMap, mounts); !issue.empty()) {
                log::warn("Cannot restore mount: {}", issue);
                return false;
            }
        }
        const auto encounters =
            decodeEncounters(doc.at("encounters"), *targetMap, mapDesc_, check, *runtime);
        if (!encounters) {
            log::warn("Save contains an invalid or missing encounter on {}", path);
            return false;
        }
        // A pending fade must never commit its old destination after a successful load.
        if (!transition_.midpointDone) transition_ = {};
        cancelPreparedTravel();
        dialogue().end();
        cutscene_.command("end", entt::null, "", 0, 0, 0);
        detachScripts();
        auto& reg = scene().registry();
        scene().events().clear();
        if (projectCombat_) {
            hud_.boss = {};
            hud_.abilities = nullptr;
            projectCombat_.reset();
        }
        reg.clear();
        mapInstance_ = {};
        world_.fromJson(state);
        attachScripts();
        if (!loadMap(path, mapDesc_)) return false;
        world_.fromJson(state); // restoring is not another shop visit
        if (!members.empty()) {
            for (auto e : players()) reg.destroy(e);
            // A save can be made on a map that also authors a carried companion.
            // The saved actor owns its inventory and position, just as on a warp.
            for (auto e : mapInstance_.entities) {
                if (!reg.valid(e)) continue;
                auto* member = reg.try_get<rpg::PartyMember>(e);
                if (member && !member->key.empty() &&
                    std::ranges::find(members, member->key, &Member::key) != members.end())
                    reg.destroy(e);
            }
        }
        entt::entity leader = entt::null;
        for (auto& m : members) {
            auto e = scene::instantiate(scene(), m.prefab, m.pos, {.assets = assets_.get()});
            if (m.bag) reg.emplace_or_replace<rpg::Inventory>(e, std::move(*m.bag));
            if (m.gear) {
                reg.emplace_or_replace<rpg::Equipment>(e, std::move(*m.gear));
                reg.emplace_or_replace<scene::SpriteLayers>(e, std::move(m.layers));
            }
            if (m.stats) reg.emplace_or_replace<rpg::Stats>(e, std::move(*m.stats));
            if (m.status) reg.emplace_or_replace<rpg::Statuses>(e, std::move(*m.status));
            if (auto* a = reg.try_get<rpg::Abilities>(e)) a->cooldowns = std::move(m.cooldowns);
            if (leader == entt::null) {
                leader = e;
                scene().follow(e, {});
            } else if (reg.all_of<rpg::PartyMember>(e))
                reg.get_or_emplace<rpg::Follower>(e).leader = leader;
        }
        syncMounts(*this);
        if (!members.empty()) syncRegionalNpcs(*this, mapInstance_);
        if (runtime->systems.usesRecords()) installProjectCombat(*runtime);
        restoreEncounters(*this, *encounters);
        scene().rng() = rng;
        return true;
    } catch (const std::exception& ex) {
        log::error("Load failed: {}", ex.what());
        return false;
    }
}
bool Engine::saveSlot(std::string_view slot) {
    OBSKUR_ZONE("Write save");
    if (!tiledMap() || cutscene_.active() || dialogue().active() ||
        (transitioning() && !transition_.midpointDone) || travelState() == TravelState::Queued)
        return false;
    if (crafting_ && !crafting_->compatible(world_)) return false;
    if (reputation_ && !reputation_->compatible(world_)) return false;
    if (skills_) {
        const auto& reg = scene().registry();
        auto valid = [&](entt::entity e) {
            const auto* stats = reg.try_get<rpg::Stats>(e);
            return !stats || !stats->block.sheet() || skills_->available(stats->block).has_value();
        };
        if (!std::ranges::all_of(players(), valid) ||
            !std::ranges::all_of(reg.view<rpg::PartyMember>(), valid)) {
            log::error("Cannot save: invalid party skill purchases");
            return false;
        }
    }
#if OBSKUR_EDITOR
    if (slot == "quick") {
        quicksave_ = saveData();
        playtest_.restoreQuick = checkpoint(*this);
        return true;
    }
#endif
    if (prefPath_.empty() || !validSlot(slot)) return false;
    if (auto* actors = projectActors()) {
        std::set<std::string> keys;
        for (auto e : actors->party.members()) {
            const auto& reg = scene().registry();
            auto* member = reg.valid(e) ? reg.try_get<rpg::PartyMember>(e) : nullptr;
            if (!member || member->key.empty() || !keys.insert(member->key).second) {
                log::error("Cannot save: every party member needs a unique key");
                return false;
            }
        }
    }
    auto base = savePrefix() + std::string(slot);
    auto doc = Json::parse(saveData());
    doc["timestamp"] = std::time(nullptr);
    doc["seconds"] = world_.playSeconds();
    if (!rpg::writeCampaign(base + ".json", saveProfile_, std::move(doc))) return false;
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
    OBSKUR_ZONE("Read save");
#if OBSKUR_EDITOR
    if (slot == "quick") {
        if (playtest_.restoreQuick && playtest_.restoreQuick()) {
            transition_ = {};
            cancelPreparedTravel();
            return true;
        }
        return !quicksave_.empty() && restoreData(quicksave_);
    }
#endif
    if (prefPath_.empty() || !validSlot(slot)) return false;
    const auto file = savePrefix() + std::string(slot) + ".json";
    for (int generation = 0; generation <= rpg::kBackupCount; ++generation) {
        auto doc = rpg::readGeneration(file, saveProfile_, generation);
        if (!doc || !restoreData(doc->dump())) continue;
        if (generation) log::warn("Recovered {} from backup {}", slot, generation);
        return true;
    }
    return false;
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
        Json doc;
        int generation = 0;
        if (!prefPath_.empty()) {
            for (; generation <= rpg::kBackupCount; ++generation) {
                auto saved =
                    rpg::readGeneration(savePrefix() + slot + ".json", saveProfile_, generation);
                if (saved) {
                    doc = std::move(*saved);
                    break;
                }
            }
        }
        auto& row = root.add<ui::Container>(slot + ".row", ui::Flow::Horizontal);
        auto name = slot;
        if (doc.is_object() && doc.contains("map") && doc["map"].is_string()) {
            name += " " + std::filesystem::path(doc["map"].get<std::string>()).stem().string();
            if (doc["seconds"].is_number())
                name += std::format(" {:.0f}m", std::floor(doc["seconds"].get<double>() / 60));
            if (doc["party"].is_array() && !doc["party"].empty() && doc["party"][0].is_object() &&
                doc["party"][0]["level"].is_number_integer())
                name += std::format(" L{}", doc["party"][0]["level"].get<int>());
            auto file = savePrefix() + slot + ".png";
            if (generation)
                name += " (backup " + std::to_string(generation) + ")";
            else if (auto image = assets::loadPng(file);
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
            std::error_code ec;
            if (!load && *armed != slot && !prefPath_.empty() &&
                std::filesystem::exists(savePrefix() + slot + ".json", ec)) {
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
