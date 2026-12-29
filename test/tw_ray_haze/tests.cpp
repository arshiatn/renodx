/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's battle fog on the parts of a Light Bounce's path (rt_path.hlsli FogBetween, rt_battle_fog.hlsli BattleFogOnWay): the shipped
// passes (rt_path.cs_6_5.hlsl in six builds, rt_bounce.cs_6_5.hlsl) on small scenes of known light against this file's own writing of the
// game's curve (tw_haze_curve.hpp). Two sets of numbers: HALF, whose every later part leaves exactly 1/2 and adds 1.5 and whose first part leaves
// all; MISTY, whose curve bends with the way, the level way and the height of the way's end.
// first. The first part: a plate 6 m over sunlit ground, seen aslant from 2 m: the ground's light x what the haze leaves, and the haze's own.
// eye.   The same with every place counted from the eye: the curve's heights are the map's.
// later. Every part after the first: between two dark planes the haze itself is the only light.
// furnace. The same planes with a light and a colour of 0.5 (PATH_PROBE): 1.3750 with 2 surfaces, 1.5938 with 3.
// sky.   The fog's cube gives the haze its colour where the fog is thick.
// none.  Row off, no mark, no cube: every byte of a frame without the haze.
// rays.  The Rays step between ground and ceiling: the haze's own light from every ray, what a ray met only where the picture shows it.
//        MISTY leaves all of 95 % of these rays (they rise out of its height part); MISTY_LEVEL leaves 0.74 of their light.
// host.  The helper's source: the views of the fog's cube, the Rays step's flag.
// Bars: 1 %, and three standard errors within it; "none" every byte. Each planted fault must fail the cell named.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <SHaRC include> <RTXPT Shaders> <scratch folder>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../tw_haze_curve.hpp"
#include "../tw_ray_scene.hpp"
#include "../tw_rt_neeat/gpu.hpp"

using gpu::ComPtr;
using namespace tw_haze;
using namespace tw_ray_scene;

namespace {

constexpr uint32_t SIZE = 256;  // the picture's, square; a path a pixel
constexpr uint32_t TEXELS = SIZE * SIZE;
constexpr uint32_t SHARC_ENTRIES = 1u << 22u;  // rt_sharc.hlsli's
constexpr float REACH = 1000.f;                // the rays'
// rt_path.hlsli's.
constexpr uint32_t PATH_TRACING = 1;
constexpr uint32_t PATH_GUIDES = 64;
constexpr uint32_t PATH_REFLECT_FOG = 16384;
constexpr uint32_t PATH_AMBIENT = 262144;
constexpr uint32_t PATHS = PATH_TRACING | PATH_GUIDES | PATH_AMBIENT;
constexpr uint32_t PROBE_FURNACE = 19;

int failures = 0;
void Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
}

using Texel = std::array<float, 4>;
constexpr Fog HALF_SKY = {{HALF[0], HALF[1], {1000.f, 1.f, 1.f, FOG_MARK}}};  // its colour is the cube's alone

struct Eye {
  Vector place;
  Vector ahead;
  Vector up;
  float lens;  // the picture's half width at 1 m
};

Place PlaceOf(const Vector& place) { return {place[0], place[1], place[2]}; }

