#include "rpg/dialogue/npc.hpp"

#include "sim/data/records.hpp"

namespace obskur::rpg {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

} // namespace

void registerNpcRecords(data::Records& records) {
    records.registerType<NpcDef>("npcs");
}

void registerNpcTypes() {
    scene::registerComponent<Npc>();
}

std::vector<std::string> barkLines(const NpcDef& def) {
    std::vector<std::string> out;
    std::string_view rest = def.barks;
    while (!rest.empty()) {
        const std::size_t bar = rest.find('|');
        const std::string_view line = trim(rest.substr(0, bar));
        if (!line.empty()) out.emplace_back(line);
        if (bar == std::string_view::npos) break;
        rest.remove_prefix(bar + 1);
    }
    return out;
}

std::string portraitFor(std::string_view base, std::string_view mood) {
    if (mood.empty()) return std::string(base);
    if (mood.find('/') != std::string_view::npos || mood.find('.') != std::string_view::npos) {
        return std::string(mood);
    }
    const std::size_t slash = base.rfind('/');
    const std::size_t dot = base.rfind('.');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
        return std::string(base) + "_" + std::string(mood);
    }
    return std::string(base.substr(0, dot)) + "_" + std::string(mood) +
           std::string(base.substr(dot));
}

} // namespace obskur::rpg
