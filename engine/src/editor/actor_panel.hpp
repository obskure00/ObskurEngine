#pragma once
#include "editor/actor_trial.hpp"

namespace obskur::editor {
struct InspectorOverlayInfo;
struct RecordPanel;
struct ActorPanel {
    ActorSetup setup;
    std::optional<ActorTrial> trial;
    std::string error;
    bool openForm = false;
    void draw(data::RecordDb& db, RecordPanel& panel, const InspectorOverlayInfo& inspector);
};
} // namespace obskur::editor
