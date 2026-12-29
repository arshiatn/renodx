/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Pixels of the game's picture that are not a number or infinite, in the shaders that would keep or spread them (the Smoke
// Light's volume: tw_smoke_light). Each part on the add-on's own shader and on a copy without its guard (CONTROL, must fail).
// 1. TAA (aa_taa_resolve.cs_5_0.hlsl), a still picture, three broken pixels in frame 10 alone, then in the first history alone: every
//    value of every frame finite, and 120 frames later the picture is the one without them within 1e-3. The history in 32-bit floats: a
//    16-bit one rounds the average's last steps back (each a tenth of what is missing) and stops up to 0.02 away.
// 2. The bounce's light (light_bounce_prepare.ps_5_0.hlsl): with broken pixels the bits it gives with those pixels black.
// 3. The paths' light of a surface on the screen (dlaa_helper/rt_path.hlsli HitLight), the prepared light, the reflections' light buffer and
//    last frame's colour (as it is, and as its square root): not a number 0, infinite 65504 (R16G16B16A16_FLOAT's largest), every other
//    pixel as before.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <folder for the copies>
#include "../tw_d3d11_shader.hpp"
#include "../tw_rt_neeat/gpu.hpp"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "../../src/games/twattila/light_bounce.h"

namespace {

using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;

constexpr uint32_t SIDE = 64;
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float WITHOUT_END = std::numeric_limits<float>::infinity();
constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};

int failures = 0;

void Check(bool holds, const std::string& what) {
  std::printf("%s %s\n", holds ? "PASS" : "FAIL", what.c_str());
  failures += holds ? 0 : 1;
}

std::vector<Half4> Halves(const std::vector<Float4>& values) {
  std::vector<Half4> halves(values.size());
  DirectX::PackedVector::XMConvertFloatToHalfStream(halves.data()->data(), 2, values.data()->data(), 4, values.size() * 4);
  return halves;
}

std::vector<Float4> Floats(const std::vector<Half4>& halves) {
  std::vector<Float4> values(halves.size());
  DirectX::PackedVector::XMConvertHalfToFloatStream(values.data()->data(), 4, halves.data()->data(), 2, halves.size() * 4);
  return values;
}

std::vector<Float4> Noise(uint32_t seed) {
  std::mt19937 random(seed);
  std::uniform_real_distribution<float> unit(0.05f, 4.f);
  std::vector<Float4> picture(size_t{SIDE} * SIDE);
  for (Float4& pixel : picture) pixel = {unit(random), unit(random), unit(random), 1.f};
  return picture;
}

// `picture` with its three broken pixels: not a number, infinite, infinite below 0 in one channel; or with those pixels black.
std::vector<Float4> Broken(std::vector<Float4> picture, bool black = false) {
  picture[(20 * SIDE) + 20] = black ? Float4{0.f, 0.f, 0.f, 1.f} : Float4{NOT_A_NUMBER, NOT_A_NUMBER, NOT_A_NUMBER, 1.f};
  picture[(40 * SIDE) + 45] = black ? Float4{0.f, 0.f, 0.f, 1.f} : Float4{WITHOUT_END, WITHOUT_END, WITHOUT_END, 1.f};
  picture[(50 * SIDE) + 13] = black ? Float4{0.f, 0.f, 0.f, 1.f} : Float4{1.f, -WITHOUT_END, 2.f, 1.f};
  return picture;
}

size_t NotFinite(const std::vector<Float4>& picture) {
  return static_cast<size_t>(std::ranges::count_if(picture, [](const Float4& pixel) { return !std::ranges::all_of(pixel, [](float value) { return std::isfinite(value); }); }));
}

