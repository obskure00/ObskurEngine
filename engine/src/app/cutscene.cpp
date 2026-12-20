#include "app/cutscene.hpp"
#include "app/engine.hpp"
#include "core/projection.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/dialogue/npc.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include <algorithm>
namespace obskur {
namespace {
struct PriorRoute {
    rpg::NavMover mover;
};
} // namespace
void CutsceneDirector::input(bool confirm, bool cancel, float dt) {
    confirm_ = engine_.scene().input().pressed("confirm");
    held_ = confirm && active_ ? held_ + dt : 0;
    if (cancel || held_ >= 0.65f) skip();
    bars_ = std::clamp(bars_ + (letterbox_ ? dt : -dt) * 5, 0.f, 1.f);
}
void CutsceneDirector::draw(ui::DrawList& list, glm::ivec2 size) const {
    int h = int(bars_ * float(size.y) / 10);
    if (h > 0) {
        list.rect({{0, 0}, {size.x, h}}, {0, 0, 0, 255});
        list.rect({{0, size.y - h}, {size.x, h}}, {0, 0, 0, 255});
    }
    if (fade_ > 0) list.rect({{0, 0}, size}, {0, 0, 0, static_cast<std::uint8_t>(255 * fade_)});
}
bool CutsceneDirector::command(std::string_view op, entt::entity actor, std::string_view arg,
                               float x, float y, float z) {
    auto& scene = engine_.scene();
    auto& camera = scene.camera();
    auto& reg = scene.registry();
    if (op == "timeline") return playTimeline(arg);
    if (op == "timeline_active") return timelineActive();
    if (op == "timeline_ok") return !timelineActive() && error_.empty();
    if (op == "begin") {
        if (active_) return false;
        active_ = letterbox_ = true;
        held_ = 0;
        return true;
    }
    if (!active_) return false;
    if (op == "end") {
        releaseTimeline();
        active_ = letterbox_ = skip_ = false;
        fade_ = 0;
        engine_.setScriptLine(entt::null, "");
        return true;
    }
    if (op == "skip") return skip_;
    if (op == "confirm") return confirm_;
    if (op == "dialogue") return engine_.dialogue().active();
    if (op == "letterbox") {
        letterbox_ = x > 0;
        return true;
    }
    if (op == "fade") {
        fade_ = std::clamp(x, 0.f, 1.f);
        return true;
    }
    if (op == "camera") {
        if (z == 0) {
            cameraStart_ = camera.position();
            camera.stopFollowing();
        }
        camera.jumpTo(cameraStart_ + (glm::vec2{x, y} - cameraStart_) * z);
        return true;
    }
    if (op == "say") {
        engine_.setScriptLine(actor, arg);
        return true;
    }
    if (!reg.valid(actor)) return false;
    const auto* t = reg.try_get<scene::Transform>(actor);
    if (!t) return false;
    glm::vec3 pos{t->x, t->y, t->z};
    if (op == "follow") {
        camera.follow(actor, project(pos), camera.desc());
        return true;
    }
    if (op == "talk") {
        auto players = reg.view<rpg::PlayerController>();
        entt::entity listener = players.empty() ? entt::null : players.front();
        return engine_.dialogue().talk(actor, listener, arg);
    }
    if (op == "move") {
        auto* map = engine_.terrainMap();
        if (!map) return false;
        auto grid = rpg::NavGrid::build(*map, {}, {});
        auto from = grid.locate(pos), to = grid.locate({x, y, pos.z});
        if (!from || !to) return false;
        auto path = rpg::findPath(grid, *from, *to);
        if (!path) return false;
        path->points.push_back({x, y, path->points.empty() ? pos.z : path->points.back().z});
        auto names = scene.systems().names(scene::Phase::Gameplay);
        if (std::find(names.begin(), names.end(), "steering") == names.end())
            rpg::addSteering(scene);
        if (auto* previous = reg.try_get<rpg::NavMover>(actor))
            reg.emplace_or_replace<PriorRoute>(actor, PriorRoute{*previous});
        auto& mover = reg.get_or_emplace<rpg::NavMover>(actor);
        mover.speed = std::max(1.f, z);
        rpg::setPath(mover, std::move(path->points));
        return true;
    }
    if (op == "moving") {
        auto* m = reg.try_get<rpg::NavMover>(actor);
        return m && !m->arrived;
    }
    if (op == "stop") {
        if (auto* m = reg.try_get<rpg::NavMover>(actor); m && !m->path.empty()) {
            auto dest = m->path.back();
            if (auto* previous = reg.try_get<PriorRoute>(actor)) {
                *m = std::move(previous->mover);
                reg.remove<PriorRoute>(actor);
            } else
                reg.remove<rpg::NavMover>(actor);
            if (auto* body = reg.try_get<physics::Body>(actor)) body->velocity = {};
            scene.teleport(actor, dest);
        }
        return true;
    }
    auto* anim = reg.try_get<anim::Animator>(actor);
    if (op == "face") {
        const auto facing = arg == "north"  ? scene::Facing::North
                            : arg == "east" ? scene::Facing::East
                            : arg == "west" ? scene::Facing::West
                                            : scene::Facing::South;
        if (auto* player = reg.try_get<rpg::PlayerController>(actor)) player->facing = facing;
        if (anim) anim->direction = anim::directionOf(facing);
        return true;
    }
    if (!anim) return false;
    if (op == "anim") {
        anim->play(arg);
        return true;
    }
    return op == "playing" && anim->playing && !anim->finished && anim->cycles == 0;
}
} // namespace obskur
