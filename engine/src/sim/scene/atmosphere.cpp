#include "sim/scene/atmosphere.hpp"

namespace obskur::scene {

void registerAtmosphereComponents() {
    registerComponent<LightShaft>();
    registerComponent<Backdrop>();
    markAssetField<Backdrop>("image");
}

} // namespace obskur::scene
