#pragma once

#include "editor/world_workspace.hpp"

struct SDL_Process;
namespace obskur::editor {

// One temporary project per play session. Only a checked lamp proposal survives Stop.
struct Preview {
    Preview() = default;
    ~Preview();
    Preview(const Preview&) = delete;
    Preview& operator=(const Preview&) = delete;
    bool prepare(const WorldWorkspace& w, bool cursor);
    bool launch(bool hidden = false);
    bool running();
    bool stop();
    bool apply(WorldWorkspace& w);
    static bool child(const std::filesystem::path& project);
    static bool propose(const WorldWorkspace& w, int id, float intensity);
    std::filesystem::path project() const { return root_ / "game"; }
    std::filesystem::path prefs() const { return root_ / "preferences"; }
    int lamp() const { return lamp_; }
    float intensity() const { return intensity_; }

private:
    std::filesystem::path root_;
    SDL_Process* process_ = nullptr;
    std::string path_, source_;
    int lamp_ = 0;
    float intensity_ = 0;
    void discard();
    void collect();
};
void previewControls(WorldWorkspace& w, const WorldView& view);
} // namespace obskur::editor
