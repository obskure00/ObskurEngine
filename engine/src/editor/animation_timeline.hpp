#pragma once
#include "sim/anim/composition.hpp"

namespace obskur::editor {
struct InspectorOverlayInfo;
struct EffectEditor;
struct OutfitView {
    const assets::AssetManager& assets;
    const scene::Sprite& sprite;
    const scene::SpriteLayers& layers;
    const fx::PaletteTables& palette;
};
// Inside an ImGui window. Stores the tag and cursor in that window's state.
void drawTimeline(const InspectorOverlayInfo& info, EffectEditor* effects = nullptr,
                  bool scrubCast = false);
} // namespace obskur::editor
