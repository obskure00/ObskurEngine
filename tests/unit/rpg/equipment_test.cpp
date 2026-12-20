// Equipment (roadmap M12.5): equip and unequip move items between the inventory and the slots,
// apply their modifiers, show their sprite layers in slot order and grant their abilities.

#include "rpg/items/equipment.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using rpg::EquipResult;

namespace {

rpg::ItemDef gear(std::string id, std::string slot, std::string modifiers, std::string layer = {},
                  int swap = 0, std::string abilities = {}) {
    rpg::ItemDef d;
    d.id = std::move(id);
    d.category = "equipment";
    d.stackSize = 1;
    d.slot = std::move(slot);
    d.modifiers = std::move(modifiers);
    d.layer = std::move(layer);
    d.swap = swap;
    d.abilities = std::move(abilities);
    return d;
}

struct Fixture {
    std::shared_ptr<const rpg::StatSheet> sheet;
    std::shared_ptr<const rpg::ItemLibrary> lib;
    rpg::StatBlock stats;
    rpg::Inventory inv{4};
    rpg::Equipment eq;
    scene::SpriteLayers layers;

    Fixture() {
        std::vector<rpg::StatDef> defs(2);
        defs[0].id = "attack";
        defs[0].value = 10;
        defs[1].id = "defence";
        defs[1].value = 2;
        sheet = std::make_shared<const rpg::StatSheet>(*rpg::StatSheet::build(defs));
        const std::vector<rpg::ItemDef> items = {
            gear("sword", "weapon", "attack +4", "sprites/sword.json", 0, "slash"),
            gear("axe", "weapon", "attack *1.5", "sprites/axe.json", 0, "slash, cleave"),
            gear("mail", "body", "defence +5", "sprites/mail.json"),
            gear("gold_mail", "body", "defence +6", "sprites/mail.json", 2),
            gear("cape", "back", "", "sprites/cape.json"),
            gear("ring", "finger", "attack +1"),
            gear("amulet", "head", "attack +1, defence +1"),
        };
        std::vector<std::string> errors;
        auto l = rpg::ItemLibrary::build(items, {}, sheet.get(), nullptr, &errors);
        REQUIRE_MESSAGE(l, (errors.empty() ? std::string() : errors.front()));
        lib = std::make_shared<const rpg::ItemLibrary>(std::move(*l));
        stats = rpg::StatBlock(sheet);
    }
    EquipResult equip(const char* id) { return rpg::equip(*lib, eq, id, &inv, &stats, &layers); }
    std::vector<std::string> layerNames() const {
        std::vector<std::string> out;
        for (const auto& l : layers.layers) out.push_back(l.name);
        return out;
    }
};

} // namespace

TEST_CASE("equipping takes from the inventory, swaps the slot's item back and applies modifiers") {
    Fixture f;
    f.inv.add(*f.lib, "sword");
    f.inv.add(*f.lib, "axe");
    CHECK(f.equip("sword") == EquipResult::Equipped);
    CHECK(f.eq.item("weapon") == "sword");
    CHECK_FALSE(f.inv.has("sword"));
    CHECK(f.stats.get("attack") == 14.0);
    CHECK(f.equip("axe") == EquipResult::Equipped); // the sword goes back
    CHECK(f.inv.has("sword"));
    CHECK_FALSE(f.inv.has("axe"));
    CHECK(f.stats.get("attack") == 15.0); // ×1.5, the sword's +4 gone
    CHECK(f.eq.abilities(*f.lib) == std::vector<std::string>{"slash", "cleave"});

    CHECK(rpg::unequip(*f.lib, f.eq, "weapon", &f.inv, &f.stats, &f.layers));
    CHECK(f.eq.item("weapon").empty());
    CHECK(f.stats.get("attack") == 10.0);
    CHECK(f.inv.has("axe"));
    CHECK_FALSE(rpg::unequip(*f.lib, f.eq, "weapon", &f.inv, &f.stats, &f.layers)); // empty
    CHECK(f.eq.abilities(*f.lib).empty());

    CHECK(f.equip("mail") == EquipResult::NotInInventory);
    CHECK(f.equip("ring") == EquipResult::NoSlot);
    CHECK(f.equip("nothing") == EquipResult::NotEquipment);
    CHECK(f.stats.get("defence") == 2.0);
}

