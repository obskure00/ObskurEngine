#include "sim/scene/scene.hpp"

namespace obskur::scene {

Scene::Scene(SceneDesc desc) : rng_(desc.seed), input_(input::defaultBindings()) {
    registerCoreComponents();
    registry_.on_construct<Transform>().connect<&Scene::onTransformConstruct>(*this);
}

Scene::~Scene() {
    registry_.on_construct<Transform>().disconnect(this);
}

void Scene::onTransformConstruct(entt::registry& registry, entt::entity e) {
    const Transform& t = registry.get<Transform>(e);
    registry.emplace_or_replace<PreviousTransform>(e, t.x, t.y, t.z);
}

entt::entity Scene::spawn(glm::vec3 pos) {
    const entt::entity e = registry_.create();
    registry_.emplace<Transform>(e, pos.x, pos.y, pos.z);
    return e;
}

void Scene::destroyLater(entt::entity e) {
    if (!registry_.valid(e)) return;
    registry_.emplace_or_replace<PendingDestroy>(e);
}

std::size_t Scene::flushDestroyed() {
    auto view = registry_.view<PendingDestroy>();
    const std::size_t count = view.size();
    if (count != 0) registry_.destroy(view.begin(), view.end());
    return count;
}

void Scene::teleport(entt::entity e, glm::vec3 pos) {
    registry_.emplace_or_replace<Transform>(e, pos.x, pos.y, pos.z);
    registry_.emplace_or_replace<PreviousTransform>(e, pos.x, pos.y, pos.z);
}

void Scene::step(float dt) {
    for (auto [e, t, prev] : registry_.view<const Transform, PreviousTransform>().each()) {
        prev = {t.x, t.y, t.z};
    }
    SystemContext ctx{*this, registry_, events_, rng_, input_, dt, steps_, Phase::Input};
    for (std::size_t p = 0; p < kPhaseCount; ++p) {
        systems_.runPhase(static_cast<Phase>(p), ctx);
        events_.update();
        flushDestroyed();
    }
    ++steps_;
}

} // namespace obskur::scene
