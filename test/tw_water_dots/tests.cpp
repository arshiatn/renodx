/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Steadier Water Reflections (dlaa_helper/rt_reflect_filter.cs_6_5.hlsl) against NRD's rule [NV: NRD 8f54396
// RELAX_AntiFirefly.cs.hlsl runRCRS] written here again: a pixel brighter (darker) than all of its 3 x 3 neighbours takes the
// brightest (darkest) one's whole colour, by luminance; neighbours past the picture's edge are left out, a pixel without a
// neighbour stays. A neighbour of any surface counts, as in NRD without material ids, if it met something. The answer is the
// next frame's history too, with the pixel's own share [NV: Relax_Specular.hpp:199].
// The scene: a picture of 45 x 37 (its last groups are cut), each pixel at random water, a floor 5 m below it with the same
// normal, a wall, or sky (its samples 0, as ReflectPixel writes them); random light, one pixel in ten met nothing; 15 pixels of
// water whose neighbours all met nothing. The bars, written before the first run:
// 1. The row off: every pixel is its sample, within one step of R16G16B16A16_FLOAT, and so is the history.
// 2. The row on: every pixel is the rule's answer within one step, and the scene holds what is asked: 100 pixels the rule changes,
//    10 of them on the picture's edge, 10 pixels without a neighbour.
// 3. The row on: the history is the rule's answer with the sample's own share, within one step.
// 4. Warhammer III's water (roughness 0.06, Squared Lobe): 2 and 3 again. The same roughness without Squared Lobe and a rough
//    surface are filtered: the row changes no bit of the picture or the history.
// CONTROL: a copy with one planted fault each must give other pixels than the rule; without the edge's test only on the edge;
// without the history's line in the history alone.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <folder for the copies>
#include "../tw_d3d11_shader.hpp"
#include "../tw_rt_neeat/gpu.hpp"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;

constexpr int WIDTH = 45;
constexpr int HEIGHT = 37;
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
constexpr uint32_t PATH_GUIDES = 64;
constexpr uint32_t PATH_REFLECT_STEADY = 32768;
constexpr uint32_t PATH_SQUARED_LOBE = 536870912;

int failures = 0;

void Check(bool holds, const std::string& what) {
  std::printf("%s %s\n", holds ? "PASS" : "FAIL", what.c_str());
  failures += holds ? 0 : 1;
}

enum class Surface { WATER,
                     FLOOR,
                     WALL,
                     SKY };

struct Scene {
  std::vector<Surface> surfaces;
  std::vector<Float4> positions;
  std::vector<Float4> normals;
  std::vector<Half4> samples;  // light, the share of the lobe that met something
};

Scene MakeScene() {
  std::mt19937 random(410);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::uniform_real_distribution<float> stops(-6.f, 6.f);
  Scene scene;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const float x = 0.01f * static_cast<float>(pixel % WIDTH);
    const float z = 0.01f * static_cast<float>(pixel / WIDTH);
    const int beside_x = std::abs(static_cast<int>(pixel % WIDTH % 10) - 3);
    const int beside_y = std::abs(static_cast<int>(pixel / WIDTH % 12) - 4);
    const bool lone = beside_x == 0 && beside_y == 0;
    const bool beside_lone = !lone && beside_x <= 1 && beside_y <= 1;
    const float kind = unit(random);
    if (lone || kind < 0.8f) {
      scene.surfaces.push_back(Surface::WATER);
      scene.positions.push_back({x, 0.f, z, 10.f});
      scene.normals.push_back({0.f, 1.f, 0.f, 0.f});
    } else if (kind < 0.9f) {
      scene.surfaces.push_back(Surface::FLOOR);
      scene.positions.push_back({x, -5.f, z, 10.f});
      scene.normals.push_back({0.f, 1.f, 0.f, 0.f});
    } else if (kind < 0.96f) {
      scene.surfaces.push_back(Surface::WALL);
      scene.positions.push_back({2.f, x, z, 10.f});
      scene.normals.push_back({1.f, 0.f, 0.f, 0.f});
    } else {
      scene.surfaces.push_back(Surface::SKY);
      scene.positions.push_back({});
      scene.normals.push_back({});
    }
    const bool met = lone || (unit(random) >= 0.1f && !beside_lone);
    Float4 sample = {std::exp2(stops(random)), std::exp2(stops(random)), std::exp2(stops(random)), met ? 0.2f + (0.8f * unit(random)) : 0.f};
    if (scene.surfaces.back() == Surface::SKY) sample = {};
    Half4 halves;
    DirectX::PackedVector::XMConvertFloatToHalfStream(halves.data(), 2, sample.data(), 4, 4);
    scene.samples.push_back(halves);
  }
  return scene;
}

