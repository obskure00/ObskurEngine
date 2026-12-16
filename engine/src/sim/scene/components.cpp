#include "sim/scene/components.hpp"

#include <algorithm>

namespace obskur::scene {

void SpriteLayers::set(SpriteLayer layer) {
    remove(layer.name);
    // After every layer of the same or a lower order: equal orders keep their insertion order.
    const auto at =
        std::upper_bound(layers.begin(), layers.end(), layer.order,
                         [](int order, const SpriteLayer& l) { return order < l.order; });
    layers.insert(at, std::move(layer));
}

bool SpriteLayers::remove(std::string_view name) {
    const auto it = std::find_if(layers.begin(), layers.end(),
                                 [&](const SpriteLayer& l) { return l.name == name; });
    if (it == layers.end()) return false;
    layers.erase(it);
    return true;
}

const SpriteLayer* SpriteLayers::find(std::string_view name) const {
    for (const SpriteLayer& l : layers) {
        if (l.name == name) return &l;
    }
    return nullptr;
}

void registerCoreComponents() {
    registerComponent<Transform>();
    registerComponent<Sprite>();
    markAssetField<Sprite>("image");
    registerComponent<PendingDestroy>();
    registerComponent<PersistentId>();
    registerComponent<Name>();
    registerComponent<SegmentProp>();
    registerComponent<TimeScale>();
    registerEnum<SpriteKind>("SpriteKind", {{"Billboard", SpriteKind::Billboard},
                                            {"Flat", SpriteKind::Flat},
                                            {"SouthFace", SpriteKind::SouthFace},
                                            {"EastFace", SpriteKind::EastFace},
                                            {"Segment", SpriteKind::Segment}});
}

} // namespace obskur::scene
