#include "render_fixture.hpp"
#include "script/script_host.hpp"
#include "support/golden.hpp"
#include <doctest/doctest.h>
#if OBSKUR_SCRIPTING
TEST_CASE("cutscene skip executes remaining commands and releases input") {
    for (bool skip : {false, true}) {
        auto engine =
            obskur::test::makeRenderEngine({.clearColor = {0.3f, 0.2f, 0.1f, 1.f},
                                            .window = {480, 270},
                                            .resolution = {240, 135},
                                            .scaleMode = obskur::ScaleMode::IntegerLetterbox});
        REQUIRE(engine);
        std::string why;
        REQUIRE(engine->scripts()->startChunk(R"(
 cutscene.play(function()
   world.set_flag("first",true)
   cutscene.wait(0.5)
   cutscene.camera_to(10,20,0.2)
   cutscene.fade_out(0.1)
   world.add("reward",5)
   cutscene.fade_in(0.1)
 end)
 )",
                                              "cutscene", &why));
        CHECK(engine->cutscene().active());
        REQUIRE(engine->step(14));
        if (skip)
            engine->cutscene().skip();
        else {
            auto check = obskur::test::checkGolden("cutscene_bars", engine->lastUi(), 0,
                                                   obskur::test::defaultGoldenConfig());
            CHECK_MESSAGE(check.passed, check.message);
        }
        REQUIRE(engine->step(skip ? 1 : 60));
        CHECK_FALSE(engine->cutscene().active());
        CHECK(engine->world().flag("first"));
        CHECK(engine->world().integer("reward") == 5);
        CHECK(engine->scene().camera().position() == glm::vec2{10, 20});
    }
}
#endif
