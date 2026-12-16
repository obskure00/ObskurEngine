#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/inspect.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

using namespace obskur::scene;

namespace {

const InspectedComponent* find(const std::vector<InspectedComponent>& list, std::string_view t) {
    for (const auto& c : list)
        if (c.type == t) return &c;
    return nullptr;
}
const InspectedField* field(const InspectedComponent& c, std::string_view name) {
    for (const auto& f : c.fields)
        if (f.name == name) return &f;
    return nullptr;
}

} // namespace

TEST_CASE("inspect reads an entity's components through meta, with widgets") {
    Scene scene;
    const entt::entity e = scene.spawn({1.0f, 2.0f, 3.0f});
    auto& reg = scene.registry();
    reg.emplace<Name>(e, Name{"Lantern"});
    reg.emplace<Sprite>(e, Sprite{.pivot = {4, 9}, .kind = SpriteKind::Flat, .depthBias = 1.5f});
    reg.emplace<Light>(e, Light{.kind = LightKind::Spot, .color = {255, 128, 0, 255}});

    const auto comps = inspect(reg, e);
    REQUIRE(find(comps, "Transform") != nullptr);
    const InspectedComponent* sprite = find(comps, "Sprite");
    REQUIRE(sprite != nullptr);
    CHECK(field(*sprite, "pivot")->widget == FieldWidget::IVec2);
    CHECK(field(*sprite, "pivot")->value.list == std::vector<double>{4.0, 9.0});
    CHECK(field(*sprite, "kind")->widget == FieldWidget::Enum);
    CHECK(field(*sprite, "kind")->value.text == "Flat");
    CHECK(field(*sprite, "image")->widget == FieldWidget::Asset);
    CHECK(field(*sprite, "depthBias")->value.number == doctest::Approx(1.5));
    const InspectedComponent* light = find(comps, "Light");
    REQUIRE(light != nullptr);
    CHECK(field(*light, "color")->widget == FieldWidget::Colour);
    CHECK(field(*light, "color")->value.text == "#ff8000");
    CHECK(field(*light, "direction")->widget == FieldWidget::Vec3);
    CHECK(field(*light, "shadows")->widget == FieldWidget::Bool);
    CHECK(field(*find(comps, "Name"), "name")->value.text == "Lantern");
    CHECK(inspect(reg, entt::null).empty());
}

TEST_CASE("setField edits one field live, and refuses bad values") {
    Scene scene;
    const entt::entity e = scene.spawn({0.0f, 0.0f, 0.0f});
    auto& reg = scene.registry();
    reg.emplace<Light>(e, Light{});
    reg.emplace<Sprite>(e, Sprite{.pivot = {1, 2}});

    CHECK(setField(reg, e, "Light", "radius", FieldValue::ofNumber(96.0)));
    CHECK(reg.get<Light>(e).radius == 96.0f);
    CHECK(reg.get<Light>(e).intensity == 1.0f); // the other fields stay
    CHECK(setField(reg, e, "Light", "kind", FieldValue::ofText("Spot")));
    CHECK(reg.get<Light>(e).kind == LightKind::Spot);
    CHECK(setField(reg, e, "Light", "color", FieldValue::ofText("#80102030")));
    CHECK(reg.get<Light>(e).color == glm::u8vec4(0x10, 0x20, 0x30, 0x80));
    CHECK(setField(reg, e, "Sprite", "pivot", FieldValue::ofList({7, 8})));
    CHECK(reg.get<Sprite>(e).pivot == glm::ivec2(7, 8));
    CHECK(setField(reg, e, "Sprite", "overlay", FieldValue::ofBool(true)));
    CHECK(reg.get<Sprite>(e).overlay);

    CHECK_FALSE(setField(reg, e, "Light", "kind", FieldValue::ofText("Laser")));
    CHECK_FALSE(setField(reg, e, "Light", "nope", FieldValue::ofNumber(1)));
    CHECK_FALSE(setField(reg, e, "Body", "radius", FieldValue::ofNumber(1))); // not on e
    CHECK_FALSE(setField(reg, e, "Sprite", "pivot", FieldValue::ofList({1})));
    CHECK(reg.get<Light>(e).kind == LightKind::Spot);
    CHECK(reg.get<Sprite>(e).pivot == glm::ivec2(7, 8));
}