struct Quad {
  Vector corner;
  Vector along;
  Vector across;
  Vector normal;  // on the side that is seen
};
Quad Level(float height, float half, float facing) { return {.corner = {-half, height, -half}, .along = {2.f * half, 0.f, 0.f}, .across = {0.f, 0.f, 2.f * half}, .normal = {0.f, facing, 0.f}}; }
std::vector<Triangle> TrianglesOf(std::vector<Quad> quads, const Vector& shift) {
  std::vector<Triangle> triangles;
  const auto plus = [](const Vector& a, const Vector& b) { return Vector{a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
  for (Quad& quad : quads) {
    quad.corner = Minus(quad.corner, shift);
    const Vector far_corner = plus(plus(quad.corner, quad.along), quad.across);
    triangles.push_back({quad.corner, plus(quad.corner, quad.along), far_corner});
    triangles.push_back({quad.corner, far_corner, plus(quad.corner, quad.across)});
  }
  return triangles;
}

struct Settings {
  uint32_t flags = PATHS | PATH_REFLECT_FOG;
  uint32_t bounces = 0;
  uint32_t probe = 0;
  uint32_t frame = 1;
  Fog fog = MISTY;
  ID3D12Resource* sky = nullptr;  // the fog's cube
};

// A scene for the rays and the surfaces the camera shows (`shown` need not be in the rays' scene). `shift`: the place on the map that every
// place the shaders read is counted from (rt_camera.hlsli eye); `places` stand on the map.
class Stage {
 public:
  Stage(gpu::Device* gpu, const std::vector<Quad>& quads, const std::vector<Quad>& shown, const Eye& eye, float sun, const Vector& shift = {})
      : eye(eye), gpu_(gpu), scene_(BuildScene(gpu, TrianglesOf(quads, shift))), shift_(shift) {
    const Vector right = Cross(eye.up, eye.ahead);
    for (size_t axis = 0; axis < 3; ++axis) {
      view_[0][axis] = right[axis] / eye.lens;
      view_[1][axis] = eye.up[axis] / eye.lens;
      view_[3][axis] = eye.ahead[axis];
    }
    for (Texel& row : view_) row[3] = -Dot({row[0], row[1], row[2]}, Minus(eye.place, shift));
    view_[2][3] = 0.1f;
    places.resize(TEXELS);
    std::vector<Texel> read(TEXELS);
    std::vector<Texel> normals(TEXELS);
    for (uint32_t index = 0; index < TEXELS; ++index) {
      const float x = (((static_cast<float>(index % SIZE) + 0.5f) / SIZE * 2.f) - 1.f) * eye.lens;
      const float y = (1.f - ((static_cast<float>(index / SIZE) + 0.5f) / SIZE * 2.f)) * eye.lens;
      Vector ray = {};
      for (size_t axis = 0; axis < 3; ++axis) ray[axis] = eye.ahead[axis] + (right[axis] * x) + (eye.up[axis] * y);
      float nearest = 1e30f;
      for (const Quad& quad : shown) {
        const float way = Dot(Minus(quad.corner, eye.place), quad.normal) / Dot(ray, quad.normal);
        const Vector place = {eye.place[0] + (ray[0] * way), eye.place[1] + (ray[1] * way), eye.place[2] + (ray[2] * way)};
        const Vector within = Minus(place, quad.corner);
        const float along = Dot(within, quad.along) / Dot(quad.along, quad.along);
        const float across = Dot(within, quad.across) / Dot(quad.across, quad.across);
        if (!(way > 0.f) || way >= nearest || along < 0.f || along > 1.f || across < 0.f || across > 1.f) continue;
        nearest = way;
        const Vector to_place = Minus(place, eye.place);
        places[index] = {place[0], place[1], place[2], std::sqrt(Dot(to_place, to_place))};
        const Vector from_eye = Minus(place, shift);
        read[index] = {from_eye[0], from_eye[1], from_eye[2], places[index][3]};
        normals[index] = {quad.normal[0], quad.normal[1], quad.normal[2], 0.f};
      }
    }
    const std::array<Texel, 5> kept = {{{0.f, 0.f, 0.f, 1.f}, {sun, sun, sun, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};  // no sky; the sun; an unseen surface's colour
    const auto texture = [&](const char* name, uint32_t width, uint32_t height, const std::vector<Texel>& data) {
      textures_[name] = gpu->Texture(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
      if (!data.empty()) gpu->WriteTexture(textures_[name].Get(), data.data(), sizeof(Texel));
      views_[name] = {.resource = textures_[name].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      gpu->Finish();
    };
    texture("positions", SIZE, SIZE, read);
    texture("guide_normals", SIZE, SIZE, normals);
    texture("guide_albedo", SIZE, SIZE, std::vector<Texel>(TEXELS, {0.5f, 0.5f, 0.5f, 1.f}));
    texture("light", SIZE, SIZE, std::vector<Texel>(TEXELS, {1.f, 1.f, 1.f, 1.f}));  // the Rays step's
    texture("sun", 16, 1, {});
    texture("bounce", SIZE, SIZE, {});
    sun_texels_[0] = {0.f, 1.f, 0.f, (sun > 0.f) ? 1.f : 0.f};
    const Vector camera = Minus(eye.place, shift);
    sun_texels_[1] = {camera[0], camera[1], camera[2], 1.f};
    sun_texels_[2][3] = 1.f;  // SUN_LIGHT_TEXEL: the game gave its sun's light
    kept_ = gpu->Buffer(sizeof(kept));
    gpu->Write(kept_.Get(), kept.data(), sizeof(kept));
    records_ = gpu->Buffer(256);
    gpu->Write(records_.Get(), std::array<uint32_t, 4>{}.data(), 16);
    gpu->Finish();
    views_["light_kept"] = {.resource = kept_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 5};
    views_["records"] = {.resource = records_.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 1};
    views_["position_pool"] = {.resource = scene_.positions.Get(), .elements = scene_.words};
  }

  // `cache`: SHaRC's empty buffers, for its reader.
  std::vector<Texel> Run(gpu::Pass* pass, const Settings& settings, const gpu::Views& cache) {
    std::array<Texel, 16> sun = sun_texels_;
    std::ranges::copy(settings.fog, sun.begin() + FOG_TEXEL);
    gpu_->WriteTexture(textures_["sun"].Get(), sun.data(), sizeof(Texel));
    gpu_->Execute();
    gpu::Views views = views_;
    views.insert(cache.begin(), cache.end());
    if (settings.sky != nullptr) views["fog_sky"] = {.resource = settings.sky, .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    else views["fog_sky"] = {.format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    gpu_->Bind(pass, views, scene_.tlas->GetGPUVirtualAddress());
    const auto set = [&](const char* buffer, const char* name, const auto& value) { gpu::Device::Set(pass, buffer, name, value); };
    set("Settings", "frame", settings.frame);
    set("Settings", "width", SIZE);
    set("Settings", "height", SIZE);
    set("Settings", "ambient_range", REACH);
    set("Settings", "ambient_rays", 4u);
    set("Paths", "path_flags", settings.flags);
    set("Paths", "eye", Texel{shift_[0], shift_[1], shift_[2], (shift_ != Vector{}) ? 1.f : 0.f});
    // The Rays step has its camera and its size in a buffer of its own, and names only what it reads of the paths'.
    const char* camera = pass->constants.contains("Bounce") ? "Bounce" : "Paths";
    set(camera, "view_projection", view_);
    set(camera, "bounce_width", SIZE);
    set(camera, "bounce_height", SIZE);
    set(camera, "bounce_scale", 1u);
    if (!pass->constants.contains("Bounce")) {
      set("Paths", "path_bounces", settings.bounces);
      set("Paths", "path_samples", 1u);
      set("Paths", "probe_mode", settings.probe);
      set("Paths", "bounce_range", REACH);
      set("Paths", "sky_range", REACH);
      set("Paths", "sharc_scene_scale", 50.f);
      set("Paths", "sharc_frames", 100u);
      set("Paths", "sharc_stale_frames", 64u);
      set("Paths", "sharc_radiance_scale", 1000.f);
    }
    gpu_->Dispatch(pass, SIZE / 8, SIZE / 8, 1);
    gpu_->Execute();
    return gpu_->ReadTexture<Texel>(textures_["bounce"].Get());
  }

  // Whether the picture shows `place` (on the map), by the Rays step's rule: the pixel's own surface within 5 cm + 2 % of its distance.
  bool Shows(const Vector& place) const {
    const Vector from = Minus(place, eye.place);
    const Vector right = Cross(eye.up, eye.ahead);
    const float depth = Dot(from, eye.ahead);
    if (!(depth > 0.f)) return false;
    const float u = (Dot(from, right) / (depth * eye.lens) * 0.5f) + 0.5f;
    const float v = 0.5f - (Dot(from, eye.up) / (depth * eye.lens) * 0.5f);
    if (u < 0.f || u >= 1.f || v < 0.f || v >= 1.f) return false;
    const Texel& there = places[(static_cast<size_t>(v * SIZE) * SIZE) + static_cast<size_t>(u * SIZE)];
    if (!(there[3] > 0.f)) return false;
    const Vector off = Minus({there[0], there[1], there[2]}, place);
    return std::sqrt(Dot(off, off)) <= 0.05f + (0.02f * there[3]);
  }

  Eye eye;
  std::vector<Texel> places;

 private:
  gpu::Device* gpu_;
  Scene scene_;
  Vector shift_;
  std::array<Texel, 4> view_ = {};  // clip = (dot(place, view_[0]), ...)
  std::array<Texel, 16> sun_texels_ = {};
  std::map<std::string, ComPtr<ID3D12Resource>> textures_;
  ComPtr<ID3D12Resource> kept_;
  ComPtr<ID3D12Resource> records_;
  gpu::Views views_;
};

struct Judged {
  bool passed = false;
  std::string text;
};
struct Sum {
  double light = 0.;
  double squares = 0.;
  double count = 0.;
  void Add(double value) {
    light += value;
    squares += value * value;
    ++count;
  }
  double Mean() const { return light / std::max(count, 1.); }
  double Error() const { return std::sqrt(std::max((squares / std::max(count, 1.)) - (Mean() * Mean()), 0.) / std::max(count, 1.)); }
  Judged Against(double known) const {
    const double off = (Mean() / known) - 1.;
    const double error = Error() / known;
    return {.passed = count >= 10000. && std::abs(off) <= 0.01 && 3. * error <= 0.01, .text = std::format("{:.4f}, known {:.4f} ({:+.2f} % +- {:.2f} %)", Mean(), known, 100. * off, 100. * error)};
  }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 7) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <SHaRC include> <RTXPT Shaders> <scratch folder>\n");
    return 2;
  }
  const std::string helper = std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper";
  const auto begun = std::chrono::steady_clock::now();
  gpu::Device gpu(argv[2]);

  Variants variants(helper, argv[6]);

  // build.ps1's rt_path, rt_path_one, its _neeat twin, rt_path_sharc_one and rt_bounce; PROBE: rt_path_probe; UNIFIED: rt_path_one_unified, a one-ray build
  // without smoke.
  enum class Build { GENERAL, ONE, LISTS, READER, PROBE, UNIFIED, RAYS };
  const std::map<Build, const char*> names = {{Build::GENERAL, "general"}, {Build::ONE, "one ray"}, {Build::LISTS, "NEE-AT"}, {Build::READER, "SHaRC's reader"}};
  const auto pass_of = [&](Build build, Files changes = {}) {
    if (build == Build::RAYS) {
      changes["rt_bounce.cs_6_5.hlsl"];
      return gpu.Compile(variants.Copy(changes) + "\\rt_bounce.cs_6_5.hlsl", "main", {"-I", helper});
    }
    std::vector<std::string> flags = {"-I", helper, "-I", argv[3], "-D", "PATH_REGIR"};
    if (build != Build::GENERAL && build != Build::PROBE) flags.insert(flags.end(), {"-D", "PATH_ONE_SAMPLE"});
    if (build == Build::PROBE) flags.insert(flags.end(), {"-D", "PATH_PROBE"});
    if (build == Build::UNIFIED) flags.insert(flags.end(), {"-D", "UNIFIED_PT"});
    if (build == Build::LISTS) flags.insert(flags.end(), {"-I", argv[5], "-D", "PATH_NEEAT", "-D", "TARGET_D3D12"});
    if (build == Build::READER) flags.insert(flags.end(), {"-T", "cs_6_6", "-I", argv[4], "-D", "SHARC", "-D", "SHARC_QUERY=1"});
    // The files on the way to a changed one are in its folder too: each include is looked for beside its file first.
    for (const char* file : {"rt_path.cs_6_5.hlsl", "rt_path.hlsli"}) changes[file];
    return gpu.Compile(variants.Copy(changes) + "\\rt_path.cs_6_5.hlsl", "main", flags);
  };
  const std::array<ComPtr<ID3D12Resource>, 3> cache = {gpu.Buffer(uint64_t{SHARC_ENTRIES} * 8), gpu.Buffer(uint64_t{SHARC_ENTRIES} * 16), gpu.Buffer(uint64_t{SHARC_ENTRIES} * 16)};
  const gpu::Views empty_cache = {{"sharc_keys", {.resource = cache[0].Get(), .elements = SHARC_ENTRIES, .stride = 8}},
                                  {"sharc_accumulated", {.resource = cache[1].Get(), .elements = SHARC_ENTRIES, .stride = 16}},
                                  {"sharc_resolved", {.resource = cache[2].Get(), .elements = SHARC_ENTRIES, .stride = 16}}};
  // The fog's cube, a texel a face, grey.
  const auto cube_of = [&](float grey) {
    ComPtr<ID3D12Resource> cube = gpu.Texture(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(grey);
    std::array<std::array<uint16_t, 4>, 6 * 64> texels = {};  // 512 bytes a face
    for (size_t face = 0; face < 6; ++face) texels[face * 64] = {half, half, half, 0x3C00};
    const ComPtr<ID3D12Resource> staging = gpu.Upload(texels.data(), sizeof(texels));
    for (UINT face = 0; face < 6; ++face) {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cube.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.Get(),
                                                .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = {.Offset = UINT64{face} * 512, .Footprint = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Width = 1, .Height = 1, .Depth = 1, .RowPitch = 256}}};
      gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    gpu.Finish();
    return cube;
  };
  const ComPtr<ID3D12Resource> dark_cube = cube_of(0.f);
  const ComPtr<ID3D12Resource> bright_cube = cube_of(5.f);

  // The stages. `plate`: seen from 4 m beside it and 4 m under it, in the picture alone, so its rays all meet the ground 6 m below (its light:
  // half the sun's 2). `between`: ground and ceiling, both in the rays' scene, no sun. `hall`: the same planes in a wide picture.
  const Quad ground = Level(0.f, 3000.f, 1.f);
  const Quad ceiling = Level(6.f, 3000.f, -1.f);
  const float slant = std::sqrt(0.5f);
  const Eye under_plate = {.place = {-4.f, 2.f, 0.f}, .ahead = {slant, slant, 0.f}, .up = {-slant, slant, 0.f}, .lens = 0.015f};
  const Vector map_place = {120.f, 3.f, -40.f};
  Stage plate(&gpu, {ground}, {Level(6.f, 1.f, -1.f)}, under_plate, 2.f);
  Stage plate_eye(&gpu, {ground}, {Level(6.f, 1.f, -1.f)}, under_plate, 2.f, map_place);
  Stage between(&gpu, {ground, ceiling}, {Level(0.f, 1.f, 1.f)}, {.place = {-4.f, 2.f, 0.f}, .ahead = Sized({4.f, -2.f, 0.f}, 1.f), .up = Sized({2.f, 4.f, 0.f}, 1.f), .lens = 0.015f}, 0.f);
  Stage hall(&gpu, {ground, ceiling}, {ground, ceiling}, {.place = {-12.f, 3.f, 0.f}, .ahead = {1.f, 0.f, 0.f}, .up = {0.f, 1.f, 0.f}, .lens = 1.f}, 0.f);

  const auto light_of = [&](Stage* stage, gpu::Pass* pass, Settings settings, uint32_t frames) {
    Sum sum;
    for (uint32_t frame = 1; frame <= frames; ++frame) {
      settings.frame = frame;
      const std::vector<Texel> light = stage->Run(pass, settings, empty_cache);
      for (size_t index = 0; index < TEXELS; ++index) {
        if (stage->places[index][3] > 0.f) sum.Add(light[index][1]);
      }
    }
    return sum;
  };

  // The cells, each true on the shipped text.
  const auto first = [&](gpu::Pass* pass, Stage* stage) {
    const double ground_light = light_of(stage, pass, {.flags = PATHS, .sky = dark_cube.Get()}, 1).Mean();
    Sum known;
    for (size_t index = 0; index < TEXELS; index += 997) known.Add(ArrivingFromPlane(MISTY, PlaceOf(stage->eye.place), {stage->places[index][0], stage->places[index][1], stage->places[index][2]}, 0., ground_light));
    Judged judged = light_of(stage, pass, {.sky = dark_cube.Get()}, 4).Against(known.Mean());
    judged.passed = judged.passed && std::abs(ground_light - 1.) <= 0.01;
    judged.text += std::format(", the ground's light {:.4f}", ground_light);
    return judged;
  };
  // `parts` after the first, on surfaces of colour 0.5: each adds 1.5 of what the ones before it left.
  const auto later = [&](gpu::Pass* pass, uint32_t bounces, const Fog& fog, double own, ID3D12Resource* sky) {
    double known = 0.;
    double weight = 1.;
    for (uint32_t part = 0; part <= bounces; ++part) {
      weight *= 0.5;  // the surface's colour
      known += weight * own;
      weight *= 0.5;  // what the haze leaves
    }
    return light_of(&between, pass, {.bounces = bounces, .fog = fog, .sky = sky}, 4).Against(known);
  };
  const auto furnace = [&](gpu::Pass* pass, uint32_t surfaces) {
    double known = 0.5;
    for (uint32_t surface = 1; surface < surfaces; ++surface) known = 0.5 + (0.5 * (1.5 + (0.5 * known)));
    return light_of(&between, pass, {.bounces = surfaces - 1, .probe = PROBE_FURNACE | (8u << 8) | (100u << 16), .fog = HALF, .sky = dark_cube.Get()}, 2).Against(known);
  };
  const auto none = [&](gpu::Pass* pass, Stage* stage) {
    Settings settings = {.flags = PATHS, .bounces = 2, .sky = dark_cube.Get()};
    const std::vector<Texel> before = stage->Run(pass, settings, empty_cache);
    size_t lit = 0;
    for (const Texel& texel : before) lit += (texel[1] > 0.f) ? 1 : 0;
    std::array<size_t, 2> other = {};
    settings.flags |= PATH_REFLECT_FOG;
    settings.fog[2][3] = 0.f;  // no mark: the numbers of a fog that is gone
    const std::vector<Texel> no_mark = stage->Run(pass, settings, empty_cache);
    settings.fog = MISTY;
    settings.sky = nullptr;
    const std::vector<Texel> no_cube = stage->Run(pass, settings, empty_cache);
    for (size_t index = 0; index < TEXELS; ++index) {
      other[0] += (std::memcmp(&before[index], &no_mark[index], sizeof(Texel)) != 0) ? 1 : 0;
      other[1] += (std::memcmp(&before[index], &no_cube[index], sizeof(Texel)) != 0) ? 1 : 0;
    }
    return Judged{.passed = lit >= 1000 && other[0] == 0 && other[1] == 0, .text = std::format("{} lit texels; {} others without the mark, {} without the cube", lit, other[0], other[1])};
  };
  // The row off: whatever the numbers, the bytes of a frame without any. MISTY's: HALF's first part leaves all, on or off.
  const auto row_off = [&](gpu::Pass* pass, Stage* stage) {
    const std::vector<Texel> before = stage->Run(pass, {.flags = PATHS, .bounces = 2, .fog = {}, .sky = dark_cube.Get()}, empty_cache);
    const std::vector<Texel> after = stage->Run(pass, {.flags = PATHS, .bounces = 2, .fog = MISTY, .sky = dark_cube.Get()}, empty_cache);
    size_t other = 0;
    for (size_t index = 0; index < TEXELS; ++index) other += (std::memcmp(&before[index], &after[index], sizeof(Texel)) != 0) ? 1 : 0;
    return Judged{.passed = other == 0, .text = std::format("{} texels are other with the row off", other)};
  };
  // The ground 8 to 16 m before the eye.
  const auto rays = [&](gpu::Pass* pass, const Fog& fog) {
    std::vector<size_t> chosen;
    for (size_t index = 0; index < TEXELS; ++index) {
      const Texel& place = hall.places[index];
      if (place[3] > 0.f && place[1] < 1.f && std::abs(place[0]) <= 4.f && std::abs(place[2]) <= 4.f) chosen.push_back(index);
    }
    Sum known;
    Sum seen;
    constexpr int STEPS = 48;
    for (const size_t index : chosen) {
      const Vector start = {hall.places[index][0], hall.places[index][1], hall.places[index][2]};
      for (int row = 0; row < STEPS; ++row) {
        const double cosine = std::sqrt((row + 0.5) / STEPS);
        const double across = 6. * std::sqrt(1. - (cosine * cosine)) / cosine;
        for (int column = 0; column < STEPS; ++column) {
          const double angle = (column + 0.5) * 2. * 3.14159265358979 / STEPS;
          const Vector hit = {start[0] + static_cast<float>(across * std::cos(angle)), 6.f, start[2] + static_cast<float>(across * std::sin(angle))};
          const double light = hall.Shows(hit) ? 1. : 0.;
          seen.Add(light);
          known.Add(Arriving(fog, PlaceOf(hall.eye.place), PlaceOf(start), PlaceOf(hit), light));
        }
      }
    }
    Sum sum;
    for (uint32_t frame = 1; frame <= 24; ++frame) {
      const std::vector<Texel> light = hall.Run(pass, {.frame = frame, .fog = fog, .sky = dark_cube.Get()}, {});
      for (const size_t index : chosen) sum.Add(light[index][1]);
    }
    Judged judged = sum.Against(known.Mean());
    judged.passed = judged.passed && seen.Mean() > 0.2 && seen.Mean() < 0.8;
    judged.text += std::format(", the picture shows {:.2f} of what the rays meet", seen.Mean());
    return judged;
  };

  std::map<Build, gpu::Pass> shipped;
  const auto report = [&](const std::string& cell, const char* name, const Judged& judged) { Report(judged.passed, std::format("{}, {}: {}", cell, name, judged.text)); };
  for (const auto& [build, name] : names) {
    gpu::Pass* pass = &shipped.emplace(build, pass_of(build)).first->second;
    report("first", name, first(pass, &plate));
    report("eye", name, first(pass, &plate_eye));
    report("later, 1 part", name, later(pass, 0, HALF, 1.5, dark_cube.Get()));
    report("later, 3 parts", name, later(pass, 2, HALF, 1.5, dark_cube.Get()));
    report("sky", name, later(pass, 0, HALF_SKY, 2.5, bright_cube.Get()));
    report("none", name, none(pass, &plate));
    report("none, row off", name, row_off(pass, &plate));
  }
  gpu::Pass unified = pass_of(Build::UNIFIED);
  report("first", "the unified mode's one ray", first(&unified, &plate));
  gpu::Pass probe = pass_of(Build::PROBE);
  report("furnace, 2 surfaces", "general", furnace(&probe, 2));
  report("furnace, 3 surfaces", "general", furnace(&probe, 3));
  gpu::Pass rays_step = pass_of(Build::RAYS);
  report("rays", "the Rays step", rays(&rays_step, MISTY));
  report("rays, no height part", "the Rays step", rays(&rays_step, MISTY_LEVEL));
  report("none", "the Rays step", none(&rays_step, &hall));
  report("none, row off", "the Rays step", row_off(&rays_step, &hall));
  {
    // Six slices seen through the fog's view remove the device, so the source alone is asked: each view of a cube comes from FogSky(), which
    // looks at the slices, and the view begins behind the reflections' six. And the Rays step's flag is written whatever the request asks.
    const std::string source = TextOf(std::filesystem::path(helper) / "rt_d3d12.hpp");
    const auto times = [&](const std::string& text) {
      size_t count = 0;
      for (size_t at = source.find(text); at != std::string::npos; at = source.find(text, at + 1)) ++count;
      return count;
    };
    const size_t views = times("&FOG_SKY_VIEW");
    Report(views == 3 && times("CreateShaderResourceView(FogSky(), &FOG_SKY_VIEW") == 2 && times("CreateShaderResourceView(nullptr, &FOG_SKY_VIEW") == 1, std::format("host: {} views of the fog's cube, each by the slices' test or of nothing", views));
    Report(times("return (environment_cube_ && environment_cube_->GetDesc().DepthOrArraySize >= 12) ? environment_cube_.Get() : nullptr;") == 1 && times(".First2DArrayFace = 6, .NumCubes = 1}") == 1, "host: the slices' test, and the view behind the first six");
    Report(times("std::memcpy(slot.paths_data + offsetof(PathConstants, flags), &fog_flag, sizeof(fog_flag));") == 1, "host: the Rays step's flag");
    Report(times("Descriptor(FOG_SKY)") == 1 && times("Descriptor((table * DESCRIPTOR_COUNT) + FOG_SKY)") == 1 && times("Descriptor(DESCRIPTOR_COUNT + FOG_SKY)") == 1
               && times(".BaseShaderRegister = 34, .OffsetInDescriptorsFromTableStart = FOG_SKY}") == 1,
           "host: the fog's cube at t34, in every table");
    Report(times("reuse_way_ = PATH_REUSE_SMOKE | (((constants.flags & PATH_REFLECT_FOG) != 0) ? PATH_REUSE_HAZE : 0u);") == 1 && times("(reuse_parity_ == 0 ? PATH_REUSE_PARITY : 0u) | reuse_way_;") == 1,
           "host: Reflection Reuse hears what this frame's reservoirs have of their light's way");
    const size_t left = source.find("if (reuse != (gi_frame_ != UINT32_MAX && gi_frame_ + 1 == frame) ||");
    Report(times("&& !no_temporal && !SceneReset(shared) && last_faces_fit) {") == 1 && left != std::string::npos && source.find("constants.flags &= ~PATH_REUSE_HISTORY;", left) < source.find("gi_ambient_ = gi_ambient;", left),
           "host: kept light, the smoke in it, goes at a cut and behind the unified mode (tw_rt_gi part 34 has the picture)");
    // The shader's side of it (tw_rt_open_sky part 28 has the pictures).
    const std::string path = TextOf(std::filesystem::path(helper) / "rt_path.hlsli");
    Report(path.find("static const uint PATH_REUSE_SMOKE = 1u;") != std::string::npos && path.find("static const uint PATH_REUSE_HAZE = 1024u;") != std::string::npos,
           "Reflection Reuse: the host's two bits are the shader's");
    // Each part of a ReSTIR PT path starts where its ray left (PT_LEAVING_PLACE): the surface's place itself in the shipped builds, so no picture shows it.
    const std::string bridge = TextOf(std::filesystem::path(helper) / "rt_rtxdi_pt_bridge.hlsli");
    const auto once = [&](const std::string& text) { return bridge.find(text) != std::string::npos && bridge.find(text) == bridge.rfind(text); };
    Report(once("FogBetween(PT_LEAVING_PLACE(surface), position, RAB_IsSurfaceValid(surface)).left") && once("FogBetween(PT_LEAVING_PLACE(from), surface_point.position, primary)"),
           "ReSTIR PT: the haze's parts start where their rays left");
    // The mirrored sky's haze asks the cube's a for the bare sky's share (SkyThroughFog). An add-on that sends the fog's cube (its slices 6 to
    // 11) must write that share: a constant 1 there lays the haze over the clouds, and over the campaign map's photograph.
    const std::filesystem::path game = std::filesystem::path(helper).parent_path();
    const std::string copy = TextOf(game / "rt_environment_copy.cs_5_0.hlsl");
    Report(!copy.empty() && (copy.find("first_slice") == std::string::npos || copy.find("(seen_kind == 2u) ? seen.Load(int4(id, 0)) : float(seen_kind)") != std::string::npos),
           "the reflections' cube brings how much of the bare sky is seen, or nobody sends the fog's");
  }
  std::printf("[%.1f s]\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());

  const auto fault = [&](const char* name, const char* cell, Build build, const Files& changes, const auto& judge) {
    gpu::Pass pass = pass_of(build, changes);
    const Judged judged = judge(&pass);
    Report(!judged.passed, std::format("fault \"{}\" caught by {}: {}", name, cell, judged.text));
  };
  const auto a_first = [&](gpu::Pass* pass) { return first(pass, &plate); };
  const auto a_ray = [&](gpu::Pass* pass) { return rays(pass, MISTY_LEVEL); };
  const auto a_later = [&](gpu::Pass* pass) { return later(pass, 2, HALF, 1.5, dark_cube.Get()); };
  // One term of the curve's answer wrong, in the path's own text: the file of the curve is the add-on's too (tw_battle_fog plants there).
  const std::pair<std::string, std::string> no_own = {"    fog.light = way.rgb;\n", "    fog.light = 0.f;\n"};
  const std::pair<std::string, std::string> no_dimming = {"    fog.left = way.www;\n", "    fog.left = 1.f;\n"};
  fault("the haze's own light left out", "first", Build::ONE, {{"rt_path.hlsli", {no_own}}}, a_first);
  fault("the haze's own light left out", "later", Build::GENERAL, {{"rt_path.hlsli", {no_own}}}, a_later);
  fault("the haze's own light left out", "furnace", Build::PROBE, {{"rt_path.hlsli", {no_own}}}, [&](gpu::Pass* pass) { return furnace(pass, 3); });
  fault("the dimming left out", "first", Build::GENERAL, {{"rt_path.hlsli", {no_dimming}}}, a_first);
  fault("the dimming left out", "later", Build::READER, {{"rt_path.hlsli", {no_dimming}}}, a_later);
  fault("the dimming left out", "furnace", Build::PROBE, {{"rt_path.hlsli", {no_dimming}}}, [&](gpu::Pass* pass) { return furnace(pass, 3); });
  fault("the first part as if nobody saw its start", "first", Build::ONE, {{"rt_path.hlsli", {{"const FogOnWay fog = FogBetween(start, hit, true);", "const FogOnWay fog = FogBetween(start, hit, false);"}}}}, a_first);
  fault("heights from the eye", "eye", Build::ONE,
        {{"rt_path.hlsli",
          {{"const float3 from = GlobalPlace(start);", "const float3 from = start;"}, {"seen ? GlobalPlace(Camera()) : from, from,", "seen ? Camera() : from, from,"}, {"GlobalPlace(hit), fog_sky, alpha_sampler);", "hit, fog_sky, alpha_sampler);"}}}},
        [&](gpu::Pass* pass) { return first(pass, &plate_eye); });
  fault("the one ray's haze left out where its surface is read again", "first", Build::UNIFIED,
        {{"rt_path.hlsli", {{"if (ray_distance < 1e29f) arriving = ThroughFog(arriving, position.xyz, position.xyz + ray_direction * ray_distance);", ""}}}}, a_first);
  fault("the haze of what the first ray met left out", "first", Build::ONE,
        {{"rt_path.hlsli", {{"ThroughFog(sample_light, smoke_start, smoke_start + direction * first_distance)", "sample_light"}}}}, a_first);
  fault("the later parts' own light dimmed by their own haze", "later", Build::GENERAL,
        {{"rt_path.hlsli", {{"      radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);\n      throughput *= fog.left;\n", "      throughput *= fog.left;\n      radiance += throughput * fog.light;\n"}}}}, a_later);
  fault("SHaRC's reader without the later parts", "later", Build::READER,
        {{"rt_sharc_path.hlsli", {{"      radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);\n      throughput *= fog.left;\n", ""}}}}, a_later);
  fault("the haze's colour without its blend toward the sky's", "sky", Build::ONE,
        {{"rt_path.hlsli", {{"sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], battle, seen ?", "sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], float4(battle.x, 0.f, battle.zw), seen ?"}}}},
        [&](gpu::Pass* pass) { return later(pass, 0, HALF_SKY, 2.5, bright_cube.Get()); });
  fault("the mark not asked", "none", Build::ONE, {{"rt_path.hlsli", {{"&& battle.w == BATTLE_FOG_MARK) {", ") {"}}}}, [&](gpu::Pass* pass) { return none(pass, &plate); });
  fault("the row not asked", "none, row off", Build::ONE, {{"rt_path.hlsli", {{"  if ((path_flags & PATH_REFLECT_FOG) == 0u) return fog;\n", ""}}}}, [&](gpu::Pass* pass) { return row_off(pass, &plate); });
  fault("the Rays step's own light only from what the picture shows", "rays", Build::RAYS,
        {{"rt_bounce.cs_6_5.hlsl", {{"      arriving += way.rgb;\n", ""}, {"uint2(bounce_width, bounce_height) - 1u)] * left;", "uint2(bounce_width, bounce_height) - 1u)] * left + (3.f * (1.f - left));"}}}}, a_ray);  // MISTY's colour
  fault("the Rays step's hits undimmed", "rays", Build::RAYS, {{"rt_bounce.cs_6_5.hlsl", {{"uint2(bounce_width, bounce_height) - 1u)] * left;", "uint2(bounce_width, bounce_height) - 1u)];"}}}}, a_ray);
  fault("the Rays step without its flag", "none, row off", Build::RAYS, {{"rt_bounce.cs_6_5.hlsl", {{"(path_flags & PATH_REFLECT_FOG) != 0u && ", ""}}}}, [&](gpu::Pass* pass) { return row_off(pass, &hall); });
  std::printf("%d failure(s), %.1f s\n", failures, std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());
  return (failures == 0) ? 0 : 1;
}
