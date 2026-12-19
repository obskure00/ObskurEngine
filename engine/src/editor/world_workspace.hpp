#pragma once
#include "editor/map_session.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/world/tile_map.hpp"

#include <functional>
#include <map>
#include <memory>

namespace obskur::editor {
struct WorldView {
    const assets::Vfs* files = nullptr;
    const world::TileMap* terrain = nullptr;
    std::string path, folder;
    glm::vec2 origin{};
    float density = 1;
    std::function<int(glm::ivec2)> pick;
    std::function<int(glm::ivec2, int)> pickFloor;
    std::function<float*(int)> lamp;
    glm::vec2 position(glm::vec2 pixel, float elevation, bool grid) const;
    glm::vec2 pixel(const MapDocument::Json& object, int floor) const;
};

struct WorldWorkspace {
    using Json = MapDocument::Json;
    using Fields = std::map<std::string, Json>;
    explicit WorldWorkspace(const WorldView& view);
    MapSession session;
    std::shared_ptr<struct Geometry> geometry;
    std::shared_ptr<struct Preview> preview;
    std::optional<glm::vec2> cursor;
    std::string spawn;
    std::filesystem::path project;
    std::map<std::string, Fields> browser;
    int floor = 0;
    int layer = 0;
    bool grid = true;
    float elevation = 0;
    std::optional<glm::vec2> start;
    std::string message;

    static int story(const Json& layer);
    static std::string kind(const Json& object);
    static const Json* property(const Json& object, const std::string& key);
    void refresh(const WorldView& view);
    void isolate(int index);
    bool place(const std::string& name, glm::vec2 xy);
    void selectVisible(const WorldView& view, glm::ivec2 pixel);
    void marquee(const WorldView& view, glm::vec2 a, glm::vec2 b);
    bool edit(const std::string& field, const Json& value);
    const Fields* fields() const;
};
struct OverlayFrame;
void drawWorld(const OverlayFrame& frame, std::shared_ptr<WorldWorkspace>& workspace, bool& open);
} // namespace obskur::editor
