#include "rpg/combat/effects.hpp"
#include "core/local_file.hpp"
#include "rpg/save/save.hpp"
#include "sim/scene/environment.hpp"
#include "sim/world/tile_map.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>

namespace obskur::rpg {
namespace {
constexpr std::array<std::string_view, 5> kinds{"trail", "impact", "casting", "decal", "death"};
constexpr float turn = 2 * std::numbers::pi_v<float>;
glm::vec2 polar(float angle) {
    return {std::cos(angle), std::sin(angle)};
}
} // namespace

bool validEffect(const EffectPreset& p) {
    return static_cast<std::size_t>(p.kind) < kinds.size() &&
           (p.attachment.empty() ||
            (p.attachment.starts_with("attach:") && p.attachment.size() > 7 &&
             p.attachment.size() <= 128 && p.attachment.find('\0') == std::string::npos)) &&
           p.direction >= 0 && p.direction < 8 && p.ticks >= 6 && p.ticks <= 120 && p.reach >= 1 &&
           p.reach <= 48 && p.count >= 4 && p.count <= 32 && p.cap >= 1 && p.cap <= 8 &&
           p.rgb >= 0 && p.rgb <= 0xffffff;
}

bool saveEffect(const std::filesystem::path& path, const EffectPreset& p) {
    if (!validEffect(p)) return false;
    const nlohmann::json j{{"version", 1},
                           {"kind", kinds[static_cast<std::size_t>(p.kind)]},
                           {"attachment", p.attachment},
                           {"direction", p.direction},
                           {"ticks", p.ticks},
                           {"reach", p.reach},
                           {"count", p.count},
                           {"cap", p.cap},
                           {"rgb", p.rgb}};
    try {
        return writeAtomic(path, j.dump(2) + "\n");
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

std::optional<EffectPreset> loadEffect(const std::filesystem::path& path) {
    const auto bytes = readLocalText(path);
    if (!bytes) return std::nullopt;
    const auto j = nlohmann::json::parse(*bytes, nullptr, false);
    if (!j.is_object() || j.size() != 9 || !j.contains("kind") || !j.contains("attachment") ||
        !j.at("attachment").is_string())
        return std::nullopt;
    for (const auto* key : {"version", "direction", "ticks", "reach", "count", "cap", "rgb"}) {
        if (!j.contains(key) || !j.at(key).is_number_integer() || j.at(key) < 0 ||
            j.at(key) > 0xffffff)
            return std::nullopt;
    }
    if (j.at("version") != 1 || !j.at("kind").is_string()) return std::nullopt;
    const auto it = std::ranges::find(kinds, j.at("kind").get<std::string>());
    if (it == kinds.end()) return std::nullopt;
    EffectPreset p{static_cast<EffectKind>(it - kinds.begin()),
                   j.at("attachment").get<std::string>(),
                   j.at("direction").get<int>(),
                   j.at("ticks").get<int>(),
                   j.at("reach").get<int>(),
                   j.at("count").get<int>(),
                   j.at("cap").get<int>(),
                   j.at("rgb").get<int>()};
    if (!validEffect(p)) return std::nullopt;
    return p;
}

bool EffectSequence::configure(const EffectPreset& preset) {
    if (!validEffect(preset)) return false;
    skip();
    preset_ = preset;
    cursor_ = 0;
    return true;
}

bool EffectSequence::cast() {
    if (live_.size() >= static_cast<std::size_t>(preset_.cap)) return false;
    auto& emission = live_.emplace_back();
    emission.pool.rng = Rng(42, live_.size());
    simulate(emission);
    sample();
    return true;
}

void EffectSequence::simulate(Emission& emission) {
    if (preset_.kind == EffectKind::Trail || preset_.kind == EffectKind::Decal) return;
    static const world::TileMap ground;
    static const scene::Environment environment;
    scene::ParticleEmitter em;
    em.rate = 0;
    em.burst = em.maxParticles = preset_.count;
    em.lifetime = float(preset_.ticks) / 60;
    em.lifetimeJitter = 0;
    em.collide = false;
    const float speed = float(preset_.reach) / em.lifetime;
    em.gravity = 0;
    // Local x and y are art pixels. Direction rotates the result at sampling time.
    if (preset_.kind == EffectKind::Impact) {
        em.velocity = {speed, 0, 0};
        em.velocityJitter = {speed * 0.6f, speed * 0.45f, 0};
    } else if (preset_.kind == EffectKind::Casting) {
        em.area = {float(preset_.reach) * 0.4f, 2, 0};
        em.velocity = {0, -speed, 0};
        em.velocityJitter = {speed * 0.16f, speed * 0.4f, 0};
    } else {
        em.velocity = {0, 0, speed};
        em.velocityJitter = {speed, speed * 0.5f, speed * 0.5f};
        em.gravity = -3 * speed / em.lifetime;
    }
    scene::stepPool(emission.pool, em, {}, environment, ground, 1.0f / 60,
                    double(emission.age) / 60);
}

void EffectSequence::sample() {
    pixels_.clear();
    const float angle = turn * float(preset_.direction) / 8;
    const auto forward = polar(angle);
    const glm::vec2 side{-forward.y, forward.x};
    for (const auto& emission : live_) {
        const float progress = float(emission.age) / float(preset_.ticks);
        const float radius = float(preset_.reach);
        const auto& pool = emission.pool;
        for (int i = 0; i < preset_.count; ++i) {
            const float u = float(i) / float(preset_.count);
            if (preset_.kind == EffectKind::Trail) {
                const float theta = angle + (progress - 0.5f) * 3 - u * 1.5f;
                pixels_.push_back({polar(theta) * radius, (1 - u) * (1 - progress)});
            } else if (preset_.kind == EffectKind::Decal) {
                pixels_.push_back(
                    {polar(turn * u) * glm::vec2{radius, radius * 0.5f}, 1 - progress});
            } else if (const auto j = static_cast<std::size_t>(i); j < pool.size()) {
                const auto point = forward * pool.x[j] + side * pool.y[j] - glm::vec2{0, pool.z[j]};
                pixels_.push_back({point, 1 - progress});
            }
        }
    }
    cursor_ = live_.empty() ? preset_.ticks : live_.back().age;
}

void EffectSequence::advance(int ticks) {
    if (ticks <= 0 || live_.empty()) return;
    if (ticks >= preset_.ticks) {
        skip();
        return;
    }
    while (ticks-- > 0) {
        for (auto& emission : live_) ++emission.age;
        std::erase_if(live_, [&](const Emission& e) { return e.age >= preset_.ticks; });
        for (auto& emission : live_) simulate(emission);
    }
    sample();
}

void EffectSequence::pause() {
    live_.clear();
}

void EffectSequence::seek(int tick) {
    skip();
    if (tick >= preset_.ticks) return;
    cast();
    advance(std::max(tick, 0));
    pause();
}

void EffectSequence::skip() {
    pause();
    pixels_.clear();
    cursor_ = preset_.ticks;
}

} // namespace obskur::rpg
