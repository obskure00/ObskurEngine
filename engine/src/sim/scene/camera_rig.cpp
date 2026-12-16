#include "sim/scene/camera_rig.hpp"

#include <glm/geometric.hpp>

#include <cmath>

namespace obskur::scene {
namespace {

// Moves v towards goal by at most maxStep (a straight line, so it is exact and deterministic).
glm::vec2 moveTowards(glm::vec2 v, glm::vec2 goal, float maxStep) {
    const glm::vec2 d = goal - v;
    const float len = std::sqrt(d.x * d.x + d.y * d.y);
    if (len <= maxStep || len == 0.0f) return goal;
    return v + d * (maxStep / len);
}

} // namespace

void CameraRig::follow(entt::entity target, glm::vec2 targetPoint, FollowDesc desc) {
    target_ = target;
    desc_ = desc;
    lookahead_ = {0.0f, 0.0f};
    jumpTo(targetPoint + desc_.offset);
}

void CameraRig::jumpTo(glm::vec2 position) {
    position_ = position;
    previous_ = position;
}

void CameraRig::update(glm::vec2 target, glm::vec2 velocity, float dt) {
    // The lookahead turns towards the direction of motion and holds it while the target stands
    // still, so stopping does not pull the view back.
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
    if (speed > 1e-3f) {
        const glm::vec2 goal = velocity * (desc_.lookahead / speed);
        lookahead_ = moveTowards(lookahead_, goal, desc_.lookaheadSpeed * dt);
    }
    // The camera moves just enough to keep the focus inside the deadzone.
    const glm::vec2 focus = target + desc_.offset + lookahead_;
    for (int i = 0; i < 2; ++i) {
        const float d = focus[i] - position_[i];
        if (d > desc_.deadzone[i]) {
            position_[i] = focus[i] - desc_.deadzone[i];
        } else if (d < -desc_.deadzone[i]) {
            position_[i] = focus[i] + desc_.deadzone[i];
        }
    }
}

void CameraRig::shake(float pixels, float seconds) {
    if (seconds <= 0.0f || pixels <= 0.0f) return;
    const float now = shakeTotal_ > 0.0f ? shakePixels_ * shakeLeft_ / shakeTotal_ : 0.0f;
    if (pixels < now) return;
    shakePixels_ = pixels;
    shakeLeft_ = shakeTotal_ = seconds;
    shakeStep_ = 0;
}

void CameraRig::stepShake(float dt) {
    if (shakeLeft_ <= 0.0f) {
        shakeOffset_ = {0.0f, 0.0f};
        return;
    }
    // A fixed walk around the compass, scaled by the fading amplitude and rounded to pixels.
    static constexpr glm::vec2 kPattern[] = {{1, 0},  {-1, 1}, {0, -1}, {1, 1},
                                             {-1, 0}, {1, -1}, {0, 1},  {-1, -1}};
    const float amplitude = shakePixels_ * shakeLeft_ / shakeTotal_;
    const glm::vec2 d = kPattern[shakeStep_ % 8] * amplitude;
    shakeOffset_ = {std::round(d.x), std::round(d.y)};
    ++shakeStep_;
    shakeLeft_ -= dt;
    if (shakeLeft_ <= 0.0f) shakeLeft_ = 0.0f;
}

} // namespace obskur::scene
