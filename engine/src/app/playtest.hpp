#pragma once
#if OBSKUR_EDITOR
#include "rpg/combat/damage.hpp"
#include <deque>
#include <filesystem>
#include <map>
namespace obskur {
class Engine;
struct Playtest {
    std::map<std::size_t, std::uint64_t> hashes;
    std::deque<rpg::Damaged> hits;
    enum class Verification { Idle, Running, Failed, Matched };
    Verification verification = Verification::Idle;
    bool report = false, teleport = false, boxes = false;
    std::function<bool()> restoreQuick{};
    std::string watched{}, compare{}, enemy{};
    std::map<std::string, std::string> loadedSlots{};
    int saveVersion = 3;
    std::size_t step = 0;
    char key[128]{}, value[128]{}, knot[128]{}, line[256]{}, loot[128]{};
    std::string result{};
    float power = 100.0f;
    int rolls = 100;
    void onDamage(const rpg::Damaged& hit) {
        if (hits.size() == 64) hits.pop_front();
        hits.push_back(hit);
    }
    void draw(Engine& engine);
    bool command(Engine& engine, std::string_view command);
};
} // namespace obskur
#endif