float LuminanceOf(const Half4& sample) {
  using DirectX::PackedVector::XMConvertHalfToFloat;
  return (0.2126f * XMConvertHalfToFloat(sample[0])) + (0.7152f * XMConvertHalfToFloat(sample[1])) + (0.0722f * XMConvertHalfToFloat(sample[2]));
}

struct Answer {
  std::vector<Half4> picture;
  std::vector<Half4> history;
  std::vector<bool> changed;
  size_t alone = 0;  // pixels without a neighbour
};

// The picture and the history with the rule, or without it (`steady` false): a pixel that met nothing (the sky too) shows
// nothing and keeps its sample.
Answer Rule(const Scene& scene, bool steady) {
  Answer answer = {.picture = scene.samples, .history = scene.samples, .changed = std::vector<bool>(PIXELS)};
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t pixel = (static_cast<size_t>(y) * WIDTH) + x;
      Half4& result = answer.picture[pixel];
      if (result[3] == 0) {
        result = {};
        continue;
      }
      if (!steady) continue;
      size_t brightest = pixel;
      size_t darkest = pixel;
      bool alone = true;
      for (int beside_y = std::max(y - 1, 0); beside_y <= std::min(y + 1, HEIGHT - 1); ++beside_y) {
        for (int beside_x = std::max(x - 1, 0); beside_x <= std::min(x + 1, WIDTH - 1); ++beside_x) {
          const size_t beside = (static_cast<size_t>(beside_y) * WIDTH) + beside_x;
          if (beside == pixel || scene.samples[beside][3] == 0) continue;
          if (alone || LuminanceOf(scene.samples[beside]) > LuminanceOf(scene.samples[brightest])) brightest = beside;
          if (alone || LuminanceOf(scene.samples[beside]) < LuminanceOf(scene.samples[darkest])) darkest = beside;
          alone = false;
        }
      }
      answer.alone += alone ? 1 : 0;
      const float own = LuminanceOf(scene.samples[pixel]);
      size_t taken = pixel;
      if (own > LuminanceOf(scene.samples[brightest])) taken = brightest;
      if (own < LuminanceOf(scene.samples[darkest])) taken = darkest;
      std::copy_n(scene.samples[taken].begin(), 3, result.begin());
      answer.history[pixel] = result;
      answer.changed[pixel] = taken != pixel;
    }
  }
  return answer;
}

bool OnEdge(size_t pixel) {
  const size_t x = pixel % WIDTH;
  const size_t y = pixel / WIDTH;
  return x == 0 || y == 0 || x == WIDTH - 1 || y == HEIGHT - 1;
}

struct Apart {
  size_t inside = 0;
  size_t edge = 0;
};

// Pixels with a channel more than one step apart (no value is below 0: the steps are the bits' difference).
Apart Compare(const std::vector<Half4>& picture, const std::vector<Half4>& wanted) {
  Apart apart;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    bool other = false;
    for (size_t channel = 0; channel < 4; ++channel) other = other || std::abs(int{picture[pixel][channel]} - int{wanted[pixel][channel]}) > 1;
    if (!other) continue;
    if (OnEdge(pixel)) {
      ++apart.edge;
    } else {
      ++apart.inside;
    }
  }
  return apart;
}

struct Fault {
  const char* name;
  const char* now;
  const char* planted;
  bool edge_alone = false;
  bool history_alone = false;
};