void TestTaa(tw_d3d11::Device* device, const std::string& twattila) {
  const std::string path = twattila + "\\aa_taa_resolve.cs_5_0.hlsl";
  // The shader rounds what it stores to its 16-bit target (stored_float.hlsli NearestHalf): five of those steps stay apart. This
  // test's targets have 32 bits, so that only the broken pixels count.
  const std::string shipped = tw_d3d11::Source(path);
  const std::string tree = tw_d3d11::Changed(shipped, "NearestHalf(float4(all(isfinite(result)) ? result : own, current.a))",
                                             "float4(all(isfinite(result)) ? result : own, current.a)");
  constexpr int FRAMES = 131;
  constexpr int BROKEN_FRAME = 10;
  const std::vector<Half4> clean = Halves(Noise(3));
  const std::vector<Half4> broken = Halves(Broken(Noise(3)));
  const std::vector<Float4> broken_history = Broken(Noise(4));
  const std::vector<float> depths(size_t{SIDE} * SIDE, 0.5f);
  const auto depth = device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R32_FLOAT, 0, depths.data(), 4);
  struct Outcome {
    std::vector<Float4> last;
    size_t not_finite = 0;  // pixels of all frames together
  };
  enum class Where { NOWHERE, FRAME, HISTORY };
  const auto run = [&](const std::string& text, Where where) {
    auto shader = device->Compile(path, text, "cs_5_0");
    const auto set = [&](const char* name, const auto& value) { device->Set(&shader, "aa_taa", name, value); };
    device->Set(&shader, "aa_settings", "g_aa_metrics", Float4{1.f / SIDE, 1.f / SIDE, SIDE, SIDE});
    for (const char* camera : {"g_taa_view_projection", "g_taa_inverse_view_projection", "g_taa_previous_view_projection"}) set(camera, IDENTITY);
    set("g_taa_projection_z", std::array{0.f, 0.5f});  // the distance at that depth: 1, the clip w of a camera of identity
    set("g_taa_history_weight", 0.9f);
    const auto pictures = std::array{device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, clean.data(), 8),
                                     device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, broken.data(), 8)};
    std::array<tw_d3d11::Texture, 2> results;
    std::array<tw_d3d11::Texture, 2> distances;
    for (size_t side = 0; side < 2; ++side) {
      results[side] = device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS,
                                          (where == Where::HISTORY && side == 1) ? broken_history.data() : nullptr, 16);
      distances[side] = device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    }
    Outcome outcome;
    for (int frame = 0; frame < FRAMES; ++frame) {
      const size_t now = static_cast<size_t>(frame) % 2;
      set("g_taa_reset", (frame == 0) ? 1.f : 0.f);
      device->Run(shader,
                  {{"t_current", &pictures[(where == Where::FRAME && frame == BROKEN_FRAME) ? 1 : 0]}, {"t_history", &results[1 - now]}, {"t_depth", &depth},
                   {"t_previous_distance", &distances[1 - now]}, {"t_rw_result", &results[now]}, {"t_rw_distance", &distances[now]}},
                  SIDE / 8, SIDE / 8);
      outcome.last = device->Read<Float4>(results[now]);
      outcome.not_finite += NotFinite(outcome.last);
    }
    return outcome;
  };
  const Outcome reference = run(tree, Where::NOWHERE);
  const auto apart = [&](const std::vector<Float4>& picture) {
    float most = 0.f;
    for (size_t pixel = 0; pixel < picture.size(); ++pixel) {
      for (size_t channel = 0; channel < 4; ++channel) {
        const float off = std::abs(picture[pixel][channel] - reference.last[pixel][channel]);
        most = std::isfinite(off) ? std::max(most, off) : WITHOUT_END;
      }
    }
    return most;
  };
  // The controls go without the last line's guard too: it catches what each guard before it lets through.
  const std::string open = tw_d3d11::Changed(tree, "all(isfinite(result)) ? result : own", "result");
  const auto judge = [&](Where where, const std::string& name, const std::string& unguarded) {
    const Outcome guarded = run(tree, where);
    const float off = apart(guarded.last);
    Check(reference.not_finite == 0 && guarded.not_finite == 0 && off <= 1e-3f,
          std::format("1 TAA, {}: {} pixels not finite in {} frames, at the end {:.6f} from the picture without the broken pixels", name, guarded.not_finite, FRAMES, off));
    const size_t shipped_not_finite = run(shipped, where).not_finite;
    Check(shipped_not_finite == 0, std::format("1 TAA as it ships, {}: {} pixels not finite in {} frames", name, shipped_not_finite, FRAMES));
    const Outcome control = run(unguarded, where);
    Check(control.not_finite > 0, std::format("1 CONTROL without the guard, {}: {} pixels not finite in {} frames, {} at the end", name, control.not_finite, FRAMES, NotFinite(control.last)));
  };
  judge(Where::FRAME, "a broken frame", tw_d3d11::Changed(open, "      if (!all(isfinite(rgb))) rgb = 0.f;\n", ""));
  judge(Where::HISTORY, "a broken history", tw_d3d11::Changed(open, "min(high, max(low, (largest > 1.f) ? centre + offset / largest : history))", "(largest > 1.f) ? centre + offset / largest : history"));
}

