#include "sim/world/tile_map.hpp"

#include <glm/common.hpp>

#include <algorithm>

namespace obskur::world {

TileMap::TileMap(const TileMapDesc& desc) : desc_(desc) {
    desc_.tileSize = std::max(desc_.tileSize, 1);
    desc_.levelHeight = std::max(desc_.levelHeight, 1);
    desc_.size = glm::max(desc_.size, glm::ivec2(1));
    desc_.chunkSize = std::max(desc_.chunkSize, 1);
    desc_.floors = std::max(desc_.floors, 1);
    const std::size_t cells =
        static_cast<std::size_t>(desc_.size.x) * static_cast<std::size_t>(desc_.size.y);
    floors_.resize(static_cast<std::size_t>(desc_.floors));
    for (Floor& f : floors_) {
        f.height.assign(cells, 0);
        f.shape.assign(cells, static_cast<std::uint8_t>(CellShape::Full));
        f.terrain.assign(cells, 0);
        f.top.assign(cells, kNoTile);
        f.southFace.assign(cells, kNoTile);
        f.eastFace.assign(cells, kNoTile);
    }
}

std::uint8_t TileMap::level(glm::ivec2 cell, int floor) const {
    return valid(cell, floor) ? floors_[static_cast<std::size_t>(floor)].height[index(cell)]
                              : kHole;
}

CellShape TileMap::shape(glm::ivec2 cell, int floor) const {
    return valid(cell, floor)
               ? static_cast<CellShape>(floors_[static_cast<std::size_t>(floor)].shape[index(cell)])
               : CellShape::Full;
}

std::uint8_t TileMap::terrain(glm::ivec2 cell, int floor) const {
    return valid(cell, floor) ? floors_[static_cast<std::size_t>(floor)].terrain[index(cell)] : 0;
}

void TileMap::setLevel(glm::ivec2 cell, std::uint8_t level, int floor) {
    if (valid(cell, floor)) floors_[static_cast<std::size_t>(floor)].height[index(cell)] = level;
}

void TileMap::setShape(glm::ivec2 cell, CellShape shape, int floor) {
    if (valid(cell, floor)) {
        floors_[static_cast<std::size_t>(floor)].shape[index(cell)] =
            static_cast<std::uint8_t>(shape);
    }
}

void TileMap::setTerrain(glm::ivec2 cell, std::uint8_t terrain, int floor) {
    if (valid(cell, floor)) floors_[static_cast<std::size_t>(floor)].terrain[index(cell)] = terrain;
}

void TileMap::fillLevel(glm::ivec2 min, glm::ivec2 size, std::uint8_t level, int floor) {
    for (int y = min.y; y < min.y + size.y; ++y) {
        for (int x = min.x; x < min.x + size.x; ++x) setLevel({x, y}, level, floor);
    }
}

void TileMap::fillTerrain(glm::ivec2 min, glm::ivec2 size, std::uint8_t terrain, int floor) {
    for (int y = min.y; y < min.y + size.y; ++y) {
        for (int x = min.x; x < min.x + size.x; ++x) setTerrain({x, y}, terrain, floor);
    }
}

TileId TileMap::topTile(glm::ivec2 cell, int floor) const {
    return valid(cell, floor) ? floors_[static_cast<std::size_t>(floor)].top[index(cell)] : kNoTile;
}

void TileMap::setTopTile(glm::ivec2 cell, TileId tile, int floor) {
    if (valid(cell, floor)) floors_[static_cast<std::size_t>(floor)].top[index(cell)] = tile;
}

TileId TileMap::faceTile(glm::ivec2 cell, bool south, int floor) const {
    if (!valid(cell, floor)) return kNoTile;
    const Floor& f = floors_[static_cast<std::size_t>(floor)];
    return (south ? f.southFace : f.eastFace)[index(cell)];
}

void TileMap::setFaceTile(glm::ivec2 cell, bool south, TileId tile, int floor) {
    if (!valid(cell, floor)) return;
    Floor& f = floors_[static_cast<std::size_t>(floor)];
    (south ? f.southFace : f.eastFace)[index(cell)] = tile;
}

glm::ivec2 TileMap::chunkCount() const {
    return (desc_.size + desc_.chunkSize - 1) / desc_.chunkSize;
}

glm::ivec2 TileMap::chunkOf(glm::ivec2 cell) const {
    return cell / desc_.chunkSize;
}

glm::ivec2 TileMap::chunkFirstCell(glm::ivec2 chunk) const {
    return chunk * desc_.chunkSize;
}

glm::ivec2 TileMap::chunkCellCount(glm::ivec2 chunk) const {
    const glm::ivec2 first = chunkFirstCell(chunk);
    return glm::clamp(desc_.size - first, glm::ivec2(0), glm::ivec2(desc_.chunkSize));
}

} // namespace obskur::world
