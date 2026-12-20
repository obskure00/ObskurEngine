#pragma once

// Dialogue sessions, the stock dialogue screen and barks (ARCHITECTURE.md §15.5, §15.8, roadmap
// M14.2). The Engine owns one DialogueDirector (Engine::dialogue()).
//
// - A session plays one Ink story (rpg::InkRunner, bound to the world state) from a knot. While
//   it runs, the dialogue screen is open, so the world sees no player input (it keeps running),
//   and the camera follows the speaker instead of the player.
// - The screen: a box along the bottom with a portrait, a name plate, the line typing out with
//   speaker blips, and the choices once a line that offers them has typed. Confirm finishes the
//   typing, then moves on; a choice is picked with the menu controls. Tags on a line:
//   #speaker:<npc record id> (name, portrait, blip), #portrait:<mood or path>, #sfx:<sound>,
//   #auto (moves on by itself after a moment).
// - Talking: interacting with an entity that has an rpg::Npc starts its record's knot.
// - Barks: Engine::bark() shows a line over an entity's head; NPCs with barks say the next one
//   when a player comes within their range, at most once per cooldown.
// - External functions: set_flag(key, on), flag(key), play_sfx(path) always; has_item(item),
//   give_item(item, count), take_item(item, count) and gold() on the listener's inventory when
//   DialogueDesc::items is set; start_quest(id), advance_quest(id) and
//   complete_objective(id, name) on Engine::quests(); anything else through bind().

#include "rpg/dialogue/ink.hpp"
#include "rpg/dialogue/npc.hpp"
#include "ui/rich_text.hpp"

#include <entt/entity/entity.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {
class ItemLibrary;
struct Interacted;
} // namespace obskur::rpg
namespace obskur::ui {
class Button;
class Container;
class ImageBox;
class Label;
class Screen;
} // namespace obskur::ui

namespace obskur {

class Engine;

struct DialogueDesc {
    std::shared_ptr<const rpg::ItemLibrary> items; // for the item functions; may be null
    std::string currency = "gold";                 // what gold() counts
    ui::TypewriterSettings typewriter{};
    float autoSeconds = 1.2f; // an #auto line waits this long once typed
    float barkSeconds = 3.0f;
};

struct DialogueRequest {
    std::string story;                   // a .ink.json
    std::string knot;                    // empty: from the start
    entt::entity speaker = entt::null;   // who talks (camera, default name plate)
    entt::entity listener = entt::null;  // the player (item functions)
    std::string npc;                     // the speaker's NpcDef id, if any
};

// What the dialogue screen shows now, for tests and tools.
struct DialogueView {
    bool open = false;
    std::string name;
    std::string text;
    std::size_t revealed = 0; // characters typed so far
    bool typing = false;
    std::vector<std::string> choices; // shown now
    std::string portrait;             // the image path, if any
};

class DialogueDirector {
public:
    explicit DialogueDirector(Engine& engine);
    ~DialogueDirector();
    DialogueDirector(const DialogueDirector&) = delete;
    DialogueDirector& operator=(const DialogueDirector&) = delete;

    void setDesc(DialogueDesc desc) { desc_ = std::move(desc); }
    const DialogueDesc& desc() const { return desc_; }

    // Starts a session; false (logged) when one is running or the story does not load.
    bool start(const DialogueRequest& request);
    // Talks to an entity with an Npc component, as interacting with it does.
    bool talk(entt::entity npc, entt::entity listener, std::string_view knot = {});
    void end();
    bool active() const { return runner_ != nullptr; }
    const DialogueView& view() const { return view_; }
    rpg::InkRunner* runner() { return runner_.get(); }

    // An external function bound in every session from now on.
    void bind(std::string name, rpg::InkRunner::ExternalFunction function);

    // Called by the engine every fixed step, after the menus took their input.
    void update(float dt);
    void reflow(int width);
    // The engine calls these around replacing its scene: a session ends with the old scene.
    void detachScene();
    void attachScene();

    // The story at a path, compiled once (null when it does not load).
    std::shared_ptr<rpg::InkStory> story(std::string_view path);

    const DialogueRequest& request() const { return request_; }
    const std::vector<std::string>& history() const { return history_; }
    void invalidateStories() { stories_.clear(); }
    void onInteracted(const rpg::Interacted& hit);

private:
    void buildScreen();
    void advance();
    void showLine(const rpg::InkLine& line);
    void showChoices();
    void pick(std::size_t index);
    void applyTags(const std::vector<std::string>& tags);
    const rpg::NpcDef* npcDef(std::string_view id) const;
    void bindStock(rpg::InkRunner& runner);
    void stepBarks(float dt);

    Engine& engine_;
    DialogueDesc desc_;
    std::map<std::string, std::shared_ptr<rpg::InkStory>, std::less<>> stories_;
    std::map<std::string, rpg::InkRunner::ExternalFunction, std::less<>> functions_;

    // The session.
    std::unique_ptr<rpg::InkRunner> runner_;
    DialogueRequest request_;
    std::optional<entt::entity> cameraBefore_;
    std::string speakerNpc_;    // the NpcDef id the current line is said by
    std::string portraitBase_;  // that NPC's portrait
    std::string blip_;
    double blipEvery_ = 2.0;
    std::size_t blipCount_ = 0;
    ui::Typewriter typewriter_;
    bool autoLine_ = false;
    float autoWait_ = 0.0f;
    bool choicesPending_ = false; // the line typing now is followed by choices
    DialogueView view_;

    // The screen's widgets (owned by the screen).
    std::string pendingShop_, pendingCutscene_;
    std::vector<std::string> history_;
    bool detaching_ = false;
    bool attached_ = false;
    ui::Screen* screen_ = nullptr;
    ui::ImageBox* portrait_ = nullptr;
    ui::Label* name_ = nullptr;
    ui::Label* text_ = nullptr;
    std::vector<ui::Button*> choiceButtons_;
};

} // namespace obskur
