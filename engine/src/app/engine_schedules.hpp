#pragma once

namespace obskur {
class Engine;
namespace scene {
struct MapInstance;
}

// Reconcile the active region without resetting local actors on a Tiled hot reload.
void syncRegionalNpcs(Engine& engine, scene::MapInstance& map);
} // namespace obskur
