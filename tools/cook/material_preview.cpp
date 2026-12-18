#include "tools/cook/material_preview.hpp"

#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/vfs.hpp"
#include "tools/cook/aseprite_cook.hpp"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <numbers>

namespace obskur::cook {
namespace {
using assets::Image;
constexpr int steps = 16;
struct Layers {
    Image albedo, normal, emissive, depth, occlusion, roughness, specular;
};

bool fits(const anim::Frame& f, const Image& image) {
    return f.pos.x >= 0 && f.pos.y >= 0 && f.size.x > 0 && f.size.y > 0 &&
           f.pos.x <= image.width - f.size.x && f.pos.y <= image.height - f.size.y;
}

glm::u8vec4 shade(const Layers& layers, int x, int y, glm::vec3 light) {
    const auto base = layers.albedo.at(x, y);
    if (!assets::isOpaque(base)) return {};
    const auto read = [=](const Image& image, glm::u8vec4 fallback) {
        if (image.empty()) return fallback;
        const auto pixel = image.at(x, y);
        return assets::isOpaque(pixel) ? pixel : fallback;
    };
    const auto mask = [&](const Image& image, int fallback) {
        return float(read(image, glm::u8vec4(static_cast<std::uint8_t>(fallback))).r) / 255.f;
    };
    const auto n = read(layers.normal, {});
    const glm::vec3 view{0, 0, 1};
    const auto normal = (n.r || n.g || n.b) ? glm::normalize(glm::vec3(n) / 127.5f - 1.f) : view;
    const auto emission = glm::vec3(read(layers.emissive, {})) / 255.f;
    // Camera-facing tangent space. Ambient occlusion affects fill only.
    // Depth is inspected separately as a signed ordering offset.
    const float ambient = .28f * mask(layers.occlusion, 255);
    const float diffuse = std::max(0.f, glm::dot(normal, light));
    const float gloss = 1.f - mask(layers.roughness, 255);
    const float halfDot = std::max(0.f, glm::dot(normal, glm::normalize(light + view)));
    const float spec = diffuse > 0 ? mask(layers.specular, 0) * (1.f + 3.f * gloss) *
                                         std::pow(halfDot, 4.f + 124.f * gloss * gloss)
                                   : 0.f;
    auto rgb = glm::vec3(base) / 255.f;
    rgb = rgb * rgb * (ambient + diffuse) + spec + emission * emission;
    auto encode = [](float v) {
        return static_cast<std::uint8_t>(255.f * std::sqrt(std::clamp(v, 0.f, 1.f)) + .5f);
    };
    return {encode(rgb.r), encode(rgb.g), encode(rgb.b), 255};
}

constexpr auto page = R"HTML(<!doctype html>
<meta charset="utf-8"><title>Material preview</title>
<style>
body{background:#13151c;color:#eee;font:16px system-ui;max-width:980px;margin:3rem auto;padding:0 16px}
h1{font-size:22px;letter-spacing:-.03em}p{display:flex;align-items:center;gap:16px}
button{color:#13151c;background:#ffd18e;border:0;border-radius:4px;width:80px;font:inherit}
input{width:320px}figcaption{color:#ced1e0;font:14px monospace}
canvas,img{image-rendering:pixelated;background:#282c3a;max-width:100%}
section{display:flex;flex-wrap:wrap;gap:12px}figure{margin:0}figcaption{margin-bottom:6px}
button,input{vertical-align:middle;accent-color:#e9ae56}button{padding:6px 12px}
</style>
<h1>Material preview</h1><canvas></canvas>
<p><button>Pause</button> <input type="range" min="0" max="15" value="0" aria-label="Light direction"></p>
<script>
const canvas=document.querySelector('canvas'), ctx=canvas.getContext('2d'),
slider=document.querySelector('input'), button=document.querySelector('button'), strip=new Image();
let play=!matchMedia('(prefers-reduced-motion: reduce)').matches;
function label(){button.textContent=play?'Pause':'Play'}
function draw(){
 const w=canvas.width,h=canvas.height;
 ctx.clearRect(0,0,w,h);ctx.drawImage(strip,w*Number(slider.value),0,w,h,0,0,w,h);
}
strip.onload=()=>{
 canvas.width=strip.width/16;canvas.height=strip.height;
 canvas.style.width=canvas.width*Math.max(1,Math.floor(Math.min(920/canvas.width,480/canvas.height)))+'px';
 label();draw();
 button.onclick=()=>{play=!play;label()};
 slider.oninput=()=>{play=false;label();draw()};
 setInterval(()=>{if(play){slider.value=(Number(slider.value)+1)%16;draw()}},150);
};
strip.src='turn.png';
</script>
)HTML";
} // namespace

std::string materialPreview(const std::filesystem::path& path, std::size_t index,
                            const std::filesystem::path& destination) {
    assets::Vfs vfs;
    if (!vfs.mount(path.has_parent_path() ? path.parent_path() : "."))
        return "cannot mount sheet directory";
    const auto name = path.filename().string();
    auto text = vfs.readText(name);
    if (!text) return "cannot read " + name;
    std::optional<anim::SpriteSheet> sheet;
    try {
        sheet = anim::parseAseprite(*text, name);
    } catch (const nlohmann::json::exception&) {
        return name + ": invalid Aseprite fields";
    }
    if (!sheet || index >= sheet->frames.size())
        return std::format("{}: invalid sheet or frame {}", name, index);
    auto image = assets::normalizePath(sheet->image);
    if (!image) return "invalid albedo path";
    Layers layers;
    const std::array maps{&layers.albedo,    &layers.normal,    &layers.emissive, &layers.depth,
                          &layers.occlusion, &layers.roughness, &layers.specular};
    static_assert(maps.size() == std::size(kMaterialLayers) + 1);
    const auto& frame = sheet->frames[index];
    if (frame.size.x > 1024 || frame.size.y > 1024)
        return std::format("{}: albedo frame {} exceeds 1024x1024", name, index);
    for (std::size_t i = 0; i < maps.size(); ++i) {
        const auto channel = i == 0 ? std::string_view("albedo") : kMaterialLayers[i - 1];
        auto file = std::filesystem::path(*image);
        if (i)
            file.replace_filename(file.stem().string() + std::string(channel) +
                                  file.extension().string());
        auto source = vfs.resolve(file.generic_string());
        if (!source && i) continue;
        auto data = source ? assets::loadPng(*source) : std::nullopt;
        if (!data) return std::format("{}: cannot read {} for frame {}", name, channel, index);
        for (std::size_t j = 0; j < sheet->frames.size(); ++j)
            if (!fits(sheet->frames[j], *data))
                return std::format("{}: {} frame {} outside {}x{}", name, channel, j, data->width,
                                   data->height);
        if (i && (data->width != layers.albedo.width || data->height != layers.albedo.height))
            return std::format("{}: {} frame {} sheet {}x{}, expected {}x{}", name, channel, index,
                               data->width, data->height, layers.albedo.width,
                               layers.albedo.height);
        *maps[i] = std::move(*data);
    }
    Image strip(steps * frame.size.x, frame.size.y);
    for (int i = 0; i < steps; ++i) {
        const float angle = 2.f * std::numbers::pi_v<float> * float(i) / float(steps);
        const auto light = glm::normalize(glm::vec3(std::cos(angle), std::sin(angle), 1.f));
        for (int y = 0; y < frame.size.y; ++y)
            for (int x = 0; x < frame.size.x; ++x)
                strip.set(i * frame.size.x + x, y,
                          shade(layers, frame.pos.x + x, frame.pos.y + y, light));
    }
    std::error_code ec;
    if (!std::filesystem::create_directories(destination, ec))
        return "choose a new writable preview directory";
    if (!assets::savePng(strip, destination / "turn.png")) return "cannot write light study";
    std::ofstream out(destination / "index.html");
    out << page << "<h2>Frame " << index << "</h2><section>";
    for (std::size_t i = 0; i < maps.size(); ++i) {
        const auto label = i == 0 ? std::string_view("albedo") : kMaterialLayers[i - 1];
        out << "<figure><figcaption>" << label << "</figcaption>";
        if (maps[i]->empty())
            out << "Default";
        else {
            Image crop(frame.size.x, frame.size.y);
            for (int y = 0; y < frame.size.y; ++y)
                for (int x = 0; x < frame.size.x; ++x)
                    crop.set(x, y, maps[i]->at(frame.pos.x + x, frame.pos.y + y));
            const auto filename = std::to_string(i) + ".png";
            if (!assets::savePng(crop, destination / filename)) return "cannot write channel";
            out << "<img width=144 src=\"" << filename << "\">";
        }
        out << "</figure>";
    }
    out << "</section>";
    out.close();
    if (!out) return "cannot write preview page";
    return {};
}
} // namespace obskur::cook
