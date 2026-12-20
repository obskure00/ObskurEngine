#include "app/cutscene.hpp"
#include "app/engine.hpp"
#include "audio/audio_engine.hpp"
#include "core/log.hpp"
#include "rpg/dialogue/timeline.hpp"
#include "sim/anim/animator.hpp"
#include "sim/scene/camera_rig.hpp"
#include <format>
#include <map>
#include <variant>

namespace obskur {
namespace {
using rpg::Cue;
using rpg::Track;
constexpr auto none = entt::null;
struct Slot {
    entt::entity actor = entt::null;
    audio::Bytes bytes;
    audio::VoiceId voice = audio::kNoVoice;
    std::optional<anim::Animator> prior;
    bool running = false;
};
} // namespace
struct CutsceneDirector::Playback {
    std::string id;
    rpg::Timeline cues;
    rpg::TimelinePlan plan;
    std::vector<Slot> slots;
    std::size_t next = 0;
    int tick = 0;
    bool talking = false;
    scene::CameraRig rig;
    glm::vec2 view{};

    std::string prepare(Engine& engine, std::string_view name) {
        const auto path = rpg::timelinePath(name);
        if (path.empty()) return "Invalid timeline ID";
        const auto& files = engine.assets().vfs();
        const auto source = files.readText(path);
        if (!source) return "Cannot read " + path;
        std::string error;
        auto draft = rpg::parseTimeline(*source, error);
        if (!draft) return error;
        id = name;
        cues = std::move(*draft);
        plan = rpg::compileTimeline(cues);
        slots.resize(cues.size());
        auto& reg = engine.scene().registry();
        std::map<std::string, audio::Bytes> cache;
        for (std::size_t i = 0; i < cues.size(); ++i) {
            const auto& c = cues[i];
            auto& s = slots[i];
            if (c.track == Track::Music || c.track == Track::Ambience || c.track == Track::Sound) {
                auto& bytes = cache[c.value];
                if (!bytes) {
                    auto data = files.read(c.value);
                    if (!data || data->empty()) return "Cannot read sound " + c.value;
                    bytes = std::make_shared<const std::vector<std::uint8_t>>(std::move(*data));
                }
                s.bytes = bytes;
            }
            if (c.track == Track::Move || c.track == Track::Animation || c.track == Track::Talk ||
                (c.track == Track::Speech && !c.actor.empty())) {
                for (auto [entity, label] : reg.view<scene::Name>().each()) {
                    if (label.name != c.actor) continue;
                    if (s.actor != none) return "Ambiguous actor " + c.actor;
                    s.actor = entity;
                }
                if (s.actor == none || !reg.all_of<scene::Transform>(s.actor))
                    return "Missing actor " + c.actor;
                if (c.track == Track::Animation && !reg.all_of<anim::Animator>(s.actor))
                    return "Missing animator " + c.actor;
            }
        }
        rig = engine.scene().camera();
        view = engine.camera().position;
        return {};
    }
    void stopVoice(Engine& e, Slot& s) {
        auto* audio = e.audio();
        if (audio && s.voice != audio::kNoVoice) {
            if (!audio->send(audio::Stop{s.voice})) {
                audio->pump();
                audio->send(audio::Stop{s.voice});
            }
            s.voice = audio::kNoVoice;
        }
    }
    void tween(Engine& e, const Cue& c, float fraction) {
        if (c.track == Track::Camera) {
            auto& camera = e.scene().camera();
            if (fraction == 0 && !camera.target()) camera.jumpTo(e.camera().position);
            e.cutscene().command("camera", none, "", float(c.x), float(c.y), fraction);
            e.camera().position = camera.position();
        } else if (c.track == Track::Fade) {
            e.cutscene().command("fade", none, "", c.value == "out" ? fraction : 1 - fraction, 0,
                                 0);
        }
    }
    void finish(Engine& e, std::size_t i) {
        auto& s = slots[i];
        if (!s.running) return;
        s.running = false;
        const auto& c = cues[i];
        auto& reg = e.scene().registry();
        stopVoice(e, s);
        if (c.track == Track::Move) e.cutscene().command("stop", s.actor, "", 0, 0, 0);
        if (c.track == Track::Speech) e.cutscene().command("say", none, "", 0, 0, 0);
        if (s.prior && reg.valid(s.actor)) {
            if (auto* a = reg.try_get<anim::Animator>(s.actor)) *a = std::move(*s.prior);
        }
        tween(e, c, 1);
    }
    bool start(Engine& e, std::size_t i) {
        auto& s = slots[i];
        const auto& c = cues[i];
        auto& director = e.cutscene();
        auto& reg = e.scene().registry();
        if (s.actor != none && !reg.valid(s.actor)) return false;
        if (c.track == Track::Talk) {
            director.command("fade", none, "", 0, 0, 0);
            talking = director.command("talk", s.actor, c.value, 0, 0, 0);
            return talking;
        }
        if (c.track == Track::Reward) {
            auto& world = e.world();
            const auto marker = "timeline." + id + ".grant." + c.grant;
            if (world.flag(marker)) return true;
            auto current = world.get(c.value);
            if (current && !std::holds_alternative<std::int64_t>(*current)) return false;
            world.setFlag(marker, true);
            world.add(c.value, c.amount);
            return true;
        }
        if (c.track == Track::Move &&
            !director.command("move", s.actor, "", float(c.x), float(c.y), float(c.speed)))
            return false;
        if (!director.skipping()) {
            if (c.track == Track::Animation) {
                auto* a = reg.try_get<anim::Animator>(s.actor);
                if (!a) return false;
                s.prior = *a;
                if (!director.command("anim", s.actor, c.value, 0, 0, 0)) return false;
            }
            if (c.track == Track::Speech) director.command("say", s.actor, c.value, 0, 0, 0);
            if (s.bytes && e.audio()) {
                auto bus = c.track == Track::Music      ? scene::AudioBus::Music
                           : c.track == Track::Ambience ? scene::AudioBus::Ambience
                                                        : scene::AudioBus::Sfx;
                s.voice = e.audio()->newVoice();
                if (!e.audio()->send(audio::Play{.voice = s.voice,
                                                 .data = s.bytes,
                                                 .bus = bus,
                                                 .loop = c.track != Track::Sound}))
                    return false;
            }
        }
        s.running = true;
        tween(e, c, 0);
        return true;
    }
};

bool CutsceneDirector::playTimeline(std::string_view id) {
    if (active_ || engine_.dialogue().active() || !engine_.uiStack().empty()) {
        error_ = "Close the menu or finish the active sequence first";
        return false;
    }
    auto run = std::make_shared<Playback>();
    error_ = run->prepare(engine_, id);
    if (!error_.empty()) {
        log::warn("Timeline: {}", error_);
        return false;
    }
    if (!command("begin", none, "", 0, 0, 0)) return false;
    timeline_ = std::move(run);
    return true;
}

void CutsceneDirector::releaseTimeline() {
    auto run = std::move(timeline_);
    if (!run) return;
    if ((run->talking || run->next < run->plan.events.size()) && error_.empty())
        error_ = "Timeline interrupted";
    if (run->talking && engine_.dialogue().active()) engine_.dialogue().end();
    for (std::size_t i = 0; i < run->slots.size(); ++i) run->finish(engine_, i);
    auto& rig = engine_.scene().camera();
    rig = run->rig;
    if (rig.target() && !engine_.scene().registry().valid(*rig.target())) rig.stopFollowing();
    engine_.camera().position = run->view;
}

void CutsceneDirector::stepTimeline() {
    auto run = timeline_;
    if (!run) return;
    if (skip_)
        for (auto& slot : run->slots) run->stopVoice(engine_, slot);
    if (run->talking && engine_.dialogue().active()) return;
    run->talking = false;
    if (!engine_.uiStack().empty()) return;
    auto& events = run->plan.events;
    while (run->next < events.size() && (skip_ || events[run->next].tick <= run->tick)) {
        auto ev = events[run->next++];
        if (!ev.start)
            run->finish(engine_, ev.cue);
        else if (!run->start(engine_, ev.cue)) {
            error_ = std::format("Timeline {} failed at cue {}", run->id, ev.cue + 1);
            log::warn("{}", error_);
            command("end", none, "", 0, 0, 0);
            return;
        }
        if (run != timeline_ || run->talking) return;
    }
    if (run->next == events.size()) {
        error_.clear();
        command("end", none, "", 0, 0, 0);
        return;
    }
    for (std::size_t i = 0; i < run->slots.size(); ++i) {
        if (!run->slots[i].running) continue;
        const auto& c = run->cues[i];
        if (run->tick > c.at) run->tween(engine_, c, float(run->tick - c.at) / float(c.duration));
    }
    ++run->tick;
}
} // namespace obskur
