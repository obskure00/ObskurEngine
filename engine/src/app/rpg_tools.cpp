// M15.2–4. Live RPG tools use the same commands and combat rules as tests.
#include "app/engine.hpp"
#include "core/local_file.hpp"
#include "core/log.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/save/save.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/data/records.hpp"
#include "sim/physics/body.hpp"
#include <cmath>
#include <format>
#include <imgui.h>
#include <numbers>
#include <sstream>
namespace obskur {
bool Playtest::command(Engine& e, std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string op, id, arg;
    in >> op;
    auto& reg = e.scene().registry();
    auto players = e.players();
    auto actor = players.empty() ? entt::entity{entt::null} : players.front();
    if (op == "/set" && in >> id >> arg) {
        if (arg == "true" || arg == "false")
            e.world().setFlag(id, arg == "true");
        else {
            std::istringstream number(arg);
            std::int64_t n;
            if (number >> n && number.eof())
                e.world().set(id, n);
            else
                e.world().set(id, arg);
        }
        return true;
    }
    if (op == "/stage" && in >> id >> arg) return e.quests().setStage(id, arg);
    if (op == "/talk" && in >> id) {
        in >> arg;
        for (auto [npc, n] : reg.view<rpg::Npc>().each())
            if (n.def == id) return e.dialogue().talk(npc, actor, arg);
        return false;
    }
    if (op == "/warp" && in >> id) {
        in >> arg;
        return e.travel(id, arg, std::nullopt);
    }
    if (op == "/time") {
        float h = 0;
        if (!(in >> h) || h < 0 || h >= 24) return false;
        e.scene().environment().timeOfDay = h;
        return true;
    }
    if (op == "/killall") {
        for (auto [target, foe] : reg.view<rpg::Enemy>().each()) {
            if (!foe.defeated) {
                e.scene().events().enqueue(
                    rpg::EnemyDefeated{.entity = target, .enemy = foe.def, .killer = actor});
                e.world().removeForGood(e.scene(), target);
            }
        }
        return true;
    }
    if (actor == entt::null) return false;
    if (op == "/god") {
        in >> arg;
        bool on = arg.empty() ? !reg.all_of<rpg::Invulnerable>(actor) : arg == "on";
        if (on)
            reg.emplace_or_replace<rpg::Invulnerable>(actor, rpg::Invulnerable{1e9f});
        else
            reg.remove<rpg::Invulnerable>(actor);
        e.world().setFlag("debug.god", on);
        return true;
    }
    if (op == "/give" && in >> id) {
        int n = 1;
        if (!(in >> n) && !in.eof()) return false;
        auto items = rpg::ItemLibrary::fromRecords(e.records());
        auto* bag = reg.try_get<rpg::Inventory>(actor);
        if (n < 1 || !items || !bag || !bag->fits(*items, id, n)) return false;
        bag->add(*items, id, n);
        e.quests().refresh();
        return true;
    }
    if (op == "/level") {
        int level;
        auto* s = reg.try_get<rpg::Stats>(actor);
        if (!s || !(in >> level) || level < 1) return false;
        s->block.setLevel(level);
        return true;
    }
    if (op == "/teleport") {
        glm::vec3 pos{};
        if (!(in >> pos.x >> pos.y)) return false;
        in >> pos.z;
        e.scene().teleport(actor, pos);
        return true;
    }
    return false;
}
void Playtest::draw(Engine& e) {
    auto& reg = e.scene().registry();
    const auto panel = [](const char* title) { return ImGui::CollapsingHeader(title); };
    ImGui::SetNextWindowSize({360, 390}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("RPG tools")) {
        auto showValue = [&](const std::string& name) {
            if (auto v = e.world().get(name))
                std::visit(
                    [&](auto& x) {
                        ImGui::TextUnformatted(std::format("{} = {}", name, x).c_str());
                    },
                    *v);
        };
        if (!watched.empty()) showValue(watched);
        if (panel("World state")) {
            if (auto* map = e.tiledMap()) {
                ImGui::TextUnformatted(map->path.c_str());
                if (auto* delta = e.world().delta(scene::mapIdOf(map->path)))
                    ImGui::Text("Removed %zu, changed %zu, spawned %zu", delta->removed.size(),
                                delta->changed.size(), delta->spawned.size());
            }
            ImGui::InputText("Key", key, sizeof key);
            ImGui::InputText("Value", value, sizeof value);
            if (ImGui::Button("Set")) command(e, std::format("/set {} {}", key, value));
            ImGui::SameLine();
            if (ImGui::Button("Watch")) watched = key;
            ImGui::SameLine();
            if (ImGui::Button("Erase")) e.world().erase(key);
            for (auto& [name, v] : e.world().values())
                if (name.find(key) != std::string::npos) showValue(name);
        }
        if (panel("Quests")) {
            for (auto& id : e.records().ids<rpg::QuestDef>()) {
                if (ImGui::TreeNode(id.c_str())) {
                    ImGui::TextUnformatted(e.quests().stage(id).c_str());
                    if (auto q = e.quests().view(id))
                        for (auto& obj : q->objectives)
                            ImGui::Text("%d/%d %s", obj.count, obj.needed, obj.text.c_str());
                    if (ImGui::Button("Track")) e.quests().track(id);
                    ImGui::SameLine();
                    if (ImGui::Button("Reset progress")) {
                        if (e.quests().tracked() == id) e.quests().track("");
                        auto snapshot = e.world().values();
                        for (auto& [name, v] : snapshot)
                            if (name.starts_with("quest." + id + ".")) e.world().erase(name);
                    }
                    for (auto& s : e.records().ids<rpg::QuestStageDef>())
                        if (s.starts_with(id + ".") && ImGui::Button(s.c_str()))
                            e.quests().setStage(id, s.substr(id.size() + 1));
                    ImGui::TreePop();
                }
            }
        }
        if (panel("Dialogue")) {
            if (ImGui::BeginCombo("Locale", e.strings().locale().c_str())) {
                for (auto& locale : e.strings().locales())
                    if (ImGui::Selectable(locale.c_str())) e.setLocale(locale);
                ImGui::EndCombo();
            }
            ImGui::InputText("Knot", knot, sizeof knot);
            for (auto [npc, n] : reg.view<rpg::Npc>().each()) {
                ImGui::PushID(int(entt::to_integral(npc)));
                if (ImGui::Button(n.def.c_str())) {
                    auto players = e.players();
                    if (!players.empty()) e.dialogue().talk(npc, players.front(), knot);
                }
                ImGui::PopID();
            }
            auto& d = e.dialogue();
            if (d.active()) {
                ImGui::Text("%s / %s", d.request().story.c_str(), d.request().knot.c_str());
                ImGui::TextWrapped("%s", d.view().text.c_str());
                for (auto& choice : d.view().choices) ImGui::BulletText("%s", choice.c_str());
                if (auto story = d.story(d.request().story))
                    for (auto& var : story->variables()) showValue(rpg::inkNameToKey(var));
            }
            if (ImGui::TreeNode("Choice history")) {
                for (auto& choice : d.history()) ImGui::BulletText("%s", choice.c_str());
                ImGui::TreePop();
            }
        }
        if (panel("Saves")) {
            for (const char* slot : {"slot1", "slot2", "slot3", "autosave"}) {
                ImGui::PushID(slot);
                ImGui::TextUnformatted(slot);
                ImGui::SameLine();
                if (ImGui::Button("Write")) result = e.saveSlot(slot) ? "Saved" : "Save failed";
                ImGui::SameLine();
                if (ImGui::Button("Read")) result = e.loadSlot(slot) ? "Loaded" : "Load failed";
                ImGui::SameLine();
                if (ImGui::Button("Inspect")) {
                    const auto text = e.prefPath().empty()
                                          ? std::nullopt
                                          : readLocalText(e.prefPath() + slot + ".json");
                    auto doc =
                        text ? nlohmann::json::parse(*text, nullptr, false) : nlohmann::json{};
                    if (doc.is_object() && rpg::SaveFormat().migrate(doc)) {
                        if (doc["world"].is_string())
                            doc["world"] = nlohmann::json::parse(doc["world"].get<std::string>(),
                                                                 nullptr, false);
                        loadedSlots[slot] = doc.dump();
                        result = doc.dump(2);
                        compare = slot;
                    } else
                        result = "Missing or invalid slot";
                }
                if (loadedSlots.contains(slot) && compare != slot &&
                    loadedSlots.contains(compare)) {
                    if (ImGui::Button("Diff with inspected slot"))
                        result = nlohmann::json::diff(nlohmann::json::parse(loadedSlots[compare]),
                                                      nlohmann::json::parse(loadedSlots[slot]))
                                     .dump(2);
                }
                ImGui::PopID();
            }
        }
        if (panel("Combat")) {
            ImGui::Checkbox("Boxes, sight and paths", &boxes);
            for (auto [actor, b] : reg.view<rpg::Brain>().each())
                ImGui::Text("#%u %s", unsigned(entt::to_integral(actor)), b.state.c_str());
            for (auto [actor, intent, action] :
                 reg.view<rpg::AttackIntent, rpg::Abilities>().each()) {
                const auto* boss = reg.try_get<rpg::Boss>(actor);
                ImGui::Text("#%u %s -> #%u  %s  phase %d", unsigned(entt::to_integral(actor)),
                            action.current.c_str(), unsigned(entt::to_integral(intent.target)),
                            action.phase == rpg::AbilityPhase::Startup ? "wind-up" : "active",
                            boss ? boss->phase : 0);
                if (intent.area)
                    ImGui::Text("Area radius %.1f, height +/- %.1f", double(intent.radius),
                                double(intent.radius) / 2);
                if (intent.projectile)
                    ImGui::Text("Projectile radius %.1f", double(intent.projectileRadius));
                if (intent.melee) ImGui::TextUnformatted("Melee uses the active frame's slices");
            }
            for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
                auto& d = it->breakdown;
                ImGui::TextWrapped("ATK %.1f DEF %.1f power %.1f resist %.2f = %.2f -> %d %s",
                                   d.attack, d.defence, d.power, d.resist, d.raw, it->amount,
                                   it->critical ? "crit" : "");
            }
        }
        if (panel("Balance")) {
            ImGui::SliderFloat("Power", &power, 0, 500);
            auto players = e.players();
            if (auto rules = rpg::DamageRules::fromRecords(e.records());
                rules && !players.empty()) {
                auto* a = reg.try_get<rpg::Stats>(players.front());
                auto rng = e.scene().rng();
                if (ImGui::BeginCombo("Target", enemy.empty() ? "Unarmoured" : enemy.c_str())) {
                    if (ImGui::Selectable("Unarmoured")) enemy.clear();
                    for (auto& id : e.records().ids<rpg::EnemyDef>())
                        if (ImGui::Selectable(id.c_str())) enemy = id;
                    ImGui::EndCombo();
                }
                std::optional<rpg::StatBlock> target;
                if (auto library = rpg::EnemyLibrary::fromRecords(e.records());
                    library && a && a->block.sheet()) {
                    if (auto* foe = library->enemy(enemy)) {
                        target.emplace(std::make_shared<rpg::StatSheet>(*a->block.sheet()));
                        target->setLevel(foe->def.level);
                        for (auto& [stat, base] : foe->stats) target->setBase(stat, base);
                    }
                }
                auto d = rules->compute(a ? &a->block : nullptr, target ? &*target : nullptr, power,
                                        "physical", rng);
                ImGui::TextWrapped("%s", rules->def().formula.c_str());
                ImGui::Text("Damage: %.2f -> %d", d.raw, d.amount);
            }
            ImGui::InputText("Loot table", loot, sizeof loot);
            ImGui::SliderInt("Rolls", &rolls, 1, 10000);
            if (ImGui::Button("Simulate")) {
                auto lib = rpg::ItemLibrary::fromRecords(e.records());
                result.clear();
                auto rng = e.scene().rng();
                std::map<std::string, int> totals;
                if (lib && lib->loot(loot)) {
                    for (int i = 0; i < rolls; ++i)
                        for (auto& item : lib->roll(loot, rng)) totals[item.item] += item.count;
                    for (auto& [id, n] : totals) result += std::format("{}: {} ", id, n);
                } else
                    result = "Unknown table";
            }
            for (auto& id : e.records().ids<rpg::LevelCurve>()) {
                if (auto p = rpg::Progression::make(*e.records().find<rpg::LevelCurve>(id))) {
                    std::vector<float> samples;
                    for (int level = 2; level <= std::min(500, p->maxLevel); ++level)
                        samples.push_back(float(p->toReach(level)));
                    if (!samples.empty())
                        ImGui::PlotLines(id.c_str(), samples.data(), int(samples.size()), 0,
                                         nullptr, 0, FLT_MAX, {180, 60});
                }
            }
        }
        if (panel("Cheats")) {
            ImGui::Checkbox("Shift-click to teleport", &teleport);
            if (ImGui::Button("Toggle god mode")) command(e, "/god");
            ImGui::SameLine();
            if (ImGui::Button("Kill all")) command(e, "/killall");
            ImGui::TextWrapped("/god on|off, /give id n, /level n, /warp map spawn, /time hour, "
                               "/killall, /teleport x y z");
            ImGui::InputText("Command", line, sizeof line);
            if (ImGui::Button("Execute")) result = e.runConsoleLine(line) ? "OK" : "Command failed";
        }
        if (panel("Playtest")) {
            ImGui::Text("Step %zu, %zu checks", step, hashes.size());
            if (ImGui::Button("Write report (F8)")) report = true;
            if (ImGui::Button("Replay from fresh title"))
                result = e.replayCapture(e.prefPath() + "playtest/replay.json")
                             ? "Playing"
                             : "Cannot load replay";
            if (failed) ImGui::TextUnformatted("Divergence (see log)");
        }
        ImGui::TextWrapped("%s", result.c_str());
    }
    ImGui::End();
    if (teleport && ImGui::GetIO().KeyShift && ImGui::IsMouseClicked(0) &&
        !ImGui::GetIO().WantCaptureMouse) {
        if (auto p = e.cursorTargetPixel()) {
            auto s =
                glm::vec2(*p + e.cameraView().origin) / float(e.worldLayout().artPixelsPerUnit);
            command(e, std::format("/teleport {} {}", float(s.y) + float(s.x) / 2,
                                   float(s.y) - float(s.x) / 2));
        }
    }
    if (!boxes) return;
    auto* out = ImGui::GetBackgroundDrawList();
    auto pixel = [&](glm::vec3 world) {
        auto v = render::worldToWindow(e.worldLayout(), e.cameraView(), world);
        return ImVec2(v.x, v.y);
    };
    const auto ring = [&](glm::vec3 center, float radius, ImU32 color) {
        if (!(radius > 0 && std::isfinite(radius))) return;
        for (int i = 0; i < 40; ++i) {
            const float a = float(i) * std::numbers::pi_v<float> / 20;
            out->PathLineTo(pixel(center + radius * glm::vec3{std::cos(a), std::sin(a), 0}));
        }
        out->PathStroke(color, 1.5f, ImDrawFlags_Closed);
    };
    for (auto [actor, intent, action] : reg.view<rpg::AttackIntent, rpg::Abilities>().each()) {
        const auto color = action.phase == rpg::AbilityPhase::Startup ? IM_COL32(255, 195, 70, 230)
                                                                      : IM_COL32(255, 60, 70, 255);
        out->AddLine(pixel(intent.origin), pixel(intent.aim), color, 2);
        if (intent.area) {
            for (const float z : {-0.5f, 0.5f})
                ring(intent.center + glm::vec3{0, 0, z * intent.radius}, intent.radius, color);
        }
    }
    for (auto [entity, shot, t] : reg.view<rpg::Projectile, scene::Transform>().each()) {
        if (const auto* def = e.records().find<rpg::ProjectileDef>(shot.def))
            ring({t.x, t.y, t.z}, float(def->radius), IM_COL32(255, 60, 70, 255));
    }
    if (auto* map = e.terrainMap()) {
        auto grid = rpg::NavGrid::build(*map, {}, {});
        for (std::size_t i = 0; i < grid.nodeCount(); ++i) {
            auto cell = grid.cellAt(i);
            if (!grid.walkable(cell)) continue;
            auto p = grid.point(cell);
            grid.forEachNeighbour(cell, [&](auto n, auto) {
                if (grid.indexOf(n) > i)
                    out->AddLine(pixel(p), pixel(grid.point(n)), IM_COL32(90, 200, 255, 60));
            });
        }
    }
    for (auto [entity, attacker, a, t] :
         reg.view<rpg::Attacker, anim::Animator, scene::Transform>().each()) {
        if (!attacker.swinging || e.assets().state(a.sheet) != assets::AssetState::Ready) continue;
        auto& sheet = e.assets().get<anim::SpriteSheet>(a.sheet);
        int frame = anim::currentFrame(a, sheet);
        if (frame < 0) continue;
        for (auto& box : rpg::hitboxesOf(sheet.frames[std::size_t(frame)], a.flip, {t.x, t.y, t.z},
                                         attacker.depth)) {
            for (std::size_t i = 0; i < 4; i++) {
                auto p = box.corners[i], q = box.corners[(i + 1) % 4];
                for (float h : {box.zMin, box.zMax})
                    out->AddLine(pixel({p, h}), pixel({q, h}), IM_COL32(255, 60, 70, 255), 2);
                out->AddLine(pixel({p, box.zMin}), pixel({p, box.zMax}),
                             IM_COL32(255, 60, 70, 255));
            }
        }
    }
    for (auto [actor, t] : reg.view<scene::Transform>().each()) {
        glm::vec3 pos{t.x, t.y, t.z};
        auto start = pixel(pos);
        if (auto* body = reg.try_get<physics::Body>(actor)) {
            auto size = e.worldLayout().scale * float(e.worldLayout().artPixelsPerUnit);
            float r = body->radius * size.x;
            out->AddRect({start.x - r, start.y - body->height * size.y}, {start.x + r, start.y},
                         reg.all_of<rpg::Hurtbox>(actor) ? IM_COL32(60, 255, 130, 255)
                                                         : IM_COL32(255, 160, 40, 255));
        }
        if (auto* mover = reg.try_get<rpg::NavMover>(actor)) {
            auto a = start;
            for (auto i = mover->next; i < mover->path.size(); ++i) {
                auto b = pixel(mover->path[i]);
                out->AddLine(a, b, IM_COL32(0, 240, 240, 255), 2);
                a = b;
            }
        }
        if (auto* sight = reg.try_get<rpg::Perception>(actor)) {
            float heading = std::atan2(sight->facing.y, sight->facing.x);
            auto prev = start;
            for (int i = -12; i <= 12; ++i) {
                float angle = heading + float(i) * sight->sightAngle * 0.001454441f;
                auto point =
                    pixel(pos + glm::vec3(std::cos(angle), std::sin(angle), 0) * sight->sightRange);
                out->AddLine(prev, point, IM_COL32(150, 255, 90, 255));
                prev = point;
            }
            out->AddLine(prev, start, IM_COL32(150, 255, 90, 255));
        }
    }
}
} // namespace obskur
