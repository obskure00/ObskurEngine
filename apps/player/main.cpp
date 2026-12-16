// obskur_player (ARCHITECTURE.md §16.2, roadmap M11.1): runs a game project folder.
//
//   obskur_player <project folder> [--engine-assets DIR]
//
// The engine's built-in assets (this build's assets/ folder unless --engine-assets names
// another) are mounted under the project, so the project overrides any of them by path.
// Projects with a native/ module get their own player build instead (cmake/ObskurGame.cmake).

#include <obskur/obskur.hpp>

#include "app/game_project.hpp"

obskur::AppDesc obskurMain(std::span<char*> args) {
    return obskur::playerMain(args, nullptr, {}, OBSKUR_ENGINE_ASSETS);
}
