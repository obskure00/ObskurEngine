#include "sim/scene/shadow.hpp"

#include <algorithm>

namespace obskur::scene {

BlobSize blobAtHeight(const BlobShadow& blob, float height) {
    const float t =
        blob.fadeHeight > 0.0f ? std::clamp(height / blob.fadeHeight, 0.0f, 1.0f) : 0.0f;
    return {.radius = blob.radius * (1.0f - 0.5f * t),
            .strength = blob.strength * (1.0f - 0.7f * t)};
}

void registerShadowComponents() {
    registerComponent<BlobShadow>();
    registerComponent<SilhouetteShadow>();
    registerComponent<Occluder>();
    registerEnum<OccluderShape>("OccluderShape",
                                {{"Circle", OccluderShape::Circle}, {"Box", OccluderShape::Box}});
}

} // namespace obskur::scene
