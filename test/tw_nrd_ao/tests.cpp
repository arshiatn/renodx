// NRD's AO rays (dlaa_helper/rt_trace.cs_6_5.hlsl, -D NRD_AO_HIT_DISTANCE; R-2378 N20, N24): the pass compiled from this tree as
// build.ps1 compiles it, over a 3840 x 2160 picture (960 x 540 for one run alone) of fourteen surfaces, each a patch of its own in a scene of planes. Each
// patch's mean is held against the same integral worked out here (Expected: the cosine-weighted directions on a grid, each
// one's nearest plane), not against the shader's constants:
// - every ray's hit distance t as 2 t / (t + f), f = A + 0.1 viewZ, a miss 2, averaged, however far the hit is [NV: NRD 8f54396
//   NRD.hlsli:28-41, :574-579, README.md:333-373; A: NRD-Sample NRDSample.cpp:255, :3745, main a4f1be9], and half of it in
//   `ambient`;
// - the rays around the G-buffer's normal, turned to the camera's side where it is the surface's other side (a sail, a leaf
//   seen from behind), a draw below the surface 0 on a solid [NV: RaytracingShared.hlsli:591, :1243-1245]; one draw in four of
//   a leaf turned round and traced from its other side [:1043, :1071, :1203-1206]; a blade's low draws from its other side
//   (ours, NVIDIA has no rule for them).
// - the rays' directions NVIDIA's 8-frame blue noise [NV: RaytracingShared.hlsli:1059-1066; NRD README.md:903]: every
//   texel's own value worked out from the mask it was given (Texel), not the mean alone.
// Runs: NVIDIA's parameters; the same at a quarter rate (every block one value); at the campaign's units (A 0.12); the
// player's own range (A = it, B = 0); without the guides; the open share without and with the guides (the
// depth's normal in both); without the signal bit (its texture stays as it was); without a
// mask, and under Ray Reconstruction (the pass's own noise there: the means alone); AMD FSR Ray Regeneration's build (`amd`, its
// own noise): `ambient` min(t, f) / f as before NRD's change, the signal NRD's of the same rays. The signal must hold values
// the R8 `ambient` has not.
// The half-size pass (dlaa_helper/rt_ao_half.hlsl, 64 rays a texel, 10 m), the same surfaces, each before a camera of its own, so a
// ray starts 13 mm off them and not 0.8 m:
// - every ray traced from the one start before the surface, also where it points below it [NV: RTXPT RTAOTrace.hlsl:80-93];
// - a blade's or leaf's ray below it from the card's other side [NV: dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl:472-473];
// - the normal turned as above. Run "half", and "half_no_grass": the blades in the picture, but not among what the rays see
//   (grass past its range rows): traced like a solid's pixel. The solids' bytes are those of the pass without the cards' rule.
// Runs "every", "every_no_grass" and "every_drawn": the same of the rays' AO at every pixel under Ray Reconstruction (rt_trace.cs_6_5.hlsl's plain
// build with this frame's guides, R-1994).
// Clear cards (cut-outs that every ray passes) stand before some patches, more of them than the 64 and 256 a ray once asked:
// the numbers stay those without them, for the AO's, the sun's and the half-size pass's rays, and in "sun_cards" for the smoke's scene.
// NVIDIA room: none taken. That question is yes or no (does a ray that met N clear cards still see the solid one), a test of our loop.
// With the drawn triangles' normals (R-2725, rt_scene.hlsli DrawnFace; runs "drawn", "drawn_open_share" and "half_drawn", the solid at 60
// degrees at 45): a ray leaves the place itself on its own side, 1 / 65536 of the place's distance off it; a solid's under its triangle
// counts as blocked, so 45 degrees leave (1 + cos 45) / 2 = 0.854 of the sky, and a plant's goes on from the other side.
// Grass in Ray Tracing at Every Ray (R-2509, rt_scene.hlsli SceneRays: b0's word 0xDD): each blade a swaying one (0x10) with its still copy
// (0x20) 10 cm behind it, still in front of where the wall's rays start (a blade 60 cm, the starts 45 cm off it). Runs "every_ray",
// "every_ray_open_share", "drawn_every_ray", "half_every_ray": the blades met by the one ray over
// its whole range and never the still copies; "sun_every_ray", with the blades once more 45 m toward the sun, past its grass ray's
// 40 m: bit for bit the lower step's; "torch": a torch behind one card of each instance mask, by the light list's ray, RTXDI's (its quick
// one and its last) and the fog's, and behind 4000 cards that let the ray through (NVIDIA's rays have no cap), there by the ambient's too; "blades": rays that leave a blade 2, 5 and 30 cm wide at 5, 30 and 60 m, traced as it is
// drawn: at most 1 % meet that blade first; the traced one 1 cm off must show in every cell (5 %), a still copy 3 cm off in the
// torches' at 5 and 30 m (4 %).
// Prints FAIL <run>/<patch>: a line each. run.ps1 also runs it over changed copies of the shaders (its mutants).
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [a run's name: that one alone, on the small picture]
// RTXDI_INCLUDE: RTXDI's include folder (the "torch" run's DI kernels).
// On the graphics card.
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <DirectXPackedVector.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_drawn_normal.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"
#include "../tw_translate_ahead.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr double PI = 3.14159265358979323846;
// The game's 4K view; for one run alone (run.ps1's mutants) a quarter each way: the same patches, fewer texels each.
uint32_t WIDTH = 3840;
uint32_t HEIGHT = 2160;
// rt_scene.hlsli's bits and masks, rt_trace.cs_6_5.hlsl's path_flags.
constexpr uint32_t AMBIENT_OCCLUSION = 2u;
constexpr uint32_t AMBIENT_QUARTER = 4u;
constexpr uint32_t PART_AMBIENT = 1u << 31;
constexpr uint32_t NRD_AMBIENT = 8388608u;
constexpr uint8_t SOLIDS = 0x01;
constexpr uint8_t LEAVES = 0x04;
constexpr uint8_t PLACED_GRASS = 0x08;
constexpr uint8_t CUT_OUTS = 0x40;
constexpr uint8_t SWAYING_GRASS = 0x10;
constexpr uint8_t STILL_COPY = 0x20;
constexpr uint32_t EVERY_RAY = 0xDD000000u;  // b0's last word at Grass in Ray Tracing's Every Ray (rt_d3d12.hpp SettingsLast)
constexpr uint32_t RECONSTRUCTED = 256u;
constexpr uint32_t PATH_GUIDES = 64u;
constexpr uint32_t PATH_AO_NRD_PARAMETERS = 128u;
constexpr uint32_t PATH_AO_SIGNAL = 256u;
constexpr uint32_t PATH_AO_OPEN_SHARE = 512u;
constexpr uint32_t SUN_SHADOWS = 1u;
constexpr uint32_t NRD_SUN = 2097152u;
constexpr uint32_t SMOKE_MET = 262144u;
constexpr uint32_t CLEAR_INSTANCE = 0xA00000u;  // rt_fade_word.hlsli FADE_MARK | FADE_BY_NUMBER, its share 0: every ray passes it

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};
Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale(const Vec3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 Normalize(const Vec3& v) { return Scale(v, 1.0 / std::sqrt(Dot(v, v))); }

// A plane near a patch: `normal` through the patch's centre + `normal` x `away`.
struct Plane {
  Vec3 normal;
  double away = 0.0;
  uint8_t mask = SOLIDS;
  uint32_t clear = 0;  // not 0: this many clear cards in its place, CLEAR_APART one behind the other
  bool apart = false;  // an instance of its own: its box holds no ray's start, so a ray meets what stands before it first
};

// A flat patch `depth` metres ahead of the camera, its side toward the camera facing `side`.
struct Patch {
  std::string name;
  uint8_t mask = SOLIDS;  // its own geometry's instances
  double depth = 10.0;
  Vec3 side;
  Vec3 guide;              // the G-buffer's normal (0: none)
  std::vector<Plane> planes;  // solids around it
  bool sun_alone = false;     // in the sun's runs, not the AO's
  double sun_at = 0.0;        // where the sun's ray must end (metres before the patch; 0: not asked)
};

constexpr Vec3 BACK = {0.0, 0.0, -1.0};  // toward the camera
constexpr Vec3 UP = {0.0, 1.0, 0.0};
constexpr Vec3 LEANING = {0.3420201433, 0.0, -0.9396926208};  // 20 degrees off BACK
constexpr double PATCH_APART = 100.0;  // metres between the patches' centres
constexpr double PATCH_HALF = 0.4;     // its geometry's half size; its texels span half of that
constexpr double PLANE_HALF = 40.0;
constexpr double CLEAR_APART = 0.0001;

Vec3 Turned(double degrees) { return {0.0, std::sin(degrees * PI / 180.0), -std::cos(degrees * PI / 180.0)}; }

std::vector<Patch>& Patches() {
  static std::vector<Patch> patches = {
      {.name = "blade_up_normal", .mask = PLACED_GRASS, .side = BACK, .guide = UP},
      {.name = "blade_before_wall", .mask = PLACED_GRASS, .side = BACK, .guide = UP, .planes = {{.normal = {0.0, 0.0, 1.0}, .away = 1.0}}},
      // It leans to the camera: its up normal lies 10 degrees past its side; the ground under it.
      {.name = "blade_leaning_over_ground", .mask = PLACED_GRASS, .side = Turned(-10.0), .guide = UP, .planes = {{.normal = {0.0, -1.0, 0.0}, .away = 1.0}}},
      {.name = "leaf_from_behind", .mask = LEAVES, .side = BACK, .guide = {0.0, 0.0, 1.0}, .planes = {{.normal = {0.0, 0.0, 1.0}, .away = 0.5}}},
      {.name = "no_guide", .side = BACK, .guide = {}, .planes = {{.normal = BACK, .away = 1.0}}},
      // The wall is what its front would see.
      {.name = "sail_from_behind", .side = BACK, .guide = {0.0, 0.0, 1.0}, .planes = {{.normal = {0.0, 0.0, 1.0}, .away = 2.0}}},
      {.name = "solid_at_90", .side = BACK, .guide = UP},
      // More clear blades before it than the 64 a grass ray once asked, then one that blocks: past the AO's reach, for the sun's ray alone.
      {.name = "solid_at_60", .side = BACK, .guide = Turned(60.0),
       .planes = {{.normal = BACK, .away = 0.3, .mask = PLACED_GRASS, .clear = 70}, {.normal = BACK, .away = 0.6, .mask = PLACED_GRASS, .apart = true}}, .sun_at = 0.6},
      // Its wall a cut-out behind more clear leaves than the 256 every other ray once asked.
      {.name = "hit_at_10_metres", .side = BACK, .guide = BACK,
       .planes = {{.normal = BACK, .away = 1.0, .mask = CUT_OUTS}, {.normal = BACK, .away = 0.3, .mask = LEAVES, .clear = 300}}, .sun_at = 1.0},
      // Blades between it and the sun, the nearest facing it, the two farther ones leaning by 20 degrees (0.88 m or more away
      // over the patch's texels): their boxes begin before the nearest blade does, so a search that ends at its first blade
      // can meet them first.
      {.name = "solid_in_grass", .side = BACK, .guide = BACK,
       .planes = {{.normal = LEANING, .away = 1.4, .mask = PLACED_GRASS}, {.normal = LEANING, .away = 0.9, .mask = PLACED_GRASS}, {.normal = BACK, .away = 0.6, .mask = PLACED_GRASS}},
       .sun_alone = true, .sun_at = 0.6},
      {.name = "hit_at_100_metres", .depth = 100.0, .side = BACK, .guide = BACK, .planes = {{.normal = BACK, .away = 1.0}}},
      {.name = "leaf_at_90", .mask = LEAVES, .side = BACK, .guide = UP},
      // Past this patch's ray start (0.45 m: it stands 450 m to the side), within GRASS_REACH of it; a wall behind the
      // blades, so the ring where they end is a small step (one frame's mean of 4 rays misses a large one by 0.005).
      {.name = "solid_before_grass", .side = BACK, .guide = BACK, .planes = {{.normal = BACK, .away = 0.6, .mask = PLACED_GRASS}, {.normal = BACK, .away = 1.0}}},
      // The normal of its other side, 130 degrees to this one: turned.
      {.name = "solid_guide_at_130", .side = BACK, .guide = Turned(130.0)},
      // A blade stands 10 cm behind it: still a solid, its low draws 0.
      {.name = "solid_with_grass_behind", .side = BACK, .guide = UP, .planes = {{.normal = {0.0, 0.0, 1.0}, .away = 0.1, .mask = PLACED_GRASS}}},
      // 130 degrees to its side as the last, but it still faces the camera (this patch stands 750 m to the side): not turned.
      {.name = "solid_at_an_outline", .side = BACK, .guide = {-std::sin(130.0 * PI / 180.0), 0.0, -std::cos(130.0 * PI / 180.0)}},
  };
  return patches;
}

// rt_scene.hlsli SurfaceOffset: how far a ray starts from its surface.
double SurfaceOffset(double camera_distance) { return 0.0029994224 + camera_distance * 0.001; }

// A quad's first axis (the second: across its normal and this).
Vec3 Across(const Vec3& normal) { return Normalize(Cross((std::abs(normal.y) < 0.9) ? UP : Vec3{0.0, 0.0, 1.0}, normal)); }

constexpr double LEAF_THROUGH = 0.25;        // [NV: NRD-Sample Shared.hlsli:108]
constexpr double GRASS_REACH = 0.5;  // rt_scene.hlsli GRASS_AMBIENT_RANGE
double grass_reach = GRASS_REACH;    // how far a run's rays meet grass (Every Ray: everywhere)

// rt_scene.hlsli Random: pcg4d's second lane, 24 bits.
double Random(uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
  std::array<uint32_t, 4> v = {x, y, z, w};
  for (uint32_t& lane : v) lane = lane * 1664525u + 1013904223u;
  const auto mix = [&] {
    v[0] += v[1] * v[3];
    v[1] += v[2] * v[0];
    v[2] += v[0] * v[1];
    v[3] += v[1] * v[2];
  };
  mix();
  for (uint32_t& lane : v) lane ^= lane >> 16;
  mix();
  return (v[1] >> 8) / 16777216.0;
}

Vec3 Centre(size_t index) {
  return {(static_cast<double>(index) - (static_cast<double>(Patches().size()) - 1.0) / 2.0) * PATCH_APART, 0.0, Patches()[index].depth};
}

// The scene's squares: every patch's own and its planes, the clear cards left out; a ray without an end can meet another patch's too.
struct Square {
  uint8_t mask = SOLIDS;
  Vec3 middle;
  Vec3 normal;
  double half = 0.0;
  bool apart = false;
  Vec3 u = Across(normal);
  Vec3 v = Cross(normal, u);
};
const std::vector<Square>& Squares() {
  static const std::vector<Square> squares = [] {
    std::vector<Square> made;
    for (size_t index = 0; index < Patches().size(); ++index) {
      const Patch& patch = Patches()[index];
      made.push_back({.mask = patch.mask, .middle = Centre(index), .normal = patch.side, .half = PATCH_HALF});
      for (const Plane& plane : patch.planes) {
        if (plane.clear != 0) continue;
        made.push_back({.mask = plane.mask, .middle = Add(Centre(index), Scale(plane.normal, plane.away)), .normal = plane.normal, .half = PLANE_HALF, .apart = plane.apart});
      }
    }
    return made;
  }();
  return squares;
}

// One ray's hit distance by the rules at the top (none: infinity), from `at` off the patch's centre. `through`: this draw
// goes through a leaf (a leaf's alone). `at_place`: the draw gave the patch's normal.
double Ray(const Patch& patch, const Vec3& drawn, double camera_distance, const Vec3& at, bool through, bool at_place) {
  const bool turned = through && patch.mask == LEAVES;
  const Vec3 direction = turned ? Scale(drawn, -1.0) : drawn;
  const bool below = Dot(drawn, patch.side) < 0.0;
  if (below && !turned && patch.mask != PLACED_GRASS) return 0.0;
  const bool behind = at_place ? (Dot(direction, patch.side) < 0.0) : (turned || below);
  const Vec3 start = Add(at, Scale(patch.side, (behind ? -1.0 : 1.0) * (at_place ? (camera_distance / 65536.0) : SurfaceOffset(camera_distance))));
  double nearest = std::numeric_limits<double>::infinity();
  const Vec3 origin = Add(Centre(static_cast<size_t>(&patch - Patches().data())), start);
  for (const Square& square : Squares()) {
    const double closing = Dot(direction, square.normal);
    if (std::abs(closing) <= 1e-9) continue;
    const Vec3 to_middle = Add(square.middle, Scale(origin, -1.0));
    const double met = Dot(to_middle, square.normal) / closing;
    if (met <= 0.0 || met >= nearest || (square.mask == PLACED_GRASS && met > grass_reach)) continue;
    const Vec3 off = Add(Scale(direction, met), Scale(to_middle, -1.0));
    if (std::abs(Dot(off, square.u)) <= square.half && std::abs(Dot(off, square.v)) <= square.half) nearest = met;
  }
  return nearest;
}

// What a ray's hit distance gives: NRD's compressed one, halved; the share that meets nothing within the reach; AMD's
// `ambient`; NRD's of AMD's rays, which end at the reach.
enum class Form { NRD, OPEN_SHARE, AMD, AMD_NRD };
double Part(Form form, double distance, double reach) {
  if (form == Form::OPEN_SHARE) return (distance >= reach) ? 1.0 : 0.0;
  if (form == Form::AMD) return std::min(distance / reach, 1.0);
  return (std::isinf(distance) || (form == Form::AMD_NRD && distance >= reach)) ? 1.0 : distance / (distance + reach);
}

// The hemisphere's normal: the G-buffer's, turned to the side the camera sees; `to_camera` from the patch.
Vec3 Hemisphere(const Patch& patch, bool guides, const Vec3& to_camera) {
  const Vec3 normal = (guides && Dot(patch.guide, patch.guide) > 0.5) ? patch.guide : patch.side;
  return (Dot(normal, patch.side) < -0.5 && Dot(normal, to_camera) < 0.0) ? Scale(normal, -1.0) : normal;
}

// A cosine-weighted direction [NV: MathLib ml.hlsli Cosine::GetRay]: the azimuth 2 pi x, the cosine the root of y. The
// basis is the helper's (rt_scene.hlsli CosineDirection), any one is as good.
Vec3 Direction(const Vec3& normal, double x, double y) {
  const Vec3 tangent = Normalize(Cross((std::abs(normal.y) < 0.999) ? UP : Vec3{1.0, 0.0, 0.0}, normal));
  const Vec3 bitangent = Cross(normal, tangent);
  const double sine = std::sqrt(1.0 - y);
  return Add(Add(Scale(tangent, sine * std::cos(2.0 * PI * x)), Scale(bitangent, sine * std::sin(2.0 * PI * x))), Scale(normal, std::sqrt(y)));
}

// The blue-noise mask given to the pass (128 x 128 x 12, two bytes): a lattice, each slice another, each byte even over a
// patch's column. Not the helper's masks: only which texel is read, and what is made of it, is asked here.
constexpr uint32_t MASK = 128;
constexpr uint32_t MASK_SLICES = 12;
std::array<uint8_t, 2> MaskTexel(uint32_t x, uint32_t y, uint32_t slice) {
  const uint32_t a = (77u * x + 29u * y + 41u * slice) % MASK;
  const uint32_t b = (45u * y + 17u * x + 53u * slice) % MASK;
  return {static_cast<uint8_t>(2u * a + (b & 1u)), static_cast<uint8_t>(2u * b + (a & 1u))};
}

// A texel's value under NVIDIA's blue noise: path 2 k + 1 of the diffuse rays, its first bounce, 8 frames a cycle; the
// steps of MathLib's Weyl2D. `x`, `y`: the noise's cell; `pixel_x`, `pixel_y`: the pixel that traced (a leaf's own number).
double Texel(const Patch& patch, const Vec3& normal, double reach, double camera_distance, const Vec3& at, uint32_t x, uint32_t y, uint32_t pixel_x, uint32_t pixel_y,
             uint32_t frame, uint32_t rays, bool at_place) {
  const std::array<uint8_t, 2> mask = MaskTexel((x + 1u) % MASK, (y + 1u) % MASK, 4u + (frame % 8u));
  const auto part = [](double value) { return value - std::floor(value); };
  const auto weyl = [&](double start, uint32_t index, uint32_t step) { return part(start + static_cast<double>(index * step) / 16777216.0); };
  double sum = 0.0;
  for (uint32_t ray = 0; ray < rays; ++ray) {
    const uint32_t path = 2u * ray + 1u;
    const double across = part((mask[0] + 0.5) / 256.0 + weyl(1.0 / std::sqrt(5.0), path, 12664745u) + weyl(1.0 / std::sqrt(11.0), 1u, 12664745u));
    const double up = part((mask[1] + 0.5) / 256.0 + weyl(1.0 / std::sqrt(7.0), path, 9560333u) + weyl(1.0 / std::sqrt(13.0), 1u, 9560333u));
    sum += Part(Form::NRD, Ray(patch, Direction(normal, across, up), camera_distance, at, Random(pixel_x, pixel_y, frame, (49u << 12) + ray) < LEAF_THROUGH, at_place), reach);
  }
  return sum / rays;
}

// What a patch's pixels should hold on average, their rays around `normal`; the open share is rt_trace's own form (around
// the depth's normal, no rule for leaves).
double Expected(const Patch& patch, const Vec3& normal, Form form, double reach, double camera_distance, bool at_place) {
  constexpr int GRID = 1024;
  double sum = 0.0;
  for (int i = 0; i < GRID; ++i) {
    for (int j = 0; j < GRID; ++j) {
      const Vec3 direction = Direction(normal, (j + 0.5) / GRID, (i + 0.5) / GRID);
      const double straight = Part(form, Ray(patch, direction, camera_distance, {}, false, at_place), reach);
      const bool leaf = patch.mask == LEAVES && form != Form::OPEN_SHARE;
      sum += leaf ? ((1.0 - LEAF_THROUGH) * straight) + (LEAF_THROUGH * Part(form, Ray(patch, direction, camera_distance, {}, true, at_place), reach)) : straight;
    }
  }
  return sum / (double{GRID} * GRID);
}

// The half-size pass: the share of a patch's rays around `normal` that meet nothing within `range`, from places all over its
// texels. `grass`: the blades are among what the rays see. `at_place`: the draw gave the patch's normal.
double ExpectedHalf(const Patch& patch, const Vec3& normal, double range, bool grass, bool at_place) {
  constexpr int GRID = 1024;
  const Vec3 u = Across(patch.side);
  const Vec3 v = Cross(patch.side, u);
  const bool planar = std::max(std::abs(Dot(normal, u)), std::abs(Dot(normal, v))) <= 0.2;  // rt_scene.hlsli Planar
  const bool in_scene = grass || patch.mask != PLACED_GRASS;
  const auto reach = [range](uint8_t mask) { return (mask == PLACED_GRASS) ? std::min(grass_reach, range) : range; };
  const auto part = [](double value) { return value - std::floor(value); };
  uint64_t open = 0;
  for (int index = 0; index < GRID * GRID; ++index) {
    const Vec3 at = Add(Scale(u, (part(index * 0.7548776662466927) - 0.5) * PATCH_HALF), Scale(v, (part(index * 0.5698402909980532) - 0.5) * PATCH_HALF));
    const Vec3 to_camera = Add({0.0, 0.0, -patch.depth}, Scale(at, -1.0));
    const double offset = SurfaceOffset(std::sqrt(Dot(to_camera, to_camera)));
    const Vec3 direction = Direction(normal, (index % GRID + 0.5) / GRID, (index / GRID + 0.5) / GRID);
    const double rising = Dot(direction, patch.side);
    if (at_place && rising < 0.0 && patch.mask == SOLIDS) continue;  // blocked by its own triangle
    const bool other_side = rising < 0.0 && in_scene && patch.mask != SOLIDS;
    Vec3 start = Add(at, other_side ? Scale(patch.side, -offset) : Scale(planar ? normal : Normalize(to_camera), offset));
    if (at_place) {
      const Vec3 place = Add(Centre(static_cast<size_t>(&patch - Patches().data())), at);
      start = Add(at, Scale(patch.side, ((rising < 0.0) ? -1.0 : 1.0) * std::sqrt(Dot(place, place)) / 65536.0));
    }
    // The surface itself, then what stands around it.
    bool met = false;
    if (const double distance = -Dot(start, patch.side) / rising; in_scene && distance > 0.0 && distance <= reach(patch.mask)) {
      const Vec3 place = Add(start, Scale(direction, distance));
      met = std::abs(Dot(place, u)) <= PATCH_HALF && std::abs(Dot(place, v)) <= PATCH_HALF;
    }
    for (const Plane& plane : patch.planes) {
      if (plane.clear != 0) continue;
      const double distance = (plane.away - Dot(start, plane.normal)) / Dot(direction, plane.normal);
      met = met || ((grass || plane.mask != PLACED_GRASS) && distance > 0.0 && distance <= reach(plane.mask));
    }
    open += met ? 0u : 1u;
  }
  return static_cast<double>(open) / (double{GRID} * GRID);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder>\n");
    return 2;
  }
  if (argc > 3) {
    WIDTH /= 4;
    HEIGHT /= 4;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("setup: line %d: %s\n", __LINE__, #x); \
      return 2;                                        \
    }                                                  \
  } while (false)

  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler)));
  ComPtr<IDxcIncludeHandler> includes;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&includes)));

  // The GPU with inline ray tracing.
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(tw_test::CreateDevice(&device)));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList4> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  std::vector<ComPtr<ID3D12Resource>> staging;  // upload buffers kept until their copies ran
  // The list recorded so far run to its end, then a new one open.
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    staging.clear();
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
  };

  tw_test::ResourcePool pool;
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    if (heap != D3D12_HEAP_TYPE_DEFAULT) return pool.Buffer(device.Get(), size, heap);
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto upload = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  };
  // Textures share every state by promotion (simultaneous access): each list uses one write state of a texture at most.
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    staging.push_back(upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  };
  // A texture's texels (texel_size bytes each, rows packed), after the work recorded so far.
  const auto read = [&](ID3D12Resource* source, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::vector<uint8_t> texels(static_cast<size_t>(desc.Width) * desc.Height * texel_size);
    if (!execute()) return texels;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + y * desc.Width * texel_size, static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch,
                  desc.Width * texel_size);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };

  // A pass of the helper's: its shader `file` (dlaa_helper's; with a folder: the repository's, a test's probe) with `defines`, its bindings from its reflection; the named
  // ones bound to the given resources, the others null.
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;  // by cbuffer name, persistently mapped upload buffers
    std::map<std::string, uint8_t*> mapped;
  };
  const auto make_pass = [&](const wchar_t* file, const std::vector<std::wstring>& defines, Pass* pass) {
    const bool probe = std::wcschr(file, L'\\') != nullptr;
    const std::wstring path = std::wstring(repository.begin(), repository.end()) + (probe ? L"\\" : L"\\src\\games\\twattila\\dlaa_helper\\") + file;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) return false;
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const char* const rtxdi = std::getenv("RTXDI_INCLUDE");
    const std::wstring rtxdi_folder = (rtxdi != nullptr) ? std::wstring(rtxdi, rtxdi + std::strlen(rtxdi)) : L"";
    if (probe && !rtxdi_folder.empty()) arguments.insert(arguments.end(), {L"-I", rtxdi_folder.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass->reflection)))) return false;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .MaxLOD = D3D12_FLOAT32_MAX,
                            .ShaderRegister = bind.BindPoint,
                            .RegisterSpace = bind.Space});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
        type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      }
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint,
                        .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                                 .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return false;
    if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass->root)))) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass->root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pass->pipeline)))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&pass->heap)));
  };
  // The views: `bound` by name (a texture, or for an acceleration structure its TLAS: `scene` for one not named), the rest null of their kind; the
  // cbuffers as zeros (set with set_constant). A `bound` name the shader does not have ends the test.
  const auto bind_pass = [&](Pass* pass, const std::map<std::string, ID3D12Resource*>& bound) {
    size_t matched = 0;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const auto found = bound.find(bind.Name);
      ID3D12Resource* resource = (found != bound.end()) ? found->second : nullptr;
      if (found != bound.end()) ++matched;
      const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
      DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
      } else if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) {
        format = DXGI_FORMAT_R8_UNORM;
      } else if (components == 1) {
        format = DXGI_FORMAT_R32_FLOAT;
      } else if (components == 2) {
        format = DXGI_FORMAT_R32G32_FLOAT;
      }
      if (resource != nullptr && resource->GetDesc().Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) format = resource->GetDesc().Format;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        if (bind.Type == D3D_SIT_CBUFFER) {
          ID3D12ShaderReflectionConstantBuffer* cbuffer = pass->reflection->GetConstantBufferByName(bind.Name);
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          cbuffer->GetDesc(&cbuffer_desc);
          const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
          constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
          std::memset(pass->mapped[bind.Name], 0, size);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          ID3D12Resource* const seen = ((resource != nullptr) ? resource : bound.at("scene"));
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = seen->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            view.Buffer.NumElements = 1;
          }
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          if (bind.Type == D3D_SIT_BYTEADDRESS) {
            // The path passes' position_pool: 36 bytes a triangle (rt_scene_data.hlsli), as a Scene's vertices.
            view.Format = DXGI_FORMAT_R32_TYPELESS;
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / 4) : 1u,
                           .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / (components * 4)) : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = (resource != nullptr) ? resource->GetDesc().DepthOrArraySize : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = 1};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
    if (matched != bound.size()) {
      std::printf("FAIL: %zu of %zu bound names in the pass:", matched, bound.size());
      for (const auto& [name, resource] : bound) {
        D3D12_SHADER_INPUT_BIND_DESC bind = {};
        if (FAILED(pass->reflection->GetResourceBindingDescByName(name.c_str(), &bind))) {
          std::printf(" %s", name.c_str());
        }
      }
      std::printf(" missing\n");
      std::exit(1);
    }
  };
  // A cbuffer variable by name (its bytes); a name the shader does not have ends the test.
  const auto set_constant = [](Pass* pass, const char* cbuffer, const char* name, const void* value, size_t size) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable)) || pass->mapped[cbuffer] == nullptr) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset, value, std::min<size_t>(size, variable.Size));
  };
  const auto set_uint = [&](Pass* pass, const char* cbuffer, const char* name, uint32_t value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto set_float = [&](Pass* pass, const char* cbuffer, const char* name, float value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto dispatch = [&](Pass* pass, uint32_t width, uint32_t height) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    return execute();
  };

  // The scene: each patch's own quad (cards not opaque, as the game's alpha-tested ones: no record asks an alpha here) and its
  // planes, an instance a mask; the clear cards and what stands apart in instances of their own.
  const auto structure = [&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    ComPtr<ID3D12Resource> built = buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> scratch = buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(),
                                                                     .Inputs = inputs,
                                                                     .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    execute();
    return built;
  };
  const std::vector<Patch>& patches = Patches();
  using Corners = std::vector<std::array<float, 3>>;
  const auto add_square = [](Corners* corners, const Square& square) {
    const Vec3 u = Scale(square.u, square.half);
    const Vec3 v = Scale(square.v, square.half);
    for (const auto& [a, b] : {std::pair{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}}) {
      const Vec3 corner = Add(square.middle, Add(Scale(u, a), Scale(v, b)));
      corners->push_back({static_cast<float>(corner.x), static_cast<float>(corner.y), static_cast<float>(corner.z)});
    }
  };
  // A plane's clear cards, before patch `index`.
  const auto add_clear = [&](Corners* corners, size_t index, const Plane& plane) {
    for (uint32_t card = 0; card < plane.clear; ++card) {
      add_square(corners, {.mask = plane.mask, .middle = Add(Centre(index), Scale(plane.normal, plane.away + card * CLEAR_APART)), .normal = plane.normal, .half = PLANE_HALF});
    }
  };
  struct InstanceKey {
    uint8_t mask = SOLIDS;
    bool clear = false;
    bool apart = false;
    auto operator<=>(const InstanceKey&) const = default;
  };
  std::map<InstanceKey, Corners> triangles;
  for (const Square& square : Squares()) add_square(std::addressof(triangles[{.mask = square.mask, .apart = square.apart}]), square);
  for (size_t index = 0; index < patches.size(); ++index) {
    for (const Plane& plane : patches[index].planes) {
      if (plane.clear != 0) add_clear(std::addressof(triangles[{.mask = plane.mask, .clear = true}]), index, plane);
    }
  }
  std::vector<ComPtr<ID3D12Resource>> kept;
  const auto make_instance = [&](const Corners& corners, uint8_t mask, bool opaque, bool clear) {
    kept.push_back(upload(corners.data(), corners.size() * 12));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .VertexCount = static_cast<UINT>(corners.size()),
                      .VertexBuffer = {.StartAddress = kept.back()->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    kept.push_back(structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry}));
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = mask, .InstanceContributionToHitGroupIndex = clear ? CLEAR_INSTANCE : 0u,
                                               .AccelerationStructure = kept.back()->GetGPUVirtualAddress()};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    return instance;
  };
  const auto make_scene = [&](const std::vector<D3D12_RAYTRACING_INSTANCE_DESC>& held) {
    kept.push_back(upload(held.data(), held.size() * sizeof(held.front())));
    return structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                      .NumDescs = static_cast<UINT>(held.size()),
                      .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                      .InstanceDescs = kept.back()->GetGPUVirtualAddress()});
  };
  std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;
  for (const auto& [key, corners] : triangles) instances.push_back(make_instance(corners, key.mask, key.mask == SOLIDS, key.clear));
  const ComPtr<ID3D12Resource> tlas = make_scene(instances);
  // The same with every blade a swaying one and its still copy 10 cm behind it.
  std::vector<D3D12_RAYTRACING_INSTANCE_DESC> swaying;
  for (D3D12_RAYTRACING_INSTANCE_DESC instance : instances) {
    const bool grass = instance.InstanceMask == PLACED_GRASS;
    if (grass) instance.InstanceMask = SWAYING_GRASS;
    swaying.push_back(instance);
    if (!grass) continue;
    instance.InstanceMask = STILL_COPY;
    instance.Transform[2][3] += 0.1f;
    swaying.push_back(instance);
  }
  const ComPtr<ID3D12Resource> swaying_tlas = make_scene(swaying);

  // The picture: a column a patch, its texels evenly over the patch's middle half.
  const uint32_t column = WIDTH / static_cast<uint32_t>(patches.size());
  std::vector<std::array<float, 4>> position_texels(size_t{WIDTH} * HEIGHT);
  std::vector<std::array<float, 4>> guide_texels(size_t{WIDTH} * HEIGHT);
  std::vector<uint32_t> drawn_texels(size_t{WIDTH} * HEIGHT);
  const auto camera_distance = [&](size_t index) { return std::sqrt(Dot(Centre(index), Centre(index))); };
  for (size_t texel = 0; texel < position_texels.size(); ++texel) {
    const uint32_t x = static_cast<uint32_t>(texel % WIDTH);
    const size_t index = x / column;
    const Patch& patch = patches[index];
    const double u = ((x % column + 0.5) / column - 0.5) * PATCH_HALF;
    const double v = ((static_cast<double>(texel / WIDTH) + 0.5) / HEIGHT - 0.5) * PATCH_HALF;
    const Vec3 at = Add(Centre(index), Add(Scale(Across(patch.side), u), Scale(Cross(patch.side, Across(patch.side)), v)));
    position_texels[texel] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(at, at)))};
    guide_texels[texel] = {static_cast<float>(patch.guide.x), static_cast<float>(patch.guide.y), static_cast<float>(patch.guide.z), 0.f};
    drawn_texels[texel] = tw_test::DrawnNormal({patch.side.x, patch.side.y, patch.side.z}, patch.mask != SOLIDS);
  }
  const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> guide_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> drawn_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
  const ComPtr<ID3D12Resource> sun = texture(3, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> ambient = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
  const ComPtr<ID3D12Resource> ambient_signal = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
  constexpr std::array<std::array<float, 4>, 3> SUN = {};  // no sun; the camera at the origin
  fill(positions.Get(), position_texels.data(), 16);
  fill(guide_normals.Get(), guide_texels.data(), 16);
  fill(drawn_normals.Get(), drawn_texels.data(), 4);
  fill(sun.Get(), SUN.data(), 16);
  CHECK(execute());
  // The runs with the drawn normals see the solid at 60 degrees at 45.
  const size_t turned = static_cast<size_t>(std::find_if(patches.begin(), patches.end(), [](const Patch& patch) { return patch.name == "solid_at_60"; }) - patches.begin());
  CHECK(turned < patches.size());
  const auto turn_solid = [&](bool at_place) {
    Patch& patch = Patches()[turned];
    const std::string name = at_place ? "solid_at_45" : "solid_at_60";
    if (patch.name == name) return true;
    patch.name = name;
    patch.guide = Turned(at_place ? 45.0 : 60.0);
    for (size_t texel = 0; texel < guide_texels.size(); ++texel) {
      if (texel % WIDTH / column == turned) guide_texels[texel] = {static_cast<float>(patch.guide.x), static_cast<float>(patch.guide.y), static_cast<float>(patch.guide.z), 0.f};
    }
    fill(guide_normals.Get(), guide_texels.data(), 16);
    return execute();
  };
  // The blue-noise mask, a slice at a time.
  const D3D12_HEAP_PROPERTIES mask_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC mask_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                         .Width = MASK,
                                         .Height = MASK,
                                         .DepthOrArraySize = MASK_SLICES,
                                         .MipLevels = 1,
                                         .Format = DXGI_FORMAT_R8G8_UNORM,
                                         .SampleDesc = {.Count = 1},
                                         .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
  ComPtr<ID3D12Resource> mask;
  CHECK(SUCCEEDED(device->CreateCommittedResource(&mask_heap, D3D12_HEAP_FLAG_NONE, &mask_desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&mask))));
  for (uint32_t slice = 0; slice < MASK_SLICES; ++slice) {
    std::vector<std::array<uint8_t, 2>> texels(size_t{MASK} * MASK);
    for (uint32_t texel = 0; texel < MASK * MASK; ++texel) texels[texel] = MaskTexel(texel % MASK, texel / MASK, slice);
    staging.push_back(upload(texels.data(), texels.size() * 2));  // rows of 256 bytes, the copy's own pitch
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = mask.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
    const D3D12_TEXTURE_COPY_LOCATION from = {
        .pResource = staging.back().Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
        .PlacedFootprint = {.Footprint = {.Format = DXGI_FORMAT_R8G8_UNORM, .Width = MASK, .Height = MASK, .Depth = 1, .RowPitch = MASK * 2}}};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  }
  CHECK(execute());

  Pass trace;
  CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {L"NRD_AO_HIT_DISTANCE"}, &trace));
  Pass amd_trace;
  CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {L"NRD_AO_HIT_DISTANCE", L"WHITE_NOISE_SITES"}, &amd_trace));
  struct Run {
    std::string name;
    uint32_t flags = 0;
    uint32_t path_flags = PATH_GUIDES | PATH_AO_NRD_PARAMETERS | PATH_AO_SIGNAL;
    float range = 3.f;  // ambient_range
    bool mask = true;
    bool amd = false;
    bool at_place = false;  // with the drawn triangles' normals
    bool every_ray = false;  // Grass in Ray Tracing: Every Ray, the blades swaying ones
  };
  const std::array<Run, 17> runs = {{
      {.name = "nvidia"},
      {.name = "quarter", .flags = AMBIENT_QUARTER},
      {.name = "campaign", .range = 0.12f},
      {.name = "reach_row", .range = 2.f},  // the AO reach row: its range for the 3 m, NVIDIA's B on top (R-2905)
      {.name = "own_range", .path_flags = PATH_GUIDES | PATH_AO_SIGNAL, .range = 2.f},  // CONTROL_NRD_FLAT_REACH's: without B
      {.name = "no_guides", .path_flags = PATH_AO_NRD_PARAMETERS | PATH_AO_SIGNAL},
      {.name = "no_signal", .path_flags = PATH_GUIDES | PATH_AO_NRD_PARAMETERS},
      {.name = "open_share", .path_flags = PATH_AO_OPEN_SHARE, .range = 2.f},
      {.name = "open_share_guides", .path_flags = PATH_GUIDES | PATH_AO_OPEN_SHARE, .range = 2.f},  // Faster AO beside the sun's guides: the same rays
      {.name = "no_mask", .mask = false},
      {.name = "reconstructed", .flags = RECONSTRUCTED},
      {.name = "amd", .amd = true},
      {.name = "drawn", .at_place = true},
      {.name = "drawn_open_share", .path_flags = PATH_AO_OPEN_SHARE, .range = 2.f, .at_place = true},
      {.name = "every_ray", .every_ray = true},
      {.name = "every_ray_open_share", .path_flags = PATH_AO_OPEN_SHARE, .range = 2.f, .every_ray = true},
      {.name = "drawn_every_ray", .at_place = true, .every_ray = true},
  }};
  constexpr std::array<float, 16> VIEW_PROJECTION = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, -0.5f, 0.f, 0.f, 1.f, 0.f};  // view z: world z
  constexpr uint16_t BEFORE = 12345;  // what the signal held
  constexpr uint16_t OPEN = 0x4000;   // half 2
  constexpr double TOLERANCE = 0.004;
  constexpr double TEXEL_TOLERANCE = 0.002;
  constexpr uint32_t FRAME = 13;  // 5 of 8, 1 of 4: each cycle another slice
  constexpr uint32_t RAYS = 4;
  uint32_t failures = 0;
  for (const Run& run : runs) {
    if (argc > 3 && run.name != argv[3]) continue;
    const std::vector<uint16_t> before(size_t{WIDTH} * HEIGHT, BEFORE);
    fill(ambient_signal.Get(), before.data(), 2);
    CHECK(execute());
    CHECK(turn_solid(run.at_place));
    grass_reach = run.every_ray ? std::numeric_limits<double>::infinity() : GRASS_REACH;
    Pass* const pass = run.amd ? &amd_trace : &trace;
    std::map<std::string, ID3D12Resource*> bound = {{"scene", run.every_ray ? swaying_tlas.Get() : tlas.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()},
                                                    {"guide_normals", guide_normals.Get()}, {"ambient", ambient.Get()}, {"ambient_signal", ambient_signal.Get()},
                                                    {"geo_normals", run.at_place ? drawn_normals.Get() : nullptr}};
    if (!run.amd) bound["sun_blue_noise"] = run.mask ? mask.Get() : nullptr;  // AMD's build reads none: its rays are white
    bind_pass(pass, bound);
    set_uint(pass, "Settings", "frame", FRAME);
    set_uint(pass, "Settings", "flags", AMBIENT_OCCLUSION | NRD_AMBIENT | run.flags);
    set_float(pass, "Settings", "ambient_range", run.range);
    set_uint(pass, "Settings", "ambient_rays", RAYS);
    set_uint(pass, "Settings", "width", WIDTH);
    set_uint(pass, "Settings", "height", HEIGHT);
    set_uint(pass, "Settings", "settings_last", run.every_ray ? EVERY_RAY : 0u);
    set_constant(pass, "Paths", "view_projection", VIEW_PROJECTION.data(), sizeof(VIEW_PROJECTION));
    set_uint(pass, "Paths", "path_flags", run.path_flags);
    CHECK(dispatch(pass, WIDTH, HEIGHT));
    const std::vector<uint8_t> shown = read(ambient.Get(), 1);
    const std::vector<uint8_t> signal_bytes = read(ambient_signal.Get(), 2);
    std::vector<uint16_t> signal(size_t{WIDTH} * HEIGHT);
    std::memcpy(signal.data(), signal_bytes.data(), signal_bytes.size());
    const bool written = (run.path_flags & PATH_AO_SIGNAL) != 0u;
    const bool open_share = (run.path_flags & PATH_AO_OPEN_SHARE) != 0u;
    const bool guides = (run.path_flags & PATH_GUIDES) != 0u && !open_share;
    const bool quarter = (run.flags & AMBIENT_QUARTER) != 0u;
    const bool blue_noise = run.mask && !run.amd && (run.flags & RECONSTRUCTED) == 0u;
    const auto reach_of = [&](size_t index) { return run.range + (((run.path_flags & PATH_AO_NRD_PARAMETERS) != 0u) ? 0.1 * patches[index].depth : 0.0); };
    const auto normal_of = [&](size_t index) { return Hemisphere(patches[index], guides, Scale(Centre(index), -1.0)); };
    const auto expect_all = [&](Form form) {
      std::vector<std::future<double>> means;
      for (size_t index = 0; index < patches.size(); ++index) {
        means.push_back(std::async(std::launch::async, [&, index] { return Expected(patches[index], normal_of(index), form, reach_of(index), camera_distance(index), run.at_place); }));
      }
      std::vector<double> values;
      for (std::future<double>& mean : means) values.push_back(mean.get());
      return values;
    };
    const std::vector<double> integrals = expect_all(open_share ? Form::OPEN_SHARE : (run.amd ? Form::AMD_NRD : Form::NRD));
    const std::vector<double> amd_shown = run.amd ? expect_all(Form::AMD) : integrals;
    for (size_t index = 0; index < patches.size(); ++index) {
      const Patch& patch = patches[index];
      if (patch.sun_alone) continue;
      const Vec3 normal = normal_of(index);
      const double reach = reach_of(index);
      double own_sum = 0.0;
      uint64_t own_count = 0;
      double expected = integrals[index];
      double sum = 0.0;
      double shown_sum = 0.0;
      uint64_t count = 0;
      uint64_t uneven = 0;     // quarter rate: texels unlike their block's first
      uint64_t unwritten = 0;  // the signal as it was (a value a ray's mean can also have: a few)
      uint64_t off = 0;        // texels unlike their own expected value
      uint64_t open = 0;       // texels at 2
      uint64_t fractions = 0;  // values R8 has not
      std::set<uint16_t> values;
      // The columns' edges left out: their depth normals and planes cross two patches.
      for (uint32_t y = 2; y < HEIGHT - 2; ++y) {
        for (uint32_t x = static_cast<uint32_t>(index) * column + 2; x < (index + 1) * column - 2; ++x) {
          const size_t texel = (size_t{y} * WIDTH) + x;
          const double half_signal = 0.5 * DirectX::PackedVector::XMConvertHalfToFloat(signal[texel]);
          sum += half_signal;
          shown_sum += shown[texel] / 255.0;
          ++count;
          values.insert(signal[texel]);
          open += (signal[texel] == OPEN) ? 1u : 0u;
          fractions += (std::abs((half_signal * 255.0) - std::round(half_signal * 255.0)) > 0.1) ? 1u : 0u;  // a half's own rounding: 0.06
          // Where the G-buffer has the normal: the depth's own is a few degrees off texel by texel on a tilted patch at 4K
          // (its positions' last bits), which moves single texels, not the mean.
          if (written && blue_noise && guides && Dot(patch.guide, patch.guide) > 0.5) {
            // At a quarter rate the block's pixel of this frame traced for its four.
            const size_t traced = quarter ? ((size_t{(y & ~1u) + ((FRAME >> 1) & 1u)} * WIDTH) + (x & ~1u) + (FRAME & 1u)) : texel;
            const Vec3 at = Add(Vec3{position_texels[traced][0], position_texels[traced][1], position_texels[traced][2]}, Scale(Centre(index), -1.0));
            const double own = Texel(patch, normal, reach, camera_distance(index), at, quarter ? (x >> 1) : x, quarter ? (y >> 1) : y,
                                     static_cast<uint32_t>(traced % WIDTH), static_cast<uint32_t>(traced / WIDTH), FRAME, RAYS, run.at_place);
            off += (std::abs(half_signal - own) > TEXEL_TOLERANCE) ? 1u : 0u;
            own_sum += own;
            ++own_count;
          }
          unwritten += (signal[texel] == BEFORE) ? 1u : 0u;
          uneven += (signal[texel] != signal[(size_t{y & ~1u} * WIDTH) + (x & ~1u)]) ? 1u : 0u;
        }
      }
      const double mean = sum / static_cast<double>(count);
      const double shown_mean = shown_sum / static_cast<double>(count);
      // Against the integral where the rays are white. Under this test's own mask one frame's rays are 128 x 128 cells of
      // it, whose mean is not the integral's (0.003 to 0.005 off beside a blade): there the mean of the texels' own values.
      const double integral = expected;
      if (own_count == count) expected = own_sum / static_cast<double>(count);
      const bool held = written ? (std::abs(mean - expected) <= TOLERANCE && std::abs(mean - integral) <= 2.0 * TOLERANCE && unwritten < count / 1000) : (unwritten == count);
      const bool even = !written || (uneven == 0) == (quarter || values.size() == 1);
      const bool fine = !written || patch.planes.empty() || expected > 0.999 || fractions > (count - open) / 2;
      const bool ok = held && even && fine && off < count / 500 && std::abs(shown_mean - (run.amd ? amd_shown[index] : expected)) <= TOLERANCE + 1.0 / 510.0;
      std::printf("%s %s/%s: signal %.4f, shown %.4f, expected %.4f (reach %.2f m), %zu values, %llu of %llu texels off\n", ok ? "ok  " : "FAIL", run.name.c_str(), patch.name.c_str(),
                  mean, shown_mean, expected, reach, values.size(), static_cast<unsigned long long>(off), static_cast<unsigned long long>(count));
      failures += ok ? 0u : 1u;
    }
  }

  // A square 2 m wide around the origin, facing z: the torch's cards and the blades, each an instance of it.
  constexpr std::array<std::array<float, 3>, 6> CARD = {{{-1.f, -1.f, 0.f}, {1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, 1.f, 0.f}}};
  kept.push_back(upload(CARD.data(), sizeof(CARD)));
  const D3D12_RAYTRACING_GEOMETRY_DESC card_geometry = {
      .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
      .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
      .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = 6, .VertexBuffer = {.StartAddress = kept.back()->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
  const ComPtr<ID3D12Resource> card_structure = structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &card_geometry});
  // Cards that let every ray through (their record says smoke, rt_scene.hlsli AlphaPasses) one behind the other toward the camera from
  // `first` on, then one that stops it: more than a ray with a cap of 64 or 256 would ask (past them the last card is culled with the others).
  constexpr uint32_t DEEP_CARDS = 4000;
  constexpr std::array<std::array<uint32_t, 4>, 2> RECORDS = {{{}, {0u, 0u, 4u << 16, 0u}}};
  const ComPtr<ID3D12Resource> records = upload(RECORDS.data(), sizeof(RECORDS));
  const auto deep_cards = [&](const Vec3& first, double half, uint8_t card) {
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> cards;
    for (uint32_t index = 0; index <= DEEP_CARDS; ++index) {
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = (index < DEEP_CARDS) ? 1u : 0u, .InstanceMask = card, .Flags = D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE, .AccelerationStructure = card_structure->GetGPUVirtualAddress()};
      instance.Transform[0][0] = instance.Transform[1][1] = static_cast<float>(half);
      instance.Transform[2][2] = 1.f;
      instance.Transform[0][3] = static_cast<float>(first.x);
      instance.Transform[1][3] = static_cast<float>(first.y);
      instance.Transform[2][3] = static_cast<float>(first.z - (index * 0.00005));
      cards.push_back(instance);
    }
    return cards;
  };


  // The sun under SIGMA: the nearest thing met, and the same bits from the build without NRD_AO_HIT_DISTANCE (rt_pt_primary has no
  // other one, and can be asked for SIGMA's distance too).
  if (argc <= 3 || std::string(argv[3]) == "sun" || std::string(argv[3]) == "sun_cards" || std::string(argv[3]) == "sun_every_ray") {
    constexpr std::array<std::array<float, 4>, 3> SUN_BEHIND_CAMERA = {{{0.f, 0.f, -1.f, 1.f}}};
    fill(sun.Get(), SUN_BEHIND_CAMERA.data(), 16);
    CHECK(execute());
    const ComPtr<ID3D12Resource> sun_rays = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
    // `smoke`: the smoke's scene (nullptr: none in the frame).
    const auto sun_texels = [&](Pass* pass, ID3D12Resource* smoke, ID3D12Resource* scene = nullptr, uint32_t settings_last = 0u) {
      std::map<std::string, ID3D12Resource*> bound = {{"scene", (scene != nullptr) ? scene : tlas.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()},
                                                      {"sun_rays", sun_rays.Get()}, {"sun_blue_noise", mask.Get()}};
      if (smoke != nullptr) bound["smoke_scene"] = smoke;
      bind_pass(pass, bound);
      set_uint(pass, "Settings", "frame", FRAME);
      set_uint(pass, "Settings", "flags", SUN_SHADOWS | NRD_SUN | ((smoke != nullptr) ? SMOKE_MET : 0u));
      set_float(pass, "Settings", "sun_cone", 0.005f);
      set_uint(pass, "Settings", "width", WIDTH);
      set_uint(pass, "Settings", "height", HEIGHT);
      set_uint(pass, "Settings", "settings_last", settings_last);
      set_constant(pass, "Paths", "view_projection", VIEW_PROJECTION.data(), sizeof(VIEW_PROJECTION));  // the rays' start takes the depth buffer's error from it
      dispatch(pass, WIDTH, HEIGHT);
      const std::vector<uint8_t> bytes = read(sun_rays.Get(), 8);
      std::vector<std::array<float, 2>> texels(size_t{WIDTH} * HEIGHT);
      std::memcpy(texels.data(), bytes.data(), bytes.size());
      return texels;
    };
    // The distance a ray has made to what stands `before` patch `index`: it starts off its surface toward the sun by a quarter of a pixel and
    // twice the depth buffer's error there: 4 steps of its 24 bits at VIEW_PROJECTION's near plane of 0.5 m, 16 of float32's; nearer than
    // 60 m a second quarter of a pixel along the normal (rt_camera.hlsli PixelRayStart, rt_start_place.hlsli DepthPlaceError).
    const auto sun_distance = [&](size_t index, double before) {
      const double away = camera_distance(index);
      return before - (((away < 60.0) ? 0.5 : 0.25) * patches[index].depth * 2.0 / HEIGHT)
             - (2.0 * ((away * away * (4.0 / 16777216.0) / 0.5) + (away * (16.0 / 8388608.0))));
    };
    Pass plain_build;
    std::vector<std::array<float, 2>> one;
    std::vector<std::array<float, 2>> plain;
    if (argc <= 3 || std::string(argv[3]) == "sun") {
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &plain_build));
      one = sun_texels(&trace, nullptr);
      plain = sun_texels(&plain_build, nullptr);
    }
    for (size_t index = 0; !one.empty() && index < patches.size(); ++index) {
      uint64_t count = 0;
      uint64_t lit_unlike = 0;
      uint64_t distance_unlike = 0;
      uint64_t off = 0;
      double lit = 0.0;
      double distance = 0.0;
      const double nearest = sun_distance(index, patches[index].sun_at);
      for (uint32_t y = 2; y < HEIGHT - 2; ++y) {
        for (uint32_t x = static_cast<uint32_t>(index) * column + 2; x < (index + 1) * column - 2; ++x) {
          const size_t texel = (size_t{y} * WIDTH) + x;
          ++count;
          lit += one[texel][0];
          distance += one[texel][1];
          lit_unlike += (one[texel][0] != plain[texel][0]) ? 1u : 0u;
          distance_unlike += (std::abs(one[texel][1] - plain[texel][1]) > 1e-4f * std::max(1.f, plain[texel][1])) ? 1u : 0u;
          if (patches[index].sun_at != 0.0) off += (one[texel][0] != 0.f || std::abs(one[texel][1] - nearest) > 0.002) ? 1u : 0u;
        }
      }
      const bool ok = lit_unlike == 0 && distance_unlike == 0 && off == 0;
      std::printf("%s sun/%s: lit %.4f, blocker %.4f m (asked: %.4f); against the plain build: lit unlike %llu, distance unlike %llu; not the nearest thing %llu of %llu texels\n",
                  ok ? "ok  " : "FAIL", patches[index].name.c_str(), lit / static_cast<double>(count), distance / static_cast<double>(count),
                  (patches[index].sun_at != 0.0) ? nearest : 0.0, static_cast<unsigned long long>(lit_unlike), static_cast<unsigned long long>(distance_unlike),
                  static_cast<unsigned long long>(off), static_cast<unsigned long long>(count));
      failures += ok ? 0u : 1u;
    }
    // The sun-only cards in the smoke's scene (rt_scene.hlsli SmokeTransmittance), before a patch with nothing else before it: 70 clear
    // ones, with a solid one behind them and without.
    if (argc <= 3 || std::string(argv[3]) == "sun_cards") {
      constexpr double SOLID_CARD = 0.6;
      const size_t index = static_cast<size_t>(std::find_if(patches.begin(), patches.end(), [](const Patch& patch) { return patch.name == "solid_at_90"; }) - patches.begin());
      Corners clear;
      add_clear(&clear, index, {.normal = BACK, .away = 0.3, .clear = 70});
      Corners solid;
      add_square(&solid, {.middle = Add(Centre(index), Scale(BACK, SOLID_CARD)), .normal = BACK, .half = PLANE_HALF});
      std::vector<D3D12_RAYTRACING_INSTANCE_DESC> cards = {make_instance(clear, SOLIDS, false, true), make_instance(solid, SOLIDS, false, false)};
      const ComPtr<ID3D12Resource> with_solid = make_scene(cards);
      cards.pop_back();
      const ComPtr<ID3D12Resource> without = make_scene(cards);
      const std::vector<std::array<float, 2>> dark = sun_texels(&trace, with_solid.Get());
      const std::vector<std::array<float, 2>> open = sun_texels(&trace, without.Get());
      const double nearest = sun_distance(index, SOLID_CARD);
      uint64_t count = 0;
      uint64_t dark_off = 0;
      uint64_t open_off = 0;
      double distance = 0.0;
      double lit = 0.0;
      for (uint32_t y = 2; y < HEIGHT - 2; ++y) {
        for (uint32_t x = static_cast<uint32_t>(index) * column + 2; x < (index + 1) * column - 2; ++x) {
          const size_t texel = (size_t{y} * WIDTH) + x;
          ++count;
          distance += dark[texel][1];
          lit += open[texel][0];
          dark_off += (dark[texel][0] != 0.f || std::abs(dark[texel][1] - nearest) > 0.002) ? 1u : 0u;
          open_off += (open[texel][0] != 1.f || open[texel][1] != 0.f) ? 1u : 0u;
        }
      }
      const bool ok = dark_off == 0 && open_off == 0;
      std::printf("%s sun_cards/%s: behind a solid card %llu texels off, blocker %.4f m (asked: %.4f); behind clear ones alone %llu off, lit %.4f; of %llu texels\n", ok ? "ok  " : "FAIL",
                  patches[index].name.c_str(), static_cast<unsigned long long>(dark_off), distance / static_cast<double>(count), nearest, static_cast<unsigned long long>(open_off),
                  lit / static_cast<double>(count), static_cast<unsigned long long>(count));
      failures += ok ? 0u : 1u;
    }
    // Every Ray leaves the sun alone: its grass has a ray of its own, 40 m long, so blades 45 m on stop neither step's.
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> far_blades = instances;
    for (D3D12_RAYTRACING_INSTANCE_DESC instance : instances) {
      if (instance.InstanceMask != PLACED_GRASS) continue;
      instance.Transform[2][3] = -45.f;
      far_blades.push_back(instance);
    }
    if (plain_build.pipeline == nullptr) CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &plain_build));
    const ComPtr<ID3D12Resource> far_scene = make_scene(far_blades);
    const std::array<std::vector<std::array<float, 2>>, 2> lower = {sun_texels(&trace, nullptr, far_scene.Get()), sun_texels(&plain_build, nullptr, far_scene.Get())};
    const std::array<std::vector<std::array<float, 2>>, 2> every = {sun_texels(&trace, nullptr, far_scene.Get(), EVERY_RAY), sun_texels(&plain_build, nullptr, far_scene.Get(), EVERY_RAY)};
    for (size_t index = 0; index < patches.size(); ++index) {
      uint64_t unlike = 0;
      double lit = 0.0;
      uint64_t count = 0;
      for (uint32_t y = 2; y < HEIGHT - 2; ++y) {
        for (uint32_t x = static_cast<uint32_t>(index) * column + 2; x < (index + 1) * column - 2; ++x) {
          const size_t texel = (size_t{y} * WIDTH) + x;
          for (size_t form = 0; form < 2; ++form) unlike += (std::memcmp(&lower[form][texel], &every[form][texel], sizeof(lower[form][texel])) != 0) ? 1u : 0u;
          lit += every[0][texel][0];
          ++count;
        }
      }
      // This one is in the open: a scene all in shade could not show a ray that meets the far blades.
      const bool ok = unlike == 0 && (patches[index].name != "solid_with_grass_behind" || lit > 0.99 * static_cast<double>(count));
      std::printf("%s sun_every_ray/%s: %llu texels unlike the lower step's, lit %.4f\n", ok ? "ok  " : "FAIL", patches[index].name.c_str(),
                  static_cast<unsigned long long>(unlike), lit / static_cast<double>(count));
      failures += ok ? 0u : 1u;
    }
  }

  if (argc <= 3 || std::string(argv[3]) == "torch") {
    struct Kind {
      const char* name;
      const wchar_t* define;
      const wchar_t* conservative = nullptr;
    };
    const ComPtr<ID3D12Resource> answers = texture(8, 8, DXGI_FORMAT_R32G32B32A32_FLOAT);
    for (const Kind& kind : {Kind{"list", L"PROBE_LIST"}, Kind{"rtxdi_quick", L"PROBE_DI", L"DI_CONSERVATIVE"}, Kind{"rtxdi_last", L"PROBE_DI"}, Kind{"fog", L"PROBE_FOG"}}) {
      Pass probe;
      std::vector<std::wstring> defines = {kind.define};
      if (kind.define == std::wstring(L"PROBE_DI")) defines.insert(defines.end(), {L"PATH_REGIR", L"PATH_DI"});
      if (kind.conservative != nullptr) defines.push_back(kind.conservative);
      CHECK(make_pass(L"test\\tw_nrd_ao\\grass_probe.hlsl", defines, &probe));
      const auto ask = [&](ID3D12Resource* scene, uint32_t word) {
        constexpr std::array<float, 4> TORCH = {0.f, 0.f, 10.f, 5.f};
        constexpr std::array<float, 4> WHITE = {1.f, 1.f, 1.f, 0.f};
        std::map<std::string, ID3D12Resource*> bound = {{"scene", scene}, {"probe_answers", answers.Get()}};
        if (kind.conservative == nullptr) bound["records"] = records.Get();
        bind_pass(&probe, bound);
        set_uint(&probe, "Settings", "settings_last", word);
        set_uint(&probe, "Lights", "light_count", 1u);
        set_constant(&probe, "Lights", "lights", TORCH.data(), sizeof(TORCH));
        set_constant(&probe, "Lights", "light_colours", WHITE.data(), sizeof(WHITE));
        std::array<std::array<float, 4>, 64> texels = {};  // not dispatched: no answer, which counts as wrong
        if (!dispatch(&probe, 8, 8)) return texels;
        const std::vector<uint8_t> bytes = read(answers.Get(), 16);
        std::memcpy(texels.data(), bytes.data(), sizeof(texels));
        return texels;
      };
      uint32_t wrong = 0;
      uint32_t still_met = 0;
      // 0x02, the smoke's: among the rays' instances at neither step.
      for (const uint8_t card : {SOLIDS, uint8_t{0x02}, LEAVES, PLACED_GRASS, SWAYING_GRASS, STILL_COPY}) {
        D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = card, .AccelerationStructure = card_structure->GetGPUVirtualAddress()};
        instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
        instance.Transform[2][3] = 10.25f;  // halfway between the torch and the places
        const ComPtr<ID3D12Resource> scene = make_scene({instance});
        for (const uint32_t word : {0u, EVERY_RAY, 0xFD000000u}) {
          const std::array<std::array<float, 4>, 64> texels = ask(scene.Get(), word);
          const bool blocked = (((word == 0u) ? 0xC5u : (word >> 24)) & card) != 0u;
          const auto unlike = static_cast<uint32_t>(std::count_if(texels.begin(), texels.end(), [&](const auto& texel) { return texel[3] != 1.f || (texel[0] == 0.f) != blocked; }));
          if (word == 0xFD000000u) {
            still_met += (card == STILL_COPY && unlike == 0) ? 1u : 0u;  // the wrong byte, which must show
          } else {
            wrong += unlike;
          }
        }
      }
      const bool ok = wrong == 0 && still_met == 1;
      std::printf("%s torch/%s: %u of 768 answers wrong; the still copy named by the byte 0xFD: %s\n", ok ? "ok  " : "FAIL", kind.name, wrong, (still_met == 1) ? "met" : "not met");
      failures += ok ? 0u : 1u;
      if (kind.conservative != nullptr) continue;  // its ray culls every card with an alpha test
      // The deep cards between the torch and the places: a ray that meets such cards asks them all, the leaves' at both steps, the grass's at Every Ray alone.
      uint32_t deep_wrong = 0;
      for (const uint8_t card : {SWAYING_GRASS, LEAVES}) {
        const ComPtr<ID3D12Resource> scene = make_scene(deep_cards({0.0, 0.0, 10.4}, 1.0, card));
        for (const uint32_t word : {0u, EVERY_RAY}) {
          const std::array<std::array<float, 4>, 64> texels = ask(scene.Get(), word);
          deep_wrong += static_cast<uint32_t>(std::ranges::count_if(texels, [&](const auto& texel) { return texel[3] != 1.f || (texel[0] == 0.f) != (word != 0u || card == LEAVES); }));
        }
      }
      std::printf("%s torch/%s_deep: %u of 256 answers wrong behind %u cards that let the ray through and one that does not\n", (deep_wrong == 0) ? "ok  " : "FAIL", kind.name, deep_wrong, DEEP_CARDS);
      failures += (deep_wrong == 0) ? 0u : 1u;
    }
    // The same for the ambient's rays, by hit distance and by the open share: 64 texels of the first patch, under cards 1 km wide.
    const ComPtr<ID3D12Resource> scene = make_scene(deep_cards(Add(Centre(0), {0.0, 0.0, -2.0}), 500.0, SWAYING_GRASS));
    for (const bool share : {false, true}) {
      uint32_t wrong = 0;
      for (const uint32_t word : {0u, EVERY_RAY}) {
        bind_pass(&trace, {{"scene", scene.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()}, {"ambient", ambient.Get()}, {"sun_blue_noise", mask.Get()}, {"records", records.Get()}});
        set_uint(&trace, "Settings", "frame", FRAME);
        set_uint(&trace, "Settings", "flags", AMBIENT_OCCLUSION | NRD_AMBIENT);
        set_float(&trace, "Settings", "ambient_range", 1000.f);  // a hit 2 m away counts as next to nothing
        set_uint(&trace, "Settings", "ambient_rays", RAYS);
        set_uint(&trace, "Settings", "width", WIDTH);
        set_uint(&trace, "Settings", "height", HEIGHT);
        set_uint(&trace, "Settings", "settings_last", word);
        set_constant(&trace, "Paths", "view_projection", VIEW_PROJECTION.data(), sizeof(VIEW_PROJECTION));
        set_uint(&trace, "Paths", "path_flags", share ? PATH_AO_OPEN_SHARE : 0u);
        CHECK(dispatch(&trace, 16, 16));
        const std::vector<uint8_t> shown = read(ambient.Get(), 1);
        for (uint32_t y = 2; y < 10; ++y) {
          for (uint32_t x = 2; x < 10; ++x) {
            const uint8_t value = shown[(size_t{y} * WIDTH) + x];
            wrong += ((word == 0u) ? (value >= 250) : (value <= 25)) ? 0u : 1u;
          }
        }
      }
      std::printf("%s torch/ambient_%s_deep: %u of 128 texels wrong\n", (wrong == 0) ? "ok  " : "FAIL", share ? "share" : "distance", wrong);
      failures += (wrong == 0) ? 0u : 1u;
    }
  }

  if (argc <= 3 || std::string(argv[3]) == "blades") {
    constexpr std::array<double, 3> WIDTHS = {0.02, 0.05, 0.3};
    constexpr std::array<double, 3> DEPTHS = {5.0, 30.0, 60.0};
    constexpr double HALF_HEIGHT = 0.3;
    constexpr uint32_t PROBE_SIZE = 1152;  // 147456 rays of each kind a blade
    const Vec3 side = LEANING;
    const Vec3 across = Normalize(Cross(UP, side));
    std::array<std::array<float, 4>, 9> middles = {};
    std::array<std::array<float, 4>, 9> sides = {};
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> drawn;
    for (uint32_t blade = 0; blade < 9; ++blade) {
      const double half_width = WIDTHS[blade % 3] / 2.0;
      const Vec3 middle = {3.0 * ((blade % 3) - 1.0), 0.4, DEPTHS[blade / 3]};
      middles[blade] = {static_cast<float>(middle.x), static_cast<float>(middle.y), static_cast<float>(middle.z), static_cast<float>(half_width)};
      sides[blade] = {static_cast<float>(side.x), static_cast<float>(side.y), static_cast<float>(side.z), static_cast<float>(HALF_HEIGHT)};
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = blade, .InstanceMask = SWAYING_GRASS, .AccelerationStructure = card_structure->GetGPUVirtualAddress()};
      const std::array<Vec3, 4> columns = {Scale(across, half_width), Scale(UP, HALF_HEIGHT), side, middle};
      for (size_t axis = 0; axis < 4; ++axis) {
        instance.Transform[0][axis] = static_cast<float>(columns[axis].x);
        instance.Transform[1][axis] = static_cast<float>(columns[axis].y);
        instance.Transform[2][axis] = static_cast<float>(columns[axis].z);
      }
      drawn.push_back(instance);
    }
    const auto moved = [&](double metres) {
      std::vector<D3D12_RAYTRACING_INSTANCE_DESC> all = drawn;
      for (D3D12_RAYTRACING_INSTANCE_DESC& instance : all) {
        instance.Transform[0][3] += static_cast<float>(side.x * metres);
        instance.Transform[2][3] += static_cast<float>(side.z * metres);
      }
      return all;
    };
    Pass probe;
    CHECK(make_pass(L"test\\tw_nrd_ao\\grass_probe.hlsl", {}, &probe));
    const ComPtr<ID3D12Resource> counts = texture(3, 9, DXGI_FORMAT_R32_UINT);
    // Each blade's share of a torch's rays and of the ambient's that meet the blade itself first.
    const auto own_hits = [&](const std::vector<D3D12_RAYTRACING_INSTANCE_DESC>& all, uint32_t word) {
      constexpr std::array<uint32_t, 27> NONE = {};
      const ComPtr<ID3D12Resource> scene = make_scene(all);
      fill(counts.Get(), NONE.data(), 4);
      execute();
      bind_pass(&probe, {{"scene", scene.Get()}, {"probe_counts", counts.Get()}});
      set_uint(&probe, "Settings", "frame", FRAME);
      set_uint(&probe, "Settings", "settings_last", word);
      set_constant(&probe, "Blades", "blade_middle", middles.data(), sizeof(middles));
      set_constant(&probe, "Blades", "blade_side", sides.data(), sizeof(sides));
      dispatch(&probe, PROBE_SIZE, PROBE_SIZE);
      const std::vector<uint8_t> bytes = read(counts.Get(), 4);
      std::array<std::array<uint32_t, 3>, 9> met = {};
      std::memcpy(met.data(), bytes.data(), sizeof(met));
      std::array<std::array<double, 2>, 9> shares = {};
      for (size_t blade = 0; blade < 9; ++blade) {
        for (size_t kind = 0; kind < 2; ++kind) shares[blade][kind] = (met[blade][0] != 0u) ? static_cast<double>(met[blade][kind + 1]) / met[blade][0] : -1.0;
      }
      return shares;
    };
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> with_still = drawn;
    for (D3D12_RAYTRACING_INSTANCE_DESC instance : moved(0.03)) {
      instance.InstanceMask = STILL_COPY;
      with_still.push_back(instance);
    }
    const auto same = own_hits(with_still, EVERY_RAY);
    const auto off = own_hits(moved(0.01), EVERY_RAY);
    const auto still = own_hits(with_still, 0xFD000000u);
    CHECK(device->GetDeviceRemovedReason() == S_OK);
    for (size_t blade = 0; blade < 9; ++blade) {
      const bool ok = same[blade][0] >= 0.0 && same[blade][0] <= 0.01 && same[blade][1] <= 0.01 && off[blade][0] >= 0.05 && off[blade][1] >= 0.05;
      std::printf("%s blades/%.0f cm at %.0f m: own blade first %.2f %% of a torch's rays, %.2f %% of the ambient's; fault, traced 1 cm off: %.2f %%, %.2f %%\n", ok ? "ok  " : "FAIL",
                  WIDTHS[blade % 3] * 100.0, DEPTHS[blade / 3], same[blade][0] * 100.0, same[blade][1] * 100.0, off[blade][0] * 100.0, off[blade][1] * 100.0);
      failures += ok ? 0u : 1u;
    }
    for (size_t depth = 0; depth < 3; ++depth) {
      const double torch = (still[depth * 3][0] + still[depth * 3 + 1][0] + still[depth * 3 + 2][0]) / 3.0;
      const bool ok = torch >= 0.04 || depth == 2;
      std::printf("%s blades/fault, the still copies 3 cm off met too, at %.0f m: %.2f %% of a torch's rays\n", ok ? "ok  " : "FAIL", DEPTHS[depth], torch * 100.0);
      failures += ok ? 0u : 1u;
    }
  }

  // The half-size pass.
  constexpr double HALF_RANGE = 10.0;
  constexpr uint32_t HALF_RAYS = 64;
  constexpr uint32_t AO_GUIDES = 4u;  // rt_ao_half.hlsli
  Pass half;
  Pass half_one_start;
  struct HalfRun {
    std::string name;
    bool grass = true;
    bool at_place = false;
    bool every = false;
    bool every_ray = false;
  };
  Pass every_pixel;
  for (const auto& [run, grass, at_place, every, every_ray] : {HalfRun{.name = "half"}, HalfRun{.name = "half_no_grass", .grass = false}, HalfRun{.name = "half_drawn", .at_place = true},
                                                    HalfRun{.name = "every", .every = true}, HalfRun{.name = "every_no_grass", .grass = false, .every = true}, HalfRun{.name = "every_drawn", .at_place = true, .every = true},
                                                    HalfRun{.name = "half_every_ray", .every_ray = true}}) {
    if (argc > 3 && run != argv[3]) continue;
    CHECK(turn_solid(at_place));
    grass_reach = every_ray ? std::numeric_limits<double>::infinity() : GRASS_REACH;
    if (half.pipeline == nullptr) {
      CHECK(make_pass(L"rt_ao_half.hlsl", {}, &half));
      CHECK(make_pass(L"rt_ao_half.hlsl", {L"MUTANT_AO_HALF_ONE_START"}, &half_one_start));
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &every_pixel));
      // Each patch's distances from its own camera.
      std::vector<std::array<float, 4>> own = position_texels;
      for (size_t texel = 0; texel < own.size(); ++texel) {
        const Vec3 at = {own[texel][0] - Centre(texel % WIDTH / column).x, own[texel][1], own[texel][2]};
        own[texel][3] = static_cast<float>(std::sqrt(Dot(at, at)));
      }
      fill(positions.Get(), own.data(), 16);
      CHECK(execute());
    }
    // Without the clear leaves: 64 rays a texel through 300 of them would be one very long piece of work.
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> seen;
    std::copy_if(instances.begin(), instances.end(), std::back_inserter(seen), [&, with_grass = grass](const auto& instance) {
      return (with_grass || instance.InstanceMask != PLACED_GRASS) && (instance.InstanceMask != LEAVES || instance.InstanceContributionToHitGroupIndex != CLEAR_INSTANCE);
    });
    const ComPtr<ID3D12Resource> half_scene = make_scene(every_ray ? swaying : seen);
    const uint32_t half_width = WIDTH / 2;
    const uint32_t half_height = HEIGHT / 2;
    const ComPtr<ID3D12Resource> ao_raw = texture(half_width, half_height, DXGI_FORMAT_R16_UNORM);
    // The rays' own mean: the add-on's R8 shows .4982 for .5 ("nvidia/solid_at_90").
    const ComPtr<ID3D12Resource> every_ambient = every ? texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_UNORM) : nullptr;
    for (size_t index = 0; index < patches.size(); ++index) {
      const Patch& patch = patches[index];
      if (patch.sun_alone) continue;
      const std::array<std::array<float, 4>, 3> camera = {{{}, {static_cast<float>(Centre(index).x), 0.f, 0.f, 1.f}, {}}};
      const auto texels = [&, normals = at_place ? drawn_normals.Get() : nullptr, settings_last = every_ray ? EVERY_RAY : 0u](Pass* pass) {
        fill(sun.Get(), camera.data(), 16);
        execute();
        bind_pass(pass, {{"scene", half_scene.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()}, {"guide_normals", guide_normals.Get()}, {"ao_raw", ao_raw.Get()}, {"geo_normals", normals}});
        set_uint(pass, "Settings", "frame", FRAME);
        set_float(pass, "Settings", "ambient_range", static_cast<float>(HALF_RANGE));
        set_uint(pass, "Settings", "ambient_rays", HALF_RAYS);
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "settings_last", settings_last);
        set_constant(pass, "Paths", "view_projection", VIEW_PROJECTION.data(), sizeof(VIEW_PROJECTION));
        set_uint(pass, "AoHalf", "half_width", half_width);
        set_uint(pass, "AoHalf", "half_height", half_height);
        set_uint(pass, "AoHalf", "ao_form", AO_GUIDES);
        dispatch(pass, half_width, half_height);
        const std::vector<uint8_t> bytes = read(ao_raw.Get(), 2);
        std::vector<uint16_t> values(size_t{half_width} * half_height);
        std::memcpy(values.data(), bytes.data(), bytes.size());
        return values;
      };
      // Every pixel's, the texels in the half-size grid's order: the first of each 2 x 2.
      const auto every_texels = [&, normals = at_place ? drawn_normals.Get() : nullptr] {
        fill(sun.Get(), camera.data(), 16);
        execute();
        bind_pass(&every_pixel, {{"scene", half_scene.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()}, {"guide_normals", guide_normals.Get()}, {"ambient", every_ambient.Get()}, {"geo_normals", normals}});
        set_uint(&every_pixel, "Settings", "flags", AMBIENT_OCCLUSION | RECONSTRUCTED | PART_AMBIENT | NRD_AMBIENT);  // the last: no history
        set_uint(&every_pixel, "Settings", "frame", FRAME);
        set_float(&every_pixel, "Settings", "ambient_range", static_cast<float>(HALF_RANGE));
        set_uint(&every_pixel, "Settings", "ambient_rays", HALF_RAYS);
        set_uint(&every_pixel, "Settings", "width", WIDTH);
        set_uint(&every_pixel, "Settings", "height", HEIGHT);
        set_constant(&every_pixel, "Paths", "view_projection", VIEW_PROJECTION.data(), sizeof(VIEW_PROJECTION));
        set_uint(&every_pixel, "Paths", "path_flags", PATH_GUIDES);
        dispatch(&every_pixel, WIDTH, HEIGHT);
        const std::vector<uint8_t> bytes = read(every_ambient.Get(), 2);
        std::vector<uint16_t> values(size_t{half_width} * half_height);
        for (size_t texel = 0; texel < values.size(); ++texel) std::memcpy(&values[texel], bytes.data() + (2 * (((texel / half_width) * 2 * WIDTH) + ((texel % half_width) * 2))), 2);
        return values;
      };
      const std::vector<uint16_t> shown = every ? every_texels() : texels(&half);
      const std::vector<uint16_t> one_start = every ? shown : texels(&half_one_start);
      CHECK(device->GetDeviceRemovedReason() == S_OK);
      double sum = 0.0;
      double one_start_sum = 0.0;
      uint64_t count = 0;
      uint64_t unlike = 0;
      for (uint32_t y = 2; y < half_height - 2; ++y) {
        for (uint32_t x = (static_cast<uint32_t>(index) * column / 2) + 2; x < (index + 1) * column / 2 - 2; ++x) {
          const size_t texel = (size_t{y} * half_width) + x;
          sum += shown[texel] / 65535.0;
          one_start_sum += one_start[texel] / 65535.0;
          unlike += (shown[texel] != one_start[texel]) ? 1u : 0u;
          ++count;
        }
      }
      const double mean = sum / static_cast<double>(count);
      double expected = ExpectedHalf(patch, Hemisphere(patch, true, BACK), HALF_RANGE, grass, at_place);
      if (patch.name == "solid_at_45") CHECK(std::abs(expected - ((1.0 + std::cos(PI / 4.0)) / 2.0)) < 0.001);
      if (patch.name == "blade_before_wall" && grass) {
        // In closed form: the far half's rays from `c` ranges before an endless wall, the near half's all open.
        const double c = (patch.planes.front().away - SurfaceOffset(patch.depth)) / HALF_RANGE;
        const double closed = 1.0 - (std::acos(c) - c * std::sqrt(1.0 - c * c)) / PI;
        CHECK(std::abs(expected - closed) < 0.001);
        expected = closed;
      }
      // Three standard errors, and the grid's own 0.001.
      const double tolerance = 0.001 + 3.0 * std::sqrt(expected * (1.0 - expected) / static_cast<double>(count * HALF_RAYS));
      const bool card = patch.mask != SOLIDS && (grass || patch.mask != PLACED_GRASS);
      const bool ok = std::abs(mean - expected) <= tolerance && (card || unlike == 0);
      std::printf("%s %s/%s: open %.4f, expected %.4f +- %.4f; from one start %.4f, %llu of %llu texels unlike\n", ok ? "ok  " : "FAIL", run.c_str(), patch.name.c_str(), mean,
                  expected, tolerance, one_start_sum / static_cast<double>(count), static_cast<unsigned long long>(unlike), static_cast<unsigned long long>(count));
      failures += ok ? 0u : 1u;
    }
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%u)\n", failures);
  return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
}
