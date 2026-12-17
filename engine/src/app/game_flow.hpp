#pragma once
#include "sim/data/game_manifest.hpp"
#include <memory>
#include <string>
namespace obskur {
class Engine;
namespace rpg {
class ItemSystems;
class ItemLibrary;
} // namespace rpg
// Stock game flow is opt-in. Native projects may keep their own front end.
class GameFlow {
public:
    GameFlow(Engine& engine, GameManifest manifest);
    ~GameFlow();
    void update();
    void title();
    void reloadItems();

private:
    void pause();
    void finish(bool victory);
    void begin(bool resume);
    Engine& engine_;
    GameManifest manifest_;
    std::shared_ptr<const rpg::ItemLibrary> items_;
    std::unique_ptr<rpg::ItemSystems> containers_;
    std::string initial_;
    bool started_ = false;
};
} // namespace obskur
