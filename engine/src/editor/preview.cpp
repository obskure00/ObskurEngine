#include "editor/preview.hpp"
#include "sim/data/game_manifest.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <imgui.h>
#include <limits>

namespace obskur::editor {
namespace {
namespace fs = std::filesystem;
using Json = MapSession::Json;
constexpr auto marker = ".obskur-preview";
constexpr auto proposal = ".obskur-lamp.json";

bool write(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    out.close();
    return out.good();
}
Json read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return Json::parse(in, nullptr, false);
}
bool copyTree(const fs::path& from, const fs::path& to) {
    if (!fs::create_directory(to)) return false;
    for (const auto& entry : fs::directory_iterator(from)) {
        auto name = entry.path().filename();
        if (name == ".git" || name.extension() == ".obskur-pending" || name == proposal) continue;
        auto status = entry.symlink_status();
        if (fs::is_directory(status)) {
            if (!copyTree(entry.path(), to / name)) return false;
        } else if (!fs::is_regular_file(status) || !fs::copy_file(entry.path(), to / name))
            return false;
    }
    return true;
}
std::vector<std::string> spawns(const MapDocument& doc) {
    std::vector<std::string> names;
    for (const auto& l : doc.root().at("layers"))
        if (l.at("type") == "objectgroup" && WorldWorkspace::kind(l) == "Entities")
            for (const auto& o : l.at("objects"))
                if (WorldWorkspace::kind(o) == "Spawn" && o.contains("name") &&
                    o.at("name").is_string() && o.at("name") != "")
                    names.push_back(o.at("name").get<std::string>());
    return names;
}
// Only the two map loader representations of a lamp can receive a change.
std::string intensityKey(const WorldWorkspace& w, int id) {
    const auto& doc = w.session.document();
    if (!doc.editable()) return {};
    for (const auto& l : doc.root().at("layers")) {
        if (l.at("type") != "objectgroup") continue;
        for (const auto& o : l.at("objects"))
            if (o.at("id") == id) {
                if (WorldWorkspace::kind(l) == "Lights")
                    return WorldWorkspace::property(o, "Light.intensity") ? "Light.intensity"
                                                                          : "intensity";
                if (WorldWorkspace::kind(l) == "Entities" &&
                    w.browser.contains(WorldWorkspace::kind(o)) &&
                    w.browser.at(WorldWorkspace::kind(o)).contains("Light.intensity"))
                    return "Light.intensity";
            }
    }
    return {};
}
} // namespace

bool Preview::child(const fs::path& project) {
    std::error_code ec;
    return !project.empty() && fs::is_regular_file(fs::symlink_status(project / marker, ec));
}
bool Preview::prepare(const WorldWorkspace& w, bool cursor) {
    if (process_ || !root_.empty() || w.project.empty() || child(w.project)) return false;
    const auto& doc = w.session.document();
    if (!doc.editable()) return false;
    auto names = spawns(doc);
    auto spawn = w.spawn;
    auto tree = doc.root();
    if (cursor) {
        if (!w.cursor || !std::isfinite(w.cursor->x) || !std::isfinite(w.cursor->y) ||
            w.cursor->x < 0 || w.cursor->y < 0 ||
            w.cursor->x >= tree.at("width").get<float>() * 16 ||
            w.cursor->y >= tree.at("height").get<float>() * 16 ||
            tree.at("nextobjectid") >= std::numeric_limits<int>::max())
            return false;
        spawn = "__preview";
        while (std::ranges::find(names, spawn) != names.end()) spawn += "_";
        bool placed = false;
        for (auto& l : tree.at("layers"))
            if (l.at("id") == w.layer && l.at("type") == "objectgroup" && w.kind(l) == "Entities" &&
                w.story(l) == w.floor) {
                int id = tree.at("nextobjectid").get<int>();
                l.at("objects").push_back({{"id", id},
                                           {"type", "Spawn"},
                                           {"name", spawn},
                                           {"point", true},
                                           {"x", w.cursor->x},
                                           {"y", w.cursor->y}});
                tree["nextobjectid"] = id + 1;
                placed = true;
                break;
            }
        if (!placed) return false;
    } else if (std::ranges::find(names, spawn) == names.end())
        return false;
    lamp_ = 0;
    try {
        const auto base = fs::canonical(w.project);
        const auto temp = fs::canonical(fs::temp_directory_path());
        for (auto parent = temp;; parent = parent.parent_path()) {
            if (fs::equivalent(parent, base)) return false;
            if (parent == parent.root_path()) break;
        }
        if (fs::exists(base / "native") ||
            !fs::is_regular_file(fs::symlink_status(base / "game.json")))
            return false;
        const auto dir =
            temp / std::format("obskur-preview-{}",
                               std::chrono::steady_clock::now().time_since_epoch().count());
        if (!fs::create_directory(dir)) return false;
        root_ = dir;
#ifndef _WIN32
        fs::permissions(root_, fs::perms::owner_all);
#endif
        if (copyTree(base, project()) && fs::create_directory(prefs())) {
            auto manifest = read(project() / "game.json");
            if (manifest.is_object()) {
                manifest["startMap"] = doc.path();
                manifest["startSpawn"] = spawn;
                const fs::path relative(std::u8string(doc.path().begin(), doc.path().end()));
                if (parseManifest(manifest.dump()) && write(project() / relative, tree.dump(2)) &&
                    write(project() / "game.json", manifest.dump(2)) &&
                    write(project() / marker, "1")) {
                    path_ = doc.path();
                    source_ = *doc.serialize();
                    return true;
                }
            }
        }
    } catch (const fs::filesystem_error&) {}
    discard();
    return false;
}
bool Preview::launch(bool hidden) {
    if (root_.empty() || process_ || !child(project())) return false;
    const char* base = SDL_GetBasePath();
    if (!base) return false;
    auto player = std::string(base) + "obskur_player";
#ifdef _WIN32
    player += ".exe";
#endif
    const auto dir = project().string(), settings = prefs().string();
    const char* args[] = {
        player.c_str(), dir.c_str(), "--pref-path", settings.c_str(), hidden ? "--hidden" : nullptr,
        nullptr};
    process_ = SDL_CreateProcess(args, false);
    return process_ != nullptr;
}
void Preview::discard() {
    if (root_.empty()) return;
    std::error_code ec;
    fs::remove_all(root_, ec);
    if (!ec) root_.clear();
}
bool Preview::propose(const WorldWorkspace& w, int id, float value) {
    if (!child(w.project) || !std::isfinite(value) || value < 0 || intensityKey(w, id).empty())
        return false;
    return write(
        w.project / proposal,
        Json{{"path", w.session.document().path()}, {"id", id}, {"intensity", value}}.dump());
}
void Preview::collect() {
    if (root_.empty()) return;
    const auto patch = read(project() / proposal);
    if (patch.is_object() && patch.contains("path") && patch.at("path") == path_ &&
        patch.contains("id") && patch.at("id").is_number_integer() && patch.at("id") > 0 &&
        patch.at("id") <= std::numeric_limits<int>::max() && patch.contains("intensity") &&
        patch.at("intensity").is_number()) {
        float v = patch.at("intensity").get<float>();
        if (std::isfinite(v) && v >= 0) {
            lamp_ = patch.at("id").get<int>();
            intensity_ = v;
        }
    }
    discard();
}
bool Preview::running() {
    if (!process_) return false;
    int code = 0;
    if (!SDL_WaitProcess(process_, false, &code)) return true;
    SDL_DestroyProcess(process_);
    process_ = nullptr;
    collect();
    return false;
}
bool Preview::stop() {
    if (running()) {
        if (!SDL_KillProcess(process_, true) || !SDL_WaitProcess(process_, true, nullptr))
            return false;
        SDL_DestroyProcess(process_);
        process_ = nullptr;
    }
    collect();
    return root_.empty();
}
Preview::~Preview() {
    if (!stop() && process_) SDL_DestroyProcess(process_);
}
bool Preview::apply(WorldWorkspace& w) {
    auto& s = w.session;
    if (!lamp_ || process_ || s.document().path() != path_ || s.document().serialize() != source_)
        return false;
    const auto key = intensityKey(w, lamp_);
    const auto old = s.selection();
    if (key.empty() || !s.select({lamp_})) return false;
    if (!s.setProperty({{"name", key}, {"type", "float"}, {"value", intensity_}})) {
        s.select(old);
        return false;
    }
    lamp_ = 0;
    return true;
}

