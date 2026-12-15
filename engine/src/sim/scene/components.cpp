#include "sim/scene/components.hpp"

namespace obskur::scene {

void registerCoreComponents() {
    registerComponent<Transform>();
    registerComponent<Sprite>();
    registerComponent<PendingDestroy>();
    registerComponent<PersistentId>();
    registerEnum<SpriteKind>("SpriteKind", {{"Billboard", SpriteKind::Billboard},
                                            {"Flat", SpriteKind::Flat},
                                            {"SouthFace", SpriteKind::SouthFace},
                                            {"EastFace", SpriteKind::EastFace}});
}

} // namespace obskur::scene
