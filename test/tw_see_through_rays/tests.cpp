/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rays of their own for blended leaves and grass (rt_see_through.hlsl) on plates of known alpha across the camera's way. The truths are worked
// out here from the plates' numbers: the mix, a surface's light (Frostbite's matte lobe, NVIDIA's leaf), the share of light behind a plate.
//   mix    three plates of .3, .5 and .7 in all six orders, without light of their own, between things that count for nothing (an alpha under
//          1 / 255, a cut, a blade seen edge-on, a copy out of the picture, a plate behind the drawn wall): light and let-through within 1e-3.
//   cap    five plates at 4 and at 8 layers: the first four, then all.
//   grass  two plates, each there twice, once for each side, as the game's blades: one layer each.
//   none   pixels without an answer: nothing drawn, a draw the rays don't have, a plate the rays don't find, a texture that is not there.
//   light  one plate of .999: the sun, the sun behind a leaf, a torch, the sun through fog, the game's ambient light.
//   shade  a pole that shades the front plate alone, the front plate over the back one, a copy out of the picture over both, with the main
//          scene's own copies of the plates in the way; the front one over the back one again, each there twice as in grass.
//   bounce  the light of an even sky by the pixel's one path alone: three plates, the same nearly black (the roulette), a leaf from both sides
//          with its own copy in the main scene, three plates through fog. The truth: each plate's integral over its half space, mixed.
//   guides  the nearest layer's own, thin (.2) before thick (.8): colours, normal, roughness, the distance along its reflection where it is
//          smooth (to a wall behind the camera, into the sky) and where it is rough; the same bytes with another frame's numbers.
// Bars of light, shade and bounce: 1 % and three standard errors; a standard error over 1 % is no answer. Every planted fault must fail its cell.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <scratch folder>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../tw_haze_curve.hpp"
#include "../tw_ray_scene.hpp"
#include "../tw_rt_neeat/gpu.hpp"

using gpu::ComPtr;
using namespace tw_ray_scene;

namespace {

constexpr uint32_t SIZE = 64;
constexpr uint32_t TEXELS = SIZE * SIZE;
constexpr uint32_t FRAMES = 64;
constexpr uint32_t PATH_TRACING = 1;            // rt_path.hlsli's
constexpr uint32_t PATH_REFLECT_FOG = 16384;
constexpr uint32_t PATH_AMBIENT = 262144;       // rt_sky.hlsli's
constexpr uint32_t BLENDED_MARK = 0x400000;     // rt_fade_word.hlsli's
constexpr uint8_t LAYER_DRAWN = 1;              // rt_see_through.hlsl's
constexpr uint8_t LAYER_KEPT = 2;
constexpr float WALL = 10.f;                    // metres to what the picture shows behind the plates
constexpr float DEPTH_SCALE = 10.f;             // depth = 1 - 1 / (this x view depth)
constexpr float SUN = 2.f;
constexpr float SKY = 1.5f;
constexpr float LEAF_LIGHT = 0.38f;
constexpr double PI = 3.14159265358979;

using Texel = std::array<float, 4>;
using Colour = std::array<double, 3>;

struct Plate {
  float place = 0.f;
  Vector colour = {};
  float alpha = 0.f;
  float left = 1.f;
  float edge = 1.f;
  bool known = true;
  bool leaf = false;
  float roughness = 1.f;
  float shine = 0.f;  // its F0
  bool turned = false;  // its triangles run the other way round
};

struct Setup {
  std::vector<Plate> plates;
  bool one_side = false;    // of each triangle, the side that the game draws
  std::vector<Plate> kept;  // at `kept_step` from the plates: a second instance of them all, out of the picture
  Vector kept_step = {};
  bool pole = false;
  bool behind_eye = false;  // a wall 3 m behind the camera
  bool wall = true;         // what the picture shows behind the plates stands in the main scene
  bool copies = true;       // so do the plates' own copies
  bool paths = false;       // the pixel's one path on
  Vector sun = {0.f, 0.6f, -0.8f};  // toward it
  float sun_light = SUN;
  float sky = 0.f;  // the even light the paths find where they meet nothing, or without them the game's ambient light
  bool torch = false;
  bool fog = false;
  uint32_t layers = 8;
  Texel drawn = {1.f, 0.f, 0.f, 0.f};  // the add-on's own draw: the nearest alpha, a draw left out
};

struct Mean {
  std::array<double, 4> value = {};
  std::array<double, 4> error = {};
  bool same = true;  // every pixel of every frame
};

struct Guides {
  std::array<std::vector<Texel>, 4> pixels;  // diffuse, specular, normal, distance: the first frame's
  bool same = true;                          // a pixel's in every frame, to the bit (two pixels see the plate at two angles)
};

int failures = 0;
void Report(const std::string& what, bool passed) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
}

std::vector<Triangle> Sheet(float x, float y, float z, float half_x, float half_y) {
  const Vector a = {x - half_x, y - half_y, z};
  const Vector b = {x + half_x, y - half_y, z};
  const Vector c = {x + half_x, y + half_y, z};
  const Vector d = {x - half_x, y + half_y, z};
  return {{a, b, c}, {a, c, d}};
}

