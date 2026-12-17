#pragma once
// M14.4. The director owns presentation and input. Lua owns command order.
#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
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
    void input(bool confirm, bool cancel, float dt);
    void draw(ui::DrawList&, glm::ivec2 size) const;
    bool command(std::string_view op, entt::entity actor, std::string_view arg, float x, float y,
                 float z);

private:
    Engine& engine_;
    bool active_ = false, skip_ = false, confirm_ = false, letterbox_ = false;
    float bars_ = 0, fade_ = 0, held_ = 0;
    glm::vec2 cameraStart_{};
};
} // namespace obskur