void TestPrepare(tw_d3d11::Device* device, const std::string& twattila) {
  const std::string path = twattila + "\\light_bounce_prepare.ps_5_0.hlsl";
  const std::string tree = "#include \"./light_bounce.hlsli\"\n" + tw_d3d11::Source(twattila + "\\light_bounce_prepare.hlsli");
  const std::vector<Float4> normals(size_t{SIDE} * SIDE, {0.5f, 0.5f, 1.f, 0.f});
  const std::vector<Float4> colours(size_t{SIDE} * SIDE, {0.5f, 0.5f, 0.5f, 0.f});
  const std::vector<Float4> depths(size_t{SIDE} * SIDE, {0.5f, 0.f, 0.f, 0.f});
  const auto of = [&](const std::vector<Float4>& texels) { return device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, texels.data(), 16); };
  const auto normal = of(normals);
  const auto colour = of(colours);
  const auto depth = of(depths);
  struct Outcome {
    std::vector<Float4> light;
    std::vector<std::array<uint32_t, 2>> geometry;
    bool operator==(const Outcome& other) const {
      return std::memcmp(light.data(), other.light.data(), light.size() * sizeof(Float4)) == 0 && geometry == other.geometry;
    }
  };
  const auto run = [&](const std::string& text, const std::vector<Float4>& picture, uint32_t scale) {
    auto shader = device->Compile(path, text, "ps_5_0");
    // Without BOUNCE_OWN_MOTION the shaders' struct ends before the jitter's four (light_bounce.h).
    const LightBounceConstants constants = {.scale = static_cast<float>(scale)};
    std::array<float, offsetof(LightBounceConstants, jitter_change_x) / sizeof(float)> known = {};
    std::memcpy(known.data(), &constants, sizeof(known));
    device->Set(&shader, "light_bounce", "LB", known);
    device->Set(&shader, "camera_VS_PS", "view", IDENTITY);
    device->Set(&shader, "camera_VS_PS", "inv_projection", IDENTITY);
    device->Set(&shader, "camera_VS_PS", "g_viewport_dimensions", Float4{SIDE, SIDE, 1.f / SIDE, 1.f / SIDE});
    const std::vector<Half4> halves = Halves(picture);
    const auto light = device->MakeTexture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, halves.data(), 8);
    const uint32_t side = SIDE / scale;
    const auto out_light = device->MakeTexture(side, side, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto out_geometry = device->MakeTexture(side, side, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET);
    device->Run(shader, {{"t_light", &light}, {"gbuffer_normal", &normal}, {"gbuffer_colour", &colour}, {"gbuffer_depth", &depth}}, side, side, {&out_light, &out_geometry});
    return Outcome{device->Read<Float4>(out_light), device->Read<std::array<uint32_t, 2>>(out_geometry)};
  };
  for (const uint32_t scale : {1u, 2u, 4u}) {
    const Outcome black = run(tree, Broken(Noise(5), true), scale);
    const Outcome guarded = run(tree, Broken(Noise(5)), scale);
    const bool lit = black.light[0][0] > 0.f;
    Check(lit && NotFinite(guarded.light) == 0 && guarded == black, std::format("2 the bounce's light at 1/{}: {} texels not finite, the bits of black pixels {}", scale,
                                                                               NotFinite(guarded.light), (guarded == black) ? "yes" : "NO"));
    const Outcome control = run(tw_d3d11::Changed(tree, "      if (!all(isfinite(pixel_light))) pixel_light = 0.f;\n", ""), Broken(Noise(5)), scale);
    // NearestR11G11B10 ends an infinite light at the format's largest: finite, but not the black pixels' picture.
    Check(!(control == black), std::format("2 CONTROL without the guard at 1/{}: {} the black pixels' picture", scale, (control == black) ? "STILL" : "not"));
  }
}

