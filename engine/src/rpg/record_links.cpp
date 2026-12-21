#include "rpg/record_links.hpp"

#include "rpg/shops/shops.hpp"

namespace obskur::rpg {
namespace {
using Text = std::string_view;

Text word(Text& row, Text whitespace = " \t\r\n\v\f") {
    auto start = row.find_first_not_of(whitespace);
    if (start == Text::npos) return {};
    row.remove_prefix(start);
    auto id = row.substr(0, row.find_first_of(whitespace));
    row.remove_prefix(id.size());
    return id;
}

std::vector<data::RecordDb::Token> recordLinks(Text folder, Text field, Text text) {
    std::vector<data::RecordDb::Token> result;
    auto add = [&](Text target, Text id) {
        if (!id.empty())
            result.push_back(
                {std::string(target), std::size_t(id.data() - text.data()), id.size()});
    };
    if (folder == "enemies") {
        if (field == "loot") add("loot", text);
        if (field == "brain") add("brains", text);
        if (field == "faction") add("factions", text);
        if (field == "healthStat") add("stats", text);
    }
    if (folder == "brains" && field == "healthStat") add("stats", text);
    if (folder == "statuses" && field == "tickStat") add("stats", text);
    if (folder == "combat" && (field == "attackStat" || field == "defenceStat" ||
                               field == "healthStat" || field == "critStat"))
        add("stats", text);
    if (folder == "shops" && field == "currency") add("items", text);
    if (folder == "npcs" && field == "shop") add("shops", text);
    if ((folder == "abilities" || folder == "projectiles") &&
        (field == "onHit" || field == "selfStatus"))
        add("statuses", text);
    if (folder == "abilities" && field == "projectile") add("projectiles", text);
    if ((folder == "enemies" && field == "stats") || (folder == "abilities" && field == "cost")) {
        // parseCost accepts arbitrary commas and spaces between pairs.
        constexpr auto separators = ", \t\r\n\v\f";
        auto pairs = text;
        while (!pairs.empty()) {
            auto stat = word(pairs, separators);
            if (stat.empty()) break;
            add("stats", stat);
            if (word(pairs, separators).empty()) break;
        }
        return result;
    }
    const char delimiter = field == "objectives" || field == "use" ? ';' : ',';
    auto rest = text;
    while (!rest.empty()) {
        auto row = rest.substr(0, rest.find(delimiter));
        rest.remove_prefix(row.size());
        if (!rest.empty()) rest.remove_prefix(1);
        if (field == "objectives") row = row.substr(0, row.find('"'));
        auto first = word(row);
        if (first.empty()) continue;
        if ((folder == "quests" || folder == "quest_stages") && field == "rewards") {
            if (first != "flag" && first != "xp") add("items", first);
        } else if (folder == "quest_stages" && field == "objectives") {
            if (first == "collect") add("items", word(row));
            if (first == "defeat") {
                const auto enemy = word(row);
                if (enemy != "any") add("enemies", enemy);
            }
            if (first == "talk") add("npcs", word(row));
        } else if ((folder == "recipes" && (field == "ingredients" || field == "output")) ||
                   (folder == "gathering" && field == "output") ||
                   (folder == "shops" && field == "stock"))
            add("items", first);
        else if (folder == "factions" && (field == "allies" || field == "neutral")) {
            for (auto id = first; !id.empty(); id = word(row)) add("factions", id);
        } else if (folder == "brains" && (field == "abilities" || field == "ranges"))
            add("abilities", first);
        else if ((folder == "items" && field == "abilities") ||
                 (folder == "abilities" && (field == "combo" || field == "cancelInto"))) {
            for (auto id = first; !id.empty(); id = word(row)) add("abilities", id);
        } else if (folder == "encounters" && field == "enemies") {
            for (auto id = first; !id.empty(); id = word(row)) {
                add("enemies", id);
                if (word(row).empty()) break;
            }
        } else if (folder == "enemies" && field == "phases")
            add("brains", word(row));
        else if (folder == "items" && field == "use" && (first == "heal" || first == "damage"))
            add("stats", word(row));
        else if (folder == "items" && field == "use" && first == "status")
            add("statuses", word(row));
        else if (folder == "loot" && (field == "entries" || field == "guaranteed")) {
            if (first.starts_with("table:"))
                add("loot", first.substr(6));
            else if (first != "nothing")
                add("items", first);
        }
    }
    return result;
}
} // namespace

data::RecordDb::Grammar recordGrammar() {
    return {recordLinks, [](Text folder) { return folder != "quests" && folder != "quest_stages"; },
            [](Text folder, Text field, Text text) {
                return folder != "shops" || field != "stock" || parseStock(text).has_value();
            }};
}
} // namespace obskur::rpg
