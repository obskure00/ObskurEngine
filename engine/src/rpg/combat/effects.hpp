#pragma once

#include "sim/particles/particles.hpp"

#include <filesystem>
#include <glm/vec2.hpp>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace obskur::rpg {

enum class EffectKind { Trail, Impact, Casting, Decal, Death };
struct EffectPreset {
    EffectKind kind = EffectKind::Impact;
    std::string attachment; // empty selects the frame pivot
    int direction = 0; // clockwise eighth turns from screen right
    int ticks = 24; // 60 Hz
    int reach = 16; // art pixels
    int count = 16;
    int cap = 4;
    int rgb = 0xffbd52;
    bool operator==(const EffectPreset&) const = default;
};

bool validEffect(const EffectPreset& preset);
bool saveEffect(const std::filesystem::path& path, const EffectPreset& preset);
std::optional<EffectPreset> loadEffect(const std::filesystem::path& path);

struct EffectPixel {
    glm::vec2 offset;
    float opacity;
    bool operator==(const EffectPixel&) const = default;
};

// Independent presentation clock. Positions are relative to the selected
// attachment. Pausing retains only a snapshot of pixels, never a live pool.
class EffectSequence {
public:
    const EffectPreset& preset() const { return preset_; }
    bool configure(const EffectPreset& preset);
    bool cast();
    void advance(int ticks);
    void pause();
    void seek(int tick);
    void skip();
    int cursor() const { return cursor_; }
    std::size_t emitters() const { return live_.size(); }
    std::span<const EffectPixel> pixels() const { return pixels_; }

private:
    struct Emission {
        scene::ParticlePool pool;
        int age = 0;
    };
    void simulate(Emission& emission);
    void sample();
    EffectPreset preset_;
    int cursor_ = 0;
    std::vector<Emission> live_;
    std::vector<EffectPixel> pixels_;
};

} // namespace obskur::rpg