// Lambert's lobe as Frostbite has it [Lagarde and de Rousiers 2014, 3.1.3], x pi x the cosine.
double Matte(double colour, double roughness, double n_dot_v, double n_dot_l, double l_dot_h) {
  const double grazing = (0.5 * roughness) + (2. * roughness * l_dot_h * l_dot_h) - 1.;
  return colour * n_dot_l * (1. + (grazing * std::pow(1. - n_dot_l, 5.))) * (1. + (grazing * std::pow(1. - n_dot_v, 5.))) * (1. + (roughness * ((1. / 1.51) - 1.)));
}
// A leaf's far side [dx12_forest_ray_tracing 86e32b7 raytrace_beauty_gi.rgen.hlsl:536-551, :705-714], at most what its front leaves.
double Behind(double colour, double tint, double cosine) {
  const double sent = colour * tint * LEAF_LIGHT * (1.5 + (0.25 * (0.3 - 1.5))) * PI * 1.1;
  return std::min(sent, 1. - colour) * (0.25 + (0.75 * std::pow(cosine, 1.5))) / 1.1;
}
// What a plate of `alpha` on its way leaves of a light, in the mean: it stops it with that chance, else it tints it.
double Left(const Plate& plate, size_t channel) { return (1. - plate.alpha) * (1. + (plate.alpha * (plate.colour[channel] - 1.))); }