constexpr std::array FAULTS = {
    Fault{"a reach of 2 pixels",
          "for (int y = -1; y <= 1; ++y) {\n      [loop]\n      for (int x = -1; x <= 1; ++x) {",
          "for (int y = -2; y <= 2; ++y) {\n      [loop]\n      for (int x = -2; x <= 2; ++x) {"},
    Fault{"each channel alone",
          "filtered.rgb = (own > highest) ? brightest : ((own < lowest) ? darkest : filtered.rgb);",
          "filtered.rgb = min(max(filtered.rgb, darkest), brightest);"},
    Fault{"the edge's pixel as its own neighbour", " || any(neighbour_pixel < 0) || any(neighbour_pixel >= int2(width, height))", "", true},
    Fault{"neighbours that met nothing", "if (neighbour.a <= 0.f) continue;", ""},
    Fault{"neighbours of its own surface alone", "if (neighbour.a <= 0.f) continue;",
          "if (neighbour.a <= 0.f || SurfaceWeight(normal, position, plane_tolerance, tile_position[texel], tile_normal[texel]) <= 0.f) continue;"},
    Fault{"the brightest one's light for the darkest too", "((own < lowest) ? darkest : filtered.rgb)", "((own < lowest) ? brightest : filtered.rgb)"},
    Fault{"the unclamped light as the history", "specular_history[id.xy] = float4(filtered.rgb, center.a);", "", false, true},
};

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) tw_d3d11::Fail("usage: tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <folder for the copies>");
  const std::string helper = std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper";
  const std::string shader = helper + "\\rt_reflect_filter.cs_6_5.hlsl";
  const Scene scene = MakeScene();
  gpu::Device device(argv[2]);
  const auto texture = [&](DXGI_FORMAT format) { return device.Texture(WIDTH, HEIGHT, format); };
  const auto positions = texture(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto normals = texture(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto roughness = texture(DXGI_FORMAT_R8_UNORM);
  const auto samples = texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const auto meta = texture(DXGI_FORMAT_R16G16_FLOAT);
  const auto history = texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const auto meta_history = texture(DXGI_FORMAT_R16G16_FLOAT);
  const auto reflection = texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const auto occlusion = texture(DXGI_FORMAT_R8_UNORM);
  device.WriteTexture(positions.Get(), scene.positions.data(), 16);
  device.WriteTexture(normals.Get(), scene.normals.data(), 16);
  device.WriteTexture(samples.Get(), scene.samples.data(), 8);
  device.WriteTexture(meta.Get(), std::vector<std::array<uint16_t, 2>>(PIXELS).data(), 4);
  device.Finish();
  const auto compile = [&](const std::string& path, const std::vector<std::string>& flags) {
    gpu::Pass pass = device.Compile(path, "main", flags);
    device.Bind(&pass, {{"positions", {.resource = positions.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"guide_normals", {.resource = normals.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"guide_roughness", {.resource = roughness.Get(), .format = DXGI_FORMAT_R8_UNORM}},
                        {"specular_accumulated", {.resource = samples.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}},
                        {"specular_meta", {.resource = meta.Get(), .format = DXGI_FORMAT_R16G16_FLOAT}},
                        {"specular_history", {.resource = history.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}},
                        {"specular_meta_history", {.resource = meta_history.Get(), .format = DXGI_FORMAT_R16G16_FLOAT}},
                        {"reflection", {.resource = reflection.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}},
                        {"specular_occlusion", {.resource = occlusion.Get(), .format = DXGI_FORMAT_R8_UNORM}}});
    return pass;
  };
  struct Outputs {
    std::vector<Half4> picture;
    std::vector<Half4> history;
    bool operator==(const Outputs&) const = default;
  };
  // `guide`: the roughness guide's byte. 8: Attila's water; 15: Warhammer III's (0.06).
  const auto run = [&](gpu::Pass* pass, bool steady, uint8_t guide, uint32_t lobe = 0) {
    device.WriteTexture(roughness.Get(), std::vector<uint8_t>(PIXELS, guide).data(), 1);
    device.Finish();
    device.Set(pass, "Settings", "width", uint32_t{WIDTH});
    device.Set(pass, "Settings", "height", uint32_t{HEIGHT});
    device.Set(pass, "Paths", "path_flags", PATH_GUIDES | lobe | (steady ? PATH_REFLECT_STEADY : 0u));
    device.Dispatch(pass, (WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    device.Finish();
    return Outputs{.picture = device.ReadTexture<Half4>(reflection.Get()), .history = device.ReadTexture<Half4>(history.Get())};
  };
  constexpr uint8_t WATER = 8;
  constexpr uint8_t SOFTER_WATER = 15;
  constexpr uint8_t ROUGH = 204;

  gpu::Pass tree = compile(shader, {});
  const auto pixels_apart = [](const std::vector<Half4>& picture, const std::vector<Half4>& wanted) {
    const Apart apart = Compare(picture, wanted);
    return apart.inside + apart.edge;
  };
  const Answer unclamped = Rule(scene, false);
  const Outputs off = run(&tree, false, WATER);
  const size_t off_picture = pixels_apart(off.picture, unclamped.picture);
  const size_t off_history = pixels_apart(off.history, unclamped.history);
  Check(off_picture + off_history == 0, std::format("1 the row off: {} of {} pixels are not their sample, {} of the history", off_picture, PIXELS, off_history));

  const Answer rule = Rule(scene, true);
  size_t changed = 0;
  size_t changed_edge = 0;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    changed += rule.changed[pixel] ? 1 : 0;
    changed_edge += (rule.changed[pixel] && OnEdge(pixel)) ? 1 : 0;
  }
  const Outputs on = run(&tree, true, WATER);
  const size_t on_picture = pixels_apart(on.picture, rule.picture);
  Check(on_picture == 0 && changed >= 100 && changed_edge >= 10 && rule.alone >= 10,
        std::format("2 NRD's rule: {} of {} pixels are not its answer; it changes {}, {} of them on the edge; {} pixels have no neighbour", on_picture, PIXELS, changed,
                    changed_edge, rule.alone));
  const size_t on_history = pixels_apart(on.history, rule.history);
  Check(on_history == 0, std::format("3 the next frame's history: {} of {} pixels are not the rule's light with their own share", on_history, PIXELS));

  const Outputs squared = run(&tree, true, SOFTER_WATER, PATH_SQUARED_LOBE);
  const size_t squared_picture = pixels_apart(squared.picture, rule.picture);
  const size_t squared_history = pixels_apart(squared.history, rule.history);
  Check(squared_picture + squared_history == 0,
        std::format("4 roughness 0.06 under Squared Lobe: {} of {} pixels are not the rule's answer, {} of the history", squared_picture, PIXELS, squared_history));
  for (const auto& [guide, name] : {std::pair{SOFTER_WATER, "roughness 0.06 without it"}, std::pair{ROUGH, "a rough surface"}}) {
    const Outputs filtered = run(&tree, false, guide);
    Check(filtered.picture != off.picture && run(&tree, true, guide) == filtered, std::format("4 {}: filtered, and the row changes no bit", name));
  }

  const std::string text = tw_d3d11::Changed(tw_d3d11::Source(shader), "#include \"./rt_path.hlsli\"", "#include \"rt_path.hlsli\"");
  const std::string copy = std::string(argv[3]) + "\\planted.hlsl";
  for (const Fault& fault : FAULTS) {
    std::ofstream(copy) << tw_d3d11::Changed(text, fault.now, fault.planted);
    gpu::Pass planted = compile(copy, {"-I", helper});
    const Outputs wrong = run(&planted, true, WATER);
    const Apart apart = (fault.history_alone ? Compare(wrong.history, rule.history) : Compare(wrong.picture, rule.picture));
    const bool elsewhere = fault.history_alone && pixels_apart(wrong.picture, rule.picture) != 0;
    Check(apart.edge > 0 && (fault.edge_alone ? apart.inside == 0 : apart.inside > 0) && !elsewhere,
          std::format("CONTROL {}: {} pixels inside and {} on the edge of the {} are not NRD's answer", fault.name, apart.inside, apart.edge,
                      fault.history_alone ? "history" : "picture"));
  }
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
