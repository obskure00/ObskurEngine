#include "sim/scene/components.hpp"

namespace obskur::scene {

void registerCoreComponents() {
    registerComponent<Transform>();
    registerComponent<Sprite>();
    registerComponent<PendingDestroy>();
}

} // namespace obskur::scene