void previewControls(WorldWorkspace& w, const WorldView& view) {
    if (Preview::child(w.project)) {
        ImGui::TextUnformatted("Preview copy");
        const auto& ids = w.session.selection();
        if (ids.size() == 1 && view.lamp) {
            if (float* value = view.lamp(ids.front())) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(150);
                ImGui::SliderFloat("Intensity", value, 0, 16);
                ImGui::SameLine();
                if (ImGui::Button("Propose lamp"))
                    w.message = Preview::propose(w, ids.front(), *value)
                                    ? "Proposed to editor"
                                    : "Cannot propose this lamp";
            }
        }
        return;
    }
    if (w.preview && w.preview->running()) {
        if (ImGui::Button("Stop")) w.message = w.preview->stop() ? "Stopped" : "Stop failed";
        ImGui::SameLine();
        ImGui::TextUnformatted("Playing a temporary copy");
        return;
    }
    if (w.preview && w.message == "Playing") w.message = "Preview closed";
    if (w.preview && w.preview->lamp()) {
        auto title =
            std::format("Apply lamp #{} ({:.2f})", w.preview->lamp(), w.preview->intensity());
        if (ImGui::Button(title.c_str()))
            w.message = w.preview->apply(w) ? "Applied lamp" : "Map changed or no edit";
        ImGui::SameLine();
        if (ImGui::Button("Discard lamp")) w.preview.reset();
        return;
    }
    const auto names = spawns(w.session.document());
    if (std::ranges::find(names, w.spawn) == names.end())
        w.spawn = names.empty() ? "" : names.front();
    ImGui::SetNextItemWidth(120);
    if (ImGui::BeginCombo("##Spawn", w.spawn.c_str())) {
        for (const auto& name : names)
            if (ImGui::Selectable(name.c_str())) w.spawn = name;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const bool play = ImGui::Button("Play spawn");
    ImGui::SameLine();
    const bool cursor = ImGui::Button("Play cursor");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Right-click the World canvas to set a starting point.");
    if (w.cursor) {
        ImGui::SameLine();
        ImGui::Text("(%.1f, %.1f)", double(w.cursor->x), double(w.cursor->y));
    }
    if (play || cursor) {
        auto p = std::make_shared<Preview>();
        if (!p->prepare(w, cursor))
            w.message = "Check spawn, cursor and loose project files.";
        else if (!p->launch())
            w.message = "Cannot launch obskur_player beside the editor.";
        else {
            w.preview = std::move(p);
            w.message = "Playing";
        }
    }
}
} // namespace obskur::editor
