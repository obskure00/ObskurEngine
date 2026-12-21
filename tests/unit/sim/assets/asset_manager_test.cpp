#include "sim/assets/asset_manager.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace obskur::assets;

namespace {

std::filesystem::path freshDir(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

Image solid(int w, int h, glm::u8vec4 c) {
    return Image(w, h, c);
}

void writeText(const std::filesystem::path& file, const std::string& text) {
    writeFile({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}, file);
}

// A text asset that reads one referenced file, to cover LoadContext::read and dependencies.
struct Note {
    std::string text;
};

} // namespace

namespace obskur::assets {
template <>
struct AssetTraits<Note> {
    // "@file" includes another file relative to this one; anything else is the text itself.
    static std::optional<Note> decode(LoadContext& ctx) {
        std::string text(ctx.bytes.begin(), ctx.bytes.end());
        if (text == "bad") return std::nullopt;
        if (text == "throw") throw std::runtime_error("invalid note");
        if (text == "unknown") throw 42;
        if (!text.empty() && text[0] == '@') {
            const auto included = ctx.read(text.substr(1));
            if (!included) return std::nullopt;
            text = std::string(included->begin(), included->end());
        }
        return Note{text};
    }
    static Note placeholder() { return {"<missing>"}; }
};
} // namespace obskur::assets

TEST_CASE("Assets: the placeholder image is a 16x16 opaque magenta checker") {
    const Image p = placeholderImage();
    CHECK(p.width == 16);
    CHECK(p.height == 16);
    CHECK(p.at(0, 0) == glm::u8vec4{255, 0, 255, 255});
    CHECK(p.at(4, 0) == glm::u8vec4{0, 0, 0, 255});
    CHECK(p.at(4, 4) == glm::u8vec4{255, 0, 255, 255});
    CHECK(p.at(15, 3) == glm::u8vec4{0, 0, 0, 255});
    CHECK(&AssetManager::placeholder<Image>() == &AssetManager::placeholder<Image>());
    CHECK(AssetManager::placeholder<Image>() == p);

    // The binary alpha rule (§9.6): alpha ≥ 0.5 is opaque.
    CHECK(isOpaque({0, 0, 0, 128}));
    CHECK_FALSE(isOpaque({255, 255, 255, 127}));
}

TEST_CASE("Assets: reference counting, sharing by path, release and id reuse") {
    const auto dir = freshDir("assets_refs");
    REQUIRE(savePng(solid(2, 3, {10, 20, 30, 255}), dir / "a.png"));
    REQUIRE(savePng(solid(4, 1, {1, 2, 3, 255}), dir / "b.png"));

    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    std::vector<AssetId> released;
    CHECK(assets.listenerCount() == 0);
    assets.onRelease<Image>([&](AssetId id) { released.push_back(id); });
    CHECK(assets.listenerCount() == 1);
    assets.onReady<Image>([](AssetId, const Image&) {});
    assets.onReady<Note>([](AssetId, const Note&) {});
    CHECK(assets.listenerCount() == 3);

    Handle<Image> a = assets.loadNow<Image>("a.png");
    REQUIRE(a.ready());
    CHECK(a->width == 2);
    CHECK(a->at(1, 2) == glm::u8vec4{10, 20, 30, 255});
    CHECK(assets.refCount(a.id()) == 1);

    {
        Handle<Image> again = assets.load<Image>("./a.png"); // the same asset, not a second load
        CHECK(again == a);
        CHECK(again.ready());
        CHECK(assets.refCount(a.id()) == 2);
        Handle<Image> copy = again;
        CHECK(assets.refCount(a.id()) == 3);
        Handle<Image> moved = std::move(copy);
        CHECK(assets.refCount(a.id()) == 3);
        CHECK_FALSE(copy.valid());
    }
    CHECK(assets.refCount(a.id()) == 1);
    CHECK(assets.liveCount() == 1);
    CHECK(released.empty());

    const AssetId aId = a.id();
    a.reset();
    CHECK_FALSE(a.valid());
    CHECK(released == std::vector<AssetId>{aId});
    CHECK(assets.liveCount() == 0);
    CHECK(assets.refCount(aId) == 0);

    // A freed id is reused by the next asset.
    Handle<Image> b = assets.loadNow<Image>("b.png");
    CHECK(b.id() == aId);
    CHECK(b->width == 4);

    // Assignment releases the old asset and references the new one.
    Handle<Image> c = assets.loadNow<Image>("a.png");
    CHECK(assets.liveCount() == 2);
    c = b;
    CHECK(assets.refCount(b.id()) == 2);
    CHECK(assets.liveCount() == 1);
    CHECK(released.size() == 2);
}

TEST_CASE("Assets: the Assets panel reads each asset's type and whether it has a file") {
    const auto dir = freshDir("assets_kinds");
    REQUIRE(savePng(solid(2, 3, {10, 20, 30, 255}), dir / "a.png"));
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    const Handle<Image> a = assets.loadNow<Image>("a.png");
    CHECK(std::string_view(assets.kind(a.id())) == "image");
    CHECK_FALSE(assets.inMemory(a.id()));
    const Handle<Image> made = assets.add<Image>("made.png", solid(1, 1, {0, 0, 0, 255}));
    CHECK(assets.inMemory(made.id()));
    CHECK(std::string_view(assets.kind(made.id())) == "image");
    CHECK(std::string_view(assets.kind(9999)) == "?");
}

TEST_CASE("Assets: missing or broken files read as the placeholder and never throw") {
    const auto dir = freshDir("assets_fail");
    writeText(dir / "broken.png", "not a png");
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));

    int readyCalls = 0;
    Image seen;
    assets.onReady<Image>([&](AssetId, const Image& image) {
        ++readyCalls;
        seen = image;
    });

    const Handle<Image> missing = assets.loadNow<Image>("missing.png");
    CHECK(missing.failed());
    CHECK(*missing == placeholderImage());
    CHECK(readyCalls == 1); // uploads see the placeholder, so something is drawn
    CHECK(seen == placeholderImage());

    const Handle<Image> broken = assets.loadNow<Image>("broken.png");
    CHECK(broken.failed());
    CHECK(broken->width == 16);

    const Handle<Image> invalid = assets.loadNow<Image>("../outside.png");
    CHECK(invalid.failed());
    CHECK(invalid->width == 16);

    const Handle<Image> none;
    CHECK_FALSE(none.valid());
    CHECK(none.failed());
    CHECK(none.get() == placeholderImage());
    CHECK(readyCalls == 3);
}

