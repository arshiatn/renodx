/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun and the sky a path of the Light Bounce meets (rt_path.hlsli, rt_sharc_path.hlsli): the shipped pass (rt_path.cs_6_5.hlsl, one
// ray a texel) on small scenes of known light, in its builds with the light grid's torches ("grid"), with NEE-AT's ("lists") and with
// SHaRC's reader over an empty cache ("reader").
// s. The sun's size (R-2764): a plate of 0.1 m under the sun, 5 m below the straight edge of a half plane, 0.22 m on the dark side of the
//    hard shadow's line, gets 0.194 of a sun of 5 degrees (tests.cpp of tw_sharc_update, part 9, has the sum).
// a to f. RTXPT's firefly filter (R-2780), T its threshold, K RTXPT's part of it for a path (PathTracerHelpers.hlsli:181-196, its quick
//    functions as they are):
//    a. an even sky of light 1: every texel min(1, T x K), and the means over a matt surface's rays;
//    b. a coloured sky: cut by the mean of its channels, its colour kept;
//    c. two bounces under a card: the light goes with T; 2: past a wall both rays' K count;
//    d. T 0: the bytes of a build without the filter;
//    e. the sun on what a path meets, and a torch beside it: each cut alone;
//    f. a surface the screen shows: the sun by the screen's traced visibility. By hand 1581 +- 32 paths a frame meet one, so four frames.
// g. The filter on what a rough reflection's ray takes whole from the screen (rt_path.hlsli SeenLightKept), in the
//    reflections' whole form: a floor and a wall of roughness 0.88, both on the screen with one light. Every texel min(1, T x K), K by its
//    own ray (a second build stores its direction) with NVIDIA's density of the bounded cap, and the light's colour kept. A mirror, a request
//    without the game's environment and a build with CONTROL_REFLECT_NO_FIREFLY keep every byte; T 0 too. A player's build has it. The two routes of a request without the game's finished light
//    (the prepared light, with the ambient put back or not) as well. The path's rays after the first go nowhere in these cells: a surface off
//    the screen would hand on a second surface's light, cut at both rays' parts. That one has a cell of its own, by its bounds. The same for
//    the game's sky, an even cube, where the floor has no wall: cut in every build, a player's too, and whole in a mirror. No fog in it. Then,
//    printed alone: what is left of a sunlit white wall, by the DLSS mode, with the exposure the wall itself brings.
// h. Cloth and sails the screen shows, by the guides' mark, as what a path meets (R-2749; ours: NVIDIA's rooms hold no screen's light): paths off the
//    ground meet the wall with the sun behind it, THIN_TRANSMITTANCE of what the same wall sends with the sun as far in front; paths off the wall
//    meet the ground with the sun in front, the rest of the ground's. Every texel within 0.1 %, bar and faults before the first run.
// Each planted fault must fail the cell named.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <SHaRC include> <RTXPT Shaders> <scratch folder>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "../tw_ray_scene.hpp"
#include "../tw_rt_neeat/gpu.hpp"

using gpu::ComPtr;
using namespace tw_ray_scene;

namespace {

constexpr uint32_t SIZE = 256;  // the picture's, square; a path a pixel
constexpr uint32_t TEXELS = SIZE * SIZE;
constexpr uint32_t SHARC_ENTRIES = 1u << 22u;  // rt_sharc.hlsli's
// rt_path.hlsli's.
constexpr uint32_t PATH_TRACING = 1;
constexpr uint32_t PATH_REFLECTIONS = 2;
constexpr uint32_t PATH_GUIDES = 64;
constexpr uint32_t PATH_SUN_TRACED = 128;
constexpr uint32_t PATH_LIGHT = 256;
constexpr uint32_t PATH_REFLECT_WHOLE = 2048;
constexpr uint32_t PATH_LOCAL_LIGHTS = 8192;
constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536;
constexpr uint32_t PATH_AMBIENT = 262144;
constexpr uint32_t PATH_KEEP_LIGHT = 524288;
constexpr uint32_t PATH_SUN_LIGHT = 2097152;
constexpr uint32_t PATH_LIGHT_FINAL = 67108864;
constexpr uint32_t PATH_NRD = 268435456;
constexpr uint32_t PATH_SQUARED_LOBE = 536870912;
constexpr float THIN_TRANSMITTANCE = 0.35f;  // rt_scene.hlsli
constexpr float GUIDE_SHEET = 64.f;          // material_id.hlsli
constexpr uint32_t OPEN_SKY = PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_NRD;
constexpr uint32_t ON_SCREEN = PATH_TRACING | PATH_GUIDES | PATH_SUN_TRACED | PATH_LIGHT | PATH_KEEP_LIGHT | PATH_SUN_LIGHT;
constexpr uint32_t SHARE_REFLECTION = PATH_REFLECTIONS | PATH_GUIDES | PATH_LIGHT | PATH_LIGHT_FINAL | PATH_REFLECT_WHOLE | PATH_SQUARED_LOBE;
constexpr uint32_t REFLECTION = SHARE_REFLECTION | PATH_REFLECT_ENVIRONMENT;
constexpr uint32_t PREPARED_REFLECTION = REFLECTION & ~PATH_LIGHT_FINAL;
constexpr uint32_t AMBIENT_REFLECTION = PREPARED_REFLECTION | PATH_KEEP_LIGHT;  // the hall's ambient is 0
constexpr uint32_t LOBE_WEIGHTS = 64;  // the side of the lobe's table of mean weights

// The passes the cells ask for, in their order. The driver makes one's program in about 10 s on one core, so Walk goes through the cells first
// without a pass or a picture, only to write them down, then main makes them side by side, then Walk goes again.
struct Builds {
  struct Asked {
    std::string file;
    std::vector<std::string> flags;
    gpu::Pass pass = {};
  };
  std::vector<Asked> asked;
  size_t next = 0;
};

int failures = 0;
bool judging = false;  // Walk's second time
void Report(bool passed, const std::string& what) {
  if (!judging) return;
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
}

using Texel = std::array<float, 4>;

struct Quad {
  Vector corner;
  Vector along;
  Vector across;
  Vector normal;  // on the side that is seen
};
std::vector<Triangle> TrianglesOf(const std::vector<Quad>& quads) {
  std::vector<Triangle> triangles;
  const auto plus = [](const Vector& a, const Vector& b) { return Vector{a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
  for (const Quad& quad : quads) {
    const Vector far_corner = plus(plus(quad.corner, quad.along), quad.across);
    triangles.push_back({quad.corner, plus(quad.corner, quad.along), far_corner});
    triangles.push_back({quad.corner, far_corner, plus(quad.corner, quad.across)});
  }
  return triangles;
}

struct Eye {
  Vector place;
  Vector ahead;
  Vector up;
  float lens;  // the picture's half width at 1 m
};

struct Light {
  Vector sky = {};
  float sun = 0.f;
  Vector to_sun = {0.f, 1.f, 0.f};
  Vector cube = {};  // the game's sky for the reflections, the same all round
};

struct Settings {
  uint32_t flags = OPEN_SKY;
  uint32_t bounces = 0;
  float threshold = 0.f;
  float sun_cone = 0.f;
  float visibility = 1.f;  // the screen's of the sun
  uint32_t frame = 1;
  float roughness = 0.f;   // of all the screen shows
  Vector seen_light = {};  // the light buffer's, everywhere
  float next_range = 100.f;  // how far a path's rays go after the first
};

struct Picture {
  std::vector<Texel> light;
  std::vector<Texel> direction;  // PATH_NRD: each texel's first ray
};

// A scene for the rays and the surfaces the camera shows (positions, normals; `shown` need not be in the rays' scene).
class Stage {
 public:
  // `mark`: the guides' fourth channel on every surface shown.
  Stage(gpu::Device* gpu, const std::vector<Quad>& quads, const std::vector<Quad>& shown, const Eye& eye, const Light& light, float mark = 0.f)
      : eye_place(eye.place), gpu_(gpu), scene_(BuildScene(gpu, TrianglesOf(quads))) {
    const Vector right = Cross(eye.up, eye.ahead);
    for (size_t axis = 0; axis < 3; ++axis) {
      view_[0][axis] = right[axis] / eye.lens;
      view_[1][axis] = eye.up[axis] / eye.lens;
      view_[3][axis] = eye.ahead[axis];
    }
    for (Texel& row : view_) row[3] = -Dot({row[0], row[1], row[2]}, eye.place);
    view_[2][3] = 0.1f;
    places.resize(TEXELS);
    normals.resize(TEXELS);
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
        normals[index] = {quad.normal[0], quad.normal[1], quad.normal[2], mark};
      }
    }
    std::array<Texel, 16> sun = {};
    sun[0] = {light.to_sun[0], light.to_sun[1], light.to_sun[2], (light.sun > 0.f) ? 1.f : 0.f};
    sun[1] = {eye.place[0], eye.place[1], eye.place[2], 1.f};
    sun[2][3] = 1.f;  // SUN_LIGHT_TEXEL: the game gave its sun's light
    const std::array<Texel, 5> kept = {{{light.sky[0], light.sky[1], light.sky[2], 1.f}, {light.sun, light.sun, light.sun, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
    const auto texture = [&](const char* name, uint32_t width, uint32_t height, const void* data, DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT) {
      textures_[name] = gpu->Texture(width, height, format);
      if (data != nullptr) gpu->WriteTexture(textures_[name].Get(), data, sizeof(Texel));
      views_[name] = {.resource = textures_[name].Get(), .format = format};
      gpu->Finish();
    };
    texture("positions", SIZE, SIZE, places.data());
    texture("guide_normals", SIZE, SIZE, normals.data());
    texture("guide_albedo", SIZE, SIZE, std::vector<Texel>(TEXELS, {0.5f, 0.5f, 0.5f, 1.f}).data());
    texture("sun", 16, 1, sun.data());
    texture("bounce", SIZE, SIZE, nullptr);
    texture("nrd_direction", SIZE, SIZE, nullptr);
    texture("nrd_hit_distance", SIZE, SIZE, nullptr, DXGI_FORMAT_R32_FLOAT);
    texture("traced_visibility", SIZE, SIZE, nullptr, DXGI_FORMAT_R16_UNORM);
    texture("guide_roughness", SIZE, SIZE, nullptr, DXGI_FORMAT_R32_FLOAT);
    texture("light", SIZE, SIZE, nullptr);
    texture("reflection", SIZE, SIZE, nullptr);
    if (light.cube != Vector{}) {
      texture("cube_texel", 1, 1, std::array{Texel{light.cube[0], light.cube[1], light.cube[2], 0.f}}.data());  // a 0: no clouds known, no fog
      textures_["environment"] = gpu->Texture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 6);
      const D3D12_TEXTURE_COPY_LOCATION texel = {.pResource = textures_["cube_texel"].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
      for (UINT side = 0; side < 6; ++side) {
        const D3D12_TEXTURE_COPY_LOCATION face = {.pResource = textures_["environment"].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = side};
        gpu->list->CopyTextureRegion(&face, 0, 0, 0, &texel, nullptr);
      }
      gpu->Finish();
      views_["environment"] = {.resource = textures_["environment"].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    }
    // A mirror's two numbers, as rt_lobe_weight.py stores them (0.96 x 65535: nothing beside Schlick's own rise).
    texture("reflect_lobe_weight", LOBE_WEIGHTS, LOBE_WEIGHTS, nullptr, DXGI_FORMAT_R16G16_UNORM);
    gpu->WriteTexture(textures_["reflect_lobe_weight"].Get(), std::vector<std::array<uint16_t, 2>>(size_t{LOBE_WEIGHTS} * LOBE_WEIGHTS, {65535, 62914}).data(), 4);
    gpu->Finish();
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
  Picture Run(gpu::Pass* pass, const Settings& settings, const gpu::Views& cache) {
    const std::vector<uint16_t> visibility(TEXELS, static_cast<uint16_t>(std::lround(settings.visibility * 65535.f)));
    gpu_->WriteTexture(textures_["traced_visibility"].Get(), visibility.data(), 2);
    gpu_->WriteTexture(textures_["guide_roughness"].Get(), std::vector<float>(TEXELS, settings.roughness).data(), 4);
    gpu_->WriteTexture(textures_["light"].Get(), std::vector<Texel>(TEXELS, {settings.seen_light[0], settings.seen_light[1], settings.seen_light[2], 1.f}).data(), sizeof(Texel));
    gpu_->Execute();
    gpu::Views views = views_;
    views.insert(cache.begin(), cache.end());
    gpu_->Bind(pass, views, scene_.tlas->GetGPUVirtualAddress());
    const auto set = [&](const char* buffer, const char* name, const auto& value) { gpu::Device::Set(pass, buffer, name, value); };
    set("Settings", "frame", settings.frame);
    set("Settings", "width", SIZE);
    set("Settings", "height", SIZE);
    set("Settings", "sun_cone", settings.sun_cone);
    set("Paths", "view_projection", view_);
    set("Paths", "bounce_width", SIZE);
    set("Paths", "bounce_height", SIZE);
    set("Paths", "bounce_scale", 1u);
    set("Paths", "path_flags", settings.flags);
    set("Paths", "path_bounces", settings.bounces);
    set("Paths", "path_samples", 1u);
    set("Paths", "bounce_range", settings.next_range);
    set("Paths", "sky_range", 100.f);
    set("Paths", "sharc_scene_scale", 50.f);
    set("Paths", "sharc_frames", 100u);
    set("Paths", "sharc_stale_frames", 64u);
    set("Paths", "sharc_radiance_scale", 1000.f);
    set("Paths", "neeat_firefly_threshold", settings.threshold);
    set("Paths", "neeat_firefly_training", 0.01f);  // the cache's paths' alone
    set("Lights", "lights", Texel{1.f, 1.5f, 0.f, 6.f});
    set("Lights", "light_colours", Texel{1.f, 1.f, 1.f, 0.f});
    set("Lights", "light_count", 1u);
    gpu_->Dispatch(pass, SIZE / 8, SIZE / 8, 1);
    gpu_->Execute();
    if ((settings.flags & PATH_REFLECTIONS) != 0) return {.light = gpu_->ReadTexture<Texel>(textures_["reflection"].Get())};
    return {.light = gpu_->ReadTexture<Texel>(textures_["bounce"].Get()), .direction = gpu_->ReadTexture<Texel>(textures_["nrd_direction"].Get())};
  }

  std::vector<Texel> places;   // w: from the eye
  std::vector<Texel> normals;  // 0: nothing is shown
  Vector eye_place;

 private:
  gpu::Device* gpu_;
  Scene scene_;
  std::array<Texel, 4> view_ = {};  // clip = (dot(place, view_[0]), ...)
  std::map<std::string, ComPtr<ID3D12Resource>> textures_;
  ComPtr<ID3D12Resource> kept_;
  ComPtr<ID3D12Resource> records_;
  gpu::Views views_;
};

double Average(const Texel& light) { return (double{light[0]} + light[1] + light[2]) / 3.0; }
double Mean(const std::vector<Texel>& light) {
  double sum = 0.0;
  for (const Texel& texel : light) sum += Average(texel);
  return sum / static_cast<double>(light.size());
}

// RTXPT's part of the threshold after one scatter with `density` a unit of solid angle [NV: PathTracerHelpers.hlsli:181-196; Utils.hlsli
// FastSqrt, FastACos: its root of 1 is 0.989].
double KeptPartOf(double density) {
  const auto quick_root = [](double value) { return double{std::bit_cast<float>(0x1FBD1DF5u + (std::bit_cast<uint32_t>(static_cast<float>(value)) >> 1))}; };
  const double turn = (density > 0.0) ? std::max(-1.0, 1.0 - (1.0 / density / (2.0 * std::numbers::pi))) : -1.0;
  const double near_angle = (1.570796 - (0.156583 * std::abs(turn))) * quick_root(1.0 - std::abs(turn));
  const double angle = 2.0 * ((turn >= 0.0) ? near_angle : (3.141593 - near_angle));
  return 32.0 / (32.0 + (angle * angle)) * quick_root(1.0);
}
// The same off a matt surface at `cosine`.
double KeptPart(double cosine) { return KeptPartOf(cosine / std::numbers::pi); }

// The density of a ray `ray` that a surface of `normal` and `roughness` mirrors toward `view` (unit vectors), drawn from the bounded cap of
// the visible normals [NV: RTXPT Microfacet.hlsli:105-150; Eto and Tokuyoshi 2023, Bounded VNDF Sampling, Listing 2].
double BoundedDensity(const Vector& normal, const Vector& view, const Vector& ray, double roughness) {
  const double alpha2 = std::pow(roughness, 4.0);
  const Vector half = Sized({view[0] + ray[0], view[1] + ray[1], view[2] + ray[2]}, 1.f);
  const double cosine = Dot(normal, half);
  const double facing = Dot(normal, view);
  const double beside = 1.0 - (facing * facing);
  const double wide = 1.0 + std::sqrt(beside);
  const double bound = (1.0 - alpha2) * wide * wide / ((wide * wide) + (alpha2 * facing * facing));
  const double spread = (cosine * cosine * (alpha2 - 1.0)) + 1.0;
  return alpha2 / (std::numbers::pi * spread * spread) / (2.0 * ((bound * facing) + std::sqrt((alpha2 * beside) + (facing * facing))));
}

struct Judged {
  bool passed;
  std::string text;
};

// Every texel with light in `over`: `light` over it against `known`, the worst and how many.
Judged Ratio(const Picture& light, const Picture& over, double known, double bar, const std::vector<bool>* only = nullptr) {
  double worst = 0.0;
  size_t judged = 0;
  for (size_t index = 0; index < over.light.size(); ++index) {
    if (!(Average(over.light[index]) > 0.0) || (only != nullptr && !(*only)[index])) continue;
    ++judged;
    worst = std::max(worst, std::abs((Average(light.light[index]) / Average(over.light[index]) / known) - 1.0));
  }
  return {.passed = judged >= 5000 && worst <= bar, .text = std::format("{} texels, the worst {:.4f} % off {}", judged, 100 * worst, known)};
}

// Every cell and planted fault. `argv`: main's.
void Walk(char** argv, gpu::Device* device, Builds* builds) {
  gpu::Device& gpu = *device;
  const std::string helper = std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper";
  Variants variants(helper, argv[6]);

  // build.ps1's rt_path_one_nrd, its _neeat twin and rt_path_sharc_one_nrd; `reservoir`: the _gi_nrd ones, whose texels are ReSTIR GI's.
  enum class Build { GRID, LISTS, READER };
  const std::map<Build, const char*> names = {{Build::GRID, "grid"}, {Build::LISTS, "lists"}, {Build::READER, "reader"}};
  const auto compiled = [&](Build build, const std::vector<std::string>& defines, Files changes) {
    if (judging) return std::move(builds->asked[builds->next++].pass);
    std::vector<std::string> flags = {"-I", helper, "-I", argv[3], "-I", argv[5], "-D", "PATH_REGIR", "-D", "PATH_FIREFLY", "-D", "TARGET_D3D12"};
    for (const std::string& define : defines) flags.insert(flags.end(), {"-D", define});
    if (build == Build::LISTS) flags.insert(flags.end(), {"-D", "PATH_NEEAT"});
    if (build == Build::READER) flags.insert(flags.end(), {"-T", "cs_6_6", "-I", argv[4], "-D", "SHARC", "-D", "SHARC_QUERY=1"});
    // The files on the way to a changed one are in its folder too: each include is looked for beside its file first.
    for (const char* file : {"rt_path.cs_6_5.hlsl", "rt_path.hlsli"}) changes[file];
    builds->asked.push_back({.file = variants.Copy(changes) + "\\rt_path.cs_6_5.hlsl", .flags = flags});
    return gpu::Pass{};
  };
  const auto pass_of = [&](Build build, bool reservoir = false, const Files& changes = {}) {
    std::vector<std::string> defines = {"NRD_HIT_CLAMP", "PATH_ONE_SAMPLE"};
    if (reservoir) defines.emplace_back("GI_RTXDI");
    return compiled(build, defines, changes);
  };
  // build.ps1's rt_reflect_one_whole and rt_reflect_one_whole_sharc; `seen`: with the filter on the screen's whole light.
  const auto reflection_of = [&](Build build, bool seen, const Files& changes = {}) {
    std::vector<std::string> defines = {"REFLECT_ONE_SAMPLE", "REFLECT", "REFLECT_WHOLE_FORM"};
    if (!seen) defines.emplace_back("CONTROL_REFLECT_NO_FIREFLY");
    return compiled(build, defines, changes);
  };
  const std::array<ComPtr<ID3D12Resource>, 3> cache = {gpu.Buffer(uint64_t{SHARC_ENTRIES} * 8), gpu.Buffer(uint64_t{SHARC_ENTRIES} * 16), gpu.Buffer(uint64_t{SHARC_ENTRIES} * 16)};
  const gpu::Views empty_cache = {{"sharc_keys", {.resource = cache[0].Get(), .elements = SHARC_ENTRIES, .stride = 8}},
                                  {"sharc_accumulated", {.resource = cache[1].Get(), .elements = SHARC_ENTRIES, .stride = 16}},
                                  {"sharc_resolved", {.resource = cache[2].Get(), .elements = SHARC_ENTRIES, .stride = 16}}};
  const auto run = [&](Stage* stage, gpu::Pass* pass, const Settings& settings) {
    if (!judging) return Picture{.light = std::vector<Texel>(TEXELS), .direction = std::vector<Texel>(TEXELS)};
    return stage->Run(pass, settings, empty_cache);
  };

  // The stages. The camera looks straight down on 0.2 x 0.2 m of ground but for `plate` (up at a face over it) and `street`.
  const Eye down = {.place = {0.f, 1.f, 0.f}, .ahead = {0.f, -1.f, 0.f}, .up = {0.f, 0.f, 1.f}, .lens = 0.1f};
  const Quad patch = {.corner = {-0.1f, 0.f, -0.1f}, .along = {0.2f, 0.f, 0.f}, .across = {0.f, 0.f, 0.2f}, .normal = {0.f, 1.f, 0.f}};
  const Quad ground = {.corner = {-20.f, 0.f, -20.f}, .along = {40.f, 0.f, 0.f}, .across = {0.f, 0.f, 40.f}, .normal = {0.f, 1.f, 0.f}};
  const Quad card = {.corner = {-2.f, 2.f, -2.f}, .along = {4.f, 0.f, 0.f}, .across = {0.f, 0.f, 4.f}, .normal = {0.f, -1.f, 0.f}};
  const Quad wall = {.corner = {2.f, 0.f, -2.f}, .along = {0.f, 4.f, 0.f}, .across = {0.f, 0.f, 4.f}, .normal = {-1.f, 0.f, 0.f}};
  const Light white = {.sky = {1.f, 1.f, 1.f}};
  Stage open(&gpu, {ground}, {patch}, down, white);
  Stage open_blue(&gpu, {ground}, {patch}, down, {.sky = {0.2f, 0.4f, 2.4f}});
  Stage under_card(&gpu, {ground, card}, {patch}, down, white);
  Stage beside_wall(&gpu, {patch, wall}, {patch}, down, white);
  // The sun on the wall (0.6 of it) and on the ground (0.8): 3 and 4 of light sent back, over every threshold here; and 0.3 and 0.4, under
  // the least that a threshold of 1 leaves (0.44).
  const Vector on_wall = {-0.6f, 0.8f, 0.f};
  Stage sunny(&gpu, {ground, card, wall}, {patch}, down, {.sun = 10.f, .to_sun = on_wall});
  Stage dim_sun(&gpu, {ground, wall}, {patch}, down, {.sun = 1.f, .to_sun = on_wall});
  const std::vector<Quad> corner = {{.corner = {-3.f, 0.f, -3.f}, .along = {6.f, 0.f, 0.f}, .across = {0.f, 0.f, 6.f}, .normal = {0.f, 1.f, 0.f}},
                                    {.corner = {-3.f, 0.f, 3.f}, .along = {6.f, 0.f, 0.f}, .across = {0.f, 4.f, 0.f}, .normal = {0.f, 0.f, -1.f}}};
  const Eye down_the_street = {.place = {0.f, 3.f, -7.f}, .ahead = Sized({0.f, -0.2f, 1.f}, 1.f), .up = Sized({0.f, 1.f, 0.2f}, 1.f), .lens = 1.f};
  Stage street(&gpu, corner, corner, down_the_street, {.sun = 10.f, .to_sun = {0.f, 0.6f, -0.8f}});
  Stage street_of_cloth(&gpu, corner, corner, down_the_street, {.sun = 10.f, .to_sun = {0.f, 0.6f, 0.8f}}, GUIDE_SHEET);
  const Quad plate = {.corner = {-0.05f, 0.f, -0.05f}, .along = {0.1f, 0.f, 0.f}, .across = {0.f, 0.f, 0.1f}, .normal = {0.f, 1.f, 0.f}};
  const Quad half_plane = {.corner = {-20.f, 5.f, -20.f}, .along = {20.22f, 0.f, 0.f}, .across = {0.f, 0.f, 40.f}, .normal = {0.f, -1.f, 0.f}};
  const Quad face = {.corner = {-0.05f, 0.08f, -0.05f}, .along = {0.1f, 0.f, 0.f}, .across = {0.f, 0.f, 0.1f}, .normal = {0.f, -1.f, 0.f}};
  const Eye up = {.place = {0.f, -1.f, 0.f}, .ahead = {0.f, 1.f, 0.f}, .up = {0.f, 0.f, 1.f}, .lens = 0.02f};
  Stage plate_open(&gpu, {plate}, {face}, up, {.sun = 1.f});
  Stage plate_shaded(&gpu, {plate, half_plane}, {face}, up, {.sun = 1.f});
  const std::vector<Quad> hall_sides = {{.corner = {-9.f, 0.f, -9.f}, .along = {18.f, 0.f, 0.f}, .across = {0.f, 0.f, 12.f}, .normal = {0.f, 1.f, 0.f}},
                                        {.corner = {-9.f, 0.f, 3.f}, .along = {18.f, 0.f, 0.f}, .across = {0.f, 9.f, 0.f}, .normal = {0.f, 0.f, -1.f}}};
  const Eye into_hall = {.place = {0.f, 3.f, -7.f}, .ahead = {0.f, 0.f, 1.f}, .up = {0.f, 1.f, 0.f}, .lens = 1.f};
  Stage hall(&gpu, hall_sides, hall_sides, into_hall, {});
  Stage open_floor(&gpu, {hall_sides[0]}, {hall_sides[0]}, into_hall, {.cube = {0.2f, 0.4f, 2.4f}});  // `seen_light`'s of the cells

  // The cells, each true on the shipped text.
  const float cone = std::tan(5.f * std::numbers::pi_v<float> / 180.f);
  const auto disk = [&](gpu::Pass* pass, float size) {
    const Settings settings = {.sun_cone = size};
    const Picture in_the_open = run(&plate_open, pass, settings);
    const auto draws = std::ranges::count_if(in_the_open.light, [](const Texel& texel) { return texel[0] > 0.f; });
    const double share = Mean(run(&plate_shaded, pass, settings).light) / std::max(Mean(in_the_open.light), 1e-9);
    return Judged{.passed = draws >= 3600 && std::abs(share - 0.194) <= 0.02, .text = std::format("the plate gets {:.4f} of the sun, known 0.194 ({} draws)", share, draws)};
  };
  const auto disk_open = [&](gpu::Pass* pass) {
    const double off = (Mean(run(&plate_open, pass, {.sun_cone = cone}).light) / Mean(run(&plate_open, pass, {}).light)) - 1.0;
    return Judged{.passed = std::abs(off) <= 0.005, .text = std::format("in the open the sun of 5 degrees against one of size 0 {:+.2f} %, by hand -0.19 %", 100 * off)};
  };
  const auto even_sky = [&](gpu::Pass* pass, Stage* stage) {
    Judged judged = {.passed = true, .text = "the sky kept, known"};
    const Vector sky = (stage == &open) ? white.sky : Vector{0.2f, 0.4f, 2.4f};
    double worst = 0.0;
    double worst_colour = 0.0;
    for (const auto& [threshold, known] : {std::pair{1.2f, 0.9230}, {1.0f, 0.7746}, {0.8f, 0.6197}, {0.6f, 0.4648}, {0.4f, 0.3098}}) {
      const Picture picture = run(stage, pass, {.threshold = threshold});
      const double mean = Mean(picture.light);
      judged.passed = judged.passed && std::abs((mean / known) - 1.0) <= 0.003;
      judged.text += std::format(" {:.4f} {:.4f},", mean, known);
      for (size_t index = 0; index < TEXELS; ++index) {
        const double light = Average(picture.light[index]);
        worst = std::max(worst, std::abs((light / std::min(1.0, threshold * KeptPart(picture.direction[index][1]))) - 1.0));
        for (size_t channel = 0; channel < 3; ++channel) worst_colour = std::max(worst_colour, std::abs((picture.light[index][channel] / light / sky[channel]) - 1.0));
      }
    }
    judged.passed = judged.passed && worst <= 0.01 && worst_colour <= 0.002;
    judged.text += std::format(" the worst texel {:.3f} %, its colour {:.4f} %", 100 * worst, 100 * worst_colour);
    return judged;
  };
  const auto twice = [&](gpu::Pass* pass, Stage* stage, Settings settings) {
    settings.threshold = 0.8f;
    const Picture high = run(stage, pass, settings);
    settings.threshold = 0.4f;
    return Ratio(high, run(stage, pass, settings), 2.0, 0.001);
  };
  const auto both_rays = [&](gpu::Pass* pass) {
    double cut = 0.0;
    double whole = 0.0;
    double first_part = 0.0;
    size_t rays = 0;
    for (uint32_t frame = 1; frame <= 2; ++frame) {
      const Picture high = run(&beside_wall, pass, {.threshold = 0.8f, .frame = frame});
      const Picture all = run(&beside_wall, pass, {.frame = frame});
      for (size_t index = 0; index < TEXELS; ++index) {
        const Texel& ray = high.direction[index];
        const Texel& place = beside_wall.places[index];
        const float way = (2.f - place[0]) / ray[0];
        if (!(ray[0] > 1e-4f) || std::abs((way * ray[1]) - 2.f) > 1.99f || std::abs(place[2] + (way * ray[2])) > 1.99f) continue;
        ++rays;
        cut += Average(high.light[index]);
        whole += Average(all.light[index]);
        first_part += KeptPart(ray[1]);
      }
    }
    const double known = 0.7746 * 0.8 * first_part / static_cast<double>(std::max<size_t>(rays, 1));
    const double share = cut / std::max(whole, 1e-9);
    return Judged{.passed = rays >= 10000 && std::abs((share / known) - 1.0) <= 0.02, .text = std::format("past a wall {:.4f} of the sky, known {:.4f} ({} rays; {:.2f} times it)", share, known, rays, share / known)};
  };
  const auto beside_a_torch = [&](gpu::Pass* pass) {
    const Settings settings = {.flags = OPEN_SKY | PATH_LOCAL_LIGHTS};
    Settings filtered = settings;
    filtered.threshold = 1.f;
    return Ratio(run(&dim_sun, pass, filtered), run(&dim_sun, pass, settings), 1.0, 1e-4);
  };
  // The texels whose rays the screen answers: dark once its sun does not reach there.
  const auto by_the_screen = [&](gpu::Pass* pass, float visibility) {
    const auto four_frames = [&](float threshold, float lit) {
      Picture frames;
      for (uint32_t frame = 1; frame <= 4; ++frame) {
        const Picture one = run(&street, pass, {.flags = ON_SCREEN, .threshold = threshold, .visibility = lit, .frame = frame});
        frames.light.insert(frames.light.end(), one.light.begin(), one.light.end());
      }
      return frames;
    };
    const Picture dark = four_frames(0.4f, 0.f);
    std::vector<bool> on_screen(dark.light.size());
    for (size_t index = 0; index < on_screen.size(); ++index) on_screen[index] = Average(dark.light[index]) == 0.0;
    const Picture low = four_frames(0.4f, 1.f);
    if (visibility == 1.f) return Ratio(four_frames(0.8f, 1.f), low, 2.0, 0.001, &on_screen);
    return Ratio(four_frames(0.4f, visibility), low, visibility, 0.001, &on_screen);
  };

  // The light a rough hall's rays take from the screen. `ways`: the same rays, each with its direction in its light's place.
  constexpr float HALL_ROUGHNESS = 0.88f;
  constexpr float SHARE_ROUGHNESS = 0.7f;  // without the environment no ray leaves past ROUGH_LIMIT
  const std::string ray = "PathRadiance(origin, direction, 1.0e4f, ray_begin, 1.f, id, 16u + sample, false, SHORT_GO_ON(false) first_distance, first_normal)";
  const Files ray_ways = {{"rt_path.hlsli", {{"const float3 sample_light = " + ray + ";", "const float3 sample_light = any(" + ray + " > 0.f) ? direction * 0.5f + 0.5f : 0.f;"}}}};
  const Files sky_ways = {{"rt_path.hlsli", {{"float3 environment_light = SkyThroughFog(origin, direction, true);", "float3 environment_light = direction * 0.5f + 0.5f;"}}}};
  const auto rough_reflection = [&](gpu::Pass* pass, gpu::Pass* ways, Stage* stage, uint32_t flags = REFLECTION) {
    Settings settings = {.flags = flags, .roughness = HALL_ROUGHNESS, .seen_light = {0.2f, 0.4f, 2.4f}, .next_range = 0.01f};
    const Picture whole = run(stage, pass, settings);
    const Picture turned = run(stage, ways, settings);
    Judged judged = {.passed = true, .text = "the light kept, known"};
    double worst = 0.0;
    double worst_colour = 0.0;
    size_t rays = 0;
    for (const float threshold : {1.2f, 0.8f, 0.4f}) {
      settings.threshold = threshold;
      const Picture cut = run(stage, pass, settings);
      double kept = 0.0;
      double known = 0.0;
      rays = 0;
      for (size_t index = 0; index < TEXELS; ++index) {
        const double weight = Average(whole.light[index]);  // the lobe's: the light's mean is 1
        if (!(weight > 0.01)) continue;
        const Texel& place = stage->places[index];
        Vector way = {};
        for (size_t axis = 0; axis < 3; ++axis) way[axis] = static_cast<float>((turned.light[index][axis] / weight * 2.0) - 1.0);
        ++rays;
        const Vector normal = {stage->normals[index][0], stage->normals[index][1], stage->normals[index][2]};
        const Vector view = Sized(Minus(stage->eye_place, {place[0], place[1], place[2]}), 1.f);
        // FastACos jumps by 2 % where it turns over, at a density of 1 / (2 pi), so the part jumps by 1.1 %: a texel within 0.2 % of it, the
        // direction's own precision, may have either side's.
        const double density = BoundedDensity(normal, view, Sized(way, 1.f), HALL_ROUGHNESS);
        const double light = Average(cut.light[index]);
        double share = std::min(1.0, threshold * KeptPartOf(density));
        for (const double beside : {0.998, 1.002}) {
          const double other = std::min(1.0, threshold * KeptPartOf(density * beside));
          if (std::abs((light / weight) - other) < std::abs((light / weight) - share)) share = other;
        }
        kept += light;
        known += share * weight;
        worst = std::max(worst, std::abs((light / weight / share) - 1.0));
        for (size_t channel = 0; channel < 3; ++channel) worst_colour = std::max(worst_colour, std::abs((cut.light[index][channel] / light / settings.seen_light[channel]) - 1.0));
      }
      judged.passed = judged.passed && rays >= 5000 && std::abs((kept / std::max(known, 1e-9)) - 1.0) <= 0.003;
      judged.text += std::format(" {:.4f} {:.4f},", kept / static_cast<double>(std::max<size_t>(rays, 1)), known / static_cast<double>(std::max<size_t>(rays, 1)));
    }
    judged.passed = judged.passed && worst <= 0.01 && worst_colour <= 0.003;
    judged.text += std::format(" {} rays, the worst {:.3f} %, its colour {:.4f} %", rays, 100 * worst, 100 * worst_colour);
    return judged;
  };
  // Where the ray's first surface is off the screen the light is a second one's: both rays' parts count, the second's by a matt surface at an
  // angle nobody stores, so between its least and its most. These texels are dark once the rays after the first go nowhere. About 210 a frame.
  const auto second_surface = [&](gpu::Pass* pass, gpu::Pass* ways) {
    constexpr float THRESHOLD = 0.4f;
    double least = 1e30;
    double most = 0.0;
    size_t judged = 0;
    for (uint32_t frame = 1; frame <= 8; ++frame) {
      Settings settings = {.flags = REFLECTION, .frame = frame, .roughness = HALL_ROUGHNESS, .seen_light = {0.2f, 0.4f, 2.4f}};
      const Picture whole = run(&hall, pass, settings);
      const Picture turned = run(&hall, ways, settings);
      settings.next_range = 0.01f;
      const Picture first = run(&hall, pass, settings);
      settings.next_range = 100.f;
      settings.threshold = THRESHOLD;
      const Picture cut = run(&hall, pass, settings);
      for (size_t index = 0; index < TEXELS; ++index) {
        const double light = Average(whole.light[index]);  // the lobe's weight x the first surface's base colour of 0.5
        if (!(light > 0.01) || Average(first.light[index]) > 0.0) continue;
        ++judged;
        const Texel& place = hall.places[index];
        Vector way = {};
        for (size_t axis = 0; axis < 3; ++axis) way[axis] = static_cast<float>((turned.light[index][axis] / light) - 1.0);
        const Vector normal = {hall.normals[index][0], hall.normals[index][1], hall.normals[index][2]};
        const Vector view = Sized(Minus(hall.eye_place, {place[0], place[1], place[2]}), 1.f);
        const double second_part = Average(cut.light[index]) / light / (THRESHOLD * KeptPartOf(BoundedDensity(normal, view, Sized(way, 1.f), HALL_ROUGHNESS)));
        least = std::min(least, second_part);
        most = std::max(most, second_part);
      }
    }
    const double lower = KeptPart(1e-6);
    const double upper = KeptPart(1.0);
    return Judged{.passed = judged >= 1000 && least >= 0.99 * lower && most <= 1.01 * upper,
                  .text = std::format("the second ray's part from {:.4f} to {:.4f}, by hand within {:.4f} to {:.4f} ({} rays)", least, most, lower, upper, judged)};
  };
  // Every byte at a threshold of 0.4 as `other` has it at 0.
  const auto uncut = [&](gpu::Pass* pass, gpu::Pass* other, Stage* stage, uint32_t flags, float roughness, float threshold = 0.4f) {
    Settings settings = {.flags = flags, .roughness = roughness, .seen_light = {0.2f, 0.4f, 2.4f}, .next_range = 0.01f};
    const Picture whole = run(stage, other, settings);
    settings.threshold = threshold;
    const Picture cut = run(stage, pass, settings);
    size_t lit = 0;
    size_t changed = 0;
    for (size_t index = 0; index < TEXELS; ++index) {
      lit += (Average(whole.light[index]) > 0.0) ? 1 : 0;
      changed += (std::memcmp(&whole.light[index], &cut.light[index], sizeof(Texel)) != 0) ? 1 : 0;
    }
    return Judged{.passed = lit >= 5000 && changed == 0, .text = std::format("{} of {} lit texels changed", changed, lit)};
  };
  const auto cloth_met = [&](gpu::Pass* pass) {
    std::array<size_t, 2> judged = {};  // paths that met the ground, the wall
    std::array<double, 2> worst = {};
    for (uint32_t frame = 1; frame <= 4; ++frame) {
      const Picture dark = run(&street, pass, {.flags = ON_SCREEN, .visibility = 0.f, .frame = frame});
      const Picture solid = run(&street, pass, {.flags = ON_SCREEN, .frame = frame});
      const Picture cloth = run(&street_of_cloth, pass, {.flags = ON_SCREEN, .frame = frame});
      for (size_t index = 0; index < TEXELS; ++index) {
        if (Average(dark.light[index]) != 0.0 || !(Average(solid.light[index]) > 0.0)) continue;
        const size_t wall = (street.places[index][1] < 1e-3f) ? 1 : 0;
        ++judged[wall];
        worst[wall] = std::max(worst[wall], std::abs((Average(cloth.light[index]) / Average(solid.light[index]) / ((wall == 1) ? THIN_TRANSMITTANCE : 1.f - THIN_TRANSMITTANCE)) - 1.0));
      }
    }
    return Judged{.passed = judged[0] >= 1000 && judged[1] >= 1000 && worst[0] <= 0.001 && worst[1] <= 0.001,
                  .text = std::format("{} paths meet the ground, lit from in front, the worst {:.4f} % off 0.65; {} the wall, lit from behind, {:.4f} % off 0.35", judged[0], 100 * worst[0], judged[1], 100 * worst[1])};
  };

  std::map<Build, gpu::Pass> shipped;
  std::map<Build, gpu::Pass> shipped_reservoir;
  for (const auto& [build, name] : names) {
    shipped.emplace(build, pass_of(build));
    shipped_reservoir.emplace(build, pass_of(build, true));
    gpu::Pass* pass = &shipped.at(build);
    const auto report = [&](const char* cell, const Judged& judged) { Report(judged.passed, std::format("{} {}: {}", cell, name, judged.text)); };
    report("s", disk(&shipped_reservoir.at(build), cone));
    report("s", disk_open(&shipped_reservoir.at(build)));
    report("a", even_sky(pass, &open));
    report("b", even_sky(pass, &open_blue));
    report("c", twice(pass, &under_card, {.bounces = 2}));
    report("c2", both_rays(pass));
    report("e", twice(pass, &sunny, {.bounces = 2}));
    if (build != Build::LISTS) report("e, a torch beside the sun", beside_a_torch(pass));  // NEE-AT's need its lists: tw_rt_neeat
    if (build != Build::READER) {  // SHaRC's reader asks its cache, not the screen
      report("f", by_the_screen(pass, 1.f));
      report("f, half the sun", by_the_screen(pass, 0.5f));
      report("h", cloth_met(pass));
    }
  }
  {
    gpu::Pass without = pass_of(Build::GRID, false, {{"rt_neeat.hlsli", {{"return (neeat_firefly == 0.f) ? 1.f : FireflyFilterShort(Average(light), neeat_firefly, path_k);", "return 1.f;"}}}});
    size_t other = 0;
    for (const auto& [stage, settings] : {std::pair<Stage*, Settings>{&under_card, {.bounces = 2}}, {&sunny, {.bounces = 2}}, {&street, {.flags = ON_SCREEN}}}) {
      const Picture ours = run(stage, &shipped.at(Build::GRID), settings);
      const Picture theirs = run(stage, &without, settings);
      for (size_t index = 0; index < TEXELS; ++index) other += (std::memcmp(&ours.light[index], &theirs.light[index], sizeof(Texel)) != 0) ? 1 : 0;
    }
    Report(other == 0, std::format("d: at a threshold of 0 {} texels are other than a build's without the filter", other));
  }
  gpu::Pass without_filter = reflection_of(Build::GRID, false);
  std::map<Build, gpu::Pass> seen;
  std::map<Build, gpu::Pass> ways;
  for (const Build build : {Build::GRID, Build::READER}) {
    seen.emplace(build, reflection_of(build, true));
    ways.emplace(build, reflection_of(build, true, ray_ways));
    gpu::Pass* pass = &seen.at(build);
    const auto report = [&](const char* cell, const Judged& judged) { Report(judged.passed, std::format("{} {}: {}", cell, names.at(build), judged.text)); };
    report("g", rough_reflection(pass, &ways.at(build), &hall));
    report("g, the prepared light", rough_reflection(pass, &ways.at(build), &hall, PREPARED_REFLECTION));
    report("g, the prepared light and the ambient", rough_reflection(pass, &ways.at(build), &hall, AMBIENT_REFLECTION));
    if (build == Build::GRID) report("g, a second surface", second_surface(pass, &ways.at(build)));  // SHaRC's reader asks the screen at the first alone
    report("g, a mirror", uncut(pass, pass, &hall, REFLECTION, 0.f));
    report("g, no environment in the rays", uncut(pass, pass, &hall, SHARE_REFLECTION, SHARE_ROUGHNESS));
  }
  {
    const Judged judged = uncut(&without_filter, &without_filter, &hall, REFLECTION, HALL_ROUGHNESS);
    Report(judged.passed, "g, a build without it: " + judged.text);
    const Judged without = uncut(&seen.at(Build::GRID), &without_filter, &hall, REFLECTION, HALL_ROUGHNESS, 0.f);
    Report(without.passed, "g, a threshold of 0 against a build without it: " + without.text);
  }
  std::map<Build, gpu::Pass> toward_sky;
  for (const auto& [build, name] : names) {
    gpu::Pass pass = reflection_of(build, false);
    toward_sky.emplace(build, reflection_of(build, false, sky_ways));
    const Judged rough = rough_reflection(&pass, &toward_sky.at(build), &open_floor);
    Report(rough.passed, std::format("g, the sky {}: {}", name, rough.text));
    const Judged mirror = uncut(&pass, &pass, &open_floor, REFLECTION, 0.f);
    Report(mirror.passed, std::format("g, the sky in a mirror {}: {}", name, mirror.text));
  }
  // The day sun's 32.3 (its luminance 33.0) on a base colour of 0.8. The wall is on the screen, so the game's white point has it: at least 0.86 x
  // a place as large as a wall there (autoexposure00_0x00016F65: 4.09 of middle grey), up to the weather's absolute white, 10 in the darkest twentieth
  // (1.55).
  for (const auto& [mode, strength] : {std::pair{"DLAA", 1.f}, {"Quality", 0.2f}, {"Balanced", 0.1f}, {"Performance", 0.05f}, {"Ultra Performance", 0.01f}}) {
    constexpr float WALL = 25.8f;
    Settings settings = {.flags = REFLECTION, .roughness = HALL_ROUGHNESS, .seen_light = {WALL, WALL, WALL}, .next_range = 0.01f};
    const double whole = Mean(run(&hall, &seen.at(Build::GRID), settings).light);
    const auto left = [&](float grey) {
      settings.threshold = strength * grey * 1000.f / std::sqrt(0.18f);
      return Mean(run(&hall, &seen.at(Build::GRID), settings).light) / whole;
    };
    if (judging) std::printf("INFO g, %s: of a sunlit white wall in a surface of roughness 0.88 %.3f is left, %.3f in a weather whose white point ends at 10\n", mode, left(4.09f), left(1.55f));
  }
  {
    const Judged judged = disk(&shipped_reservoir.at(Build::GRID), 0.f);
    Report(!judged.passed, "fault \"the paths are given size 0\" caught by s: " + judged.text);
  }
  const auto fault = [&](const char* name, const char* cell, const Files& changes, const auto& judge, Build build = Build::GRID, bool reservoir = false) {
    gpu::Pass pass = pass_of(build, reservoir, changes);
    const Judged judged = judge(&pass);
    Report(!judged.passed, std::format("fault \"{}\" caught by {}: {}", name, cell, judged.text));
  };
  const auto a = [&](gpu::Pass* pass) { return even_sky(pass, &open); };
  const auto s = [&](gpu::Pass* pass) { return disk(pass, cone); };
  const std::string miss = "      path_place.cone = cone;\n#endif\n#if defined(RT_HIT_MATERIALS)";
  fault("a disk twice as wide", "s", {{"rt_sun_point.hlsli", {{"DiskPoint(centre, sun_cone, uv)", "DiskPoint(centre, 2.f * sun_cone, uv)"}}}}, s, Build::GRID, true);
  fault("the ray goes to the sun's middle", "s", {{"rt_path.hlsli", {{"if (!SunReaches(surface, behind, normal, toward_sun)) return 0.f;", "if (!SunReaches(surface, behind, normal, centre.xyz)) return 0.f;"}}}}, s, Build::GRID, true);
  fault("cut by the luminance", "b", {{"rt_neeat.hlsli", {{"FireflyFilterShort(Average(light), neeat_firefly, path_k)", "FireflyFilterShort(NeeatNvidiaLuminance(light), neeat_firefly, path_k)"}}}},
        [&](gpu::Pass* pass) { return even_sky(pass, &open_blue); });
  fault("the ray's part by the exact functions", "a",
        {{"rt_path.hlsli", {{"  cone.firefly_k = ComputeNewScatterFireflyFilterK((lpfloat)cone.firefly_k, density, lobe_share);\n",
                             "  const float exact = 2.f * acos(max(-1.f, 1.f - 1.f / (6.2831853f * density)));\n  cone.firefly_k *= 32.f / (32.f + exact * exact) * sqrt(lobe_share);\n"}}}}, a);
  fault("the sky's share taken after the path's throughput", "c",
        {{"rt_path.hlsli", {{"FireflyShare(SkyLight(direction, shade, mip) * ((vertex > 0u) ? SkyCalibration(leaving_normal) : first_calibration), path_place.cone.firefly_k)", "FireflyShare(sky, path_place.cone.firefly_k)"}}}},
        [&](gpu::Pass* pass) { return twice(pass, &under_card, {.bounces = 2}); });
  fault("one share for the sun and the torch together", "e, a torch beside the sun",
        {{"rt_path.hlsli", {{"float3 emitted = HitSunLight(surface, behind, normal, albedo, transmittance, -1.f, light_seed);", "float3 emitted = SunLit(surface, behind, normal, albedo, transmittance, -1.f, HitSunDisk(light_seed));"},
                            {"  return emitted;\n", "  return emitted * FireflyShare(emitted, ComputeNewScatterFireflyFilterK((lpfloat)path_place.cone.firefly_k, 1e30f, 1.f));\n"}}}}, beside_a_torch);
  fault("the cone does not reach the sky's filter", "a", {{"rt_path.hlsli", {{miss, "#endif\n#if defined(RT_HIT_MATERIALS)"}}}}, a);
  fault("the cone does not reach it past SHaRC's reader", "a", {{"rt_sharc_path.hlsli", {{miss, "#endif\n#if defined(RT_HIT_MATERIALS)"}}}}, a, Build::READER);
  fault("only the first ray's cone reaches it", "c2", {{"rt_path.hlsli", {{miss, "      if (vertex == 0u) path_place.cone = cone;\n#endif\n#if defined(RT_HIT_MATERIALS)"}}}}, both_rays);
  fault("a surface the screen shows sends the sun back uncut", "f",
        {{"rt_path.hlsli", {{"HitSunLight(surface, behind, normal, albedo, transmittance, visibility, light_seed) + albedo", "SunLit(surface, behind, normal, albedo, transmittance, visibility, HitSunDisk(light_seed)) + albedo"}}}},
        [&](gpu::Pass* pass) { return by_the_screen(pass, 1.f); });
  fault("the mean of the sun's rays is cut, not each", "f, half the sun", {{"rt_path.hlsli", {{"FireflyShare((visibility > 0.f) ? light / visibility : light,", "FireflyShare(light,"}}}},
        [&](gpu::Pass* pass) { return by_the_screen(pass, 0.5f); });
  const auto reflection_fault = [&](const char* name, const char* cell, const Files& changes, const auto& judge, Build build = Build::GRID, bool filtered = true) {
    gpu::Pass pass = reflection_of(build, filtered, changes);
    const Judged judged = judge(&pass);
    Report(!judged.passed, std::format("fault \"{}\" caught by {}: {}", name, cell, judged.text));
  };
  const auto g = [&](gpu::Pass* pass) { return rough_reflection(pass, &ways.at(Build::GRID), &hall); };
  const std::string own_density = "mirror ? 1e30f : (GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha) / cap_share),";
  reflection_fault("a reflection cut by the luminance", "g", {{"rt_neeat.hlsli", {{"FireflyFilterShort(Average(light), neeat_firefly, path_k)", "FireflyFilterShort(NeeatNvidiaLuminance(light), neeat_firefly, path_k)"}}}}, g);
  reflection_fault("every reflected ray has a mirror's part", "g", {{"rt_path.hlsli", {{own_density, "1e30f,"}}}}, g);
  reflection_fault("the whole cap's density for the bounded one's", "g",
                   {{"rt_path.hlsli", {{own_density, "mirror ? 1e30f : GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha),"}}}}, g);
  reflection_fault("the ray's cone does not reach the seen hit", "g",
                   {{"rt_path.hlsli", {{"    path_place.cone = cone;\n    path_place.throughput = throughput;\n#endif\n    const uint record_index", "    path_place.throughput = throughput;\n#endif\n    const uint record_index"}}}}, g);
  reflection_fault("it does not reach it in SHaRC's reader", "g",
                   {{"rt_sharc_path.hlsli", {{"    path_place.cone = cone;\n    path_place.throughput = throughput;\n#endif\n    const float3 water_left", "    path_place.throughput = throughput;\n#endif\n    const float3 water_left"}}}},
                   [&](gpu::Pass* pass) { return rough_reflection(pass, &ways.at(Build::READER), &hall); }, Build::READER);
  reflection_fault("the prepared light is not cut", "g, the prepared light", {{"rt_path.hlsli", {{"light_there = SeenLightKept(screen_light);", "light_there = screen_light;"}}}},
                   [&](gpu::Pass* pass) { return rough_reflection(pass, &ways.at(Build::GRID), &hall, PREPARED_REFLECTION); });
  reflection_fault("the prepared light is not cut where the ambient is put back", "g, the prepared light and the ambient",
                   {{"rt_path.hlsli", {{"light_there = SeenLightKept(screen_light + albedo * AmbientAt(hit_normal));", "light_there = screen_light + albedo * AmbientAt(hit_normal);"}}}},
                   [&](gpu::Pass* pass) { return rough_reflection(pass, &ways.at(Build::GRID), &hall, AMBIENT_REFLECTION); });
  reflection_fault("only the first ray's cone reaches a second surface", "g, a second surface",
                   {{"rt_path.hlsli", {{"    path_place.cone = cone;\n    path_place.throughput = throughput;\n#endif\n    const uint record_index", "    if (vertex == 0u) path_place.cone = cone;\n    path_place.throughput = throughput;\n#endif\n    const uint record_index"}}}},
                   [&](gpu::Pass* pass) { return second_surface(pass, &ways.at(Build::GRID)); });
  reflection_fault("a mirror is cut too", "g, a mirror", {{"rt_path.hlsli", {{" && path_place.cone.roughness > 0.f) return light_there", ") return light_there"}}}},
                   [&](gpu::Pass* pass) { return uncut(pass, pass, &hall, REFLECTION, 0.f); });
  reflection_fault("a request without the environment is cut too", "g, no environment in the rays",
                   {{"rt_path.hlsli", {{"if ((path_flags & PATH_REFLECT_ENVIRONMENT) != 0u && path_place.cone", "if (path_place.cone"}}}},
                   [&](gpu::Pass* pass) { return uncut(pass, pass, &hall, SHARE_REFLECTION, SHARE_ROUGHNESS); });
  reflection_fault("a player's build has it not", "g", {{"rt_path.hlsli", {{"#if !defined(CONTROL_REFLECT_NO_FIREFLY) && defined(REFLECT_WHOLE_FORM)", "#if defined(REFLECT_SEEN_FIREFLY) && defined(REFLECT_WHOLE_FORM)"}}}}, g);
  const auto sky = [&](gpu::Pass* pass) { return rough_reflection(pass, &toward_sky.at(Build::GRID), &open_floor); };
  reflection_fault("the sky a rough reflection meets is not cut", "g, the sky",
                   {{"rt_path.hlsli", {{"        if (!mirror) environment_light *= FireflyShare(environment_light, path_start.firefly_k);\n", ""}}}}, sky, Build::GRID, false);
  reflection_fault("it is cut at the camera's part, not the ray's", "g, the sky",
                   {{"rt_path.hlsli", {{"FireflyShare(environment_light, path_start.firefly_k)", "FireflyShare(environment_light, 1.f)"}}}}, sky, Build::GRID, false);
  reflection_fault("a mirror's sky is cut too", "g, the sky in a mirror", {{"rt_path.hlsli", {{"if (!mirror) environment_light *=", "environment_light *="}}}},
                   [&](gpu::Pass* pass) { return uncut(pass, pass, &open_floor, REFLECTION, 0.f); }, Build::GRID, false);
  fault("cloth the screen shows sends the front's light alone", "h", {{"rt_path.hlsli", {{"return ((path_flags & PATH_GUIDES) != 0u && SeenSheet(pixel)) ? THIN_TRANSMITTANCE : 0.f;", "return 0.f;"}}}}, cloth_met);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 7) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <SHaRC include> <RTXPT Shaders> <scratch folder>\n");
    return 2;
  }
  const auto begun = std::chrono::steady_clock::now();
  gpu::Device gpu(argv[2]);
  Builds builds;
  Walk(argv, &gpu, &builds);
  // Ahead of the card (tw_translate_ahead.hpp) they are only translated: a compiler takes about 700 MB.
  tw_test::InParallel(builds.asked.size(), [&](size_t index) { builds.asked[index].pass = gpu.Compile(builds.asked[index].file, "main", builds.asked[index].flags); }, tw_test::TranslatesAhead() ? 4 : 8);
  if (tw_test::TranslatesAhead()) return tw_test::AtTheEnd(0);
  std::printf("%zu passes made in %.1f s\n", builds.asked.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());
  judging = true;
  Walk(argv, &gpu, &builds);
  std::printf("%d failure(s), %.1f s\n", failures, std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count());
  return (failures == 0) ? 0 : 1;
}
