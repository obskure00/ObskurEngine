#pragma once

// The scene's camera rig (ARCHITECTURE.md §4.7, §20; roadmap M3.8): follows an entity with a
// deadzone and a lookahead. It lives in the simulation, so it steps with the fixed step, is
// interpolated by the renderer like any transform (§9.2) and replays bit for bit.
//
// Positions are in projected world pixels, (x − y, (x + y)/2 − z) with y pointing down: the
// rig's position is the point at the centre of the view (Engine's Camera).

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>

#include <optional>

namespace obskur::scene {

struct FollowDesc {
    // Half the size of the box around the view's centre that the focus moves in freely; the
    // camera moves only to keep it inside.
    glm::vec2 deadzone{24.0f, 16.0f};
    // How far ahead of the target, along its projected direction of motion, the focus is.
    float lookahead = 12.0f;
    // How fast the lookahead offset moves to a new direction, in projected pixels per second.
    float lookaheadSpeed = 48.0f;
    // Added to the target's projected foot point: (0, −12) aims at the chest of a 24-unit body.
    glm::vec2 offset{0.0f, -12.0f};
};

class CameraRig {
public:
    // Follows target from the next step; the camera jumps to it now.
    void follow(entt::entity target, glm::vec2 targetPoint, FollowDesc desc = {});
    void stopFollowing() { target_.reset(); }
    std::optional<entt::entity> target() const { return target_; }
    const FollowDesc& desc() const { return desc_; }

    glm::vec2 position() const { return position_; }
    glm::vec2 previous() const { return previous_; }
    glm::vec2 lookaheadOffset() const { return lookahead_; }
    // The position for a frame between the previous and the current step.
    glm::vec2 interpolate(float alpha) const { return previous_ + (position_ - previous_) * alpha; }
    // Moves the camera without interpolating the jump (teleports, scene starts).
    void jumpTo(glm::vec2 position);

    // One fixed step: target is the target's projected foot point, velocity its projected
    // velocity in pixels per second. Scene::step calls it in the camera phase.
    void update(glm::vec2 target, glm::vec2 velocity, float dt);
    // Remembers the position for interpolation; Scene::step calls it before the phases.
    void beginStep() { previous_ = position_; }

    // Screen shake (§15.6, roadmap M12.7): for `seconds` the view jumps by up to `pixels` whole
    // pixels, fading out. A stronger shake replaces a weaker one. The pattern depends only on
    // the steps since it started, so replays shake the same way.
    void shake(float pixels, float seconds);
    // This step's offset in whole pixels (zero when still); advanced by stepShake.
    glm::vec2 shakeOffset() const { return shakeOffset_; }
    void stepShake(float dt);

private:
    std::optional<entt::entity> target_;
    FollowDesc desc_{};
    glm::vec2 position_{0.0f, 0.0f};
    glm::vec2 previous_{0.0f, 0.0f};
    glm::vec2 lookahead_{0.0f, 0.0f};
    float shakePixels_ = 0.0f;
    float shakeLeft_ = 0.0f;
    float shakeTotal_ = 0.0f;
    unsigned shakeStep_ = 0;
    glm::vec2 shakeOffset_{0.0f, 0.0f};
};

} // namespace obskur::scene
