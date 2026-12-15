#include "sim/scene/components.hpp"
#include "sim/scene/reflect.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string_view through operator<< (MSVC needs it)
#include <string_view>
#include <vector>

namespace game {

struct Burning {
    float dps = 0.0f;
    int ticks = 0;
    bool spreads = false;
};
OBSKUR_COMPONENT(Burning, dps, ticks, spreads)

struct PlayerTag {};
OBSKUR_TAG_COMPONENT(PlayerTag)

} // namespace game

using namespace obskur::scene;
using namespace entt::literals;

TEST_CASE("OBSKUR_COMPONENT registers the type and its fields in declaration order") {
    const entt::meta_type type = registerComponent<game::Burning>();
    REQUIRE(type);
    CHECK(type.name() == "Burning");
    CHECK(fieldNames(type) == std::vector<std::string_view>{"dps", "ticks", "spreads"});
    CHECK(findComponent("Burning") == type);
    CHECK(registerComponent<game::Burning>() == type); // idempotent
    CHECK(fieldNames(type).size() == 3u);

    // Fields read and write through meta.
    game::Burning burning{2.5f, 3, false};
    CHECK(type.data("ticks"_hs).get(burning).cast<int>() == 3);
    CHECK(type.data("dps"_hs).set(burning, 7.0f));
    CHECK(burning.dps == 7.0f);
    CHECK(type.data("spreads"_hs).type() == entt::resolve<bool>());

    const entt::meta_type tag = registerComponent<game::PlayerTag>();
    CHECK(tag.name() == "PlayerTag");
    CHECK(fieldNames(tag).empty());
    CHECK_FALSE(findComponent("NoSuchComponent"));
}

TEST_CASE("Core components are reflected") {
    registerCoreComponents();
    CHECK(fieldNames(findComponent("Transform")) == std::vector<std::string_view>{"x", "y", "z"});
    CHECK(fieldNames(findComponent("Sprite")) ==
          std::vector<std::string_view>{"image", "pivot", "srcPos", "srcSize", "kind", "flip",
                                        "tint", "depthBias", "overlay", "translucent", "visible",
                                        "emissiveStrength", "sway", "reflect", "cycle", "swap",
                                        "reveal"});
    CHECK(findComponent("PendingDestroy"));
}
