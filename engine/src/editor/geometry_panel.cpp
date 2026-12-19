#include "editor/geometry.hpp"
#include <algorithm>
#include <format>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace obskur::editor {
namespace {
void cells(const char* label, glm::ivec2& value) {
    int pair[] = {value.x, value.y};
    if (ImGui::InputInt2(label, pair)) value = {pair[0], pair[1]};
}
void joins(const std::vector<Geometry::Piece>& pieces) {
    if (pieces.empty()) return;
    const auto at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float scale =
        std::max(1.f, std::min(width - 10, 96.f)) / float(pieces.back().b.x - pieces.back().b.y);
    auto point = [&](glm::ivec2 c) {
        return ImVec2(at.x + 5 + scale * float(c.x - c.y),
                      at.y + 54 + scale * float(c.x + c.y) * .5f);
    };
    ImGui::Dummy({width, 108});
    auto* draw = ImGui::GetWindowDrawList();
    for (const auto& p : pieces) {
        if (p.parent >= 0) continue;
        const auto a = point(p.a), b = point(p.b);
        draw->AddLine(
            a, b, p.role == "arch" ? IM_COL32(109, 223, 137, 255) : IM_COL32(210, 171, 118, 255),
            4);
        draw->AddCircleFilled(a, 2, IM_COL32_WHITE);
        draw->AddCircleFilled(b, 2, IM_COL32_WHITE);
    }
}

void controls(WorldWorkspace& w, const WorldView& view) {
    auto& g = *w.geometry;
    int brush = static_cast<int>(g.brush);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##Brush", &brush,
                     "Height / slope\0Ground\0South cliff\0East cliff\0Collision box\0Block east "
                     "edge\0Block south edge\0Zone\0Light\0Spawn\0Warp\0Cutaway\0Foliage\0Exclude "
                     "details\0Surface decal\0Structure\0")) {
        g.brush = static_cast<Brush>(brush);
        g.replaceSelected = false;
    }
    if (g.brush != Brush::Light && g.brush != Brush::Spawn && g.brush != Brush::Structure)
        cells("Cells", g.size);
    else
        g.size = {1, 1};
    if (g.brush == Brush::Foliage) {
        if (ImGui::BeginCombo("Saved", "Load brush")) {
            for (const auto& [key, preset] : g.brushes) {
                if (key.first == w.floor && ImGui::Selectable(key.second.c_str())) g.biome = preset;
            }
            ImGui::EndCombo();
        }
        ImGui::InputText("Biome", &g.biome.name);
        ImGui::InputText("Set (.tsj)", &g.biome.set);
        ImGui::SliderFloat("Density", &g.biome.density, 0.1f, 32.f);
        ImGui::SliderInt("Cluster size", &g.biome.clusterSize, 0, 32);
        ImGui::TextWrapped("Use a set relative to the map. Stamping saves settings for this biome "
                           "on this floor. Choose a tile for the density mask.");
    }
    if (g.brush == Brush::Exclude)
        ImGui::TextWrapped("Any tile masks foliage and decals. Erase to restore.");
    if (g.brush == Brush::Structure) {
        bool changed = ImGui::InputText("Kit", &g.kit);
        changed |= ImGui::InputText("Layout", &g.layout);
        if (changed)
            for (auto& list : g.joins) list.clear();
        ImGui::InputText("Group", &g.name);
        ImGui::Checkbox("Rising diagonal", &g.rising);
        if (ImGui::Button("Preview both joins")) {
            if (!g.plan(w.session.document(), *view.files))
                w.message = "Check kit, layout and prefabs";
            else
                w.message = "White joins, green openings";
        }
        for (const auto& list : g.joins) joins(list);
    } else if (g.brush <= Brush::EastCliff || g.brush >= Brush::Foliage) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##Palette", g.palette.contains(g.gid) ? g.palette.at(g.gid).c_str()
                                                                     : "Choose tile")) {
            for (const auto& [id, text] : g.palette)
                if (ImGui::Selectable(text.c_str(), id == g.gid)) g.gid = id;
            ImGui::EndCombo();
        }
    } else {
        ImGui::InputText("Name", &g.name);
        if (g.brush == Brush::Cutaway) {
            ImGui::InputInt("Structure root", &g.structureRoot);
            ImGui::Checkbox("Hide roof", &g.hideRoof);
            ImGui::Checkbox("Hide walls and trim", &g.hideWalls);
        } else if (g.brush == Brush::Warp) {
            ImGui::InputText("Map", &g.targetMap);
            ImGui::InputText("Spawn", &g.targetSpawn);
            ImGui::TextWrapped("Use a .tmj path relative to this map and a named spawn.");
        } else if (g.brush == Brush::Light) {
            ImGui::InputFloat("Radius", &g.radius);
            ImGui::InputFloat("Intensity", &g.intensity);
        } else if (g.brush == Brush::Zone)
            ImGui::InputFloat("Exposure", &g.exposure);
        else if (g.brush != Brush::Spawn) {
            ImGui::InputInt("Bottom", &g.bottom);
            ImGui::InputInt("Top", &g.top);
        }
        ImGui::Checkbox("Replace selected", &g.replaceSelected);
        if (w.session.selection().size() == 1)
            ImGui::Text("Selected #%d", w.session.selection().front());
    }
    ImGui::SeparatorText("Navigation");
    ImGui::Checkbox("Preview route", &g.showRoute);
    if (g.showRoute) {
        cells("From", g.from);
        cells("To", g.to);
        g.path(w.floor);
        if (g.route)
            ImGui::Text("%zu cells", g.route->cells.size());
        else
            ImGui::TextUnformatted("No route");
    }
    ImGui::SliderFloat("Zoom", &g.zoom, 14, 60, "%.0f");
    ImGui::TextWrapped("Click to stamp. Red cells are blocked. Gold edges mark painted cliffs. "
                       "Numbers show elevation levels.");
}

