#pragma once

#include "rpg/items/exchange.hpp"

namespace obskur::rpg {
class WorldState;

struct RecipeDef {
    std::string id, ingredients, output;
};
struct GatheringDef {
    std::string id, output;
    double days = 1; // Positive whole world days until available again.
};
OBSKUR_RECORD(RecipeDef, id, ingredients, output)
OBSKUR_RECORD(GatheringDef, id, output, days)

enum class Gather { Harvested, Unknown, Depleted, NoRoom, InvalidState };

class Crafting {
public:
    static constexpr std::string_view prefix = "modules.crafting.ready.";
    static std::optional<Crafting>
    build(const data::Records& records, std::shared_ptr<const ItemLibrary> items, std::string& why);
    Exchange craft(Inventory& bag, std::string_view recipe) const;
    Gather gather(Inventory& bag, WorldState& world, std::string_view node) const;
    static bool hasState(const WorldState& world);
    bool compatible(const WorldState& world) const;

private:
    struct Recipe {
        std::vector<ItemStack> inputs, outputs;
    };
    struct Node {
        std::vector<ItemStack> outputs;
        int days = 1;
    };
    std::shared_ptr<const ItemLibrary> items_;
    std::map<std::string, Recipe, std::less<>> recipes_;
    std::map<std::string, Node, std::less<>> nodes_;
};
} // namespace obskur::rpg
