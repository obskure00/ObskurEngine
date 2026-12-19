// Sedge production proof (M21.5). Uses the same sheets and layer composition as a game,
// without requiring a licensed Aseprite installation on a build worker.
#include "render_fixture.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/composition.hpp"
#include "support/golden.hpp"
#include "ui/font.hpp"

#include <array>
#include <filesystem>
#include <ostream>

namespace {
using namespace obskur;
using anim::SpriteSheet;
using assets::Image;
constexpr std::array slots{"cloak", "figure", "armour", "hair", "spear", "shield"};
constexpr std::array labels{"Run 1",  "Run 2",   "Run 3",  "Run 4",  "Wind-up", "Draw",
                            "Strike", "Recover", "Cloak",  "Figure", "Armour",  "Hair",
                            "Spear",  "Shield",  "Ride 1", "Ride 2", "Ride 3",  "Ride 4"};
constexpr int margin = 90, cell = 64, pitch = 42, header = 38;
constexpr glm::u8vec4 jade{121, 222, 193, 255}, gold{248, 192, 103, 255};

TEST_CASE("production: Sedge layers match Aseprite across every frame and direction") {
    assets::AssetManager assets({.workers = 0});
    const auto root = std::filesystem::path(OBSKUR_SOURCE_DIR);
    REQUIRE(assets.vfs().mount(root / "art/actors/sedge/export"));
    REQUIRE(assets.vfs().mount(root / "assets"));
    const auto foot = assets.loadNow<SpriteSheet>("sedge.json");
    const auto rider = assets.loadNow<SpriteSheet>("mounted.json");
    const auto horse = assets.loadNow<SpriteSheet>("mare.json");
    REQUIRE(foot.ready());
    REQUIRE(rider.ready());
    REQUIRE(horse.ready());
    for (const auto* sheet : {&*foot, &*rider, &*horse}) {
        REQUIRE(sheet->frames.size() == 64);
        CHECK(sheet->albedo.pixels.size() == 42 * 37 * 64 * 4);
        CHECK_FALSE(sheet->material());
        CHECK_FALSE(sheet->emissiveMap());
    }
    // South looks straight at the camera on foot and in every saddle transition.
    // Check just the face, since the spear, shield and cloak are asymmetric.
    const auto checkFace = [](const SpriteSheet& sheet, const anim::Frame& frame, int eyeY) {
        const auto pixel = [&](int dx, int dy) {
            return sheet.albedo.at(frame.pos.x + frame.pivot.x + dx, frame.pos.y + eyeY + dy);
        };
        constexpr glm::u8vec4 ink{25, 21, 45, 255};
        CHECK(pixel(-2, 0) == ink);
        CHECK(pixel(2, 0) == ink);
        CHECK(pixel(0, 0) != ink);
        for (int dy = -4; dy <= 3; ++dy)
            for (int dx = 1; dx <= 4; ++dx) CHECK(pixel(-dx, dy) == pixel(dx, dy));
    };
    constexpr std::array eyeRow{9, 8, 9, 8, 10, 9, 9, 9};
    for (std::size_t pose = 0; pose < eyeRow.size(); ++pose) {
        CAPTURE(pose);
        constexpr std::size_t south = 3 * 8; // E, NE, N, S in both exported frame lists.
        checkFace(*foot, foot->frames[south + pose], eyeRow[pose]);
        checkFace(*rider, rider->frames[south + pose], 7);
    }
    const auto page = assets.loadNow<Image>("ui/pixel5x7.png");
    REQUIRE(page.ready());
    auto desc = assets.vfs().readText("ui/pixel5x7.json");
    REQUIRE(desc);
    std::string why;
    const auto font = ui::parseGridFont(*desc, *page, &why);
    REQUIRE_MESSAGE(font, why);
    Image proof(margin + 8 * cell + 8, header + pitch * int(labels.size()) + 8, {19, 22, 36, 255});
    const auto text = [&](int left, int top, std::string_view value, glm::u8vec4 colour) {
        std::vector<ui::GlyphQuad> quads;
        ui::layoutText(*font, {left, top}, value, &quads);
        for (const auto& q : quads)
            for (int y = 0; y < q.src.w; ++y)
                for (int x = 0; x < q.src.z; ++x)
                    if (assets::isOpaque(page->at(q.src.x + x, q.src.y + y)))
                        proof.set(q.dst.x + x, q.dst.y + y, colour);
    };
    text(12, 14, "SEDGE", gold);
    for (int row = 0; row < int(labels.size()); ++row)
        text(12, header + pitch * row + 17, labels[static_cast<std::size_t>(row)],
             row == 6 ? gold : jade);
    SpriteSheet blank;
    blank.frames = foot->frames;
    blank.albedo = Image(foot->albedo.width, foot->albedo.height);
    scene::SpriteLayers gear, seat;
    seat.set({.name = "saddle", .path = "mounted.json", .image = rider.id()});
    std::vector<assets::Handle<Image>> parts;
    int order = 0;
    for (const auto* slot : slots) {
        const auto path = std::string(slot) + ".png";
        const auto& part = parts.emplace_back(assets.loadNow<Image>(path));
        REQUIRE(part.ready());
        REQUIRE(part->width == blank.albedo.width);
        REQUIRE(part->height == blank.albedo.height);
        gear.set({.name = slot, .path = path, .image = part.id(), .order = ++order});
    }
    const fx::PaletteTables palette;
    for (int col = 0; col < 8; ++col) {
        const auto dir = static_cast<anim::Direction>(col);
        const auto left = margin + col * cell;
        text(left + 26, 14, anim::directionSuffix(dir), jade);
        const auto draw = [&](int row, const anim::PaperDoll& doll) {
            REQUIRE(doll.warnings.empty());
            const int top = header + row * pitch;
            int count = 0;
            for (int y = 0; y < pitch - 1; ++y)
                for (int x = 0; x < cell - 1; ++x)
                    proof.set(left + x, top + y,
                              row == 6 ? glm::u8vec4(65, 45, 46, 255)
                                       : glm::u8vec4(33, 38, 56, 255));
            for (int y = 0; y < doll.image.height; ++y)
                for (int x = 0; x < doll.image.width; ++x) {
                    const auto pixel = doll.image.at(x, y);
                    if (!assets::isOpaque(pixel)) continue;
                    proof.set(left + 32 + x - doll.pivot.x, top + 36 + y - doll.pivot.y, pixel);
                    ++count;
                }
            // The far shield disappears completely behind the torso in the NE view.
            CHECK((count == 0) == (row == 13 && dir == anim::Direction::NE));
        };
        for (auto tag : {"run", "attack", "ride"}) {
            CAPTURE(col);
            CAPTURE(tag);
            const std::string_view action = tag;
            const bool mounted = action == "ride";
            const auto& sheet = mounted ? *horse : *foot;
            const auto ref = sheet.findClip(tag, dir);
            REQUIRE(ref.clip >= 0);
            CHECK_FALSE(ref.flip);
            const auto& clip = sheet.clips[static_cast<std::size_t>(ref.clip)];
            REQUIRE(clip.sequence.size() == 4);
            scene::Sprite sprite;
            sprite.flip = static_cast<std::uint8_t>(ref.flip);
            int k = 0;
            for (int f : clip.sequence) {
                REQUIRE(f >= 0);
                REQUIRE(static_cast<std::size_t>(f) < sheet.frames.size());
                const auto& frame = sheet.frames[static_cast<std::size_t>(f)];
                REQUIRE(frame.size == glm::ivec2(42, 37));
                using D = anim::Direction;
                const bool west = dir == D::W || dir == D::NW || dir == D::SW;
                const bool east = dir == D::E || dir == D::NE || dir == D::SE;
                REQUIRE(frame.pivot == glm::ivec2(mounted && west ? 21 : 20, mounted ? 34 : 31));
                if (mounted) {
                    draw(14 + k, anim::paperDoll(assets, sheet, f, dir, sprite, seat, palette));
                } else {
                    // A baked-vs-layered comparison alone cannot catch an anatomically
                    // mirrored pose: the same mistake can appear in both exports.
                    int spearOverlap = 0, shieldOverlap = 0;
                    int spearOffset = 0, shieldOffset = 0;
                    for (int y = 0; y < frame.size.y; ++y) {
                        for (int x = 0; x < frame.size.x; ++x) {
                            const auto visible = [&](std::size_t slot) {
                                return assets::isOpaque(
                                    parts[slot]->at(frame.pos.x + x, frame.pos.y + y));
                            };
                            const bool body = visible(0) || visible(1) || visible(2) || visible(3);
                            if (visible(4)) {
                                spearOverlap += int(body);
                                spearOffset += x - frame.pivot.x;
                            }
                            if (visible(5)) {
                                shieldOverlap += int(body);
                                shieldOffset += x - frame.pivot.x;
                            }
                        }
                    }
                    CHECK((spearOverlap > 0) == (east || dir == D::S));
                    CHECK((shieldOverlap > 0) == (west || dir == D::S));
                    if (dir == D::N || dir == D::S) {
                        const int right = dir == D::N ? 1 : -1;
                        CHECK(spearOffset * right > 0);
                        CHECK(shieldOffset * right < 0);
                    }
                    const auto layered =
                        anim::paperDoll(assets, blank, f, dir, sprite, gear, palette);
                    const auto exported =
                        anim::paperDoll(assets, sheet, f, dir, sprite, {}, palette);
                    CHECK(layered.image == exported.image);
                    draw((action == "run" ? 0 : 4) + k, layered);
                    if (action == "attack" && k == 2) {
                        int row = 8;
                        for (auto& part : gear.layers) {
                            scene::SpriteLayers single;
                            single.set(part);
                            draw(row++,
                                 anim::paperDoll(assets, blank, f, dir, sprite, single, palette));
                        }
                    }
                }
                ++k;
            }
            anim::Animator a;
            a.play(tag, dir);
            std::vector<std::pair<int, std::string>> events;
            for (int step = 1; step <= 30; ++step) {
                const int f =
                    anim::advance(a, sheet, 1.f / 60.f, [&](const anim::FrameEvent& ev, int) {
                        events.emplace_back(step, ev.name);
                    });
                REQUIRE(f >= 0);
                CHECK(a.flip == ref.flip);
            }
            if (action == "attack") {
                const decltype(events) expected{{12, "hitbox:on"}, {18, "hitbox:off"}};
                CHECK(events == expected);
                CHECK(a.finished);
            } else {
                const decltype(events) expected{{6, mounted ? "stride_left" : "foot_left"},
                                                {18, mounted ? "stride_right" : "foot_right"},
                                                {30, mounted ? "stride_left" : "foot_left"}};
                CHECK(events == expected);
                CHECK_FALSE(a.finished);
            }
        }
    }
    auto golden = test::checkGolden("sedge", proof, 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
} // namespace