TEST_CASE("Assets: asynchronous loads complete on workers and hand over on update()") {
    const auto dir = freshDir("assets_async");
    for (int i = 0; i < 24; ++i) {
        REQUIRE(savePng(solid(i + 1, 2, {static_cast<std::uint8_t>(i), 0, 0, 255}),
                        dir / ("img" + std::to_string(i) + ".png")));
    }

    AssetManager assets({.workers = 3});
    REQUIRE(assets.vfs().mount(dir));
    const auto mainThread = std::this_thread::get_id();
    int callbacks = 0;
    bool onMain = true;
    assets.onReady<Image>([&](AssetId, const Image&) {
        ++callbacks;
        onMain = onMain && std::this_thread::get_id() == mainThread;
    });

    LoadGroup group(assets);
    std::vector<Handle<Image>> handles;
    for (int i = 0; i < 24; ++i) {
        handles.push_back(group.require<Image>("img" + std::to_string(i) + ".png"));
    }
    group.require<Image>("missing.png");
    CHECK(group.size() == 25);
    // Nothing is handed over before update(), however fast the workers are.
    CHECK_FALSE(group.ready());
    CHECK(handles[0].loading());
    CHECK(handles[0]->width == 16); // the placeholder while loading
    CHECK(callbacks == 0);
    CHECK(group.progress() == doctest::Approx(0.0f));

    assets.waitAll();
    CHECK(assets.pendingCount() == 0);
    CHECK(group.ready());
    CHECK(group.progress() == doctest::Approx(1.0f));
    CHECK(group.failedCount() == 1);
    CHECK(callbacks == 25);
    CHECK(onMain);
    for (int i = 0; i < 24; ++i) {
        CHECK(handles[static_cast<std::size_t>(i)].ready());
        CHECK(handles[static_cast<std::size_t>(i)]->width == i + 1);
    }

    // The group keeps its assets alive; clearing it frees those nobody else holds.
    CHECK(assets.liveCount() == 25);
    handles.clear();
    CHECK(assets.liveCount() == 25);
    group.clear();
    CHECK(assets.liveCount() == 0);
}