void grid(WorldWorkspace& w, const WorldView& view) {
    auto& g = *w.geometry;
    const auto& map = g.preview->map;
    const int f = w.floor;
    const float z = g.zoom;
    auto at = ImGui::GetCursorScreenPos();
    const auto point = [&](glm::vec2 cell) { return ImVec2(at.x + cell.x * z, at.y + cell.y * z); };
    ImGui::InvisibleButton("Cells", {float(map.size().x) * z, float(map.size().y) * z});
    auto* draw = ImGui::GetWindowDrawList();
    constexpr auto gold = IM_COL32(255, 192, 69, 255);
    constexpr auto red = IM_COL32(255, 98, 76, 255);
    for (int y = 0; y < map.size().y; ++y)
        for (int x = 0; x < map.size().x; ++x) {
            const glm::ivec2 c{x, y};
            const glm::vec2 a(c);
            const auto lo = point(a), hi = point(a + 1.f);
            if (!ImGui::IsRectVisible(lo, hi)) continue;
            const auto level = map.level(c, f);
            auto fill =
                g.grid.walkable({c, f}) ? IM_COL32(34, 83, 77, 255) : IM_COL32(107, 48, 48, 255);
            if (level == world::kHole) fill = IM_COL32(25, 28, 33, 255);
            draw->AddRectFilled(lo, {hi.x - 1, hi.y - 1}, fill);
            if (level != world::kHole) {
                const char* labels[] = {"", "^", ">", "v", "<", "S^", "Sv", "H"};
                draw->AddText(
                    {lo.x + 2, lo.y + 1}, IM_COL32_WHITE,
                    std::format("{}{}", level, labels[static_cast<int>(map.shape(c, f))]).c_str());
            }
            if (map.topTile(c, f) != world::kNoTile)
                draw->AddCircleFilled(point(a + glm::vec2(.22f, .8f)), 2, gold);
            if (map.faceTile(c, true, f) != world::kNoTile)
                draw->AddLine({lo.x, hi.y}, hi, gold, 2);
            if (map.faceTile(c, false, f) != world::kNoTile)
                draw->AddLine({hi.x, lo.y}, hi, gold, 2);
        }
    if (g.brush >= Brush::Foliage && g.brush <= Brush::Decal) {
        for (const auto& c : map.cover())
            if (c.floor == f)
                draw->AddCircleFilled(point(glm::vec2(c.cell) + glm::vec2(.7f, .7f)),
                                      std::clamp(c.density, 1.5f, z * .3f),
                                      IM_COL32(144, 238, 128, 255));
        for (const auto& d : map.decor())
            if (d.floor == f)
                draw->AddCircle(point(glm::vec2(d.cell) + .5f), 4, IM_COL32(235, 182, 255, 255));
        for (const auto& l : w.session.document().root().at("layers")) {
            if (w.kind(l) != "DetailExclude" || w.story(l) != f || l.at("type") != "tilelayer")
                continue;
            int i = 0;
            for (const auto& gid : l.at("data")) {
                const glm::vec2 a(i % map.size().x, i / map.size().x);
                if (gid != 0)
                    draw->AddLine(point(a), point(a + 1.f), IM_COL32(255, 151, 87, 255), 2);
                ++i;
            }
        }
    }
    for (const auto& wall : g.preview->colliders) {
        for (std::size_t i = 1; i < wall.points.size(); ++i)
            draw->AddLine(point(wall.points[i - 1] / 16.f), point(wall.points[i] / 16.f), red, 3);
        if (wall.closed && !wall.points.empty())
            draw->AddLine(point(wall.points.front() / 16.f), point(wall.points.back() / 16.f), red,
                          3);
    }
    for (const auto& l : w.session.document().root().at("layers")) {
        if (l.at("type") != "objectgroup" || w.story(l) != f) continue;
        for (const auto& o : l.at("objects")) {
            const auto kind = w.kind(o);
            const glm::vec2 xy = glm::vec2(o.at("x").get<float>(), o.at("y").get<float>()) / 16.f;
            const auto p = point(xy);
            if ((w.kind(l) == "Zones" || kind == "Warp" || kind == "Cutaway") &&
                o.contains("width") && o.contains("height") && o.at("width").is_number() &&
                o.at("height").is_number())
                draw->AddRect(
                    p,
                    point(xy + glm::vec2(o.at("width").get<float>(), o.at("height").get<float>()) /
                                   16.f),
                    IM_COL32(149, 179, 255, 255), 0, 2);
            if (w.kind(l) == "Lights") {
                const auto* radius = w.property(o, "radius");
                if (radius && radius->is_number())
                    draw->AddCircle(p, std::clamp(radius->get<float>(), 0.f, 10000.f) * z / 16.f,
                                    gold);
            }
            if (w.kind(l) != "Collision" && !w.property(o, "attachedTo"))
                draw->AddText({p.x, p.y}, gold,
                              std::format("{} #{}", kind, o.at("id").get<int>()).c_str());
        }
    }
    if (g.showRoute && g.route) {
        for (const auto& node : g.route->cells)
            if (node.floor == f)
                draw->AddCircleFilled(point(glm::vec2(node.cell) + .5f), 3,
                                      IM_COL32(98, 255, 209, 255));
    }
    if (!ImGui::IsItemHovered()) return;
    auto mouse = ImGui::GetMousePos();
    glm::ivec2 cell{int((mouse.x - at.x) / z), int((mouse.y - at.y) / z)};
    if (!map.contains(cell)) return;
    if (g.brush == Brush::Structure) {
        for (const auto& piece : g.joins[g.rising ? 1 : 0]) {
            if (piece.parent >= 0) continue;
            draw->AddLine(point(glm::vec2(cell + piece.a)), point(glm::vec2(cell + piece.b)),
                          piece.role == "arch" ? IM_COL32(109, 223, 137, 255) : gold, 3);
        }
    }
    const auto end = glm::vec2(cell) + glm::vec2(g.size);
    draw->AddRect(point(glm::vec2(cell)), point(end), IM_COL32_WHITE);
    const auto tile = map.topTile(cell, f);
    const auto label = tile == world::kNoTile ? std::string("automatic") : std::to_string(tile);
    ImGui::SetTooltip("Cell %d, %d   Level %d   Terrain %d   Top tile %s", cell.x, cell.y,
                      int(map.level(cell, f)), int(map.terrain(cell, f)), label.c_str());
    if (ImGui::IsItemClicked()) {
        const auto& ids = w.session.selection();
        const int replace = g.replaceSelected ? (ids.size() == 1 ? ids.front() : -1) : 0;
        if (g.apply(w.session, *view.files, f, cell, replace)) {
            w.message = "Applied";
            g.replaceSelected = false;
        } else
            w.message = "Unchanged. Check brush, bounds, selection and destination.";
    }
}
} // namespace
void geometryPanel(WorldWorkspace& w, const WorldView& view) {
    auto& g = *w.geometry;
    ImGui::SameLine();
    g.prefabFolder = view.folder.empty() ? "prefabs" : view.folder;
    if (ImGui::Button("Refresh tiles") || g.source != w.session.document().serialize())
        g.refresh(w.session.document(), *view.files);
    if (!g.preview) {
        ImGui::TextUnformatted("Cannot load map or tilesets.");
        return;
    }
    if (ImGui::BeginChild("Brushes", {245, 0}, ImGuiChildFlags_Borders)) controls(w, view);
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("Plan", {}, 0, ImGuiWindowFlags_HorizontalScrollbar)) grid(w, view);
    ImGui::EndChild();
}
} // namespace obskur::editor
