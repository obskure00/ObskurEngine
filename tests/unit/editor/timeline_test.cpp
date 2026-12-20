#include "core/local_file.hpp"
#include "editor/timeline_session.hpp"
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::rpg;
namespace fs = std::filesystem;
TEST_CASE(
    "timeline compiler sorts endpoints, preserves decision order, and round trips all tracks") {
    Timeline cues{{Track::Talk, 60, 0, "keeper", "ask"},
                  {Track::Reward, 60, 0, "", "silver", "gift", 0, 0, 48, 2},
                  {Track::Camera, 0, 60, "", "", "", -2, 11},
                  {Track::Animation, 0, 30, "keeper", "run"},
                  {Track::Move, 0, 30, "keeper", "", "", 32, 50, 120},
                  {Track::Speech, 10, 40, "keeper", "Welcome!\nHere."},
                  {Track::Fade, 0, 5, "", "in"},
                  {Track::Sound, 30, 30, "", "bell.wav"},
                  {Track::Music, 0, 100, "", "music.ogg"},
                  {Track::Ambience, 0, 100, "", "wind.wav"},
                  {Track::Fade, 5, 5, "", "out"}};
    auto bytes = serializeTimeline(cues);
    REQUIRE(bytes);
    std::string why;
    auto parsed = parseTimeline(*bytes, why);
    REQUIRE_MESSAGE(parsed, why);
    CHECK(*parsed == cues);
    CHECK(serializeTimeline(*parsed) == bytes);
    auto plan = compileTimeline(cues);
    REQUIRE(plan);
    REQUIRE(plan.events.size() == 20);
    CHECK(plan.events.front().tick == 0);
    CHECK(plan.events.back().tick == 100);
    std::vector<std::size_t> atDecision;
    for (const auto& e : plan.events)
        if (e.tick == 60) atDecision.push_back(e.cue);
    CHECK(atDecision == std::vector<std::size_t>{2, 7, 0, 1});
    cues[10].at = 4;
    CHECK_FALSE(compileTimeline(cues));
    cues[10].at = 5;
    cues[0].at = 59;
    CHECK_FALSE(compileTimeline(cues));
    cues[0].at = 60;
    cues.push_back(cues[1]);
    CHECK_FALSE(compileTimeline(cues));
}

TEST_CASE(
    "timeline input refuses malformed files, hostile paths, invalid numbers and incomplete cues") {
    std::string why;
    for (auto invalid : {"[]", "{", R"({"version":1,"cues":[]})", R"({"version":2,"cues":[]})",
                         R"({"version":1,"other":0,"cues":[]})", R"({"version":1,"cues":[{}]})"}) {
        CHECK_FALSE(parseTimeline(invalid, why));
        CHECK_FALSE(why.empty());
    }
    for (auto invalid :
         {R"("track":"unknown")", R"("track":"speech","value":false)",
          R"("track":"fade","value":"near")", R"("track":"move","actor":"guide","x":1.5)",
          R"("track":"camera","y":18446744073709551615)", R"("track":"camera","xx":2)",
          R"("track":"move")", R"("track":"animation","actor":"a")",
          R"("track":"music","value":"../track.ogg")",
          R"("track":"reward","value":"coins","grant":"one")"}) {
        CAPTURE(invalid);
        CHECK_FALSE(parseTimeline(
            std::string(R"({"version":1,"cues":[{"at":0,"duration":2,)") + invalid + "}]}", why));
        CHECK_FALSE(why.empty());
    }
    CHECK_FALSE(parseTimeline(std::string(256 * 1024 + 1, ' '), why));
    CHECK_FALSE(serializeTimeline({{Track::Reward, 0, 0, "", "timeline.id.grant.once", "second"}}));
    CHECK_FALSE(serializeTimeline({{Track::Reward, 0, 0, "", "coins", "bad.id"}}));
    CHECK_FALSE(serializeTimeline({{Track::Reward, 0, 0, "", "coins", "once", 0, 0, 48, -1}}));
    CHECK_FALSE(serializeTimeline({{Track::Camera, -1, 1}}));
    CHECK_FALSE(serializeTimeline({{Track::Camera, maxTimelineTicks, 1}}));
    CHECK_FALSE(serializeTimeline({{Track::Camera, 0, 0}}));
    CHECK_FALSE(serializeTimeline({{Track::Speech, 0, 2, "", std::string(1025, 'X')}}));
    CHECK_FALSE(serializeTimeline(Timeline(129)));
    CHECK_FALSE(serializeTimeline({{Track(80), 0, 1}}));
    CHECK(timelinePath("../file").empty());
    CHECK(timelinePath("cross-road_1") == "timeline-cross-road_1.json");
}
TEST_CASE("timeline editor keeps invalid drafts local, supports undo and protects pending and "
          "external edits") {
    auto dir = fs::temp_directory_path() / "obskur_tests" / "timeline-doc";
    fs::remove_all(dir);
    fs::create_directories(dir);
    editor::TimelineSession doc;
    using editor::MapSave;
    CHECK_FALSE(doc.open(dir, "../bad"));
    CHECK_FALSE(doc.replace({Cue{}}));
    REQUIRE(doc.open(dir, "intro"));
    auto path = dir / timelinePath("intro");
    CHECK(doc.save() == MapSave::Unchanged);
    CHECK_FALSE(doc.undo());
    REQUIRE(doc.replace({{Track::Speech, 1, 1}}));
    CHECK_FALSE(doc.open(dir, "other"));
    CHECK(doc.save() == MapSave::Invalid);
    CHECK_FALSE(fs::exists(path));
    REQUIRE(doc.replace({{Track::Speech, 1, 2, "", "Hello"}}));
    REQUIRE(doc.undo());
    REQUIRE(doc.redo());
    REQUIRE(doc.save() == MapSave::Saved);
    CHECK_FALSE(doc.dirty());
    auto source = readLocalText(path);
    REQUIRE(source);
    auto changed = doc.cues();
    changed[0].value = "Changed";
    auto bytes = serializeTimeline(changed);
    REQUIRE(bytes);
    editor::DocumentStorage pending{dir, timelinePath("intro"), source};
    REQUIRE(pending.stage(*bytes) == MapSave::Staged);
    editor::TimelineSession other;
    REQUIRE(other.open(dir, "intro"));
    REQUIRE(other.replace({Cue{}}));
    CHECK(other.save() == MapSave::RecoveryPending);
    CHECK_FALSE(other.recover());
    REQUIRE(other.undo());
    REQUIRE(other.recover());
    CHECK(other.cues() == changed);
    REQUIRE(other.save() == MapSave::Saved);
    CHECK(readLocalText(path) == bytes);
    REQUIRE(doc.replace({Cue{}}));
    CHECK(doc.save() == MapSave::Conflict);
    CHECK(readLocalText(path) == bytes);
    CHECK(doc.dirty());
    std::ofstream(dir / timelinePath("invalid")) << "corrupt";
    CHECK_FALSE(other.open(dir, "invalid"));
    CHECK(other.id() == "intro");
    fs::remove_all(dir);
}
} // namespace