TEST_CASE("Assets: a result for an asset freed while it decoded is dropped") {
    const auto dir = freshDir("assets_stale");
    REQUIRE(savePng(solid(3, 3, {9, 9, 9, 255}), dir / "a.png"));
    AssetManager assets({.workers = 0}); // decodes inline: the result waits for update()
    REQUIRE(assets.vfs().mount(dir));
    int callbacks = 0;
    assets.onReady<Image>([&](AssetId, const Image&) { ++callbacks; });

    Handle<Image> a = assets.load<Image>("a.png");
    const AssetId id = a.id();
    a.reset(); // freed before the hand-over
    Handle<Image> other = assets.add("generated", solid(1, 1, {1, 1, 1, 255}));
    CHECK(other.id() == id); // the id is reused at once
    CHECK(callbacks == 1);   // add() fires at once
    CHECK(assets.update() == 0);
    CHECK(callbacks == 1);
    CHECK(other->width == 1); // not overwritten by a.png's stale result
}

TEST_CASE("Assets: in-memory assets, typed lookups, dependencies and reload") {
    const auto dir = freshDir("assets_reload");
    writeText(dir / "notes" / "main.txt", "@parts/inner.txt");
    writeText(dir / "notes" / "parts" / "inner.txt", "hello");
    writeText(dir / "plain.txt", "plain");

    AssetManager assets({.workers = 2});
    REQUIRE(assets.vfs().mount(dir));
    std::vector<std::string> seen;
    assets.onReady<Note>([&](AssetId, const Note& note) { seen.push_back(note.text); });

    Handle<Note> note = assets.loadNow<Note>("notes/main.txt");
    REQUIRE(note.ready());
    CHECK(note->text == "hello");
    CHECK(assets.files(note.id()) ==
          std::vector<std::string>{"notes/main.txt", "notes/parts/inner.txt"});

    // Types are separate namespaces: the same path as an Image is another asset.
    const Handle<Image> asImage = assets.loadNow<Image>("notes/main.txt");
    CHECK(asImage.failed());
    CHECK(asImage.id() != note.id());

    // Reload: the handle keeps its id and the old value until the new one is handed over.
    writeText(dir / "notes" / "parts" / "inner.txt", "changed");
    REQUIRE(assets.reload(note.id()));
    CHECK(note->text == "hello");
    assets.waitAll();
    CHECK(note->text == "changed");
    CHECK(note.ready());

    // A failed reload keeps the last good value.
    writeText(dir / "notes" / "main.txt", "bad");
    REQUIRE(assets.reload(note.id()));
    assets.waitAll();
    CHECK(note->text == "changed");
    CHECK(note.ready());
    CHECK(seen == std::vector<std::string>{"hello", "changed"});

    // In-memory assets are found by name and replaced in place by a second add().
    Handle<Note> made = assets.add("made/by/code", Note{"one"});
    CHECK(made.ready());
    CHECK(assets.load<Note>("made/by/code") == made);
    const Handle<Note> replaced = assets.add("made/by/code", Note{"two"});
    CHECK(replaced == made);
    CHECK(made->text == "two");
    CHECK_FALSE(assets.reload(made.id())); // nothing to read it from
    CHECK_FALSE(assets.reload(kNoAsset));

    CHECK(assets.get<Note>(note.id()).text == "changed");
    CHECK(assets.get<Image>(note.id()) == placeholderImage()); // wrong type: the placeholder
    CHECK(assets.liveIds().size() == 3);
}

TEST_CASE("Assets: polling finds changed, created and deleted files and reloads their assets") {
    const auto dir = freshDir("assets_poll");
    writeText(dir / "main.txt", "@inner.txt");
    writeText(dir / "inner.txt", "one");
    writeText(dir / "other.txt", "other");
    // Modification times may be coarse: move them explicitly.
    const auto touch = [](const std::filesystem::path& file, int seconds) {
        std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) +
                                                   std::chrono::seconds(seconds));
    };

    AssetManager assets({.workers = 1});
    REQUIRE(assets.vfs().mount(dir));
    Handle<Note> note = assets.loadNow<Note>("main.txt");
    Handle<Note> other = assets.loadNow<Note>("other.txt");
    REQUIRE(note.ready());
    CHECK(assets.pollChanges().empty()); // nothing changed

    // A dependency changes: its asset reloads.
    writeText(dir / "inner.txt", "two");
    touch(dir / "inner.txt", 5);
    CHECK(assets.pollChanges() == std::vector<AssetId>{note.id()});
    CHECK(assets.pollChanges().empty()); // in flight: not reloaded twice
    assets.waitAll();
    CHECK(note->text == "two");
    CHECK(assets.pollChanges().empty());

    // The asset's own file changes to name another file; then that file is created.
    writeText(dir / "main.txt", "@later.txt");
    touch(dir / "main.txt", 10);
    REQUIRE(assets.pollChanges().size() == 1);
    assets.waitAll();
    CHECK(note->text == "two"); // later.txt is missing: the reload failed, the old value stays
    writeText(dir / "later.txt", "three");
    REQUIRE(assets.pollChanges().size() == 1); // the missing dependency appeared
    assets.waitAll();
    CHECK(note->text == "three");
    CHECK(other->text == "other");
}