void TestPaths(const std::string& repository, const std::string& dxc_folder, const std::string& out) {
  gpu::Device device(dxc_folder);
  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper";
  const std::string probe = repository + "\\test\\tw_broken_pixel\\hit_light.cs_6_5.hlsl";
  // The copy with the lines before, and the probe on it.
  const auto write = [&](const std::string& name, const std::string& text) { std::ofstream(out + "\\" + name) << text; };
  std::string unguarded = tw_d3d11::Source(helper + "\\rt_path.hlsli");
  for (const auto& [now, before] : {std::pair{"light_there = SeenLightKept(clamp(light[pixel], 0.f, 65504.f));", "light_there = SeenLightKept(max(light[pixel], 0.f));"},
                                    std::pair{"screen_light = clamp(light[min(pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)], 0.f, 65504.f);",
                                              "screen_light = max(light[min(pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)], 0.f);"},
                                    std::pair{"return min((previous_square_root != 0u) ? color * color : color, 65504.f);", "return (previous_square_root != 0u) ? color * color : color;"}}) {
    unguarded = tw_d3d11::Changed(unguarded, now, before);
  }
  write("rt_path_unguarded.hlsli", unguarded);
  write("hit_light_unguarded.hlsl", tw_d3d11::Changed(tw_d3d11::Source(probe), "../../src/games/twattila/dlaa_helper/rt_path.hlsli", "rt_path_unguarded.hlsli"));
  std::vector<Float4> places;
  for (uint32_t y = 0; y < SIDE; ++y) {
    for (uint32_t x = 0; x < SIDE; ++x) places.push_back({((2.f * (static_cast<float>(x) + 0.5f)) / SIDE) - 1.f, 1.f - ((2.f * (static_cast<float>(y) + 0.5f)) / SIDE), 0.5f, 1.f});
  }
  std::vector<Float4> picture = Broken(Noise(7));
  picture[5] = {-3.f, 0.f, 65504.f, 1.f};
  const std::vector<Float4> light = Floats(Halves(picture));
  const auto positions = device.Texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto light_texture = device.Texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const auto found = device.Texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT);
  device.WriteTexture(positions.Get(), places.data(), 16);
  device.WriteTexture(light_texture.Get(), Halves(picture).data(), 8);
  device.Finish();
  constexpr uint32_t PATH_HISTORY_VALID = 8;
  constexpr uint32_t PATH_LIGHT = 256;
  constexpr uint32_t PATH_LIGHT_FINAL = 67108864;
  struct Read {
    const char* name;
    uint32_t flags;
    uint32_t square_root = 0;
  };
  for (const bool control : {false, true}) {
    gpu::Pass pass = control ? device.Compile(out + "\\hit_light_unguarded.hlsl", "main", {"-I", helper}) : device.Compile(probe, "main", {});
    device.Bind(&pass, {{"positions", {.resource = positions.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"previous_positions", {.resource = positions.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"light", {.resource = light_texture.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}},
                        {"previous_color", {.resource = light_texture.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}},
                        {"found", {.resource = found.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}}});
    for (const Read& read : {Read{"the prepared light", PATH_LIGHT}, Read{"the light buffer", PATH_LIGHT | PATH_LIGHT_FINAL}, Read{"last frame's colour", PATH_HISTORY_VALID},
                             Read{"last frame's colour as its square root", PATH_HISTORY_VALID, 1}}) {
      for (const auto& [name, value] : {std::pair{"width", SIDE}, std::pair{"height", SIDE}}) device.Set(&pass, "Settings", name, value);
      for (const auto& [name, value] : {std::pair{"bounce_width", SIDE}, std::pair{"bounce_height", SIDE}, std::pair{"bounce_scale", 1u}, std::pair{"path_flags", read.flags},
                                       std::pair{"previous_square_root", read.square_root}}) {
        device.Set(&pass, "Paths", name, value);
      }
      for (const char* camera : {"view_projection", "previous_view_projection"}) device.Set(&pass, "Paths", camera, IDENTITY);
      device.Dispatch(&pass, SIDE / 8, SIDE / 8, 1);
      device.Finish();  // the copy of ReadTexture in the same list read what the dispatch before had written
      const std::vector<Float4> answers = device.ReadTexture<Float4>(found.Get());
      size_t wrong = 0;
      size_t unknown = 0;
      for (size_t pixel = 0; pixel < answers.size(); ++pixel) {
        unknown += (answers[pixel][3] == 1.f) ? 0 : 1;
        for (size_t channel = 0; channel < 3; ++channel) {
          const float value = std::isnan(light[pixel][channel]) ? 0.f : std::max(light[pixel][channel], 0.f);
          wrong += (answers[pixel][channel] == std::min((read.square_root != 0) ? value * value : value, 65504.f)) ? 0 : 1;
        }
      }
      const std::string what = std::format("{} the paths' light, {}: {} pixels not seen, {} channels wrong", control ? "3 CONTROL without the guard," : "3",
                                           read.name, unknown, wrong);
      Check(unknown == 0 && (control ? wrong > 0 : wrong == 0), what);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) tw_d3d11::Fail("usage: tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <folder for the copies>");
  const std::string twattila = std::string(argv[1]) + "\\src\\games\\twattila";
  tw_d3d11::Device device;
  TestTaa(&device, twattila);
  TestPrepare(&device, twattila);
  TestPaths(argv[1], argv[2], argv[3]);
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
