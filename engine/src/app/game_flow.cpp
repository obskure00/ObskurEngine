#include "app/game_flow.hpp"
#include "app/character_screen.hpp"
#include "app/engine.hpp"
#include "app/inventory_panel.hpp"
#include "app/journal_screen.hpp"
#include "app/options_screen.hpp"
#include "core/log.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/save/campaign.hpp"
#include "rpg/stats/stats.hpp"
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace obskur {
namespace {
ui::Container& menu(Engine& e, const char* name, bool cancel = false) {
    auto& s = e.uiStack().push(name);
    s.pausesWorld = true;
    s.closeOnCancel = cancel;
    s.root().background = "panel";
    return s.root();
}

// Only compare timestamps within this run. Some Windows standard libraries
// discard the fractional part of last_write_time, creating false ties.
std::optional<std::int64_t> saveTimestamp(const std::filesystem::path& path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return std::nullopt;
    const auto t = data.ftLastWriteTime;
    return (static_cast<std::int64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
#else
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(path, ec);
    if (ec) return std::nullopt;
    return t.time_since_epoch().count();
#endif
}

bool continueCampaign(Engine& engine) {
    if (engine.prefPath().empty()) return false;
    struct Candidate {
        std::string slot;
        std::int64_t time;
    };
    std::vector<Candidate> slots;
    for (std::string slot : {"slot1", "slot2", "slot3", "autosave"}) {
        const auto file = engine.savePrefix() + slot + ".json";
        for (int i = 0; i <= rpg::kBackupCount; ++i) {
            const auto time = saveTimestamp(rpg::generationPath(file, i));
            if (!time || !rpg::readGeneration(file, engine.saveProfile(), i)) continue;
            slots.push_back({slot, *time});
            break;
        }
    }
    // A readable save can reference a removed map or incompatible project
    // data. Try each slot with its own backup chain, retaining slot order on ties.
    std::ranges::stable_sort(slots, std::greater{}, &Candidate::time);
    for (const auto& candidate : slots) {
        if (engine.loadSlot(candidate.slot)) return true;
        log::warn("Continue: could not restore {}", candidate.slot);
    }
    return false;
}
} // namespace
GameFlow::GameFlow(Engine& e, GameManifest m) : engine_(e), manifest_(std::move(m)) {
    auto& reg = e.scene().registry();
    reloadItems();
    for (auto p : e.players()) {
        (void)reg.get_or_emplace<rpg::Inventory>(p);
        if (manifest_.systems.stats) continue; // initialized by startProject
        if (auto sheet = rpg::StatSheet::fromRecords(e.records()); sheet && sheet->size()) {
            reg.emplace_or_replace<rpg::Stats>(
                p, rpg::Stats{rpg::StatBlock(std::make_shared<rpg::StatSheet>(std::move(*sheet)))});
        }
    }
    HudDesc hud;
    if (manifest_.systems.combat) hud.abilities = e.hud().abilities;
    hud.enabled = true;
    if (manifest_.systems.actors) hud.boss = e.hud().boss;
    e.setHud(hud);
    e.enableAutosave(!manifest_.training);
    initial_ = e.saveData();
#if OBSKUR_EDITOR
    e.startCapture();
#endif
    title();
}
GameFlow::~GameFlow() = default;
void GameFlow::title() {
    auto& root = menu(engine_, "title");
    root.add<ui::Label>("title", manifest_.title).colour = "accent";
    root.add<ui::Button>("new", "@flow.new", [this] { begin(false); });
    if (!manifest_.training)
        root.add<ui::Button>("load", "@save.load", [this] { engine_.saveScreen(true); });
    root.add<ui::Button>("options", "@flow.options", [this] { pushOptionsScreen(engine_); });
}
void GameFlow::begin(bool resume) {
    auto& e = engine_;
    if (resume) {
        if (!continueCampaign(e)) {
            if (auto* top = e.uiStack().top(); top && top->name() == "game_over") {
                if (auto* heading = dynamic_cast<ui::Label*>(top->root().find("heading")))
                    heading->setText("@save.load_error");
            }
            return;
        }
    } else {
        if (started_ && !e.restoreData(initial_)) return;
#if OBSKUR_SCRIPTING
        if (!manifest_.startScript.empty()) {
            auto code = e.assets().vfs().readText(manifest_.startScript);
            std::string why;
            if (!code || !e.scripts()->startChunk(*code, "@" + manifest_.startScript, &why)) {
                log::error("Cannot run {}: {}", manifest_.startScript, why);
                return;
            }
        }
#endif
    }
    started_ = true;
    e.uiStack().popLater();
}
void GameFlow::pause() {
    auto& root = menu(engine_, "pause", true);
    root.add<ui::Button>("resume", "@flow.resume", [this] { engine_.uiStack().popLater(); });
    if (manifest_.training) {
        root.add<ui::Button>("retry", "@flow.retry", [this] { begin(false); });
    } else {
        root.add<ui::Button>("journal", "@journal.title", [this] { pushJournalScreen(engine_); });
        root.add<ui::Button>("character", "@flow.character", [this] {
            auto players = engine_.players();
            if (players.empty()) return;
            CharacterScreenDesc d;
            d.actor = players.front();
            d.items = items_;
            pushCharacterScreen(engine_, d);
        });
    }
    root.add<ui::Button>("options", "@flow.options", [this] { pushOptionsScreen(engine_); });
    if (!manifest_.training)
        root.add<ui::Button>("save", "@save.write", [this] { engine_.saveScreen(false); });
    if (!manifest_.training)
        root.add<ui::Button>("load", "@save.load", [this] { engine_.saveScreen(true); });
    root.add<ui::Button>("title", "@flow.title", [this] {
        engine_.uiStack().close(engine_.uiStack().top());
        title();
    });
}
void GameFlow::finish(bool victory) {
    auto& root = menu(engine_, victory ? "credits" : "game_over");
    root.add<ui::Label>("heading", victory ? manifest_.credits : "@flow.over");
    if (manifest_.training)
        root.add<ui::Button>("retry", "@flow.retry", [this] { begin(false); });
    else if (!victory)
        root.add<ui::Button>("continue", "@flow.continue", [this] { begin(true); });
    root.add<ui::Button>("title", "@flow.title", [this] {
        engine_.uiStack().close(engine_.uiStack().top());
        title();
    });
}
void GameFlow::update() {
    auto& e = engine_;
    if (!e.uiStack().empty() || e.cutscene().active() || e.transitioning()) return;
    started_ = true;
    if (e.world().flag("game.credits")) {
        finish(true);
        return;
    }
    auto& reg = e.scene().registry();
    auto party = e.players();
    const auto leader = party.empty() ? entt::null : party.front();
    for (auto actor : reg.view<rpg::PartyMember>()) party.push_back(actor);
    if (e.world().flag("game.over") ||
        (!party.empty() &&
         std::ranges::all_of(party, [&](auto actor) { return reg.all_of<rpg::Dead>(actor); }))) {
        finish(false);
        return;
    }
    const auto& input = e.scene().input();
    if (input.pressed("pause")) {
        pause();
        return;
    }
    if (!items_ || manifest_.training || leader == entt::null || reg.all_of<rpg::Dead>(leader))
        return;
    if (input.pressed("quick1"))
        useQuickItem(e, leader, *items_, 0);
    else if (input.pressed("quick2"))
        useQuickItem(e, leader, *items_, 1);
}
} // namespace obskur

void obskur::GameFlow::reloadItems() {
    auto& e = engine_;
    if (auto lib = rpg::ItemLibrary::fromRecords(e.records())) {
        containers_.reset();

        items_ = std::make_shared<rpg::ItemLibrary>(std::move(*lib));
        containers_ = std::make_unique<rpg::ItemSystems>(e.scene(), items_, &e.world());
        e.quests().setRewards({items_, {}});
        DialogueDesc d;
        d.items = items_;
        e.dialogue().setDesc(d);
#if OBSKUR_SCRIPTING
        if (e.scripts()) e.scripts()->setItems(items_.get());
#endif
    }
}