TEST_CASE("Assets: replacing a pending file still watches the next edit") {
    const auto dir = freshDir("assets_replace_pending");
    for (int workers : {0, 1}) {
        CAPTURE(workers);
        for (bool reloading : {false, true}) {
            CAPTURE(reloading);
            writeText(dir / "main.txt", "@inner.txt");
            writeText(dir / "inner.txt", "original");
            AssetManager assets({.workers = workers});
            REQUIRE(assets.vfs().mount(dir));
            std::vector<std::string> seen;
            assets.onReady<Note>([&](AssetId, const Note& note) { seen.push_back(note.text); });

            auto note = assets.load<Note>("main.txt");
            const auto file = dir / (reloading ? "inner.txt" : "main.txt");
            const auto edit = [&](const char* text) {
                const auto stamp = std::filesystem::last_write_time(file);
                writeText(file, text);
                std::filesystem::last_write_time(file, stamp + std::chrono::seconds(5));
            };
            if (reloading) {
                assets.waitAll();
                REQUIRE(note.ready());
                seen.clear();
                edit("stale");
                REQUIRE(assets.pollChanges() == std::vector<AssetId>{note.id()});
            }
            REQUIRE(assets.pendingCount() == 1);
            const auto replacement = assets.add("./main.txt", Note{"replacement"});
            CHECK(replacement == note);
            CHECK_FALSE(assets.inMemory(note.id()));
            CHECK(assets.pollChanges().empty());
            assets.waitAll();
            CHECK(assets.pendingCount() == 0);
            CHECK(note->text == "replacement");
            CHECK(seen == std::vector<std::string>{"replacement"});
            CHECK(assets.pollChanges().empty());

            edit("new");
            CHECK(assets.pollChanges() == std::vector<AssetId>{note.id()});
            CHECK(assets.pollChanges().empty());
            assets.waitAll();
            CHECK(replacement->text == "new");
            CHECK(seen == std::vector<std::string>{"replacement", "new"});
            CHECK(assets.pollChanges().empty());
        }
    }
}

TEST_CASE("Assets: decoder exceptions follow normal failure and recovery rules") {
    const auto dir = freshDir("assets_throw");
    for (int workers : {0, 1}) {
        CAPTURE(workers);
        AssetManager assets({.workers = workers});
        REQUIRE(assets.vfs().mount(dir));
        std::vector<std::string> seen;
        assets.onReady<Note>([&](AssetId, const Note& note) { seen.push_back(note.text); });
        writeText(dir / "main.txt", "throw");
        auto note = assets.loadNow<Note>("main.txt");
        CHECK(note.failed());
        CHECK(note->text == "<missing>");
        const auto reload = [&](const char* text) {
            writeText(dir / "main.txt", text);
            REQUIRE(assets.reload(note.id()));
            assets.waitAll();
            CHECK(assets.pendingCount() == 0);
            CHECK(note.ready());
        };
        reload("first");
        reload("unknown");
        CHECK(note->text == "first");
        reload("second");
        CHECK(note->text == "second");
        CHECK(seen == std::vector<std::string>{"<missing>", "first", "second"});
    }
}

TEST_CASE("Assets: a ready listener can finish the rest of the batch") {
    const auto dir = freshDir("assets_nested_wait");
    writeText(dir / "a.txt", "a");
    writeText(dir / "b.txt", "b");
    writeText(dir / "c.txt", "c");
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    auto first = assets.load<Note>("a.txt");
    auto second = assets.load<Note>("b.txt");
    std::vector<std::string> seen;
    assets.onReady<Note>([&](AssetId id, const Note& note) {
        seen.push_back(note.text);
        if (id == first.id()) {
            assets.waitAll();
            CHECK(second.ready());
            CHECK(assets.pendingCount() == 0);
            CHECK(assets.loadNow<Note>("c.txt")->text == "c");
        }
    });
    CHECK(assets.update() == 1); // The nested calls delivered the other two.
    CHECK(seen == std::vector<std::string>{"a", "b", "c"});
    CHECK(assets.pendingCount() == 0);
    CHECK(assets.update() == 0);
}