TEST_CASE("an entity saved as a prefab round-trips through JSON") {
    Scene scene;
    auto& reg = scene.registry();
    const entt::entity e = scene.spawn({5.0f, 6.0f, 0.0f});
    reg.emplace<Name>(e, Name{"Torch"});
    reg.emplace<Light>(e, Light{.kind = LightKind::Spot,
                                .color = {10, 20, 30, 200},
                                .intensity = 0.25f,
                                .direction = {0.0f, 1.0f, -1.0f},
                                .flicker = 0.5f,
                                .shadows = true});
    reg.emplace<Sprite>(e, Sprite{.pivot = {3, 4}, .kind = SpriteKind::SouthFace});
    reg.emplace<PersistentId>(e, PersistentId{1, 2});
    setField(reg, e, "Light", "radius", FieldValue::ofNumber(33.0)); // an edit, then the save

    const Prefab saved = prefabFromEntity(reg, e, "prefabs/torch.json");
    for (const PrefabComponent& c : saved.components) {
        CHECK(c.type != "Transform");
        CHECK(c.type != "PersistentId");
    }
    const std::string json = prefabToJson(saved);
    std::string error;
    const auto parsed = parsePrefab(json, "prefabs/torch.json", &error);
    REQUIRE_MESSAGE(parsed, error);

    const entt::entity copy = instantiate(scene, *parsed, {0.0f, 0.0f, 0.0f}, {});
    const Light& a = reg.get<Light>(e);
    const Light& b = reg.get<Light>(copy);
    CHECK(b.kind == a.kind);
    CHECK(b.color == a.color);
    CHECK(b.intensity == a.intensity);
    CHECK(b.radius == 33.0f);
    CHECK(b.direction == a.direction);
    CHECK(b.flicker == a.flicker);
    CHECK(b.shadows);
    CHECK(reg.get<Sprite>(copy).pivot == glm::ivec2(3, 4));
    CHECK(reg.get<Sprite>(copy).kind == SpriteKind::SouthFace);
    CHECK(reg.get<Name>(copy).name == "Torch");
    // Saving the copy gives the same JSON.
    CHECK(prefabToJson(prefabFromEntity(reg, copy, "prefabs/torch.json")) == json);
}

TEST_CASE("relative asset paths and the entity filter") {
    CHECK(relativeTo("maps/a/prefabs/torch.json", "maps/a/art/torch.png") == "../art/torch.png");
    CHECK(relativeTo("prefabs/torch.json", "prefabs/torch.png") == "torch.png");
    CHECK(relativeTo("torch.json", "art/torch.png") == "art/torch.png");
    CHECK(relativeTo("a/b/c.json", "d.png") == "../../d.png");

    Scene scene;
    auto& reg = scene.registry();
    const entt::entity hero = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<Name>(hero, Name{"Hero"});
    reg.emplace<Sprite>(hero, Sprite{});
    const entt::entity lamp = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<Light>(lamp, Light{});
    CHECK(entityLabel(reg, hero).ends_with(" Hero"));
    CHECK(entityLabel(reg, lamp).starts_with("#"));
    CHECK(entityMatches(reg, hero, ""));
    CHECK(entityMatches(reg, hero, "hero"));
    CHECK(entityMatches(reg, hero, "sprite HER"));
    CHECK_FALSE(entityMatches(reg, hero, "light"));
    CHECK(entityMatches(reg, lamp, "light"));
    CHECK_FALSE(entityMatches(reg, lamp, "hero light"));
}

TEST_CASE("setField keeps a component's runtime state, such as a body's physics handle") {
    Scene scene;
    auto& reg = scene.registry();
    const entt::entity e = scene.spawn({8.0f, 8.0f, 0.0f});
    reg.emplace<obskur::physics::Body>(e);
    const auto handle = reg.get<obskur::physics::Body>(e).handle;
    REQUIRE(handle != 0);
    REQUIRE(setField(reg, e, "Body", "height", FieldValue::ofNumber(6.0)));
    CHECK(reg.get<obskur::physics::Body>(e).height == doctest::Approx(6.0f));
    CHECK(reg.get<obskur::physics::Body>(e).handle == handle);
    scene.step(1.0f / 60.0f); // the physics step reads the body through its handle
    CHECK(reg.get<obskur::physics::Body>(e).handle == handle);
}