Mean Run(gpu::Device* gpu, gpu::Pass* pass, const Setup& setup, uint32_t frames, Guides* guides = nullptr) {
  std::vector<Triangle> triangles = Sheet(0.f, setup.wall ? 0.f : 1000.f, WALL, 1.f, 1.f);
  const auto add = [&](const std::vector<Triangle>& more) { triangles.insert(triangles.end(), more.begin(), more.end()); };
  if (setup.pole) add(Sheet(0.f, 2.25f, 2.f, 0.5f, 0.25f));
  if (setup.behind_eye) add(Sheet(0.f, 0.f, -3.f, 3.f, 3.f));
  const std::vector<Triangle> solid = triangles;
  const uint32_t first_plate = static_cast<uint32_t>(triangles.size());
  std::vector<Triangle> plates;
  for (const Plate& plate : setup.plates) {
    std::vector<Triangle> sheet = Sheet(0.f, 0.f, plate.place, 3.f, 3.f);
    for (Triangle& triangle : sheet) {
      if (plate.turned) std::swap(triangle[1], triangle[2]);
    }
    plates.insert(plates.end(), sheet.begin(), sheet.end());
  }
  add(plates);
  // The last frame's scene, with the plates' own copies in it; then the layers' scene.
  const Scene scene = setup.copies ? BuildScene(gpu, triangles, first_plate, BLENDED_MARK) : BuildScene(gpu, solid);
  const ComPtr<ID3D12Resource> corners = gpu->Buffer(triangles.size() * sizeof(Triangle));
  gpu->Write(corners.Get(), triangles.data(), triangles.size() * sizeof(Triangle));
  gpu->Finish();
  std::vector<D3D12_RAYTRACING_INSTANCE_DESC> places = {{.Transform = {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}, .InstanceID = 1, .InstanceMask = LAYER_DRAWN}};
  if (!setup.kept.empty()) {
    const Vector& step = setup.kept_step;
    places.push_back({.Transform = {{1.f, 0.f, 0.f, step[0]}, {0.f, 1.f, 0.f, step[1]}, {0.f, 0.f, 1.f, step[2]}}, .InstanceID = 1, .InstanceMask = LAYER_KEPT});
  }
  for (D3D12_RAYTRACING_INSTANCE_DESC& place : places) place.Flags = setup.one_side ? D3D12_RAYTRACING_INSTANCE_FLAG_NONE : D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
  const Scene layers = BuildScene(gpu, plates, 0, 0, places);

  const auto texture = [&](uint32_t width, uint32_t height, const std::vector<Texel>& data) {
    ComPtr<ID3D12Resource> made = gpu->Texture(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
    if (!data.empty()) gpu->WriteTexture(made.Get(), data.data(), sizeof(Texel));
    gpu->Finish();
    return made;
  };
  std::vector<Texel> sun_texels(16);
  sun_texels[0] = {setup.sun[0], setup.sun[1], setup.sun[2], (setup.sun_light > 0.f) ? 1.f : 0.f};
  sun_texels[1] = {0.f, 0.f, 0.f, 1.f};
  sun_texels[2][3] = 1.f;
  if (setup.fog) std::ranges::copy(tw_haze::MISTY, sun_texels.begin() + tw_haze::FOG_TEXEL);
  const ComPtr<ID3D12Resource> sun = texture(16, 1, sun_texels);
  const ComPtr<ID3D12Resource> depth = texture(SIZE, SIZE, std::vector<Texel>(TEXELS, {1.f - (1.f / (DEPTH_SCALE * WALL)), 0.f, 0.f, 0.f}));
  const ComPtr<ID3D12Resource> drawn = texture(SIZE, SIZE, std::vector<Texel>(TEXELS, setup.drawn));
  const ComPtr<ID3D12Resource> answer = texture(SIZE, SIZE, {});
  const std::array<ComPtr<ID3D12Resource>, 4> own = {texture(SIZE, SIZE, {}), texture(SIZE, SIZE, {}), texture(SIZE, SIZE, {}), texture(SIZE, SIZE, {})};
  // The haze is asked for only where the game's sky cube is there (rt_battle_fog.hlsli); this fog takes nothing of its colour.
  const ComPtr<ID3D12Resource> fog_sky = (setup.fog ? gpu->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6) : nullptr);
  const auto buffer = [&](const auto& data) {
    ComPtr<ID3D12Resource> made = gpu->Buffer(std::max<size_t>(sizeof(data), 256));
    gpu->Write(made.Get(), data.data(), sizeof(data));
    gpu->Finish();
    return made;
  };
  const std::array<Texel, 5> kept = {{{setup.sky, setup.sky, setup.sky, 1.f}, {setup.sun_light, setup.sun_light, setup.sun_light, 1.f}, {}, {}, {}}};
  const std::array<uint32_t, 8> records = {0, 0, 0, 0, 0, first_plate, 0, 0};
  std::array<float, 32> frame_words = {};  // two HitFrames
  frame_words[12] = LEAF_LIGHT;
  const ComPtr<ID3D12Resource> kept_buffer = buffer(kept);
  const ComPtr<ID3D12Resource> records_buffer = buffer(records);
  const ComPtr<ID3D12Resource> frame_buffer = buffer(frame_words);
  constexpr DXGI_FORMAT WIDE = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const gpu::Views views = {{"sun", {.resource = sun.Get(), .format = WIDE}},
                            {"late_depth", {.resource = depth.Get(), .format = WIDE}},
                            {"see_through_alpha", {.resource = drawn.Get(), .format = WIDE}},
                            {"see_through", {.resource = answer.Get(), .format = WIDE}},
                            {"see_through_diffuse", {.resource = own[0].Get(), .format = WIDE}},
                            {"see_through_specular", {.resource = own[1].Get(), .format = WIDE}},
                            {"see_through_normal", {.resource = own[2].Get(), .format = WIDE}},
                            {"see_through_distance", {.resource = own[3].Get(), .format = WIDE}},
                            {"light_kept", {.resource = kept_buffer.Get(), .format = WIDE, .elements = 5}},
                            {"records", {.resource = records_buffer.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 2}},
                            {"position_pool", {.resource = corners.Get(), .elements = static_cast<UINT>(triangles.size() * 9)}},
                            {"hit_frame", {.resource = frame_buffer.Get(), .elements = 2, .stride = 64}},
                            {"see_through_scene", {.scene = layers.tlas->GetGPUVirtualAddress()}},
                            {"fog_sky", {.resource = fog_sky.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}};
  gpu->Bind(pass, views, scene.tlas->GetGPUVirtualAddress());
  const auto set = [&](const char* block, const char* name, const auto& value) { gpu::Device::Set(pass, block, name, value); };
  constexpr float LENS = 0.001f;  // the picture's half width at 1 m: every ray goes along z
  set("Settings", "width", SIZE);
  set("Settings", "height", SIZE);
  set("Paths", "view_projection", std::array<Texel, 4>{{{1.f / LENS, 0.f, 0.f, 0.f}, {0.f, 1.f / LENS, 0.f, 0.f}, {}, {0.f, 0.f, 1.f, 0.f}}});
  set("Paths", "late_unproject", std::array<Texel, 4>{{{LENS, 0.f, 0.f, 0.f}, {0.f, LENS, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, -DEPTH_SCALE, DEPTH_SCALE}}});
  set("Paths", "path_flags", (setup.fog ? PATH_REFLECT_FOG : 0u) | (setup.paths ? (PATH_TRACING | PATH_AMBIENT) : 0u));
  set("Paths", "see_through_layers", setup.layers);
  std::array<Texel, 8> colours = {};
  std::array<Texel, 8> cuts = {};
  std::array<Texel, 8> surfaces = {};
  size_t index = 0;
  for (const std::vector<Plate>& group : {setup.plates, setup.kept}) {
    for (const Plate& plate : group) {
      if (index == colours.size()) gpu::Fail("more plates than the room has places");
      colours[index] = {plate.colour[0], plate.colour[1], plate.colour[2], plate.alpha};
      cuts[index] = {plate.place, plate.left, plate.edge, plate.known ? 1.f : 0.f};
      surfaces[index++] = {plate.roughness, plate.leaf ? 1.f : 0.f, plate.shine, 0.f};
    }
  }
  set("Room", "plates", colours);
  set("Room", "plate_cuts", cuts);
  set("Room", "plate_surfaces", surfaces);
  if (setup.torch) {
    set("Lights", "light_count", 1u);
    set("Lights", "lights", Texel{0.f, 3.f, 1.f, 20.f});
    set("Lights", "light_colours", Texel{4.f, 4.f, 4.f, 0.f});
  } else {
    set("Lights", "light_count", 0u);
  }
  Mean mean;
  std::array<double, 4> sums = {};
  std::array<double, 4> squares = {};
  Texel first = {};
  for (uint32_t frame = 0; frame < frames; ++frame) {
    set("Settings", "frame", frame + 1);
    gpu->Dispatch(pass, SIZE / 8, SIZE / 8, 1);
    gpu->Execute();
    if (guides != nullptr) {
      std::array<std::vector<Texel>, 4> written;
      std::ranges::transform(own, written.begin(), [&](const auto& guide) { return gpu->ReadTexture<Texel>(guide.Get()); });
      if (frame == 0) guides->pixels = written;
      guides->same = guides->same && written == guides->pixels;
    }
    const std::vector<Texel> texels = gpu->ReadTexture<Texel>(answer.Get());
    if (frame == 0) first = texels[0];
    for (const Texel& texel : texels) {
      for (size_t channel = 0; channel < 4; ++channel) {
        mean.same = mean.same && std::abs(texel[channel] - first[channel]) <= 1e-4f;
        sums[channel] += texel[channel];
        squares[channel] += static_cast<double>(texel[channel]) * texel[channel];
      }
    }
  }
  const double count = static_cast<double>(frames) * TEXELS;
  for (size_t channel = 0; channel < 4; ++channel) {
    mean.value[channel] = sums[channel] / count;
    mean.error[channel] = std::sqrt(std::max((squares[channel] / count) - (mean.value[channel] * mean.value[channel]), 0.) / count);
  }
  return mean;
}

std::string TextOf(const Mean& mean, const std::array<double, 4>& known) {
  return std::format("({:.5f} {:.5f} {:.5f} {:.5f}), known ({:.5f} {:.5f} {:.5f} {:.5f}), largest standard error {:.5f}", mean.value[0], mean.value[1], mean.value[2], mean.value[3],
                     known[0], known[1], known[2], known[3], *std::ranges::max_element(mean.error));
}
bool Exact(const Mean& mean, const std::array<double, 4>& known) {
  bool passed = mean.same;
  for (size_t channel = 0; channel < 4; ++channel) passed = passed && std::abs(mean.value[channel] - known[channel]) <= 1e-3;
  return passed;
}
bool Close(const Mean& mean, const std::array<double, 4>& known) {
  bool passed = std::abs(mean.value[3] - known[3]) <= 1e-3;
  for (size_t channel = 0; channel < 3; ++channel) {
    passed = passed && mean.error[channel] <= 0.01 * known[channel] && std::abs(mean.value[channel] - known[channel]) <= (0.01 * known[channel]) + (3. * mean.error[channel]);
  }
  return passed;
}
// The exact mix of `plates`, nearest first, each with its light.
std::array<double, 4> MixOf(const std::vector<Plate>& plates, const std::function<Colour(size_t)>& light) {
  std::array<double, 4> mix = {0., 0., 0., 1.};
  for (size_t index = 0; index < plates.size(); ++index) {
    const Colour own = light(index);
    for (size_t channel = 0; channel < 3; ++channel) mix[channel] += mix[3] * plates[index].alpha * own[channel];
    mix[3] *= 1. - plates[index].alpha;
  }
  return mix;
}
std::array<double, 4> FlatMix(const std::vector<Plate>& plates) {
  return MixOf(plates, [&](size_t index) { return Colour{plates[index].colour[0], plates[index].colour[1], plates[index].colour[2]}; });
}

const Plate RED = {.colour = {0.8f, 0.2f, 0.1f}, .alpha = 0.3f};
const Plate GREEN = {.colour = {0.1f, 0.7f, 0.3f}, .alpha = 0.5f};
const Plate BLUE = {.colour = {0.2f, 0.3f, 0.9f}, .alpha = 0.7f};
Plate At(Plate plate, float place) {
  plate.place = place;
  return plate;
}

// Each returns whether its bar holds.
bool Mix(gpu::Device* gpu, gpu::Pass* flat, std::string* text) {
  std::array<Plate, 3> order = {RED, GREEN, BLUE};
  std::array<int, 3> turn = {0, 1, 2};
  bool passed = true;
  do {
    const std::vector<Plate> seen = {At(order[turn[0]], 4.f), At(order[turn[1]], 5.f), At(order[turn[2]], 7.f)};
    std::vector<Plate> all = seen;
    all.push_back({.place = 2.f, .colour = {1.f, 1.f, 1.f}, .alpha = 0.003f});            // no 1 / 255
    all.push_back({.place = 3.f, .colour = {1.f, 1.f, 1.f}, .alpha = 0.6f, .left = -0.1f});  // the game's cut
    all.push_back({.place = 6.f, .colour = {1.f, 1.f, 1.f}, .alpha = 0.6f, .edge = -0.1f});  // seen edge-on
    all.push_back({.place = 12.f, .colour = {1.f, 1.f, 1.f}, .alpha = 0.6f});             // behind the wall
    const std::array<double, 4> known = FlatMix(seen);
    const Mean mean = Run(gpu, flat, {.plates = all, .layers = 4}, 1);
    passed = passed && Exact(mean, known);
    *text = TextOf(mean, known);
    if (!passed) return false;
  } while (std::ranges::next_permutation(turn).found);
  // A copy that is not in this frame's picture, half a metre before the plates.
  const std::vector<Plate> seen = {At(RED, 4.f), At(GREEN, 5.f)};
  const std::array<double, 4> known = FlatMix(seen);
  const Mean mean = Run(gpu, flat, {.plates = seen, .kept = {At(BLUE, 3.5f), At(BLUE, 4.5f)}, .kept_step = {0.f, 0.f, -0.5f}}, 1);
  *text = TextOf(mean, known);
  return Exact(mean, known);
}
// Each of `plates` and, behind it in the list, its other side, `apart` metres on: 0 is the game's.
std::vector<Plate> BothSides(const std::vector<Plate>& plates, float apart) {
  std::vector<Plate> sides;
  for (const Plate& plate : plates) {
    sides.push_back(plate);
    sides.push_back(plate);
    sides.back().turned = true;
    sides.back().place += apart;
  }
  return sides;
}
bool Grass(gpu::Device* gpu, gpu::Pass* flat, std::string* text) {
  const std::vector<Plate> blades = {At(RED, 4.f), At(GREEN, 6.f)};
  const std::array<double, 4> known = FlatMix(blades);
  // 2 mm, as the walk steps over what lies at the very same length of its straight rays: with 0 a camera ray never meets the second one.
  const Mean mean = Run(gpu, flat, {.plates = BothSides(blades, 0.002f), .one_side = true}, 1);
  *text = TextOf(mean, known);
  return Exact(mean, known);
}
bool Cap(gpu::Device* gpu, gpu::Pass* flat, std::string* text) {
  const std::vector<Plate> five = {At(RED, 3.f), At(GREEN, 4.f), At(RED, 5.f), At(BLUE, 6.f), At(GREEN, 7.f)};
  const Mean four_layers = Run(gpu, flat, {.plates = five, .layers = 4}, 1);
  const std::array<double, 4> four_known = FlatMix({five.begin(), five.begin() + 4});
  const Mean eight_layers = Run(gpu, flat, {.plates = five, .layers = 8}, 1);
  *text = std::format("4: {}; 8: {}", TextOf(four_layers, four_known), TextOf(eight_layers, FlatMix(five)));
  return Exact(four_layers, four_known) && Exact(eight_layers, FlatMix(five));
}
bool None(gpu::Device* gpu, gpu::Pass* flat, std::string* text) {
  const std::array<double, 4> none = {-1., -1., -1., -1.};
  Plate unread = At(GREEN, 4.f);
  unread.known = false;
  const std::array<std::pair<const char*, Setup>, 4> cases = {{{"nothing drawn", {.plates = {At(GREEN, 4.f)}, .drawn = {0.f, 0.f, 0.f, 0.f}}},
                                                                {"a draw left out", {.plates = {At(GREEN, 4.f)}, .drawn = {0.5f, 1.f, 0.f, 0.f}}},
                                                                {"nothing found", {.plates = {At(GREEN, 12.f)}}},
                                                                {"no texture", {.plates = {unread, At(BLUE, 5.f)}}}}};
  bool passed = true;
  for (const auto& [name, setup] : cases) {
    if (Exact(Run(gpu, flat, setup, 1), none)) continue;
    passed = false;
    *text += std::format("{}: an answer; ", name);
  }
  if (passed) *text = "-1 in all four";
  return passed;
}
bool Light(gpu::Device* gpu, gpu::Pass* pass, std::string* text) {
  const double alpha = 0.999;
  const auto plate_of = [&](bool leaf, float roughness) { return Plate{.place = 5.f, .colour = {0.5f, 0.3f, 0.1f}, .alpha = static_cast<float>(alpha), .leaf = leaf, .roughness = roughness}; };
  bool passed = true;
  const auto judge = [&](const char* name, const Setup& setup, const std::function<double(size_t)>& light) {
    const std::array<double, 4> known = {alpha * light(0), alpha * light(1), alpha * light(2), 1. - alpha};
    const Mean mean = Run(gpu, pass, setup, FRAMES);
    const bool good = Close(mean, known);
    if (!good || text->empty()) *text = std::format("{}: {}", name, TextOf(mean, known));
    passed = passed && good;
  };
  const std::vector<Plate> solid = {plate_of(false, 0.6f)};
  // Head on; the sun at the cosine .8, the half way at sqrt(.9).
  const auto sunlit = [&](size_t channel) { return SUN * Matte(solid[0].colour[channel], 0.6, 1., 0.8, std::sqrt(0.9)); };
  judge("sun", {.plates = solid}, sunlit);
  judge("sun behind a leaf", {.plates = {plate_of(true, 0.6f)}, .sun = {0.f, 0.6f, 0.8f}}, [&](size_t channel) {
    constexpr Colour TINT = {0.85, 1.35, 0.45};
    return SUN * Behind(solid[0].colour[channel], TINT[channel], 0.8);
  });
  judge("torch", {.plates = solid, .sun_light = 0.f, .torch = true}, [&](size_t channel) {
    // 3 m up and 4 m before the plate, of a reach of 20: the falloff's square.
    return 4. * 0.75 * 0.75 * Matte(solid[0].colour[channel], 0.6, 1., 0.8, std::sqrt(0.9));
  });
  judge("sun through fog", {.plates = solid, .fog = true}, [&](size_t channel) { return tw_haze::Arriving(tw_haze::MISTY, {0., 0., 0.}, {0., 0., 0.}, {0., 0., 5.}, sunlit(channel)); });
  judge("the game's ambient light", {.plates = solid, .sun_light = 0.f, .sky = SKY}, [&](size_t channel) { return SKY * solid[0].colour[channel]; });
  return passed;
}
bool Shade(gpu::Device* gpu, gpu::Pass* pass, std::string* text) {
  const std::vector<Plate> plates = {At(RED, 5.f), At(BLUE, 6.f)};
  const auto sunlit = [&](size_t index, size_t channel) { return SUN * Matte(plates[index].colour[channel], 1., 1., 0.8, std::sqrt(0.9)); };
  bool passed = true;
  const auto judge = [&](const char* name, const Setup& setup, const std::function<double(size_t, size_t)>& left) {
    const std::array<double, 4> known = MixOf(plates, [&](size_t index) {
      Colour light = {};
      for (size_t channel = 0; channel < 3; ++channel) light[channel] = sunlit(index, channel) * left(index, channel);
      return light;
    });
    const Mean mean = Run(gpu, pass, setup, FRAMES);
    const bool good = Close(mean, known);
    if (!good || text->empty()) *text = std::format("{}: {}", name, TextOf(mean, known));
    passed = passed && good;
  };
  judge("the front one over the back one", {.plates = plates}, [&](size_t index, size_t channel) { return (index == 0) ? 1. : Left(plates[0], channel); });
  judge("the same as grass", {.plates = BothSides(plates, 0.f), .one_side = true}, [&](size_t index, size_t channel) { return (index == 0) ? 1. : Left(plates[0], channel); });
  judge("a pole over the front one", {.plates = plates, .pole = true}, [&](size_t index, size_t channel) { return (index == 0) ? 0. : Left(plates[0], channel); });
  // Behind the camera, over the ways from both to the sun: the copies of both.
  const std::vector<Plate> kept = {At(GREEN, -2.f), At(RED, -1.f)};
  judge("copies behind the camera", {.plates = plates, .kept = kept, .kept_step = {0.f, 5.25f, -7.f}},
        [&](size_t index, size_t channel) { return Left(kept[0], channel) * Left(kept[1], channel) * ((index == 0) ? 1. : Left(plates[0], channel)); });
  return passed;
}

// A plate's light from an even sky of 1: over the half space before it, a leaf's behind it with it.
double Bounced(const Plate& plate, size_t channel) {
  constexpr int STEPS = 2000;
  constexpr Colour TINT = {0.85, 1.35, 0.45};
  double sum = 0.;
  for (int step = 0; step < STEPS; ++step) {
    const double cosine = (step + 0.5) / STEPS;
    sum += Matte(plate.colour[channel], plate.roughness, 1., cosine, std::sqrt(0.5 * (1. + cosine)));
    if (plate.leaf) sum += Behind(plate.colour[channel], TINT[channel], cosine);
  }
  return 2. * sum / STEPS;
}
bool Bounce(gpu::Device* gpu, gpu::Pass* pass, std::string* text) {
  bool passed = true;
  const auto judge = [&](const char* name, Setup setup, const std::function<double(double light, double way)>& arriving) {
    setup.sun_light = 0.f;
    setup.paths = true;
    setup.sky = SKY;
    const std::array<double, 4> known = MixOf(setup.plates, [&](size_t index) {
      Colour light = {};
      for (size_t channel = 0; channel < 3; ++channel) light[channel] = arriving(SKY * Bounced(setup.plates[index], channel), setup.plates[index].place);
      return light;
    });
    const Mean mean = Run(gpu, pass, setup, FRAMES);
    const bool good = Close(mean, known);
    if (!good || text->empty()) *text = std::format("{}: {}", name, TextOf(mean, known));
    passed = passed && good;
  };
  const auto clear = [](double light, double) { return light; };
  std::vector<Plate> plates = {At(RED, 4.f), At(GREEN, 5.f), At(BLUE, 7.f)};
  judge("three plates", {.plates = plates, .copies = false}, clear);
  judge("three plates through fog", {.plates = plates, .copies = false, .fog = true},
        [](double light, double way) { return tw_haze::Arriving(tw_haze::MISTY, {0., 0., 0.}, {0., 0., 0.}, {0., 0., way}, light); });
  for (Plate& plate : plates) {
    for (float& channel : plate.colour) channel *= 0.05f;
  }
  judge("nearly black", {.plates = plates, .copies = false}, clear);
  judge("a leaf", {.plates = {{.place = 5.f, .colour = {0.5f, 0.3f, 0.1f}, .alpha = 0.999f, .leaf = true, .roughness = 0.6f}}, .wall = false}, clear);
  return passed;
}
// Ray Reconstruction's specular albedo head on [NV: DLSS-RR Integration Guide, appendix, EnvBRDFApprox2].
double SpecularGuide(double shine, double roughness) {
  const double a = roughness * roughness;
  const double cube = a * a * a;
  const double bias = ((0.99044 - 1.28514) + ((1.29678 - 0.755907) * a)) /
                      ((1. + 2.92338 + 59.4188) + ((20.3225 - 27.0302 + 222.592) * a) + ((121.563 + 626.13 + 316.627) * cube));
  const double scale = ((0.0365463 + 3.32707) + ((9.0632 - 9.04756) * a)) /
                       ((1. + 3.59685 - 1.36772) + ((9.04401 - 16.3174 + 9.22949) * a) + ((5.56589 + 19.7886 - 20.2123) * cube));
  return std::clamp((shine * std::max(scale, 0.)) + std::max(bias * std::clamp(shine * 50., 0., 1.), 0.), 0., 1.);
}
bool OwnGuides(gpu::Device* gpu, gpu::Pass* pass, std::string* text) {
  bool passed = true;
  const auto judge = [&](const char* name, float roughness, bool behind_eye, double distance) {
    Plate thin = At(RED, 5.f);
    thin.alpha = 0.2f;
    thin.roughness = roughness;
    thin.shine = 0.04f;
    Plate thick = At(BLUE, 6.f);
    thick.alpha = 0.8f;
    Guides own;
    Run(gpu, pass, {.plates = {thin, thick}, .behind_eye = behind_eye, .copies = false, .paths = true, .sky = SKY}, 2, &own);
    const double specular = SpecularGuide(0.04, roughness);
    bool good = own.same;
    size_t shown = 0;  // the first wrong pixel
    for (size_t texel = 0; texel < TEXELS; ++texel) {
      const Texel& normal = own.pixels[2][texel];
      bool right = std::abs(normal[0]) < 1e-5f && std::abs(normal[1]) < 1e-5f && std::abs(normal[2] + 1.f) < 1e-5f && normal[3] == roughness &&
                   std::abs(own.pixels[3][texel][0] - distance) <= 1e-3 * distance;
      for (size_t channel = 0; channel < 3; ++channel) {
        right = right && std::abs(own.pixels[1][texel][channel] - specular) < 1e-4 && std::abs(own.pixels[0][texel][channel] - RED.colour[channel]) < 1e-5f;
      }
      if (!right && good) shown = texel;
      good = good && right;
    }
    if ((!good && passed) || text->empty()) {
      const Texel& diffuse = own.pixels[0][shown];
      const Texel& normal = own.pixels[2][shown];
      *text = std::format("{}: diffuse {:.4f} {:.4f} {:.4f}, specular {:.4f} (known {:.4f}), normal {:.3f} {:.3f} {:.3f}, roughness {:.2f}, distance {:.3f} (known {:.3f}), {}", name, diffuse[0], diffuse[1],
                          diffuse[2], own.pixels[1][shown][0], specular, normal[0], normal[1], normal[2], normal[3], own.pixels[3][shown][0], distance, own.same ? "the same in both frames" : "NOT the same in both frames");
    }
    passed = passed && good;
  };
  judge("smooth, a wall behind the camera", 0.1f, true, 8.);
  judge("smooth, the sky behind the camera", 0.1f, false, 65504.);
  judge("rough", 0.6f, true, 0.);
  return passed;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <scratch folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper";
  std::string room = repository + "/test/tw_see_through_rays/room.hlsli";
  std::ranges::replace(room, '\\', '/');
  const auto begun = std::chrono::steady_clock::now();
  gpu::Device gpu(argv[2]);
  Variants variants(helper, argv[4]);
  const char* const kernel = "rt_see_through.hlsl";
  const std::pair<std::string, std::string> unlit = {"float3 lit = UnseenLight(surface, behind, slot, -direction, uint4(id.xy, frame, DIM_PATH_LIGHTS + (LAYER_PATHS + layers) * 32u));",
                                                     "float3 lit = layer.material.surface.base_colour;"};
  const auto pass_of = [&](Files changes, bool flat) {
    if (flat) changes[kernel].push_back(unlit);
    // The files on the way to a changed one are in its folder too: each include is looked for beside its file first.
    for (const char* file : {kernel, "rt_path.hlsli"}) changes[file];
    return gpu.Compile(variants.Copy(changes) + "\\" + kernel, "main", {"-T", "cs_6_6", "-I", helper, "-I", argv[3], "-D", "PATH_REGIR", "-D", "HIT_MATERIAL_ROOM=\"" + room + "\""});
  };
  using Cell = bool (*)(gpu::Device*, gpu::Pass*, std::string*);
  struct Kind {
    Cell run;
    bool flat;  // the plates' colour is their light
  };
  const std::map<std::string, Kind> cells = {{"mix", {Mix, true}}, {"grass", {Grass, true}}, {"cap", {Cap, true}}, {"none", {None, true}}, {"light", {Light, false}}, {"shade", {Shade, false}}, {"bounce", {Bounce, false}}, {"guides", {OwnGuides, false}}};
  std::map<bool, gpu::Pass> ours;
  for (const auto& [name, cell] : cells) {
    if (!ours.contains(cell.flat)) ours[cell.flat] = pass_of({}, cell.flat);
    std::string text;
    const bool passed = cell.run(&gpu, &ours[cell.flat], &text);
    Report(name + ": " + text, passed);
  }

  struct Fault {
    const char* name;
    const char* cell;
    const char* file;
    const char* from;
    const char* to;
  };
  const std::vector<Fault> faults = {
      {"far one first", "mix", kernel, "light += through * alpha * ThroughFog(lit, camera, layer.place.position);", "light = lerp(light, lit, alpha);"},
      {"two layers at most", "mix", kernel, "min(see_through_layers, MOST_LAYERS)", "min(see_through_layers, 2u)"},
      {"start not moved on", "mix", kernel, "start = asfloat(asuint(layer.ray_t) + 1u);", ""},
      {"the drawn surface's distance left out", "mix", kernel, "(depth <= 0.f || depth >= 1.f) ? 1.0e4f", "true ? 1.0e4f"},
      {"copies out of the picture seen", "mix", kernel, "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN, ray", "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN | LAYER_KEPT, ray"},
      {"both copies of a blade seen", "grass", kernel, "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN, ray", "RAY_FLAG_FORCE_NON_OPAQUE, LAYER_DRAWN, ray"},
      {"both copies of a blade shade", "shade", kernel, "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN | LAYER_KEPT, ray", "RAY_FLAG_FORCE_NON_OPAQUE, LAYER_DRAWN | LAYER_KEPT, ray"},
      {"solid parts taken unasked", "mix", kernel, "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN, ray", "RAY_FLAG_NONE, LAYER_DRAWN, ray"},
      {"an alpha under 1 / 255 counts", "mix", kernel, "material.layer_alpha >= 1.f / 255.f && ", ""},
      {"the game's cut left out", "mix", kernel, " && material.layer_left >= 0.f", ""},
      {"blades seen edge-on", "mix", kernel, " || layer.material.layer_edge < 0.f", ""},
      {"four layers whatever is asked", "cap", kernel, "layers < min(see_through_layers, MOST_LAYERS)", "layers < 4u"},
      {"an answer where nothing is drawn", "none", kernel, "drawn.x == 0.f || ", ""},
      {"an answer for a draw left out", "none", kernel, " || drawn.y != 0.f", ""},
      {"nothing found is clear", "none", kernel, "(layers == 0u) ? -1.f : ", ""},
      {"a missing texture passes", "none", kernel, "return !material.layer_known || (", "return material.layer_known && ("},
      {"light of the wall behind", "light", kernel, "const float3 surface = LeavingOrigin(layer.place.position,", "const float3 surface = LeavingOrigin(LatePlace(at, depth),"},
      {"no light through a leaf", "light", "rt_material_hits.hlsli", "    kind = SLOT_LEAF;", "    kind = SLOT_SOLID;"},
      {"torches by the paths' row", "light", "rt_slot_light.hlsli", "(layer_lit || UnseenLocalLights())", "UnseenLocalLights()"},
      {"fog left out", "light", kernel, "ThroughFog(lit, camera, layer.place.position)", "lit"},
      {"the layers' scene not asked", "shade", kernel, "if (blocked) return true;", "return blocked;"},
      {"the main scene's copies asked too", "shade", kernel, "blended_passed = true;", ""},
      {"drawn ones alone throw shade", "shade", kernel, "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN | LAYER_KEPT, ray", "RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, LAYER_DRAWN, ray"},
      {"no tint", "shade", kernel, "layers_left *= lerp(1.f, layer.material.surface.base_colour, alpha);", ""},
      {"one number for all on the way", "shade", kernel, "min(met++, 63u)", "0u * met"},
      {"no ambient light", "light", kernel, "if ((path_flags & PATH_AMBIENT) == 0u) lit +=", "if (false) lit +="},
      {"a way's weight by the alpha once more", "bounce", kernel, "const float3 weight = through * FogBetween(", "const float3 weight = through * alpha * FogBetween("},
      {"the way's weight without its chance", "bounce", kernel, "way.weight *= strengths / way.strength;", ""},
      {"the first way kept always", "bounce", kernel, " < strength / strengths) {", " < 0.f) {"},
      {"what the roulette takes not given back", "bounce", kernel, "way.weight /= min(survival, 1.f);", ""},
      {"no fog before a way's layer", "bounce", kernel, "through * FogBetween(camera, layer.place.position, true).left * kept", "through * kept"},
      {"every way from the layer's front", "bounce", kernel, "SlotBehind(slot.kind, slot.normal, slot.face, next) ? behind : surface", "surface"},
      {"the thick one's guides", "guides", kernel, "    if (layers == 0u) {", "    if (alpha >= 0.5f) {"},
      {"the distance of a rough one too", "guides", kernel, "(slot.roughness < 0.25f) ?", "true ?"},
      {"the distance by the roughness alone", "guides", kernel, "(slot.roughness < 0.25f) ?", "false ?"},
      {"guides by the frame's numbers", "guides", kernel, "reflect(direction, slot.normal), layer.place", "reflect(normalize(direction + 0.1f * Random(uint4(id.xy, frame, 0u))), slot.normal), layer.place"},
      {"tint kept for the next light", "shade", "rt_slot_light.hlsli", "return light THROUGH_LAYERS;", "return light;"},
  };
  for (const Fault& fault : faults) {
    const Kind& cell = cells.at(fault.cell);
    gpu::Pass pass = pass_of({{fault.file, {{fault.from, fault.to}}}}, cell.flat);
    std::string text;
    const bool caught = !cell.run(&gpu, &pass, &text);
    Report(std::format("fault '{}' fails {}: {}", fault.name, fault.cell, text), caught);
  }
  std::printf("%s after %.0f s\n", (failures == 0) ? "ALL PASSED" : "FAILED", std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());
  return (failures == 0) ? 0 : 1;
}
