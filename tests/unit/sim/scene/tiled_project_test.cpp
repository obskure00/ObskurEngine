#include "sim/scene/tiled_project.hpp"

#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

TEST_CASE("Tiled project: property types come from the reflection, and the fixture is current") {
    obskur::scene::registerEngineTypes();
    // Other tests register their own components; the committed project holds the engine's.
    const auto engine = [](std::string_view name) {
        for (const std::string_view n :
             {"Animator",        "Backdrop",      "BlobShadow",       "Body",
              "Direction",       "LightShaft",    "Facing",           "FootprintShape",
              "LedgePolicy",     "Light",         "LightKind",        "LightSprite",
              "Occluder",        "OccluderShape", "PendingDestroy",   "PersistentId",
              "PlayerControl",   "SegmentProp",   "SilhouetteShadow", "Sprite",
              "ParticleEmitter", "ParticleMode",  "CoverBender",      "RevealFocus",
              "SpriteKind",      "Transform",     "Trigger",          "Saddle",
              "PersonalMount"}) {
            if (n == name) return true;
        }
        return false;
    };
    const std::string text = obskur::scene::tiledProjectJson(engine);
    CHECK(text == obskur::scene::tiledProjectJson(engine)); // deterministic
    // Enums, vector classes and components with typed members and defaults.
    CHECK(text.find(R"("name": "FootprintShape")") != std::string::npos);
    CHECK(text.find(R"("name": "vec2")") != std::string::npos);
    CHECK(text.find(R"("name": "Body")") != std::string::npos);
    CHECK(text.find(R"("propertyType": "LedgePolicy")") != std::string::npos);
    CHECK(text.find(R"("type": "file")") != std::string::npos); // Sprite.image, Animator.sheet
    CHECK(text.find(R"("value": "#ffffffff")") != std::string::npos); // Sprite.tint

    CHECK(text.find(R"("name": "PersonalMount")") != std::string::npos);
    CHECK(text.find(R"("name": "Saddle")") != std::string::npos);
    // This fixture includes only the selected types. For a full project export
    // use obskur_cook tiled-project --project games/sample.
    const std::filesystem::path committed = std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                            "fixtures" / "tiled" / "obskur.tiled-project";
    std::ifstream in(committed, std::ios::binary);
    REQUIRE(in);
    const std::string existing((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
    CHECK_MESSAGE(existing == text, "update the filtered Tiled types in " << committed);
}