TEST_CASE("Assets: add and asynchronous delivery hold a reference for listeners") {
    const auto dir = freshDir("assets_notification");
    writeText(dir / "file", "disk");
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    std::vector<std::string> seen;
    auto disk = assets.load<Note>("file");
    assets.onRelease<Note>([&](AssetId) { seen.push_back("release"); });
    assets.onReady<Note>([&](AssetId id, const Note&) {
        CHECK(assets.refCount(id) > 0);
        if (id == disk.id()) disk.reset();
        CHECK(assets.refCount(id) > 0);
    });
    assets.onReady<Note>([&](AssetId id, const Note& note) {
        seen.push_back(note.text);
        CHECK(assets.state(id) == AssetState::Ready);
    });
    auto made = assets.add("made", Note{"memory"});
    CHECK(assets.refCount(made.id()) == 1);
    assets.waitAll();
    CHECK_FALSE(disk.valid());
    CHECK(seen == std::vector<std::string>{"memory", "disk", "release"});
    made.reset();
    CHECK(assets.liveCount() == 0);
}

TEST_CASE(
    "Assets: nested replacement keeps the old reference valid and publishes only the latest") {
    AssetManager assets({.workers = 0});
    std::vector<std::string> seen;
    assets.onReady<Note>([&](AssetId id, const Note& note) {
        if (note.text == "old") {
            const auto replacement = assets.add("generated", Note{"new"});
            CHECK(replacement.id() == id);
            CHECK(note.text == "old");
        }
    });
    assets.onReady<Note>([&](AssetId, const Note& note) { seen.push_back(note.text); });
    const auto made = assets.add("generated", Note{"old"});
    CHECK(made->text == "new");
    CHECK(seen == std::vector<std::string>{"new"});
}

TEST_CASE("Assets: ready listeners can register and clear listeners during dispatch") {
    AssetManager assets({.workers = 0});
    std::vector<int> seen;
    assets.onReady<Note>([&, calls = 0](AssetId, const Note&) mutable {
        seen.push_back(++calls);
        if (calls == 1) {
            assets.onReady<Note>([&](AssetId, const Note&) { seen.push_back(4); });
        } else if (calls == 3) {
            assets.clearCallbacks();
            assets.onReady<Note>([&](AssetId, const Note&) { seen.push_back(5); });
        }
    });
    assets.onReady<Note>([&](AssetId, const Note&) { seen.push_back(0); });
    for (int i = 0; i < 4; ++i) {
        const auto generated = assets.add("made", Note{"hello"});
        CHECK(generated.ready());
    }
    CHECK(seen == std::vector<int>{1, 0, 2, 0, 4, 3, 5});
}

TEST_CASE("Assets: release callbacks can repopulate the same key and clear listeners") {
    AssetManager assets({.workers = 0});
    auto old = assets.add("made", Note{"old"});
    const auto oldId = old.id();
    Handle<Note> next;
    int releases = 0;
    assets.onRelease<Note>([&](AssetId id) {
        CHECK(id == oldId);
        CHECK_FALSE(old.valid());
        CHECK(assets.path(id) == "made");
        ++releases;
        next = assets.add("made", Note{"new"});
        CHECK(next.id() != oldId);
        assets.clearCallbacks();
    });
    assets.onRelease<Note>([&](AssetId) { ++releases; });
    old.reset();
    CHECK(assets.listenerCount() == 0);
    CHECK(releases == 1);
    CHECK(assets.liveIds() == std::vector<AssetId>{next.id()});
    CHECK(assets.load<Note>("made") == next);
    CHECK(next->text == "new");
    const auto again = assets.add("other", Note{"other"});
    CHECK(again.id() == oldId);
    next.reset();
    CHECK(releases == 1);
}

TEST_CASE("Assets: release listeners added during dispatch start on the next release") {
    AssetManager assets({.workers = 0});
    std::vector<int> seen;
    assets.onRelease<Note>([&, calls = 0](AssetId) mutable {
        seen.push_back(++calls);
        if (calls == 1) assets.onRelease<Note>([&](AssetId) { seen.push_back(3); });
    });
    auto first = assets.add("a", Note{"one"});
    auto second = assets.add("b", Note{"two"});
    first.reset();
    CHECK(seen == std::vector<int>{1});
    second.reset();
    CHECK(seen == std::vector<int>{1, 2, 3});
}
