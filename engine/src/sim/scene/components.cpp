#include "sim/scene/components.hpp"

namespace obskur::scene {

void registerCoreComponents() {
    registerComponent<Transform>();
    registerComponent<Sprite>();
    markAssetField<Sprite>("image");
    registerComponent<PendingDestroy>();
    registerComponent<PersistentId>();
    registerComponent<Name>();
    registerComponent<SegmentProp>();
    registerEnum<SpriteKind>("SpriteKind", {{"Billboard", SpriteKind::Billboard},
                                            {"Flat", SpriteKind::Flat},
                                            {"SouthFace", SpriteKind::SouthFace},
                                            {"EastFace", SpriteKind::EastFace},
                                            {"Segment", SpriteKind::Segment}});
}

} // namespace obskur::scene
