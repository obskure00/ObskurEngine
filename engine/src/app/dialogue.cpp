#include "app/dialogue.hpp"
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include "app/engine.hpp"
#include "core/log.hpp"
#include "core/projection.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/items/items.hpp"
#include "rpg/state/reputation.hpp"
#include "sim/assets/image.hpp"
#include "sim/data/records.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "ui/screen.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <variant>

namespace obskur {
namespace {

constexpr std::size_t kMaxChoices = 6;
constexpr int kPortraitSize = 32;

std::string textOf(const rpg::InkValue& v) {
    if (const auto* s = std::get_if<std::string>(&v)) return *s;
    return {};
}

std::int64_t integerOf(const rpg::InkValue& v, std::int64_t fallback) {
    if (const auto* i = std::get_if<std::int64_t>(&v)) return *i;
    if (const auto* d = std::get_if<double>(&v)) return static_cast<std::int64_t>(*d);
    return fallback;
}

bool truthy(const rpg::InkValue& v) {
    if (const auto* b = std::get_if<bool>(&v)) return *b;
    if (const auto* i = std::get_if<std::int64_t>(&v)) return *i != 0;
    if (const auto* d = std::get_if<double>(&v)) return *d != 0.0;
    return !std::get<std::string>(v).empty();
}

} // namespace

DialogueDirector::DialogueDirector(Engine& engine) : engine_(engine) {
    attachScene();
}

DialogueDirector::~DialogueDirector() {
    detachScene();
}

void DialogueDirector::attachScene() {
    if (attached_) return;
    attached_ = true;
    auto& events = engine_.scene().events();
    events.sink<rpg::Interacted>().connect<&DialogueDirector::onInteracted>(*this);
    // Queues for what it sends from handlers (entt's dispatcher must not grow while delivering).
    (void)events.sink<rpg::Talked>();
    (void)events.sink<rpg::DialogueEnded>();
    (void)events.sink<rpg::PickedUp>();
}

void DialogueDirector::detachScene() {
    if (!attached_) return;
    detaching_ = true;
    end();
    detaching_ = false;
    attached_ = false;
    engine_.scene().events().sink<rpg::Interacted>().disconnect<&DialogueDirector::onInteracted>(
        *this);
}

std::shared_ptr<rpg::InkStory> DialogueDirector::story(std::string_view path) {
    if (const auto it = stories_.find(path); it != stories_.end()) return it->second;
    std::shared_ptr<rpg::InkStory> story;
    if (const auto text = engine_.assets().vfs().readText(path)) {
        std::string error;
        story = rpg::InkStory::fromJson(*text, &error);
        if (!story) log::warn("dialogue: {}: {}", path, error);
    }
    stories_.emplace(std::string(path), story);
    return story;
}

const rpg::NpcDef* DialogueDirector::npcDef(std::string_view id) const {
    if (id.empty()) return nullptr;
    return engine_.records().find<rpg::NpcDef>(id);
}

void DialogueDirector::bind(std::string name, rpg::InkRunner::ExternalFunction function) {
    if (runner_) runner_->bind(name, function);
    functions_[std::move(name)] = std::move(function);
}

void DialogueDirector::bindStock(rpg::InkRunner& runner) {
    using Args = std::span<const rpg::InkValue>;
    runner.bind("set_flag", [this](Args a) -> std::optional<rpg::InkValue> {
        if (!a.empty() && !textOf(a[0]).starts_with(rpg::Reputation::prefix) &&
            !textOf(a[0]).starts_with(rpg::Crafting::prefix))
            engine_.world().setFlag(textOf(a[0]), a.size() < 2 || truthy(a[1]));
        return std::nullopt;
    });
    runner.bind("flag", [this](Args a) -> std::optional<rpg::InkValue> {
        return rpg::InkValue{!a.empty() && engine_.world().flag(textOf(a[0]))};
    });
    runner.bind("standing", [this](Args a) -> std::optional<rpg::InkValue> {
        const auto* rep = engine_.reputation();
        const auto score =
            rep && a.size() == 1 ? rep->standing(engine_.world(), textOf(a[0])) : std::nullopt;
        return rpg::InkValue{std::int64_t{score.value_or(0)}};
    });
    runner.bind("change_standing", [this](Args a) -> std::optional<rpg::InkValue> {
        const auto* delta = a.size() == 2 ? std::get_if<std::int64_t>(&a[1]) : nullptr;
        return rpg::InkValue{delta && engine_.changeStanding(textOf(a[0]), *delta)};
    });
    runner.bind("play_sfx", [this](Args a) -> std::optional<rpg::InkValue> {
        if (!a.empty()) engine_.playSound(textOf(a[0]), scene::AudioBus::Sfx);
        return std::nullopt;
    });
    const auto inventory = [this]() -> rpg::Inventory* {
        auto& reg = engine_.scene().registry();
        const entt::entity e = request_.listener;
        return reg.valid(e) ? reg.try_get<rpg::Inventory>(e) : nullptr;
    };
    runner.bind("gather", [this, inventory](Args a) -> std::optional<rpg::InkValue> {
        auto* bag = inventory();
        auto* crafting = engine_.crafting();
        bool ok = bag && crafting && a.size() == 1 &&
                  crafting->gather(*bag, engine_.world(), textOf(a[0])) == rpg::Gather::Harvested;
        if (ok) engine_.quests().refresh();
        return rpg::InkValue{ok};
    });
    runner.bind("craft", [this, inventory](Args a) -> std::optional<rpg::InkValue> {
        auto* bag = inventory();
        auto* crafting = engine_.crafting();
        bool ok = bag && crafting && a.size() == 1 &&
                  crafting->craft(*bag, textOf(a[0])) == rpg::Exchange::Applied;
        if (ok) engine_.quests().refresh();
        return rpg::InkValue{ok};
    });
    runner.bind("has_item", [inventory](Args a) -> std::optional<rpg::InkValue> {
        const rpg::Inventory* inv = inventory();
        const auto n = a.size() > 1 ? integerOf(a[1], 1) : 1;
        return rpg::InkValue{inv != nullptr && !a.empty() &&
                             inv->has(textOf(a[0]), static_cast<int>(n))};
    });
    runner.bind("give_item", [this, inventory](Args a) -> std::optional<rpg::InkValue> {
        rpg::Inventory* inv = inventory();
        if (inv == nullptr || a.empty() || !desc_.items) return rpg::InkValue{false};
        const auto n = static_cast<int>(a.size() > 1 ? integerOf(a[1], 1) : 1);
        const int left = inv->add(*desc_.items, textOf(a[0]), n);
        if (left < n) {
            engine_.scene().events().enqueue(rpg::PickedUp{
                .collector = request_.listener, .item = textOf(a[0]), .count = n - left});
        }
        return rpg::InkValue{left == 0};
    });
    runner.bind("take_item", [inventory](Args a) -> std::optional<rpg::InkValue> {
        rpg::Inventory* inv = inventory();
        if (inv == nullptr || a.empty()) return rpg::InkValue{false};
        const auto n = static_cast<int>(a.size() > 1 ? integerOf(a[1], 1) : 1);
        if (!inv->has(textOf(a[0]), n)) return rpg::InkValue{false};
        inv->remove(textOf(a[0]), n);
        return rpg::InkValue{true};
    });
    runner.bind("gold", [this, inventory](Args) -> std::optional<rpg::InkValue> {
        const rpg::Inventory* inv = inventory();
        if (inv == nullptr) return rpg::InkValue{std::int64_t{0}};
        const auto it = inv->purse().find(desc_.currency);
        return rpg::InkValue{it != inv->purse().end() ? it->second : std::int64_t{0}};
    });
    runner.bind("open_shop", [this](Args a) -> std::optional<rpg::InkValue> {
        if (a.empty()) return rpg::InkValue{false};
        pendingShop_ = textOf(a[0]);
        return rpg::InkValue{true};
    });
    // Quests (M14.3); Ink reads stages as quest__<id>__stage.
    runner.bind("start_quest", [this](Args a) -> std::optional<rpg::InkValue> {
        return rpg::InkValue{!a.empty() && engine_.quests().start(textOf(a[0]))};
    });
    runner.bind("advance_quest", [this](Args a) -> std::optional<rpg::InkValue> {
        return rpg::InkValue{!a.empty() && engine_.quests().advance(textOf(a[0]))};
    });
    runner.bind("complete_objective", [this](Args a) -> std::optional<rpg::InkValue> {
        return rpg::InkValue{a.size() > 1 &&
                             engine_.quests().completeObjective(textOf(a[0]), textOf(a[1]))};
    });
    for (const auto& [name, fn] : functions_) runner.bind(name, fn);
}

bool DialogueDirector::talk(entt::entity npc, entt::entity listener, std::string_view knot) {
    auto& reg = engine_.scene().registry();
    const auto* n = reg.valid(npc) ? reg.try_get<rpg::Npc>(npc) : nullptr;
    if (n == nullptr) return false;
    const rpg::NpcDef* def = npcDef(n->def);
    DialogueRequest request;
    request.story = !n->story.empty() ? n->story : def != nullptr ? def->story : std::string();
    request.knot = !n->knot.empty() ? n->knot : def != nullptr ? def->knot : std::string();
    if (!knot.empty()) request.knot = knot;
    request.speaker = npc;
    request.listener = listener;
    request.npc = n->def;
    if (def && !def->shop.empty() && request.story.empty())
        return engine_.openShop(def->shop, listener);
    if (request.story.empty()) {
        log::warn("dialogue: npc {} has no story", n->def);
        return false;
    }
    if (!start(request)) return false;
    engine_.scene().events().enqueue(rpg::Talked{.actor = listener, .npc = npc, .def = n->def});
    return true;
}

void DialogueDirector::onInteracted(const rpg::Interacted& hit) {
    if (active()) return;
    if (hit.kind == "save") {
        engine_.saveSlot("autosave");
        engine_.saveScreen(false);
        return;
    }
    if (engine_.scene().registry().all_of<rpg::Npc>(hit.target)) talk(hit.target, hit.actor);
}

bool DialogueDirector::start(const DialogueRequest& request) {
    if (active()) {
        log::warn("dialogue: {} asked to start while another runs", request.story);
        return false;
    }
#if OBSKUR_EDITOR
    // Recompile on a new session so edited Ink takes effect without restarting.
    if (engine_.hasFlow()) stories_.erase(request.story);
#endif
    auto s = story(request.story);
    if (!s) return false;
    auto runner = std::make_unique<rpg::InkRunner>(s);
    if (!request.knot.empty() && !runner->jump(request.knot)) {
        log::warn("dialogue: {} has no knot {}", request.story, request.knot);
        return false;
    }
    request_ = request;
    runner_ = std::move(runner);
    bindStock(*runner_);
    runner_->bindWorldState(engine_.world());

    // The camera follows the speaker while it talks.
    auto& camera = engine_.scene().camera();
    cameraBefore_ = camera.target();
    auto& reg = engine_.scene().registry();
    if (reg.valid(request.speaker) && reg.all_of<scene::Transform>(request.speaker)) {
        const glm::vec2 position = camera.position();
        const auto& t = reg.get<scene::Transform>(request.speaker);
        camera.follow(request.speaker, project(glm::vec3{t.x, t.y, t.z}), camera.desc());
        camera.jumpTo(position); // ease over from where it was
    }

    speakerNpc_ = request.npc;
    const rpg::NpcDef* def = npcDef(speakerNpc_);
    portraitBase_ = def != nullptr ? def->portrait : std::string();
    blip_ = def != nullptr ? def->blip : std::string();
    blipEvery_ = def != nullptr ? def->blipEvery : 2.0;
    typewriter_ = ui::Typewriter(desc_.typewriter);
    view_ = {};
    view_.open = true;
    buildScreen();
    advance();
    return active();
}

void DialogueDirector::end() {
    if (!runner_) return;
    if (!runner_->error().empty()) log::warn("dialogue: {}", runner_->error());
    runner_.reset();
    if (screen_ != nullptr) engine_.uiStack().close(screen_);
    screen_ = nullptr;
    portrait_ = nullptr;
    name_ = nullptr;
    text_ = nullptr;
    choiceButtons_.clear();
    auto& camera = engine_.scene().camera();
    auto& reg = engine_.scene().registry();
    if (cameraBefore_ && reg.valid(*cameraBefore_) &&
        reg.all_of<scene::Transform>(*cameraBefore_)) {
        const glm::vec2 position = camera.position();
        const auto& t = reg.get<scene::Transform>(*cameraBefore_);
        camera.follow(*cameraBefore_, project(glm::vec3{t.x, t.y, t.z}), camera.desc());
        camera.jumpTo(position);
    }
    cameraBefore_.reset();
    engine_.scene().events().enqueue(
        rpg::DialogueEnded{.actor = request_.listener, .npc = request_.speaker});
    view_ = {};
    if (detaching_) {
        pendingShop_.clear();
        pendingCutscene_.clear();
        return;
    }
    if (auto* def = npcDef(request_.npc); def && pendingShop_.empty()) pendingShop_ = def->shop;
    if (!pendingShop_.empty()) engine_.openShop(std::exchange(pendingShop_, {}), request_.listener);
}

void DialogueDirector::buildScreen() {
    ui::Screen& screen = engine_.uiStack().push("dialogue");
    screen_ = &screen;
    screen.closeOnCancel = false;
    screen.anchor = ui::Anchor::Bottom;
    screen.margin = {.left = 4, .top = 0, .right = 4, .bottom = 4};
    const glm::ivec2 view = engine_.uiSafeArea().size;
    ui::Container& root = screen.root();
    root.flow = ui::Flow::Horizontal;
    root.background = "panel";
    root.size = {view.x - 8, 0};
    portrait_ = &root.add<ui::ImageBox>("dialogue.portrait", ui::Icon{});
    portrait_->size = {kPortraitSize, kPortraitSize};
    portrait_->visible = false;
    ui::Container& column = root.add<ui::Container>("dialogue.column", ui::Flow::Vertical);
    name_ = &column.add<ui::Label>("dialogue.name", "");
    name_->colour = "accent";
    text_ = &column.add<ui::Label>("dialogue.text", "");
    ui::Container& choices = column.add<ui::Container>("dialogue.choices", ui::Flow::Vertical);
    for (std::size_t i = 0; i < kMaxChoices; ++i) {
        auto& b = choices.add<ui::Button>("dialogue.choice" + std::to_string(i), "",
                                          [this, i] { pick(i); });
        b.visible = false;
        choiceButtons_.push_back(&b);
    }
    // Confirm finishes the typing, then moves on; while choices show, the buttons take it.
    screen.onUpdate = [this] {
        if (!active() || !view_.choices.empty()) return false;
        if (!engine_.scene().input().pressed("confirm")) return false;
        if (!typewriter_.done()) {
            typewriter_.finish();
        } else if (choicesPending_) {
            showChoices();
        } else {
            advance();
        }
        return true;
    };
}

void DialogueDirector::applyTags(const std::vector<std::string>& tags) {
    autoLine_ = false;
    std::string mood;
    for (const std::string& tag : tags) {
        const auto [key, value] = rpg::splitTag(tag);
        if (key == "speaker") {
            speakerNpc_ = std::string(value);
            const rpg::NpcDef* def = npcDef(speakerNpc_);
            portraitBase_ = def != nullptr ? def->portrait : std::string();
            blip_ = def != nullptr ? def->blip : std::string();
            blipEvery_ = def != nullptr ? def->blipEvery : 2.0;
        } else if (key == "portrait") {
            mood = std::string(value);
        } else if (key == "sfx" && !value.empty()) {
            engine_.playSound(value, scene::AudioBus::Sfx);
        } else if (key == "cutscene" && !value.empty() &&
                   value.find_first_not_of(
                       "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
                       std::string_view::npos) {
            pendingCutscene_ = value;
        } else if (key == "auto") {
            autoLine_ = true;
        }
    }
    // The name plate: the record's name, else the speaking entity's Name, else the tag.
    std::string name;
    if (const rpg::NpcDef* def = npcDef(speakerNpc_)) name = def->name;
    if (name.empty() && speakerNpc_ == request_.npc) {
        auto& reg = engine_.scene().registry();
        if (reg.valid(request_.speaker)) {
            if (const auto* n = reg.try_get<scene::Name>(request_.speaker)) name = n->name;
        }
    }
    if (name.empty()) name = speakerNpc_;
    view_.name = localise(name);
    view_.portrait = portraitBase_.empty() ? std::string() : rpg::portraitFor(portraitBase_, mood);
    if (name_ != nullptr) {
        name_->setText(view_.name);
        name_->visible = !view_.name.empty();
    }
    if (portrait_ != nullptr) {
        const auto icon = view_.portrait.empty() ? std::nullopt : engine_.uiImage(view_.portrait);
        portrait_->visible = icon.has_value();
        if (icon) {
            portrait_->icon = *icon;
            portrait_->size = {icon->src.z, icon->src.w};
        }
    }
}

void DialogueDirector::showLine(const rpg::InkLine& line) {
    applyTags(line.tags);
    view_.text = line.text;
    view_.choices.clear();
    for (ui::Button* b : choiceButtons_) b->visible = false;
    const ui::RichText rich = ui::parseRichText(localise(line.text));
    typewriter_.start(rich);
    blipCount_ = 0;
    autoWait_ = 0.0f;
    if (text_ != nullptr) {
        reflow(engine_.uiSafeArea().size.x);
        text_->setText(line.text);
        text_->reveal = 0;
    }
    view_.revealed = 0;
    view_.typing = !typewriter_.done();
}

void DialogueDirector::reflow(int width) {
    if (!screen_ || !engine_.uiStack().contains(screen_) || !text_) return;
    screen_->root().size.x = std::max(0, width - 8);
    const int portraitWidth = portrait_ && portrait_->visible ? kPortraitSize + 4 : 0;
    text_->wrapWidth = std::max(40, width - 16 - portraitWidth);
}

void DialogueDirector::showChoices() {
    choicesPending_ = false;
    const auto choices = runner_->choices();
    view_.choices.clear();
    for (std::size_t i = 0; i < choiceButtons_.size(); ++i) {
        ui::Button* b = choiceButtons_[i];
        b->visible = i < choices.size();
        if (b->visible) {
            b->text = choices[i].text;
            view_.choices.push_back(choices[i].text);
        }
    }
    if (choices.size() > choiceButtons_.size()) {
        log::warn("dialogue: {} choices, the screen shows {}", choices.size(),
                  choiceButtons_.size());
    }
    if (screen_ != nullptr && !choiceButtons_.empty()) screen_->setFocus(choiceButtons_.front());
}

void DialogueDirector::pick(std::size_t index) {
    if (!runner_ || index >= view_.choices.size()) return;
    if (history_.size() == 64) history_.erase(history_.begin());
    history_.push_back(view_.choices[index]);
    view_.choices.clear();
    for (ui::Button* b : choiceButtons_) b->visible = false;
    if (screen_ != nullptr) screen_->setFocus(static_cast<ui::Widget*>(nullptr));
    runner_->choose(index);
    advance();
}

void DialogueDirector::advance() {
    if (!runner_) return;
    // The next line with text; tags of empty lines (logic, sound cues) still apply.
    while (runner_->canContinue()) {
        rpg::InkLine line = runner_->next();
        if (!runner_->error().empty()) break;
        if (line.text.empty()) {
            applyTags(line.tags);
            continue;
        }
        showLine(line);
        choicesPending_ = !runner_->canContinue() && !runner_->choices().empty();
        return;
    }
    if (runner_->error().empty() && !runner_->choices().empty()) {
        showChoices();
        return;
    }
    end();
}

void DialogueDirector::update(float dt) {
    stepBarks(dt);
#if OBSKUR_SCRIPTING
    if (!active() && !pendingCutscene_.empty() && !engine_.cutscene().active() &&
        engine_.uiStack().empty()) {
        auto path = "scripts/cutscenes/" + std::exchange(pendingCutscene_, {}) + ".lua";
        auto chunk = engine_.assets().vfs().readText(path);
        std::string why;
        if (!chunk || !engine_.scripts() || !engine_.scripts()->startChunk(*chunk, path, &why))
            log::warn("cutscene {} failed: {}", path, why);
    }
#endif
    if (!runner_) return;
    // A screen closed from outside (a menu popped it) ends the session.
    if (screen_ == nullptr || !engine_.uiStack().contains(screen_)) {
        end();
        return;
    }
    if (engine_.cutscene().skipping()) {
        // Skip can reveal a decision, but only the player picks a branch.
        if (view_.choices.empty()) {
            if (choicesPending_) {
                typewriter_.finish();
                view_.typing = false;
                view_.revealed = typewriter_.visible();
                if (text_) text_->reveal = view_.revealed;
                showChoices();
            } else
                advance();
        }
        return;
    }
    if (!typewriter_.done()) {
        for (const ui::Typewriter::Event& e : typewriter_.update(dt)) {
            if (e.c == U' ' || blip_.empty()) continue;
            const auto every = static_cast<std::size_t>(std::max(1.0, std::round(blipEvery_)));
            if (blipCount_++ % every == 0) engine_.playSound(blip_, scene::AudioBus::Sfx);
        }
    }
    view_.revealed = typewriter_.visible();
    view_.typing = !typewriter_.done();
    if (text_ != nullptr) text_->reveal = typewriter_.visible();
    if (typewriter_.done()) {
        if (choicesPending_) {
            showChoices();
        } else if (autoLine_ && view_.choices.empty()) {
            autoWait_ += dt;
            if (autoWait_ >= desc_.autoSeconds) advance();
        }
    }
}

void DialogueDirector::stepBarks(float dt) {
    auto& reg = engine_.scene().registry();
    for (auto [e, bark] : reg.view<rpg::Bark>().each()) bark.age += dt;
    std::vector<entt::entity> done;
    for (auto [e, bark] : reg.view<rpg::Bark>().each()) {
        if (bark.age >= bark.seconds) done.push_back(e);
    }
    for (const entt::entity e : done) reg.remove<rpg::Bark>(e);

    // NPCs bark when a player is near and no one is talking.
    const auto players = engine_.players();
    for (auto [e, npc, t] : reg.view<rpg::Npc, scene::Transform>().each()) {
        npc.barkWait = std::max(0.0f, npc.barkWait - dt);
        if (active() || npc.barkWait > 0.0f || reg.all_of<rpg::Bark>(e)) continue;
        const rpg::NpcDef* def = npcDef(npc.def);
        if (def == nullptr) continue;
        const auto lines = rpg::barkLines(*def);
        if (lines.empty()) continue;
        const auto range = static_cast<float>(def->barkRange);
        bool near = false;
        for (const entt::entity p : players) {
            if (const auto* pt = reg.try_get<scene::Transform>(p)) {
                const float dx = pt->x - t.x;
                const float dy = pt->y - t.y;
                near = near || dx * dx + dy * dy <= range * range;
            }
        }
        if (!near) continue;
        engine_.bark(e, lines[npc.nextBark % lines.size()], desc_.barkSeconds);
        npc.nextBark = (npc.nextBark + 1) % lines.size();
        npc.barkWait = static_cast<float>(def->barkCooldown);
    }
}

} // namespace obskur
