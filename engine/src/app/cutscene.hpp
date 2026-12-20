#pragma once
// M14.4. The director owns presentation and input. Lua owns command order.
#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <memory>
#include <string>
#include <string_view>
namespace obskur {
class Engine;
namespace ui {
class DrawList;
}
class CutsceneDirector {
public:
    explicit CutsceneDirector(Engine& engine) : engine_(engine) {}
    bool active() const { return active_; }
    bool skipping() const { return skip_; }
    void skip() {
        if (active_) skip_ = true;
    }
    // An authored timeline uses fixed steps and shares the same input lock as Lua.
    bool playTimeline(std::string_view id);
    bool timelineActive() const { return timeline_ != nullptr; }
    const std::string& timelineError() const { return error_; }
    void stepTimeline();
    void input(bool confirm, bool cancel, float dt);
    void draw(ui::DrawList&, glm::ivec2 size) const;
    bool command(std::string_view op, entt::entity actor, std::string_view arg, float x, float y,
                 float z);

private:
    struct Playback;
    std::shared_ptr<Playback> timeline_;
    std::string error_;
    void releaseTimeline();
    Engine& engine_;
    bool active_ = false, skip_ = false, confirm_ = false, letterbox_ = false;
    float bars_ = 0, fade_ = 0, held_ = 0;
    glm::vec2 cameraStart_{};
};
} // namespace obskur