TEST_CASE("a full inventory keeps the worn item when nothing can go back") {
    Fixture f;
    f.inv.setCapacity(1);
    f.inv.add(*f.lib, "sword");
    REQUIRE(f.equip("sword") == EquipResult::Equipped);
    f.inv.add(*f.lib, "axe"); // the only slot
    CHECK(f.equip("axe") == EquipResult::Equipped); // the axe's slot frees room for the sword
    CHECK(f.inv.has("sword"));
    f.inv.setCapacity(1);
    CHECK_FALSE(rpg::unequip(*f.lib, f.eq, "weapon", &f.inv, &f.stats, &f.layers)); // full
    CHECK(f.eq.item("weapon") == "axe");
    CHECK(f.stats.get("attack") == 15.0);
}

TEST_CASE("worn items show their sprite layers in slot order with their palette swaps") {
    Fixture f;
    f.inv.setCapacity(8);
    for (const char* id : {"sword", "mail", "cape", "amulet", "gold_mail"}) f.inv.add(*f.lib, id);
    CHECK(f.equip("sword") == EquipResult::Equipped);
    CHECK(f.equip("cape") == EquipResult::Equipped);
    CHECK(f.equip("mail") == EquipResult::Equipped);
    CHECK(f.equip("amulet") == EquipResult::Equipped); // no layer
    CHECK(f.layerNames() == std::vector<std::string>{"back", "body", "weapon"});
    CHECK(f.layers.find("back")->order == -1);
    CHECK(f.layers.find("weapon")->path == "sprites/sword.json");
    CHECK(f.layers.find("body")->swap == 0);
    CHECK(f.stats.get("defence") == 8.0);
    CHECK(f.equip("gold_mail") == EquipResult::Equipped); // the same sheet, swap 2
    CHECK(f.layers.find("body")->swap == 2);
    CHECK(f.layerNames() == std::vector<std::string>{"back", "body", "weapon"});
    CHECK(rpg::unequip(*f.lib, f.eq, "back", &f.inv, &f.stats, &f.layers));
    CHECK(f.layerNames() == std::vector<std::string>{"body", "weapon"});

    // A fresh stat block and layer list from the worn items.
    rpg::StatBlock fresh(f.sheet);
    scene::SpriteLayers again;
    rpg::refreshEquipment(*f.lib, f.eq, &fresh, &again);
    CHECK(fresh.get("defence") == f.stats.get("defence"));
    CHECK(fresh.get("attack") == f.stats.get("attack"));
    CHECK(again.layers.size() == 2);

    // Equal orders keep insertion order; set replaces by name.
    scene::SpriteLayers l;
    l.set({.name = "a", .path = "", .image = 0, .order = 1});
    l.set({.name = "b", .path = "", .image = 0, .order = 1});
    l.set({.name = "c", .path = "", .image = 0, .order = -2});
    l.set({.name = "a", .path = "x", .image = 0, .order = 1});
    std::vector<std::string> names;
    for (const auto& x : l.layers) names.push_back(x.name);
    CHECK(names == std::vector<std::string>{"c", "b", "a"});
}

TEST_CASE("a rejected equipment exchange preserves the exact bag, worn gear and modifiers") {
    Fixture f;
    auto axes = gear("axes", "weapon", "attack +9");
    axes.stackSize = 3;
    auto lib = rpg::ItemLibrary::build(
        std::vector<rpg::ItemDef>{gear("sword", "weapon", "attack +4", "sword.json"), axes}, {},
        f.sheet.get());
    REQUIRE(lib);
    f.inv.setCapacity(1);
    f.inv.add(*lib, "sword");
    REQUIRE(rpg::equip(*lib, f.eq, f.inv.slots()[0].item, &f.inv, &f.stats, &f.layers) ==
            EquipResult::Equipped);
    REQUIRE(f.inv.add(*lib, "axes", 2) == 0);
    const auto before = f.inv.toJson();
    CHECK(rpg::equip(*lib, f.eq, f.inv.slots()[0].item, &f.inv, &f.stats, &f.layers) ==
          EquipResult::InventoryFull);
    CHECK(f.inv.toJson() == before);
    CHECK(f.eq.item("weapon") == "sword");
    CHECK(f.stats.get("attack") == 14.0);
    REQUIRE(f.layers.layers.size() == 1);
    CHECK(f.layers.layers[0].path == "sword.json");
}
