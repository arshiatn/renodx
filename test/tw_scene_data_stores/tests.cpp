// The helper's scene data passes (dlaa_helper/rt_scene_data.cs_6_5.hlsl and rt_compact.cs_6_5.hlsl, compiled as build.ps1
// compiles them) on the GPU against a CPU model of what they write (R-2363, R-2364): the position pool, UVs,
// records, cluster arguments, the vertices (a capture's left-out triangles emptied), the garbage counts. Every output starts as
// 0xCD bytes, so a store too many shows as much as one missing.
// 1. The position pool is the model's byte for byte: a still capture's triangle's three vertices at 36 x its number (garbage's
//    empty), none for what moves; behind them the place of its corners for each record of what moves (rt_corner_places.h): a
//    capture's first vertex, a cluster's and the first byte of its triangles in the sets.
// 2. The counts of left-out triangles are exact, their example is one of them; the vertices after the pass, UVs, records
//    and cluster arguments are the model's byte for byte. UVs: a still capture's, and of a draw
//    those of its first instance where a micromap bake reads them. CONTROLS: what has none counted on from NONE (over other meshes').
//    Water moves and is no part of anything: its triangles with edges of 1,500 m stand. CONTROL: water taken for a part.
// 3. The stores as whole lines (R-2364) write what a thread's own three stores do (CONTROL_LANE_POSITION_STORES).
// 4. A cluster with a garbage triangle, some on vertices good ones use: its own list (the garbage one index three times), its own
//    corners (one no good triangle uses holds a good one), the arguments of its build; past the room for such builds, or without one good
//    triangle, a block of zeros. The two numbers they are given come in any order: each is read out of the cluster's own argument, and
//    must be given once, from 0 on, below the room (ExpectedArguments). CONTROLS: PLANTED, each on part 8's scene.
// 5. Captures whose structure is updated in place (CAPTURE_UPDATED, R-2511): what is left out of them is a point, no NaN: past the
//    grass's range and what the game cuts off a soldier at its own first vertex (inside the soldier's box), garbage and triangles that came
//    empty at the camera; the counts as without the mark.
//    CONTROLS: the marks taken off the table (today's NaN), the marks on every capture (points everywhere), garbage at its own
//    first vertex (past MAX_COORDINATE).
//    Captures built from clusters, of things of 2 to 193 triangles (R-2939, R-3644): a left-out triangle is a point on a corner of its cluster that stands, so no NaN beside one that
//    stands and no box grows; a cluster with none that stands stays empty; the same places in 16 runs. CONTROLS: the things' triangles taken
//    off the table and the second dispatch left out (NaN beside those that stand), the mark for an update in their place (points at the camera: the boxes grow); PLANTED_CLUSTERS.
// 6. The host's camera (rt_camera.hpp) from 1000 view-projections with jitter within 1 cm, 5 km from the origin. CONTROL: row 2 for
//    row 3.
// 7. A structure of 64 triangles updated 30 times while some become points and points become triangles: every ray's hit as a fresh
//    build's (the first run of a changed test 7 alone, -Alone, with D3D12's debug layer).
// 8. A unit's garbage triangle on its block's first vertex, its place for Units Ray Tracing Range (R-2525): garbage is in range, so
//    every cluster of the instance stays, also far off and in one that came as NaNs whole (its bones gone).
// 9. A puff of smoke's square comes out as large as its opacity needs (rt_scene.hlsli SmokeReach) round its own middle, within PUFF_OFF.
//    CONTROL: the middle of the wrong side of its two triangles.
// 10. Soldiers who may be cut (RT_SEVERED, R-2939): a cluster with a cut corner takes its set's asking template (or the asking flag, built
//    from its triangles) and its record says so; one with nothing left lies at its own first corner and is marked, but only with rt_sway
//    behind the pass (SWAY_CUT): the mark is the high half of a 64-bit stride. One with a garbage triangle too is no cluster with nothing
//    left: it is repaired (part 4), asks, and takes no micromaps. A soldier captured as drawn: a solid part loses the
//    triangles with nothing left and its record says that the hit is tested (rt_scene.hlsli AlphaPasses), an alpha-tested part every
//    triangle with a cut corner. Whole men, a draw without the flag and an alpha-tested part taken as solid with the same fourth numbers: as before. Cloth keeps the flag that
//    hands a triangle over once, whole or cut. COUNT_CUTS' numbers are the model's.
//    PLANTED, each must fail: severed_plants, captured_plants. No ray structure is ever made from these arguments.
// Cases: captures of 1..200 triangles off the vertex texture's threes, slots adjacent and apart, unplaced and short ones, every
// kind, far-off and stretched triangles, grass past its range; clusters of 1, 85, 127 and 128 triangles, from templates and
// built, instances left out by their rows and by the units' range; over 65535 groups in both passes (a second row).
// CONTROLS, each must fail part 1: the model with two corners swapped (every written triangle), the model with positions for part
// 1's skipped triangles too (exactly those), the kernel with a cluster's place at its set's first triangle (MUTANT_PLACE_OF_SET:
// every cluster but the sets' first).
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [another tree's dlaa_helper folder]
// The third: its two kernels must write the same bytes (but part 1's skipped triangles and part 5). Kernels
// that read a table of another layout are refused before a device is made (exit 2): with two rows a capture for three, 520,406
// triangles of "captures past a row of groups" wrote outside the vertices, which have no bounds here (12-23: two GPU errors, the
// device lost).
// RENODX_TW_TEST_DEBUG_LAYER=1: D3D12's debug layer, with RENODX_TW_TEST_GPU_VALIDATION=1 its GPU-based validation too; an error
// of theirs fails the test.
#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_cluster_places.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_compact_draws.h"
#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

namespace dlaa_bridge = twattila::dlaa_bridge;
using twattila::dlaa_helper::ArgumentsLayout;
using twattila::dlaa_helper::CLUSTER_POSITION_BITS;
using twattila::dlaa_helper::CORNER_PIECE_SHIFT;
using twattila::dlaa_helper::CORNER_LAYERS_PIECE;
using twattila::dlaa_helper::CORNER_PIECES;
using twattila::dlaa_helper::CORNER_PLACES_OFFSET;
using twattila::dlaa_helper::CORNER_STREAMED_PIECE;
using twattila::dlaa_helper::CORNERS_IN_ORDER;
using twattila::dlaa_helper::RT_DRAW_HEAD;
using twattila::dlaa_helper::RT_DRAW_HEAD_ROWS;
using twattila::dlaa_helper::RT_DRAW_ROWS;
using twattila::dlaa_helper::RT_ROWS_IN_PIECE;
using twattila::dlaa_helper::RT_REPAIR_ARGS_BYTES;
using twattila::dlaa_helper::RT_REPAIR_CORNERS_BYTES;
using twattila::dlaa_helper::RT_REPAIR_LIST_BYTES;
using twattila::dlaa_helper::RT_REPAIR_PLACE_BYTES;
using twattila::dlaa_helper::RT_SEVERED_UV;

using Uint4 = std::array<uint32_t, 4>;

constexpr uint32_t NONE = 0xFFFFFFFFu;
constexpr uint32_t UNWRITTEN = 0xCDCDCDCDu;
constexpr uint32_t OwnWord(uint32_t word) { return 0xCD000000u + word; }  // a streamed scene's own piece: every word another
constexpr uint32_t EMPTY = 0x7FC00000u;       // a left-out vertex's coordinates
constexpr uint32_t ROW_GROUPS = 65535;        // D3D12's most along x
constexpr double PUFF_OFF = 1e-3;             // metres, part 9: floats near 1 km
constexpr uint32_t RECORD_MASKED = 1;         // rt_scene.hlsli
constexpr uint32_t RECORD_THIN = 2;
constexpr uint32_t RECORD_SMOKE = 4;
constexpr uint32_t RECORD_SEVERED = 0x80000000u;  // in a record's last word
constexpr float RANGE = 500.f;                // the grass's, the units' and the sway's, along z (the views below)
constexpr uint32_t CAPTURE_UPDATED = 0x80000000u;  // rt_scene_data.cs_6_5.hlsl
constexpr std::array<float, 3> CAMERA = {12.5f, 30.f, -7.f};
constexpr float MAX_COORDINATE = 2.0e5f;
// The left_out words of the counts: far off, stretched parts, stretched others, not finite, clusters with a garbage triangle.
constexpr std::array<size_t, 5> COUNT_WORDS = {0, 1, 2, 16, 17};
constexpr std::array<size_t, 2> CUT_WORDS = {20, 21};  // COUNT_CUTS': clusters a cut meets, those it leaves nothing of
constexpr size_t LEFT_OUT_WORDS = 24;
// The first words of the UV pool, no capture's or draw's: where UVs counted on from NONE would land.
constexpr uint32_t FREE_UVS = 600;
// The host's addresses, each near a carry into the high word.
constexpr uint64_t ARGUMENTS_ADDRESS = 0x4FFFF0000ull;
constexpr uint64_t CLAS_ADDRESS = 0x5FFFF8000ull;
constexpr uint64_t ZEROS_ADDRESS = 0x6FFFFF000ull;
constexpr uint32_t REPAIR_STRIDE = 9088;

bool IsNaN(uint32_t bits) {
  return (bits & 0x7FFFFFFFu) > 0x7F800000u;
}

// A cluster with some garbage triangles, not all: what it is built from this frame.
struct Repair {
  uint32_t cluster = 0;
  std::array<uint32_t, RT_REPAIR_LIST_BYTES / 4> list = {};
  std::vector<Uint4> corners;
  std::array<uint32_t, RT_REPAIR_ARGS_BYTES / 4> arguments = {};  // one from templates: its build's, but for the list's and corners' places
};

// What a run reads and what it must write.
struct Scene {
  bool compact = false;
  std::vector<Uint4> vertices;
  uint32_t piece = 0;                   // the one the vertices lie in: 0 the helper's own (u6), else one of the game's, with the rows in t7
  std::vector<Uint4> table;             // the captures' (3 a capture) or the compact draws' (rt_compact_draws.h)
  std::vector<uint32_t> template_offsets = {0};  // each template's cluster's first block in an instance
  std::vector<uint32_t> sets;           // the clusters and their triangles' bytes
  std::array<uint32_t, 8> dispatch = {};   // b1
  std::array<uint32_t, 20> templates = {};  // b2
  uint32_t groups = 0;
  // The model.
  std::vector<uint32_t> positions;
  std::vector<uint32_t> positions_of_all;  // the control's: with what moves
  std::vector<std::array<uint32_t, 2>> places;  // by record
  size_t later_clusters = 0;            // those not their set's first
  std::vector<uint32_t> skipped;        // slots without positions
  std::vector<uint32_t> written;        // slots with
  std::vector<uint32_t> uvs;
  std::vector<Uint4> records;
  std::vector<uint32_t> arguments;      // but for the repairs' (ExpectedArguments)
  ArgumentsLayout layout;
  uint32_t templated = 0;               // the first of the clusters: from templates
  std::vector<Repair> repairs;
  std::vector<Uint4> vertices_after;
  std::array<uint32_t, COUNT_WORDS.size()> left_out = {};
  std::vector<std::array<uint32_t, 13>> left_out_triangles;  // source, 3 x 4 words
  std::vector<uint32_t> updated_vertices;  // part 5: the marked captures' vertices
  // Part 5: a capture's cluster, its vertices and the box of its triangles that stand (`low` past `high`: none does).
  struct CaptureCluster {
    uint32_t first_vertex = 0;
    uint32_t vertices = 0;
    std::array<float, 3> low = {FLT_MAX, FLT_MAX, FLT_MAX};
    std::array<float, 3> high = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
  };
  std::vector<CaptureCluster> capture_clusters;
  std::vector<uint32_t> cut_off;  // the first vertex of each triangle the game cuts off a soldier whose structure is updated
  // Part 9: the puffs' vertices in the made square, three a triangle, and what they are with the middle of the triangle's other side.
  std::vector<uint32_t> puff_vertices;
  std::vector<std::array<double, 3>> puff_places;
  std::vector<std::array<double, 3>> puff_places_wrong;
  bool severed = false;                 // part 10
  std::array<uint32_t, 2> cuts = {};    // its clusters with a cut corner, those with nothing left
};

struct Output {
  std::vector<uint32_t> positions;
  std::vector<uint32_t> uvs;
  std::vector<uint32_t> records;
  std::vector<uint32_t> arguments;
  std::vector<uint32_t> vertices;
  std::vector<uint32_t> left_out;
  std::vector<uint32_t> places;
};

std::mt19937 random_bits;

uint32_t Pick(uint32_t low, uint32_t high) {
  return low + (random_bits() % (high - low + 1));
}

float Between(float low, float high) {
  return low + ((high - low) * static_cast<float>(random_bits() >> 8) / 16777216.f);
}

// Two finite halves (a leaf's UV), so no load turns a NaN's bits.
uint32_t PackedUv() {
  return (Pick(0, 0x3FFF) << 16) | Pick(0, 0x3FFF);
}

Uint4 Vertex(float x, float y, float z) {
  return {std::bit_cast<uint32_t>(x), std::bit_cast<uint32_t>(y), std::bit_cast<uint32_t>(z), PackedUv()};
}

// A soldier's corner's fourth number (rt_capture.hlsli RtSevered): his solid part's value less the game's limit, his alpha-tested part's
// UV or the mark. 0 is not cut.
uint32_t Fourth(bool cut, bool masked) {
  if (masked) return cut ? RT_SEVERED_UV : PackedUv();
  return std::bit_cast<uint32_t>(cut ? -Between(0.01f, 1.f) : ((Pick(0, 3) == 0) ? 0.f : Between(0.f, 1.f)));
}

bool Cut(uint32_t fourth, bool masked) {
  return masked ? fourth == RT_SEVERED_UV : std::bit_cast<float>(fourth) < 0.f;
}

enum class Garbage { NO, FAR_OFF, STRETCHED, NOT_FINITE };
constexpr std::array<uint32_t, 4> NOT_FINITE_WORDS = {EMPTY, 0xFFC00001u, 0x7F800000u, 0xFF800000u};

// rt_scene.hlsli SmokeReach. `word`: a puff's corner, its low half +-(1 + opacity).
double SmokeReach(uint32_t word) {
  const double opacity = std::abs(static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(word)))) - 1.0;
  return 0.75 * (0.5 - std::sin(std::asin((2.0 * std::min((1.0 / 1024.0) / std::max(0.7 * opacity, 1.0e-6), 1.0)) - 1.0) / 3.0));
}

// A triangle near (`x`, 0, `depth`) with edges of a few metres; `part`: MAX_PART's 200 m or MAX_EDGE's 5000 m stretch it.
std::array<Uint4, 3> Triangle(float x, float depth, bool part, Garbage garbage) {
  const float y = Between(-50.f, 50.f);
  std::array<Uint4, 3> corners = {
      Vertex(x, y, depth),
      Vertex(x + Between(0.5f, 4.f), y + Between(-1.f, 1.f), depth + Between(-1.f, 1.f)),
      Vertex(x + Between(-1.f, 1.f), y + Between(0.5f, 4.f), depth + Between(-1.f, 1.f)),
  };
  if (garbage == Garbage::NOT_FINITE) {
    corners[Pick(0, 2)][Pick(0, 2)] = NOT_FINITE_WORDS[Pick(0, 3)];
  } else if (garbage != Garbage::NO) {
    corners[Pick(0, 2)][Pick(0, 1)] = std::bit_cast<uint32_t>((garbage == Garbage::FAR_OFF) ? 3.0e6f : (part ? 1500.f : 9000.f));
  }
  return corners;
}

void Reserve(Scene* scene, uint32_t slots, uint32_t uvs, uint32_t records, uint32_t argument_bytes) {
  scene->positions.assign(size_t{slots} * 9, UNWRITTEN);
  scene->positions_of_all = scene->positions;
  scene->places.assign(std::max(records, 1u), {UNWRITTEN, UNWRITTEN});
  scene->uvs.assign(std::max(uvs, 1u), UNWRITTEN);
  scene->records.assign(std::max(records, 1u), {UNWRITTEN, UNWRITTEN, UNWRITTEN, UNWRITTEN});
  scene->arguments.assign(std::max(argument_bytes / 4, 64u), UNWRITTEN);
  scene->vertices_after = scene->vertices;
}

// rt_scene.hlsli GarbageCorner.
bool GarbageCorner(const Uint4& corner) {
  return !std::ranges::all_of(std::span(corner).first(3), [](uint32_t axis) { return std::abs(std::bit_cast<float>(axis)) <= MAX_COORDINATE; });
}

// rt_scene_data.hlsli's triangle in the model, every triangle from the vertices as they came; true: garbage.
bool ModelTriangle(Scene* scene, const std::array<uint32_t, 3>& vertex, bool part, uint32_t source, uint32_t slot, uint32_t uv, bool positions) {
  std::array<std::array<double, 3>, 3> at = {};
  bool far_off = false;
  bool not_finite = false;
  for (size_t corner = 0; corner < 3; ++corner) {
    for (size_t axis = 0; axis < 3; ++axis) {
      at[corner][axis] = std::bit_cast<float>(scene->vertices[vertex[corner]][axis]);
      far_off = far_off || std::abs(at[corner][axis]) > MAX_COORDINATE;
      not_finite = not_finite || !std::isfinite(at[corner][axis]);
    }
  }
  double longest = 0.0;
  for (size_t corner = 0; corner < 3; ++corner) {
    const auto& from = at[corner];
    const auto& to = at[(corner + 1) % 3];
    longest = std::max(longest, std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]));
  }
  const bool garbage = not_finite || far_off || longest > (part ? 200.0 : 5000.0);
  // One that came empty, every x a NaN, is left out without a word.
  if (garbage && !std::ranges::all_of(at, [](const auto& corner) { return std::isnan(corner[0]); })) {
    const size_t stretched = part ? 1 : 2;
    ++scene->left_out[not_finite ? 3 : (far_off ? 0 : stretched)];
    std::array<uint32_t, 13> example = {source};
    for (size_t corner = 0; corner < 3; ++corner) std::copy_n(scene->vertices[vertex[corner]].begin(), 4, example.begin() + 1 + (corner * 4));
    scene->left_out_triangles.push_back(example);
  }
  const auto placed = scene->positions_of_all.begin() + (size_t{slot} * 9);
  for (size_t corner = 0; corner < 3; ++corner) {
    if (garbage) {
      std::fill_n(placed + (corner * 3), 3, EMPTY);
    } else {
      std::copy_n(scene->vertices[vertex[corner]].begin(), 3, placed + (corner * 3));
    }
  }
  if (positions) {
    scene->written.push_back(slot);
    std::copy_n(placed, 9, scene->positions.begin() + (size_t{slot} * 9));
  } else {
    scene->skipped.push_back(slot);
  }
  if (uv != NONE) {
    for (size_t corner = 0; corner < 3; ++corner) scene->uvs[uv + corner] = scene->vertices[vertex[corner]][3];
  }
  return garbage;
}

// What the captures are: their bridge and record flags, whether only the sun's rays meet them (rt_d3d12.hpp: the instance
// each goes to).
struct Kind {
  uint32_t flags = 0;
  uint32_t record_flags = 0;
  bool sun_alone = false;
};
constexpr std::array KINDS = {
    Kind{.flags = 0},
    Kind{.flags = dlaa_bridge::RT_TERRAIN},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_TERRAIN},
    Kind{.flags = dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED | 16u},
    Kind{.flags = dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED | 16u | 128u},
    // Grass: placed or static, as drawn, without its opacity mask (opaque: among the solids).
    Kind{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS, .record_flags = RECORD_MASKED | 8u},
    Kind{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS | dlaa_bridge::RT_INSTANCED, .record_flags = RECORD_MASKED | 8u},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS, .record_flags = RECORD_MASKED | 8u},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS},
    // The sun's rays alone: smoke, sprite soldiers (with and without their mask).
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_SMOKE, .record_flags = RECORD_MASKED | RECORD_SMOKE, .sun_alone = true},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS | dlaa_bridge::RT_SUN_ONLY, .record_flags = RECORD_MASKED | 8u, .sun_alone = true},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS | dlaa_bridge::RT_SUN_ONLY, .sun_alone = true},
    // Smoke's flag on a static mesh: a leaves' instance.
    Kind{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_SMOKE, .record_flags = RECORD_MASKED | RECORD_SMOKE},
    Kind{.flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_WATER},
};
// Whether an edge over MAX_PART makes a capture's triangle garbage, else one over MAX_EDGE.
bool IsPart(uint32_t flags) { return (flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_TERRAIN | dlaa_bridge::RT_WATER)) == dlaa_bridge::RT_DYNAMIC; }

// Soldiers captured as drawn, who may be cut: solid, alpha-tested, alpha-tested taken as solid (no room for its UVs), and one without the flag.
constexpr uint32_t SOLDIER = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_UNIT;
constexpr std::array SEVERED_KINDS = {
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED},
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED},
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE},
    Kind{.flags = SOLDIER},
};
// Whether the triangle is one of the game's (rt_scene.hlsli GarbageTriangle: no); `part`: MAX_PART or MAX_EDGE.
bool Stands(std::span<const Uint4> corners, bool part) {
  if (std::ranges::any_of(corners, GarbageCorner)) return false;
  double longest = 0.0;
  for (size_t corner = 0; corner < 3; ++corner) {
    std::array<double, 3> edge = {};
    for (size_t axis = 0; axis < 3; ++axis) edge[axis] = static_cast<double>(std::bit_cast<float>(corners[(corner + 1) % 3][axis])) - std::bit_cast<float>(corners[corner][axis]);
    longest = std::max(longest, std::hypot(edge[0], edge[1], edge[2]));
  }
  return longest <= (part ? 200.0 : 5000.0);
}

// Whether such a capture's or draw's fourth numbers are read as a cut.
bool Severs(uint32_t flags, bool masked) {
  return (flags & dlaa_bridge::RT_SEVERED) != 0 && ((flags & dlaa_bridge::RT_FOLIAGE) != 0) == masked;
}

// Captures of every kind over `triangles` triangles or more; `shared`: all of them over the same few vertices (no garbage,
// none past the range), for a count past a row of groups; `updated`: those captured every frame marked but the sun-alone ones, some
// triangles of every capture come empty (whole, or one coordinate) and some start far off, past the grass's range; `severed`: SEVERED_KINDS
// instead of every kind; `clustered`: the solids captured every frame are built from clusters, 85 triangles at most and
// none past the end of a thing (THINGS, the next one each round of the kinds), some captures empty behind a third.
constexpr std::array<uint32_t, 5> THINGS = {2, 85, 36, 100, 193};
Scene Captures(uint32_t seed, uint32_t triangles, bool shared, bool updated = false, bool severed = false, bool clustered = false) {
  random_bits.seed(seed);
  struct Capture {
    uint32_t first_vertex = 0;
    uint32_t triangles = 0;
    uint32_t slot = 0;
    uint32_t uv = NONE;
    uint32_t first = 0;
    uint32_t slice = 0;
    float cutoff = 0.f;
    bool placed = true;
    bool cut_short = false;
    Kind kind;
  };
  const std::span<const Kind> kinds = severed ? std::span<const Kind>(SEVERED_KINDS) : std::span<const Kind>(KINDS);
  Scene scene;
  std::vector<Capture> captures;
  uint32_t uvs = FREE_UVS;
  uint32_t count = 0;
  if (shared) {
    for (uint32_t triangle = 0; triangle < 200; ++triangle) {
      for (const Uint4& corner : Triangle(Between(-900.f, 900.f), Between(-400.f, 400.f), true, Garbage::NO)) scene.vertices.push_back(corner);
    }
  }
  while (count < triangles) {
    Capture capture = {.triangles = Pick(1, 200), .first = count, .slice = Pick(0, 0xFFFF), .cutoff = Between(0.f, 1.5f), .kind = kinds[captures.size() % kinds.size()]};
    // Its vertices are written (part 9): never another capture's too.
    if (shared && (capture.kind.record_flags & RECORD_SMOKE) != 0) {
      capture.kind = KINDS[0];
    }
    // Unplaced or shorter than its place in the count: never so from the host, the kernel leaves their threads out.
    capture.placed = Pick(0, 15) != 0;
    capture.cut_short = Pick(0, 15) == 0;
    count += capture.triangles;
    if (!shared) {
      for (uint32_t gap = Pick(0, 5); gap != 0; --gap) scene.vertices.push_back(Vertex(0.f, 0.f, 0.f));
      capture.first_vertex = static_cast<uint32_t>(scene.vertices.size());
      const bool part = IsPart(capture.kind.flags) || (capture.kind.flags & dlaa_bridge::RT_WATER) != 0;
      for (uint32_t triangle = 0; triangle < capture.triangles; ++triangle) {
        const uint32_t garbage = Pick(0, 39);
        for (const Uint4& corner : Triangle(Between(-900.f, 900.f), Between(-900.f, 900.f), part,
                                            (garbage < 3) ? std::array{Garbage::FAR_OFF, Garbage::STRETCHED, Garbage::NOT_FINITE}[garbage] : Garbage::NO)) {
          scene.vertices.push_back(corner);
          if ((capture.kind.record_flags & RECORD_SMOKE) != 0) scene.vertices.back()[3] |= 0xBC00u;  // -(1 + opacity), 0 to 1
          if (severed) {
            const bool masked = Severs(capture.kind.flags, false) == Severs(capture.kind.flags, true) ? Pick(0, 1) == 0 : Severs(capture.kind.flags, true);
            scene.vertices.back()[3] = Fourth(Pick(0, 3) == 0, masked);
          }
        }
        if (updated || clustered) {
          const std::span corners = std::span(scene.vertices).last(3);
          const uint32_t special = Pick(0, 29);
          if (special == 0) {
            for (Uint4& corner : corners) std::fill_n(corner.begin(), 3, EMPTY);
          } else if (special == 1) {
            corners[Pick(0, 2)][Pick(0, 2)] = 0xFFC00001u;
          } else if (special == 2 && garbage > 2) {
            corners[0][2] = std::bit_cast<uint32_t>(-3.0e6f);
          }
          if (clustered && captures.size() % 9 == 0 && triangle > capture.triangles / 3) {
            for (Uint4& corner : corners) std::fill_n(corner.begin(), 3, EMPTY);
          }
        }
      }
    }
    // The still ones': the rays take a moving one's from its vertices.
    if ((capture.kind.record_flags & RECORD_MASKED) != 0 && (capture.kind.flags & dlaa_bridge::RT_DYNAMIC) == 0) {
      capture.uv = uvs;
      uvs += capture.triangles * 3;
    }
    captures.push_back(capture);
  }
  // Slots in another order than the captures', some runs adjacent, some apart.
  std::vector<size_t> order(captures.size());
  for (size_t index = 0; index < order.size(); ++index) order[index] = index;
  for (size_t index = order.size(); index > 1; --index) std::swap(order[index - 1], order[Pick(0, static_cast<uint32_t>(index) - 1)]);
  uint32_t slots = 0;
  for (const size_t index : order) {
    slots += (Pick(0, 2) == 0) ? Pick(1, 7) : 0;
    captures[index].slot = slots;
    slots += captures[index].triangles;
  }
  Reserve(&scene, slots + 7, uvs, static_cast<uint32_t>(captures.size()) + 3, 0);
  scene.dispatch = {static_cast<uint32_t>(captures.size()), count, 0u, std::bit_cast<uint32_t>(RANGE),
                    0, 0, std::bit_cast<uint32_t>(1.f), 0};
  scene.groups = (count + 63) / 64;
  std::ranges::transform(CAMERA, scene.templates.begin(), [](float axis) { return std::bit_cast<uint32_t>(axis); });
  for (uint32_t index = 0; index < captures.size(); ++index) {
    const Capture& capture = captures[index];
    const uint32_t held = capture.triangles - (capture.cut_short ? std::min(capture.triangles - 1, 3u) : 0);
    const uint32_t record = index + 3;
    scene.table.push_back({capture.first_vertex, held * 3, capture.placed ? capture.slot : NONE, capture.uv});
    const bool marked = updated && (capture.kind.flags & dlaa_bridge::RT_DYNAMIC) != 0 && !capture.kind.sun_alone;
    scene.table.push_back({record, capture.slice | (capture.kind.record_flags << 16), capture.first, capture.kind.flags | (marked ? CAPTURE_UPDATED : 0u)});
    const bool masked = (capture.kind.record_flags & RECORD_MASKED) != 0;
    const bool rest = (capture.kind.flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_WATER)) == dlaa_bridge::RT_DYNAMIC && !capture.kind.sun_alone && !(masked && (capture.kind.flags & dlaa_bridge::RT_GRASS) != 0);
    const uint32_t thing = (clustered && rest) ? THINGS[(index / kinds.size()) % THINGS.size()] : 0u;
    scene.table.push_back({(masked ? std::bit_cast<uint32_t>(capture.cutoff) : 0u), thing << 16, 0, 0});
    if (!capture.placed) continue;
    const auto stands = [&](uint32_t triangle) {
      return Stands(std::span(scene.vertices).subspan(capture.first_vertex + (size_t{triangle} * 3), 3), (capture.kind.flags & dlaa_bridge::RT_TERRAIN) == 0);
    };
    uint32_t end = 0;
    for (uint32_t start = 0; thing != 0 && start < held; start = end) {
      // A thing's own end is the first multiple of its triangles past the start.
      end = std::min({start + dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES, ((start / thing) + 1) * thing, held});
      Scene::CaptureCluster cluster = {.first_vertex = capture.first_vertex + (start * 3), .vertices = (end - start) * 3};
      for (uint32_t corner = 0; corner < cluster.vertices; ++corner) {
        if (!stands(start + (corner / 3))) continue;
        for (size_t axis = 0; axis < 3; ++axis) {
          const float place = std::bit_cast<float>(scene.vertices[cluster.first_vertex + corner][axis]);
          cluster.low[axis] = std::min(cluster.low[axis], place);
          cluster.high[axis] = std::max(cluster.high[axis], place);
        }
      }
      scene.capture_clusters.push_back(cluster);
    }
    const bool drawn_grass = (capture.kind.flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_GRASS | dlaa_bridge::RT_SUN_ONLY | dlaa_bridge::RT_INSTANCED))
                             == (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_GRASS);
    for (uint32_t triangle = 0; triangle < held; ++triangle) {
      const uint32_t first = capture.first_vertex + (triangle * 3);
      std::array<uint32_t, 3> at = {EMPTY, EMPTY, EMPTY};
      if (marked) {
        std::copy_n(scene.templates.begin(), 3, at.begin());
        scene.updated_vertices.insert(scene.updated_vertices.end(), {first, first + 1, first + 2});
      }
      bool left_out = false;
      // InViewRange, its row 3 (0, 0, 1, 0): one of the three not finite is past the range (0 x infinity is a NaN).
      const bool in_range = std::abs(std::bit_cast<float>(scene.vertices[first][2])) <= RANGE
                            && std::ranges::all_of(std::span(scene.vertices[first]).first(3), [](uint32_t axis) { return std::isfinite(std::bit_cast<float>(axis)); });
      if (drawn_grass && !in_range) {
        left_out = true;
        if (marked && !GarbageCorner(scene.vertices[first])) std::copy_n(scene.vertices[first].begin(), 3, at.begin());
      } else {
        left_out = ModelTriangle(&scene, {first, first + 1, first + 2},
                                 IsPart(capture.kind.flags), index,
                                 capture.slot + triangle, (capture.uv != NONE) ? capture.uv + (triangle * 3) : NONE,
                                 (capture.kind.flags & dlaa_bridge::RT_DYNAMIC) == 0);
        if (Severs(capture.kind.flags, masked)) {
          const auto cut_corners = std::ranges::count_if(std::span(scene.vertices).subspan(first, 3), [&](const Uint4& corner) { return Cut(corner[3], masked); });
          if (!left_out && cut_corners >= (masked ? 1 : 3)) {
            left_out = true;
            if (marked) {
              std::copy_n(scene.vertices[first].begin(), 3, at.begin());
              scene.cut_off.push_back(first);
            }
          }
        }
      }
      if (left_out && thing != 0) {
        const uint32_t start = triangle - (triangle % thing % dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES);
        const uint32_t end = std::min({start + dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES, ((triangle / thing) + 1) * thing, held});
        uint32_t on = triangle;
        if (!stands(triangle)) {
          for (on = start; on < end && !stands(on);) ++on;
        }
        if (on != end) std::copy_n(scene.vertices[capture.first_vertex + (on * 3)].begin(), 3, at.begin());
      }
      if (left_out) {
        for (uint32_t corner = 0; corner < 3; ++corner) std::ranges::copy(at, scene.vertices_after[first + corner].begin());
      } else if ((capture.kind.record_flags & RECORD_SMOKE) != 0) {
        const auto shrunk = [&](uint32_t corner, uint32_t opposite) {
          std::array<double, 3> place = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            const double middle = 0.5 * (static_cast<double>(std::bit_cast<float>(scene.vertices[first][axis])) + std::bit_cast<float>(scene.vertices[first + opposite][axis]));
            place[axis] = middle + (SmokeReach(scene.vertices[first][3]) * (std::bit_cast<float>(scene.vertices[first + corner][axis]) - middle));
          }
          return place;
        };
        const uint32_t opposite = ((triangle & 1u) == 0u ? 2u : 1u);
        for (uint32_t corner = 0; corner < 3; ++corner) {
          scene.puff_vertices.push_back(first + corner);
          scene.puff_places.push_back(shrunk(corner, opposite));
          scene.puff_places_wrong.push_back(shrunk(corner, 3u - opposite));
        }
      }
    }
    scene.records[record] = {capture.uv, capture.slot, capture.slice | (capture.kind.record_flags << 16),
                             masked ? std::bit_cast<uint32_t>(capture.cutoff) : (Severs(capture.kind.flags, false) ? RECORD_SEVERED : 0u)};
    if ((capture.kind.flags & dlaa_bridge::RT_DYNAMIC) != 0) scene.places[record] = {capture.first_vertex, CORNERS_IN_ORDER};
  }
  return scene;
}

template <typename Words>
void StoreAddress(Words* words, uint64_t byte, uint64_t address) {
  (*words)[byte / 4] = static_cast<uint32_t>(address);
  (*words)[(byte / 4) + 1] = static_cast<uint32_t>(address >> 32);
}

// A cluster without triangles: its corners all zeros, one built from triangles its list too.
void EmptyCluster(std::vector<uint32_t>* arguments, const Scene& scene, uint32_t cluster) {
  if (cluster < scene.templated) {
    StoreAddress(arguments, (cluster * 32ull) + 16, ZEROS_ADDRESS);
  } else {
    const uint64_t own = scene.layout.Built() + ((cluster - scene.templated) * 64ull);
    StoreAddress(arguments, own + 24, ZEROS_ADDRESS);
    StoreAddress(arguments, own + 32, ZEROS_ADDRESS);
  }
}

// Compact draws: `draw_count` of every kind and cluster size, or one of a triangle's clusters past a row of groups
// (`instances`); `repaired_quarters`: the room for the clusters with a garbage triangle, in quarters of those there are;
// `shared_garbage`: such triangles on vertices good ones use (part 4); `first_garbage`: units' on their blocks' first vertices, and
// units all NaN (part 8); `severed`: part 10's draws alone; `sway_cut`: rt_sway behind the pass.
Scene Compact(uint32_t seed, uint32_t draw_count, uint32_t instances, uint32_t repaired_quarters, bool shared_garbage, bool first_garbage = false, bool severed = false,
              bool sway_cut = true) {
  random_bits.seed(seed);
  struct Draw {
    uint32_t flags = 0;
    uint32_t record_flags = 0;
    bool rows = false;
    bool twin = false;  // its set has asking templates too
  };
  constexpr std::array SEVERED_DRAWS = {
      Draw{.flags = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED, .twin = true},
      Draw{.flags = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED},
      Draw{.flags = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED, .twin = true},
      Draw{.flags = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE, .twin = true},  // taken as solid, its fourth numbers a UV
      Draw{.flags = dlaa_bridge::RT_UNIT, .twin = true},  // the same numbers without the flag (a clip-space game's UVs)
      Draw{.flags = dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED, .rows = true, .twin = true},
      Draw{.flags = dlaa_bridge::RT_SEVERED, .rows = true, .twin = true},  // no game has one: a copy left out by its rows, its arguments behind the barrier
      // Cloth: a triangle handed over once, whole or cut.
      Draw{.flags = dlaa_bridge::RT_THIN, .record_flags = RECORD_THIN},
      Draw{.flags = dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_THIN | dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED | RECORD_THIN, .twin = true},
  };
  constexpr std::array DRAWS = {
      Draw{.flags = 0},
      Draw{.flags = dlaa_bridge::RT_TERRAIN},
      Draw{.flags = dlaa_bridge::RT_UNIT},
      Draw{.flags = dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED, .rows = true},
      Draw{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS, .record_flags = RECORD_MASKED | 8u, .rows = true},
      Draw{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS, .record_flags = RECORD_MASKED | 8u},
      Draw{.flags = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS, .rows = true},  // no mask: opaque, among the solids
      Draw{.flags = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED | 32u | 256u},
  };
  constexpr std::array<uint32_t, 5> SIZES = {128, 1, 85, 127, 40};
  constexpr uint32_t FIRST_RECORD = 5;
  constexpr uint64_t VERTICES_ADDRESS = 0x1FFFF0000ull;  // near a carry into the high word
  constexpr uint64_t SETS_ADDRESS = 0x2FFFFFF00ull;
  constexpr uint64_t TEMPLATES_ADDRESS = 0x3FFFFF000ull;
  constexpr uint64_t PLACES_ADDRESS = 0x2FFFFF000ull;  // crosses 4 GB after 4 KB
  constexpr uint64_t MICROMAPS_ADDRESS = 0x7FFFFFF80ull;
  constexpr uint64_t MICROMAP_INDICES_ADDRESS = 0x8FFFFFFF0ull;
  constexpr uint32_t TEMPLATE_BYTES = 4096;
  struct Cluster {
    Uint4 desc = {};
    std::vector<std::array<uint32_t, 3>> triangles;
  };
  struct Made {
    Draw kind;
    std::vector<Cluster> clusters;
    uint32_t instances = 0;
    uint32_t first_vertex = 0;
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    uint32_t rows = NONE;
    uint32_t set_bytes = 0;
    uint32_t slot = 0;
    uint32_t uv = NONE;  // its first instance's, for a micromap bake
    uint32_t slice = 0;
    float cutoff = 0.f;
    uint32_t template_first = 0;
    std::vector<bool> left_out;  // by instance
  };
  const std::span<const Draw> kinds = severed ? std::span<const Draw>(SEVERED_DRAWS) : std::span<const Draw>(DRAWS);
  Scene scene = {.compact = true, .piece = (seed % 3 == 1) ? 0u : Pick(CORNER_STREAMED_PIECE, CORNER_LAYERS_PIECE - 1), .severed = severed};
  std::vector<uint8_t> sets;
  std::vector<Made> draws;
  uint32_t slots = 3;
  uint32_t uvs = FREE_UVS;
  for (uint32_t index = 0; index < draw_count; ++index) {
    Made made = {.kind = kinds[index % kinds.size()], .instances = (instances != 0) ? instances : Pick(1, 4), .slice = Pick(0, 0xFFFF), .cutoff = Between(0.f, 1.5f), .template_first = Pick(0, 900)};
    const uint32_t cluster_count = (instances != 0) ? 1 : Pick(1, 4);
    for (uint32_t cluster = 0; cluster < cluster_count; ++cluster) {
      const uint32_t size = (instances != 0) ? 1 : SIZES[(index + cluster) % SIZES.size()];
      Cluster entry = {.desc = {made.vertices, 0, made.triangles, size}};
      // The first triangles on vertices of their own (the left-out ones among them), the rest on any of the cluster's.
      const uint32_t own = std::min(size, 12u);
      const uint32_t vertices = std::max(own * 3, std::min(size * 3, dlaa_bridge::RT_CLUSTER_VERTICES));
      for (uint32_t triangle = 0; triangle < size; ++triangle) {
        if (triangle < own || size * 3 <= dlaa_bridge::RT_CLUSTER_VERTICES) {
          entry.triangles.push_back({triangle * 3, (triangle * 3) + 1, (triangle * 3) + 2});
        } else {
          const uint32_t first = Pick(shared_garbage ? 1 : own, (vertices / 3) - 1) * 3;
          const uint32_t second = Pick(shared_garbage ? 1 : own, (vertices / 3) - 1) * 3;
          entry.triangles.push_back({first, (first + 1), (first == second) ? first + 2 : second});
        }
      }
      entry.desc[1] = vertices;
      made.vertices += vertices;
      made.triangles += size;
      made.clusters.push_back(entry);
    }
    // Its block: a run of vertices an instance (garbage never on the first, a unit's place, but in part 8), its rows after.
    made.first_vertex = static_cast<uint32_t>(scene.vertices.size());
    const bool part = (made.kind.flags & dlaa_bridge::RT_TERRAIN) == 0;
    const bool unit = (made.kind.flags & dlaa_bridge::RT_UNIT) != 0;
    for (uint32_t instance = 0; instance < made.instances; ++instance) {
      const size_t block = scene.vertices.size();
      const float depth = (instances != 0) ? 100.f : (((Pick(0, 2) == 0) ? 700.f : 100.f) * ((Pick(0, 1) == 0) ? 1.f : -1.f));
      for (size_t cluster = 0; cluster < made.clusters.size(); ++cluster) {
        const float x = Between(-900.f, 900.f);
        // A cluster of a soldier who may be cut: whole, cut in part, wholly, or wholly but with a garbage triangle.
        enum Cutting : uint32_t { WHOLE, PART, ALL, ALL_WITH_GARBAGE };
        const uint32_t cutting = severed ? Pick(WHOLE, ALL_WITH_GARBAGE) : WHOLE;
        for (uint32_t corners = 0; corners < made.clusters[cluster].desc[1]; corners += 3) {
          const bool first = first_garbage && unit && cluster == 0 && corners == 0;
          const bool garbage = cutting != ALL && ((cutting == ALL_WITH_GARBAGE && corners == 3)
                                                  || (first ? Pick(0, 1) == 0 : (instances == 0 && corners != 0 && corners < 36 && Pick(0, 11) == 0)));
          std::array<Uint4, 3> triangle = Triangle(x + Between(-30.f, 30.f), depth, part,
                                                   (garbage && !first) ? std::array{Garbage::FAR_OFF, Garbage::STRETCHED, Garbage::NOT_FINITE}[Pick(0, 2)] : Garbage::NO);
          // The place itself garbage: along the view's z too far off, or one of the three no number.
          if (first && garbage) triangle[0][std::array{2, 1, 0}[Pick(0, 2)]] = std::array{std::bit_cast<uint32_t>(3.0e6f), EMPTY, 0x7F800000u}[Pick(0, 2)];
          for (uint32_t corner = 0; corner < std::min(3u, made.clusters[cluster].desc[1] - corners); ++corner) {
            scene.vertices.push_back(triangle[corner]);
            if (severed) {
              const bool masked = Severs(made.kind.flags, false) == Severs(made.kind.flags, true) ? Pick(0, 1) == 0 : Severs(made.kind.flags, true);
              scene.vertices.back()[3] = Fourth(cutting >= ALL || (cutting == PART && Pick(0, 2) == 0), masked);
            }
          }
        }
      }
      if (first_garbage && unit && Pick(0, 3) == 0) {
        for (size_t vertex = block; vertex < scene.vertices.size(); ++vertex) std::fill_n(scene.vertices[vertex].begin(), 3, EMPTY);
      }
      made.left_out.push_back(sway_cut && std::abs(depth) > RANGE && (made.kind.rows || (unit && !GarbageCorner(scene.vertices[block]))));
    }
    if (made.kind.rows) {
      made.rows = static_cast<uint32_t>(scene.vertices.size());
      for (const bool left_out : made.left_out) {
        for (uint32_t row = 0; row < 4; ++row) scene.vertices.push_back({0, 0, 0, std::bit_cast<uint32_t>((row == 2 && left_out) ? 700.f : 10.f)});
      }
    }
    // Its set: the clusters, then three bytes a triangle, at any multiple of 16.
    sets.resize((sets.size() + 15) / 16 * 16);
    made.set_bytes = static_cast<uint32_t>(sets.size());
    for (const Cluster& cluster : made.clusters) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(cluster.desc.data());
      sets.insert(sets.end(), bytes, bytes + 16);
    }
    for (const Cluster& cluster : made.clusters) {
      for (const auto& triangle : cluster.triangles) {
        for (const uint32_t corner : triangle) sets.push_back(static_cast<uint8_t>(corner));
      }
    }
    made.slot = slots;
    slots += made.triangles * made.instances + ((Pick(0, 1) == 0) ? 5 : 0);
    if ((made.kind.record_flags & RECORD_MASKED) != 0 && (index / DRAWS.size()) % 2 == 0) {
      made.uv = uvs;
      uvs += made.triangles * 3;
    }
    draws.push_back(std::move(made));
  }
  sets.resize((sets.size() + 31) / 16 * 16);
  scene.sets.resize(sets.size() / 4);
  std::memcpy(scene.sets.data(), sets.data(), sets.size());

  uint32_t clusters = 0;
  uint32_t templated = 0;
  for (size_t index = 0; index < draws.size(); ++index) {
    clusters += static_cast<uint32_t>(draws[index].clusters.size()) * draws[index].instances;
    if (index == draws.size() / 2) templated = clusters;
  }
  scene.templated = templated;
  scene.layout.room = std::max(templated, clusters - templated) + 2;
  const auto built_arguments = static_cast<uint32_t>(scene.layout.Built());
  scene.table.resize(size_t{RT_DRAW_HEAD} + RT_DRAW_HEAD_ROWS);
  uint64_t next_place = PLACES_ADDRESS;
  Reserve(&scene, slots + 3, uvs, FIRST_RECORD + clusters, static_cast<uint32_t>(scene.layout.Bytes()));
  scene.groups = clusters;
  scene.dispatch = {draw_count, clusters, FIRST_RECORD, 0u, static_cast<uint32_t>(SETS_ADDRESS), static_cast<uint32_t>(SETS_ADDRESS >> 32)};
  const uint32_t piece_place = scene.piece << CORNER_PIECE_SHIFT;
  scene.templates = {static_cast<uint32_t>(TEMPLATES_ADDRESS), static_cast<uint32_t>(TEMPLATES_ADDRESS >> 32), TEMPLATE_BYTES, templated, built_arguments,
                     (sway_cut ? 1u : 0u) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(RANGE)} << 16), std::bit_cast<uint32_t>(RANGE), std::bit_cast<uint32_t>(RANGE)};
  scene.templates[8 + 8 + 2] = std::bit_cast<uint32_t>(1.f);  // the view's row 3: z

  uint32_t cluster_index = 0;
  for (uint32_t index = 0; index < draws.size(); ++index) {
    const Made& made = draws[index];
    const bool masked = (made.kind.record_flags & RECORD_MASKED) != 0;
    const uint32_t mask = made.slice | (made.kind.record_flags << 16);
    const uint32_t twin_first = made.template_first + 1000;
    const uint64_t draw_place = next_place;
    const auto instance_blocks = static_cast<uint32_t>((made.clusters.size() * 9) + 5);
    // Its templates' micromaps: an alpha-tested set's, but not every one's (baked later).
    const bool micromaps = masked && cluster_index < templated && index % 3 != 0;
    const uint64_t micromap_array = MICROMAPS_ADDRESS + (index * 128ull);
    const uint64_t micromap_indices = MICROMAP_INDICES_ADDRESS + (index * 4ull);
    const uint64_t block_address = VERTICES_ADDRESS + (uint64_t{made.first_vertex} * 16);
    const uint32_t rows_texel = (made.rows == NONE || scene.piece != 0) ? made.rows : (made.rows | RT_ROWS_IN_PIECE);
    const std::array<Uint4, RT_DRAW_ROWS> rows = {{
        {cluster_index, piece_place + made.first_vertex, made.set_bytes, static_cast<uint32_t>(made.clusters.size())},
        {made.vertices, made.triangles, made.slot, made.uv},
        {mask, 1000 + index, made.kind.flags, made.template_first},
        {rows_texel, (masked ? std::bit_cast<uint32_t>(made.cutoff) : 0u), 0, 0},
        {static_cast<uint32_t>(draw_place), static_cast<uint32_t>(draw_place >> 32), instance_blocks, made.kind.twin ? twin_first : NONE},
        micromaps ? Uint4{static_cast<uint32_t>(micromap_array), static_cast<uint32_t>(micromap_array >> 32), static_cast<uint32_t>(micromap_indices),
                          static_cast<uint32_t>(micromap_indices >> 32)}
                  : Uint4{},
        {static_cast<uint32_t>(block_address), static_cast<uint32_t>(block_address >> 32), 0, 0},
    }};
    std::ranges::copy(rows, scene.table.begin() + (size_t{index} * RT_DRAW_ROWS));
    if (cluster_index < templated) {
      next_place += uint64_t{instance_blocks} * made.instances * 128;
      scene.template_offsets.resize(std::max(scene.template_offsets.size(), made.template_first + made.clusters.size()));
      for (uint32_t place = 0; place < scene.template_offsets.size(); ++place) scene.template_offsets[place] = (1u << 25) + (place * 5);  // every place needs the high word
    }
    const bool severs = Severs(made.kind.flags, masked);
    for (uint32_t instance = 0; instance < made.instances; ++instance) {
      for (uint32_t local = 0; local < made.clusters.size(); ++local, ++cluster_index) {
        const Cluster& cluster = made.clusters[local];
        const uint32_t first_vertex = made.first_vertex + (instance * made.vertices) + cluster.desc[0];
        const uint32_t first_triangle = (instance * made.triangles) + cluster.desc[2];
        const uint64_t vertices_at = VERTICES_ADDRESS + (uint64_t{first_vertex} * 16);
        const uint64_t corners_at = SETS_ADDRESS + made.set_bytes + (made.clusters.size() * 16) + (cluster.desc[2] * 3);
        // Its triangles: its list, the vertices its good ones use, and what they say of the man's cut.
        std::vector<uint8_t> list;
        std::vector<uint8_t> used(cluster.desc[1]);
        uint32_t garbage = 0;
        bool cut = false;
        bool stands = false;
        for (uint32_t triangle = 0; triangle < cluster.triangles.size() && (!made.left_out[instance] || instance == 0); ++triangle) {
          std::array<uint32_t, 3> corners = cluster.triangles[triangle];
          const auto cut_corners = severs ? std::ranges::count_if(corners, [&](uint32_t corner) { return Cut(scene.vertices[first_vertex + corner][3], masked); }) : 0;
          cut = cut || cut_corners != 0;
          if (ModelTriangle(&scene, {first_vertex + corners[0], first_vertex + corners[1], first_vertex + corners[2]}, (made.kind.flags & dlaa_bridge::RT_TERRAIN) == 0,
                            1000 + index, made.slot + first_triangle + triangle,
                            (instance == 0 && made.uv != NONE) ? made.uv + ((first_triangle + triangle) * 3) : NONE, false)) {
            ++garbage;
            stands = true;
            corners.fill(corners[0]);
          } else {
            stands = stands || cut_corners < (masked ? 1 : 3);
            for (const uint32_t corner : corners) used[corner] = 1;
          }
          for (const uint32_t corner : corners) list.push_back(static_cast<uint8_t>(corner));
        }
        const bool gone = cut && !stands;
        scene.cuts[0] += cut ? 1 : 0;
        scene.cuts[1] += gone ? 1 : 0;
        if (gone) {
          for (const auto& corners : cluster.triangles) {
            for (const uint32_t corner : corners) std::copy_n(scene.vertices[first_vertex].begin(), 3, scene.vertices_after[first_vertex + corner].begin());
          }
        }
        const uint32_t mark = (made.left_out[instance] || (gone && sway_cut)) ? 1 : 0;
        const uint32_t counts = cluster.desc[3] | (cluster.desc[1] << 9) | (CLUSTER_POSITION_BITS << 18) | (1u << 24);
        // rt_d3d12.hpp GeometryFlags: cloth each hit once, what a ray asks about none, the rest solid.
        const uint32_t id_flags = cluster_index | ((made.kind.record_flags & RECORD_THIN) != 0 ? 1u << 30 : ((masked || cut) ? 0u : 1u << 31));
        if (cluster_index < templated) {
          const uint64_t template_at = TEMPLATES_ADDRESS + (uint64_t{((cut && made.kind.twin) ? twin_first : made.template_first) + local} * TEMPLATE_BYTES);
          const std::array<uint32_t, 8> arguments = {cluster_index, cluster_index, static_cast<uint32_t>(template_at), static_cast<uint32_t>(template_at >> 32),
                                                     static_cast<uint32_t>(vertices_at), static_cast<uint32_t>(vertices_at >> 32), 16, mark};
          std::ranges::copy(arguments, scene.arguments.begin() + (cluster_index * 8));
          const uint64_t place = draw_place + (((uint64_t{instance} * instance_blocks) + scene.template_offsets[made.template_first + local]) * 128);
          StoreAddress(&scene.arguments, scene.layout.Places() + (uint64_t{cluster_index} * 8), place);
        } else {
          const std::array<uint32_t, 16> arguments = {cluster_index, 0, counts, id_flags,
                                                      1u | (16u << 16), 0, static_cast<uint32_t>(corners_at), static_cast<uint32_t>(corners_at >> 32),
                                                      static_cast<uint32_t>(vertices_at), static_cast<uint32_t>(vertices_at >> 32), 0, 0, 0, 0, 0, mark};
          std::ranges::copy(arguments, scene.arguments.begin() + (built_arguments / 4) + ((cluster_index - templated) * 16));
        }
        scene.records[FIRST_RECORD + cluster_index] = {NONE, made.slot + first_triangle, mask,
                                                       (masked ? std::bit_cast<uint32_t>(made.cutoff) : 0) | (cut ? RECORD_SEVERED : 0u)};
        scene.places[FIRST_RECORD + cluster_index] = {piece_place + first_vertex, static_cast<uint32_t>(corners_at - SETS_ADDRESS)};
        scene.later_clusters += (cluster.desc[2] != 0) ? 1 : 0;
        if (made.left_out[instance] && instance != 0) continue;
        if (garbage == cluster.triangles.size()) {
          EmptyCluster(&scene.arguments, scene, cluster_index);
        } else if (garbage != 0) {
          Repair& repair = scene.repairs.emplace_back(Repair{.cluster = cluster_index});
          std::memcpy(repair.list.data(), list.data(), list.size());
          const auto first_used = static_cast<uint32_t>(std::ranges::find(used, uint8_t{1}) - used.begin());
          for (uint32_t corner = 0; corner < cluster.desc[1]; ++corner) repair.corners.push_back(scene.vertices[first_vertex + (used[corner] != 0 ? corner : first_used)]);
          const bool with_micromaps = micromaps && !cut;
          repair.arguments = {cluster_index, 0, counts | (with_micromaps ? 4u << 28 : 0u), id_flags, 1u | (16u << 16), with_micromaps ? 4u << 16 : 0u};
          if (with_micromaps) {
            StoreAddress(&repair.arguments, 48, micromap_array);
            StoreAddress(&repair.arguments, 56, micromap_indices + (uint64_t{cluster.desc[2]} * 4));
          }
        }
      }
    }
  }
  // The room for the repairs: known now.
  scene.left_out[4] = static_cast<uint32_t>(scene.repairs.size());
  if (repaired_quarters != 0) scene.layout.repairs = std::max(static_cast<uint32_t>(scene.repairs.size()) * repaired_quarters / 4, 1u);
  scene.arguments.resize(scene.layout.Bytes() / 4, UNWRITTEN);
  if (scene.layout.repairs != 0) std::fill_n(scene.arguments.begin() + static_cast<ptrdiff_t>(scene.layout.Repairs() / 4), 4, 0u);
  scene.table[RT_DRAW_HEAD] = {scene.layout.room, scene.layout.repairs, REPAIR_STRIDE, 0};
  StoreAddress(&scene.table[RT_DRAW_HEAD + 1], 0, ARGUMENTS_ADDRESS);
  StoreAddress(&scene.table[RT_DRAW_HEAD + 1], 8, CLAS_ADDRESS);
  StoreAddress(&scene.table[RT_DRAW_HEAD + 2], 0, ZEROS_ADDRESS);
  return scene;
}

// What `arguments` must be, by the numbers they themselves give the clusters with a garbage triangle: one among the lists, and one from
// templates another among the builds; none when a number is given twice, not below the room or not from 0 on.
std::optional<std::vector<uint32_t>> ExpectedArguments(const Scene& scene, const std::vector<uint32_t>& arguments) {
  const ArgumentsLayout& layout = scene.layout;
  const auto address = [&](uint64_t byte) { return arguments[byte / 4] | (uint64_t{arguments[(byte / 4) + 1]} << 32); };
  std::vector<uint32_t> expected = scene.arguments;
  std::vector<uint8_t> lists(layout.repairs);
  std::vector<uint8_t> builds(layout.repairs);
  for (const Repair& repair : scene.repairs) {
    const bool from_template = repair.cluster < scene.templated;
    const uint64_t own_place = layout.Places() + (uint64_t{repair.cluster} * 8);
    const uint64_t own_arguments = from_template ? repair.cluster * 32ull : layout.Built() + ((repair.cluster - scene.templated) * 64ull);
    const bool empty = from_template ? std::equal(expected.begin() + static_cast<ptrdiff_t>(own_place / 4), expected.begin() + static_cast<ptrdiff_t>(own_place / 4) + 2,
                                                  arguments.begin() + static_cast<ptrdiff_t>(own_place / 4))
                                     : address(own_arguments + 24) == ZEROS_ADDRESS;
    if (empty) {
      EmptyCluster(&expected, scene, repair.cluster);
      continue;
    }
    const uint64_t build = from_template ? (address(own_place) - CLAS_ADDRESS) / REPAIR_STRIDE : 0;
    if (from_template && (build >= layout.repairs || std::exchange(builds[build], uint8_t{1}) != 0)) return std::nullopt;
    const uint64_t build_arguments = layout.RepairArguments() + (build * RT_REPAIR_ARGS_BYTES);
    const uint64_t list = (address((from_template ? build_arguments : own_arguments) + 24) - ARGUMENTS_ADDRESS - layout.RepairLists()) / RT_REPAIR_LIST_BYTES;
    if (list >= layout.repairs || std::exchange(lists[list], uint8_t{1}) != 0) return std::nullopt;
    const uint64_t list_at = layout.RepairLists() + (list * RT_REPAIR_LIST_BYTES);
    const uint64_t corners_at = layout.RepairCorners() + (list * RT_REPAIR_CORNERS_BYTES);
    std::ranges::copy(repair.list, expected.begin() + static_cast<ptrdiff_t>(list_at / 4));
    std::memcpy(expected.data() + (corners_at / 4), repair.corners.data(), repair.corners.size() * 16);
    if (from_template) {
      EmptyCluster(&expected, scene, repair.cluster);
      std::ranges::copy(repair.arguments, expected.begin() + static_cast<ptrdiff_t>(build_arguments / 4));
      for (const uint64_t place : {own_place, layout.RepairPlaces() + (build * RT_REPAIR_PLACE_BYTES)}) StoreAddress(&expected, place, CLAS_ADDRESS + (build * REPAIR_STRIDE));
    }
    StoreAddress(&expected, (from_template ? build_arguments : own_arguments) + 24, ARGUMENTS_ADDRESS + list_at);
    StoreAddress(&expected, (from_template ? build_arguments : own_arguments) + 32, ARGUMENTS_ADDRESS + corners_at);
  }
  const auto given = [](uint8_t taken) { return taken != 0; };
  if (!std::ranges::is_partitioned(lists, given) || !std::ranges::is_partitioned(builds, given)
      || std::ranges::count_if(lists, given) != std::min(std::ssize(scene.repairs), std::ssize(lists))) return std::nullopt;
  if (layout.repairs != 0) expected[layout.Repairs() / 4] = static_cast<uint32_t>(std::ranges::count_if(builds, given));
  return expected;
}

bool ArgumentsRight(const Scene& scene, const std::vector<uint32_t>& arguments) {
  const auto expected = ExpectedArguments(scene, arguments);
  return expected && *expected == arguments;
}

// A fault in one of the kernels' files: `from`, which stands there once, replaced.
struct Planted {
  const char* name = nullptr;
  std::wstring_view file;
  std::string_view from;
  std::string_view to;
  bool uvs = false;       // seen in the UVs, else in the clusters' arguments
  bool vertices = false;  // in the vertices instead
};
// The bytes alone are judged and nothing is built from them, so faults that would cost the card in a frame are safe here.
constexpr std::wstring_view COMPACT_FILE = L"rt_compact.cs_6_5.hlsl";
constexpr std::wstring_view CAPTURES_FILE = L"rt_scene_data.cs_6_5.hlsl";
constexpr std::array PLANTED = {
    Planted{"a garbage triangle's indices as they are, its corner on a good one", COMPACT_FILE, "staged_list[thread.x] = own.x * 0x010101u;",
            "staged_list[thread.x] = packed & 0xFFFFFFu;"},
    Planted{"no test for what is no number", L"rt_scene.hlsli", "return NotFinite(corner) || any(abs(corner) > MAX_COORDINATE);", "return any(abs(corner) > MAX_COORDINATE);"},
    Planted{"an unused corner copied as it is", COMPACT_FILE, "if ((corners_used[from / 32u] & (1u << (from % 32u))) == 0u) {", "if (false) {"},
    Planted{"the template given the corners as they are", COMPACT_FILE, "cluster_args.Store2(arguments + 16u, draws[RT_DRAW_HEAD + 2u].xy);", ""},
    Planted{"a cluster past the room keeps its corners", COMPACT_FILE, "cluster_args.Store2(arguments + 16u, zeros);", ""},
    Planted{"the micromap's indices left out", COMPACT_FILE, "Address(micromaps.zw, desc.z * 4u)", "uint2(0u, 0u)"},
    Planted{"the micromap's indices one entry on", COMPACT_FILE, "Address(micromaps.zw, desc.z * 4u)", "Address(micromaps.zw, desc.z * 4u + 4u)"},
    Planted{"a build's number given past the room for lists", COMPACT_FILE, "if (place < room.y && from_template) {", "if (from_template) {"},
    Planted{"one number for lists and builds", COMPACT_FILE, "const uint repair = repair_arguments + repair_argument * RT_REPAIR_ARGS_BYTES;",
            "const uint repair = repair_arguments + place * RT_REPAIR_ARGS_BYTES;"},
    Planted{"a cluster without a good triangle repaired", COMPACT_FILE, "if (thread.x == 0u && garbage < desc.w) {",
            "if (thread.x == 0u) {\n    if (garbage == desc.w) corners_used[0] = 1u;"},
    Planted{"a unit's far first corner out of range", COMPACT_FILE, "left_out = !GarbageCorner(asfloat(place))", "left_out = !NotFinite(asfloat(place))"},
    Planted{"a repaired cluster's corners without their piece", COMPACT_FILE, "BuildCorner(first_vertex + from)", "BuildCorner((first_vertex & CORNER_IN_PIECE) + from)"},
    Planted{"the streamed rows read from the helper's own piece", COMPACT_FILE, "if ((rows & RT_ROWS_IN_PIECE) != 0u) return", "if (true) return"},
    Planted{"UVs counted on from none, a draw no bake reads", COMPACT_FILE, "(instance == 0u && block.w != NO_UVS)", "(instance == 0u)", true},
};
constexpr std::array PLANTED_CAPTURES = {
    Planted{"UVs counted on from none, a moving leaf's", CAPTURES_FILE, "(uvs != NO_UVS)", "(masked)", true},
    Planted{"water taken for a part", CAPTURES_FILE, "CAPTURE_DYNAMIC | CAPTURE_TERRAIN | CAPTURE_WATER", "CAPTURE_DYNAMIC | CAPTURE_TERRAIN", false, true},
};

// A left-out triangle's cluster: as it was before the things, and past its thing's end.
constexpr std::array PLANTED_CLUSTERS = {
    Planted{"a thing taken for a cluster", CAPTURES_FILE, "const uint before = in_thing % CAPTURE_CLUSTER_TRIANGLES;", "const uint before = in_thing;"},
    Planted{"full clusters in a row", CAPTURES_FILE, "const uint in_thing = local % thing_triangles;", "const uint in_thing = local;"},
    Planted{"a cluster past its thing's end", CAPTURES_FILE, "min(thing_triangles - (in_thing - before), (capture.y / 3u) - first)", "(capture.y / 3u) - first"},
};

// The kernels' files and what they include, with the faults of `planted`.
class Sources final : public IDxcIncludeHandler {
 public:
  Sources(IDxcUtils* utils, std::span<const Planted> planted) : utils_(utils), planted_(planted) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    ComPtr<IDxcBlobEncoding> file;
    if (FAILED(utils_->LoadFile(name, nullptr, &file))) return E_FAIL;
    std::string text(static_cast<const char*>(file->GetBufferPointer()), file->GetBufferSize());
    for (const Planted& fault : planted_) {
      if (!std::wstring_view(name).ends_with(fault.file)) continue;
      const size_t at = text.find(fault.from);
      if (at == std::string::npos || text.find(fault.from, at + 1) != std::string::npos) return E_FAIL;
      text.replace(at, fault.from.size(), fault.to);
    }
    ComPtr<IDxcBlobEncoding> made;
    const HRESULT status = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &made);
    *source = made.Detach();
    return status;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  // On the caller's stack, outliving the compile.
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  IDxcUtils* utils_;
  std::span<const Planted> planted_;
};

// The triangles of the pool whose 36 bytes differ.
std::vector<uint32_t> SlotsOff(const std::vector<uint32_t>& pool, const std::vector<uint32_t>& expected) {
  std::vector<uint32_t> off;
  for (size_t slot = 0; slot < expected.size() / 9; ++slot) {
    if (std::memcmp(pool.data() + (slot * 9), expected.data() + (slot * 9), 36) != 0) off.push_back(static_cast<uint32_t>(slot));
  }
  return off;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder> [another tree's dlaa_helper folder]\n");
    return 2;
  }
  const std::string helper = std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper";
  const std::string dxc_folder = argv[2];
  const std::string other_helper = (argc > 3) ? argv[3] : "";
  int failures = 0;
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  // The tables' layout: how the scenes above write them, in the words of the kernels that read them.
  for (const std::string& folder : {helper, other_helper}) {
    if (folder.empty()) continue;
    for (const auto& [file, reads] : {std::pair{"rt_scene_data.cs_6_5.hlsl", "capture_table[low * 3u + 2u].x"}, std::pair{"rt_compact.cs_6_5.hlsl", "draws[draw_row + RT_DRAW_MICROMAPS]"}}) {
      std::ifstream source(folder + "\\" + file, std::ios::binary);
      if (std::string(std::istreambuf_iterator<char>(source), {}).find(reads) != std::string::npos) continue;
      std::printf("REFUSED, nothing run: %s\\%s does not read this test's table (%s)\n", folder.c_str(), file, reads);
      return 2;
    }
  }

  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  ComPtr<IDxcIncludeHandler> includes;  // part 7's
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&includes)));

  if (GetEnvironmentVariableA("RENODX_TW_TEST_DEBUG_LAYER", nullptr, 0) != 0) {
    ComPtr<ID3D12Debug> debug_layer;
    CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_layer))));
    debug_layer->EnableDebugLayer();
    if (GetEnvironmentVariableA("RENODX_TW_TEST_GPU_VALIDATION", nullptr, 0) != 0) {
      ComPtr<ID3D12Debug1> validation;
      CHECK(SUCCEEDED(debug_layer.As(&validation)));
      validation->SetEnableGPUBasedValidation(TRUE);
    }
  }
  // A null adapter fails here: D3D12CreateDevice(nullptr) would take the default one.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;

  // The kernels' resources: b1, b2, t0 (the sets), t8 (the table), u6..u8 (vertices, left_out, arguments), u0 space1 (the
  // position pool) and a table of the typed u3 and u4 (records, UVs), t7 (the
  // streamed rows) and t53 on (rt_scene_pieces.hlsli's array).
  ComPtr<ID3D12RootSignature> root_signature;
  {
    std::array<D3D12_ROOT_PARAMETER, 10> parameters = {};
    parameters[9] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 18}};
    parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}};
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 2, .Num32BitValues = 20}};
    parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}};
    parameters[3] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 8}};
    parameters[4] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 6}};
    parameters[5] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 7}};
    parameters[6] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 8}};
    parameters[7] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 1}};
    const std::array<D3D12_DESCRIPTOR_RANGE, 3> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 2, .BaseShaderRegister = 3},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 7, .OffsetInDescriptorsFromTableStart = 2},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = CORNER_PIECES, .BaseShaderRegister = 53, .OffsetInDescriptorsFromTableStart = 3},
    }};
    parameters[8] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 3, .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    CHECK(SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)));
    CHECK(SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_signature))));
  }

  using Kernels = std::array<ComPtr<ID3D12PipelineState>, 2>;  // rt_scene_data, rt_compact
  const auto compile = [&](const std::string& folder, const std::vector<LPCWSTR>& defines, Kernels* kernels, std::span<const Planted> planted = {}) {
    Sources sources(utils.Get(), planted);
    for (size_t index = 0; index < kernels->size(); ++index) {
      const std::string file = folder + ((index == 0) ? "\\rt_scene_data.cs_6_5.hlsl" : "\\rt_compact.cs_6_5.hlsl");
      const std::wstring path(file.begin(), file.end());
      ComPtr<IDxcBlob> source;
      if (FAILED(sources.LoadSource(path.c_str(), &source))) {
        std::printf("%s did not load, or a fault does not stand in it once\n", file.c_str());
        return false;
      }
      std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
      for (const LPCWSTR define : defines) arguments.insert(arguments.end(), {L"-D", define});
      const DxcBuffer text = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_UTF8};
      ComPtr<IDxcResult> result;
      HRESULT status = E_FAIL;
      if (FAILED(compiler->Compile(&text, arguments.data(), static_cast<UINT32>(arguments.size()), &sources, IID_PPV_ARGS(&result)))
          || FAILED(result->GetStatus(&status)) || FAILED(status)) {
        ComPtr<IDxcBlobUtf8> errors;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
        std::printf("%s: %s\n", file.c_str(), errors ? errors->GetStringPointer() : "no compiler output");
        return false;
      }
      ComPtr<IDxcBlob> code;
      result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr);
      const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root_signature.Get(),
                                                      .CS = {.pShaderBytecode = code->GetBufferPointer(), .BytecodeLength = code->GetBufferSize()}};
      if (FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&(*kernels)[index])))) {
        std::printf("%s: no pipeline\n", file.c_str());
        return false;
      }
    }
    return true;
  };

  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = (heap == D3D12_HEAP_TYPE_DEFAULT) ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 3 + CORNER_PIECES, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> descriptors;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&descriptors))));

  // The scene's pass, as the host sends it (rows of 65535 groups): one dispatch, two with captures built from clusters (`points`).
  const auto run = [&](const Kernels& kernels, const Scene& scene, Output* output, bool points = true) {
    enum : size_t { POSITIONS, UVS, RECORDS, ARGUMENTS, VERTICES, LEFT_OUT, PLACES, OUTPUTS };  // PLACES: in POSITIONS' buffer
    const std::array<uint64_t, OUTPUTS> sizes = {scene.positions.size() * 4, scene.uvs.size() * 4, scene.records.size() * 16,
                                                 scene.arguments.size() * 4, scene.vertices.size() * 16, LEFT_OUT_WORDS * 4, scene.places.size() * 8};
    std::array<uint32_t, LEFT_OUT_WORDS> left_out_start = {};
    left_out_start[3] = NONE;
    std::array<ComPtr<ID3D12Resource>, OUTPUTS> written;
    std::array<ComPtr<ID3D12Resource>, OUTPUTS> staging;
    std::array<ComPtr<ID3D12Resource>, OUTPUTS> readback;
    for (size_t index = 0; index < OUTPUTS; ++index) {
      written[index] = (index == PLACES) ? written[POSITIONS]
                                         : buffer((index == POSITIONS) ? CORNER_PLACES_OFFSET + sizes[PLACES] : sizes[index], D3D12_HEAP_TYPE_DEFAULT,
                                                  D3D12_RESOURCE_STATE_COMMON);
      staging[index] = buffer(sizes[index], D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
      readback[index] = buffer(sizes[index], D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
      void* mapped = nullptr;
      if (!written[index] || !staging[index] || !readback[index] || FAILED(staging[index]->Map(0, nullptr, &mapped))) return false;
      if (index == VERTICES && scene.piece == 0) {
        std::memcpy(mapped, scene.vertices.data(), sizes[index]);
      } else if (index == VERTICES) {
        for (uint32_t word = 0; word < sizes[index] / 4; ++word) static_cast<uint32_t*>(mapped)[word] = OwnWord(word);
      } else if (index == LEFT_OUT) {
        std::memcpy(mapped, left_out_start.data(), sizes[index]);
      } else {
        std::memset(mapped, 0xCD, sizes[index]);
        // The repairs' count at 0, as the host copies it there.
        if (index == ARGUMENTS && scene.layout.repairs != 0) std::memset(static_cast<uint8_t*>(mapped) + scene.layout.Repairs(), 0, 16);
      }
      staging[index]->Unmap(0, nullptr);
      list->CopyBufferRegion(written[index].Get(), (index == PLACES) ? CORNER_PLACES_OFFSET : 0, staging[index].Get(), 0, sizes[index]);
    }
    const auto read_only = [&](const void* data, size_t size) {
      ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
      if (void* mapped = nullptr; resource && SUCCEEDED(resource->Map(0, nullptr, &mapped))) {
        std::memcpy(mapped, data, size);
        resource->Unmap(0, nullptr);
      }
      return resource;
    };
    const ComPtr<ID3D12Resource> table = read_only(scene.table.data(), scene.table.size() * 16);
    const ComPtr<ID3D12Resource> sets = read_only(scene.sets.data(), scene.sets.size() * 4);
    const ComPtr<ID3D12Resource> template_offsets = read_only(scene.template_offsets.data(), scene.template_offsets.size() * 4);
    const ComPtr<ID3D12Resource> streamed = (scene.piece != 0) ? read_only(scene.vertices.data(), scene.vertices.size() * 16) : nullptr;
    if (!table || !sets || !template_offsets || (scene.piece != 0 && !streamed)) return false;
    const auto barriers = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      std::array<D3D12_RESOURCE_BARRIER, PLACES> all = {};
      for (size_t index = 0; index < all.size(); ++index) {
        all[index].Transition = {.pResource = written[index].Get(), .StateBefore = before, .StateAfter = after};
      }
      list->ResourceBarrier(static_cast<UINT>(all.size()), all.data());
    };
    barriers(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (const auto& [place, index, format, bytes] : {std::tuple{0u, RECORDS, DXGI_FORMAT_R32G32B32A32_UINT, 16u}, std::tuple{1u, UVS, DXGI_FORMAT_R32_UINT, 4u}}) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = static_cast<UINT>(sizes[index] / bytes)}};
      device->CreateUnorderedAccessView(written[index].Get(), nullptr, &view, {descriptors->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{place} * step)});
    }
    const D3D12_SHADER_RESOURCE_VIEW_DESC streamed_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
                                                           .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                           .Buffer = {.NumElements = static_cast<UINT>(scene.vertices.size() * 4), .Flags = D3D12_BUFFER_SRV_FLAG_RAW}};
    for (UINT place = 2; place < 3 + CORNER_PIECES; ++place) {
      device->CreateShaderResourceView((place == 2 || place == 3 + scene.piece) ? streamed.Get() : nullptr, &streamed_view,
                                       {descriptors->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{place} * step)});
    }
    ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_signature.Get());
    list->SetPipelineState(kernels[scene.compact ? 1 : 0].Get());
    list->SetComputeRoot32BitConstants(0, 8, scene.dispatch.data(), 0);
    list->SetComputeRoot32BitConstants(1, 20, scene.templates.data(), 0);
    list->SetComputeRootShaderResourceView(2, sets->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(3, table->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(9, template_offsets->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(4, written[VERTICES]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(5, written[LEFT_OUT]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(6, written[ARGUMENTS]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(7, written[POSITIONS]->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(8, descriptors->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch(std::min(scene.groups, ROW_GROUPS), (scene.groups + ROW_GROUPS - 1) / ROW_GROUPS, 1);
    if (points && !scene.capture_clusters.empty()) {
      const D3D12_RESOURCE_BARRIER emptied = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = written[VERTICES].Get()}};
      list->ResourceBarrier(1, &emptied);
      list->SetComputeRoot32BitConstant(0, 1u, 2);
      list->Dispatch(std::min(scene.groups, ROW_GROUPS), (scene.groups + ROW_GROUPS - 1) / ROW_GROUPS, 1);
    }
    barriers(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (size_t index = 0; index < OUTPUTS; ++index) {
      list->CopyBufferRegion(readback[index].Get(), 0, written[index].Get(), (index == PLACES) ? CORNER_PLACES_OFFSET : 0, sizes[index]);
    }
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    if (device->GetDeviceRemovedReason() != S_OK || FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(), nullptr))) return false;
    const std::array<std::vector<uint32_t>*, OUTPUTS> read = {&output->positions, &output->uvs, &output->records,
                                                              &output->arguments, &output->vertices, &output->left_out, &output->places};
    for (size_t index = 0; index < OUTPUTS; ++index) {
      void* mapped = nullptr;
      if (FAILED(readback[index]->Map(0, nullptr, &mapped))) return false;
      read[index]->resize(sizes[index] / 4);
      std::memcpy(read[index]->data(), mapped, sizes[index]);
      readback[index]->Unmap(0, nullptr);
    }
    return true;
  };

  const auto expect = [&](bool holds, const std::string& name, const std::string& what) {
    if (!holds) ++failures;
    std::printf("  %s %s: %s\n", holds ? "ok  " : "FAIL", name.c_str(), what.c_str());
  };
  const auto counts_equal = [](const std::vector<uint32_t>& left_out, const std::vector<uint32_t>& reference) {
    return std::ranges::all_of(COUNT_WORDS, [&](size_t word) { return left_out[word] == reference[word]; });
  };
  // The buffers of `output` that differ from `reference`'s, left_out's example (whichever triangle came first) apart; the
  // positions only at the slots of `written` and no places (another tree's kernels may have none); the arguments against the model.
  const auto differing = [&](const Scene& scene, const Output& output, const Output& reference, const std::vector<uint32_t>* written) {
    std::string names;
    if (written == nullptr) {
      if (output.positions != reference.positions) names += " positions";
      if (output.places != reference.places) names += " places";
    } else if (std::ranges::any_of(*written, [&](uint32_t slot) {
                 return std::memcmp(output.positions.data() + (size_t{slot} * 9), reference.positions.data() + (size_t{slot} * 9), 36) != 0;
               })) {
      names += " positions";
    }
    if (output.uvs != reference.uvs) names += " uvs";
    if (output.records != reference.records) names += " records";
    if (!ArgumentsRight(scene, output.arguments)) names += " arguments";
    if (output.vertices != reference.vertices) names += " vertices";
    if (!counts_equal(output.left_out, reference.left_out)) names += " left_out";
    return names;
  };

  Kernels shipped;
  Kernels place_of_set;
  CHECK(compile(helper, {}, &shipped));
  CHECK(compile(helper, {L"MUTANT_PLACE_OF_SET"}, &place_of_set));
  Kernels lane_stores;
  CHECK(compile(helper, {L"CONTROL_LANE_POSITION_STORES"}, &lane_stores));
  Kernels other;
  if (!other_helper.empty()) CHECK(compile(other_helper, {}, &other));
  // Part 10's. The bytes alone are judged here too.
  Kernels counted_cuts;
  CHECK(compile(helper, {L"COUNT_CUTS"}, &counted_cuts));
  enum class Shows { ALWAYS, WITH_SWAY_CUT, WITHOUT_SWAY_CUT, UPDATED };
  struct Plant {
    std::string name;
    std::vector<Planted> lines;
    Shows shows = Shows::ALWAYS;
    bool counts = false;  // built with COUNT_CUTS, seen in the count of the repairs asked for
    bool vertices = false;  // seen in the own piece alone
    Kernels kernels = {};
  };
  constexpr std::string_view EARLY_LINE = "if (thread.x == 0u && (!severs || !written)) {";
  constexpr std::string_view TEMPLATE_WORDS = "((cut && twin != NO_TWIN) ? twin : kind.w)";
  std::array<Plant, 13> severed_plants = {{
      // With rt_sway behind the pass the mark may stand, without it no copy is left out.
      {.name = "marked without SWAY_CUT (the 4 GB stride)",
       .lines = {{.file = COMPACT_FILE, .from = "left_out || (gone && (sway_flags & SWAY_CUT) != 0u));", .to = "left_out || gone);"}},
       .shows = Shows::WITHOUT_SWAY_CUT},
      {.name = "the flag not asked", .lines = {{.file = COMPACT_FILE, .from = "const bool severs = Severs(kind.z, masked);", .to = "const bool severs = true;"}}},
      {.name = "no asking template", .lines = {{.file = COMPACT_FILE, .from = TEMPLATE_WORDS, .to = "kind.w"}}},
      {.name = "the asking template of a set without", .lines = {{.file = COMPACT_FILE, .from = TEMPLATE_WORDS, .to = "(cut ? twin : kind.w)"}}},
      {.name = "every draw's arguments behind the barrier",
       .lines = {{.file = COMPACT_FILE, .from = EARLY_LINE, .to = "if (false) {"},
                 {.file = COMPACT_FILE,
                  .from = "bool cut = false;",
                  .to = "bool cut = false; if (thread.x == 0u && !severs) WriteCluster(cluster, kind.w + set_cluster, instance, set_cluster, clas_place, desc, block, kind, rest.y, first_vertex, vertices_address, first_triangle, corners, false, left_out);"}},
       .shows = Shows::WITH_SWAY_CUT},
      {.name = "a severed copy left out leaves before its arguments", .lines = {{.file = COMPACT_FILE, .from = EARLY_LINE, .to = "if (thread.x == 0u && !severs) {"}}, .shows = Shows::WITH_SWAY_CUT},
      {.name = "garbage counts as gone",
       .lines = {{.file = COMPACT_FILE, .from = "garbage_triangle || !NothingLeft(cut_corner, masked)", .to = "!garbage_triangle && !NothingLeft(cut_corner, masked)"}},
       .shows = Shows::WITH_SWAY_CUT},
      {.name = "a cluster from triangles with all its position bits", .lines = {{.file = COMPACT_FILE, .from = "(CLUSTER_POSITION_BITS << 18) | ", .to = ""}}},
      {.name = "a cut man's repaired cluster with micromaps", .lines = {{.file = COMPACT_FILE, .from = "any(micromaps.xy != 0u) && !cut;", .to = "any(micromaps.xy != 0u);"}}},
      {.name = "a cut man's repaired cluster solid", .lines = {{.file = COMPACT_FILE, .from = ": 0u), IdFlags(cluster, kind.x >> 16, cut)", .to = ": 0u), IdFlags(cluster, kind.x >> 16, false)"}}},
      {.name = "cloth without its flag",
       .lines = {{.file = COMPACT_FILE, .from = "if ((record_flags & RECORD_THIN) != 0u) return cluster | GEOMETRY_NO_DUPLICATE_ANYHIT;", .to = ""}}},
      {.name = "the cuts counted in the garbage's words",
       .lines = {{.file = COMPACT_FILE, .from = "InterlockedAdd(80u,", .to = "InterlockedAdd(64u,"}, {.file = COMPACT_FILE, .from = "InterlockedAdd(84u,", .to = "InterlockedAdd(68u,"}},
       .counts = true},
      {.name = "a streamed man cut off whole, emptied in the helper's own piece",
       .lines = {{.file = COMPACT_FILE, .from = " && (first_vertex >> CORNER_PIECE_SHIFT) < CORNER_STREAMED_PIECE", .to = ""}},
       .vertices = true},
  }};
  for (Plant& plant : severed_plants) {
    CHECK(compile(helper, plant.counts ? std::vector<LPCWSTR>{L"COUNT_CUTS"} : std::vector<LPCWSTR>{}, &plant.kernels, plant.lines));
  }
  // The same for the soldiers captured as drawn.
  std::array<Plant, 4> captured_plants = {{
      {.name = "a solid triangle left out for one cut corner",
       .lines = {{.file = CAPTURES_FILE, .from = "NothingLeft(CutCorners(fourth, masked), masked)) {", .to = "any(CutCorners(fourth, masked))) {"}}},
      {.name = "a solid record without its mark", .lines = {{.file = CAPTURES_FILE, .from = "(Severs(placement.w, false) ? RECORD_SEVERED : 0u)", .to = "0u"}}},
      {.name = "what is cut off at the camera",
       .lines = {{.file = CAPTURES_FILE, .from = "if (updated) left_out_at = vertices_written.Load3(vertex.x * 16u);", .to = ""}},
       .shows = Shows::UPDATED},
      {.name = "what is cut off on its second corner",
       .lines = {{.file = CAPTURES_FILE, .from = "if (updated) left_out_at = vertices_written.Load3(vertex.x * 16u);", .to = "if (updated) left_out_at = vertices_written.Load3(vertex.y * 16u);"}},
       .shows = Shows::UPDATED},
  }};
  for (Plant& plant : captured_plants) CHECK(compile(helper, {}, &plant.kernels, plant.lines));

  struct Case {
    std::string name;
    Scene scene;
    uint32_t runs = 1;
    std::span<const Planted> planted;
    bool severed_captures = false;
  };
  const auto judge = [&](const Case& test) {
    const Scene& scene = test.scene;
    std::printf("%s: %u groups, %zu triangles with positions, %zu without, %zu left out\n", test.name.c_str(), scene.groups, scene.written.size(),
                scene.skipped.size(), scene.left_out_triangles.size());
    Output output;
    if (!run(shipped, scene, &output)) return false;
    // Part 1.
    const std::vector<uint32_t> off = SlotsOff(output.positions, scene.positions);
    expect(off.empty(), "positions", std::to_string(off.size()) + " triangles off the model");
    std::vector<uint32_t> swapped = scene.positions;
    for (const uint32_t slot : scene.written) std::swap_ranges(swapped.begin() + (size_t{slot} * 9) + 3, swapped.begin() + (size_t{slot} * 9) + 6, swapped.begin() + (size_t{slot} * 9) + 6);
    const size_t swapped_off = SlotsOff(output.positions, swapped).size();
    const size_t swapped_all = SlotsOff(swapped, scene.positions).size();  // not the triangles that came empty: their corners are alike
    expect((swapped_all != 0 || scene.written.empty()) && swapped_off == swapped_all, "CONTROL corners swapped", std::to_string(swapped_off) + " of " + std::to_string(swapped_all) + " fail");
    std::vector<uint32_t> skipped = scene.skipped;
    std::ranges::sort(skipped);
    const std::vector<uint32_t> all_off = SlotsOff(output.positions, scene.positions_of_all);
    expect(all_off == skipped, "CONTROL positions for every triangle", std::to_string(all_off.size()) + " of " + std::to_string(skipped.size()) + " fail");
    const auto places_off = [&](const Output& tested) {
      size_t off = 0;
      for (size_t record = 0; record < scene.places.size(); ++record) {
        off += (std::memcmp(tested.places.data() + (record * 2), scene.places[record].data(), 8) != 0) ? 1 : 0;
      }
      return off;
    };
    expect(places_off(output) == 0, "places", std::to_string(places_off(output)) + " of " + std::to_string(scene.places.size()) + " records off the model");
    if (scene.compact) {
      Output misplaced;
      if (!run(place_of_set, scene, &misplaced)) return false;
      expect(places_off(misplaced) == scene.later_clusters, "CONTROL a cluster's place at its set's first triangle",
             std::to_string(places_off(misplaced)) + " of " + std::to_string(scene.later_clusters) + " fail");
    }
    // Part 2.
    std::string counted;
    std::string modelled;
    std::vector<uint32_t> model_counts(LEFT_OUT_WORDS);
    for (size_t count = 0; count < COUNT_WORDS.size(); ++count) {
      model_counts[COUNT_WORDS[count]] = scene.left_out[count];
      counted += (count == 0 ? "" : " / ") + std::to_string(output.left_out[COUNT_WORDS[count]]);
      modelled += (count == 0 ? "" : " / ") + std::to_string(scene.left_out[count]);
    }
    expect(counts_equal(output.left_out, model_counts), "left out", counted + ", the model " + modelled);
    const bool example = scene.left_out_triangles.empty()
                             ? output.left_out[3] == NONE
                             : std::ranges::any_of(scene.left_out_triangles, [&](const auto& triangle) { return std::equal(triangle.begin(), triangle.end(), output.left_out.begin() + 3); });
    expect(example, "left-out example", "source " + std::to_string(static_cast<int32_t>(output.left_out[3])));
    expect(output.uvs == scene.uvs, "uvs", std::to_string(scene.uvs.size()) + " words");
    expect(std::memcmp(output.records.data(), scene.records.data(), scene.records.size() * 16) == 0, "records", std::to_string(scene.records.size()));
    expect(ArgumentsRight(scene, output.arguments), "cluster arguments",
           std::to_string(scene.arguments.size()) + " words, " + std::to_string(scene.repairs.size()) + " clusters with a garbage triangle, room for " + std::to_string(scene.layout.repairs));
    // Part 9, its places then as written: the rest byte for byte.
    std::vector<Uint4> vertices_after = scene.vertices_after;
    for (uint32_t vertex = 0; scene.piece != 0 && vertex < vertices_after.size(); ++vertex) {
      for (uint32_t axis = 0; axis < 4; ++axis) vertices_after[vertex][axis] = OwnWord((vertex * 4) + axis);  // u6 is not touched
    }
    size_t puffs_off = 0;
    size_t puffs_off_wrong = 0;
    for (size_t index = 0; index < scene.puff_vertices.size(); ++index) {
      const size_t vertex = scene.puff_vertices[index];
      const auto off = [&](const std::array<double, 3>& place) {
        bool far_off = false;
        for (size_t axis = 0; axis < 3; ++axis) {
          const double written = std::bit_cast<float>(output.vertices[(vertex * 4) + axis]);
          far_off = far_off || (std::isnan(place[axis]) != std::isnan(written)) || std::abs(written - place[axis]) > PUFF_OFF;
        }
        return far_off;
      };
      if (off(scene.puff_places[index])) ++puffs_off;
      if (off(scene.puff_places_wrong[index])) ++puffs_off_wrong;
      std::copy_n(output.vertices.begin() + static_cast<ptrdiff_t>(vertex * 4), 3, vertices_after[vertex].begin());
    }
    if (!scene.puff_vertices.empty()) {
      expect(puffs_off == 0, "puffs", std::to_string(puffs_off) + " of " + std::to_string(scene.puff_vertices.size()) + " vertices off");
      expect(puffs_off_wrong != 0, "CONTROL the wrong side's middle", std::to_string(puffs_off_wrong) + " off");
    }
    expect(std::memcmp(output.vertices.data(), vertices_after.data(), vertices_after.size() * 16) == 0, "vertices after", std::to_string(vertices_after.size()));
    // Part 3.
    Output lanes;
    if (!run(lane_stores, scene, &lanes)) return false;
    const std::string lanes_off = differing(scene, lanes, output, nullptr);
    expect(lanes_off.empty(), "a thread's own stores", lanes_off.empty() ? "the same bytes" : "differ:" + lanes_off);
    // Part 4.
    for (uint32_t again = 1; again < test.runs; ++again) {
      Output repeated;
      if (!run(shipped, scene, &repeated)) return false;
      if (const std::string off_again = differing(scene, repeated, output, nullptr); !off_again.empty()) expect(false, "run " + std::to_string(again), "differ:" + off_again);
    }
    // Part 5.
    if (!scene.updated_vertices.empty()) {
      const auto worst = [&](const std::vector<uint32_t>& vertices) {
        size_t empty = 0;
        float farthest = 0.f;
        for (const uint32_t vertex : scene.updated_vertices) {
          for (size_t axis = 0; axis < 3; ++axis) {
            const uint32_t bits = vertices[(size_t{vertex} * 4) + axis];
            if (IsNaN(bits)) {
              ++empty;
            } else {
              farthest = std::max(farthest, std::abs(std::bit_cast<float>(bits)));
            }
          }
        }
        return std::pair{empty, farthest};
      };
      const auto [empty, farthest] = worst(output.vertices);
      expect(empty == 0 && farthest <= MAX_COORDINATE, "no NaN and nothing far off in what is updated",
             std::to_string(empty) + " NaN, the farthest " + std::to_string(farthest) + " m, of " + std::to_string(scene.updated_vertices.size()) + " vertices");
      const std::span model(reinterpret_cast<const uint32_t*>(vertices_after.data()), vertices_after.size() * 4);
      Scene unmarked = scene;
      Scene marked = scene;
      for (size_t entry = 1; entry < scene.table.size(); entry += 3) {
        unmarked.table[entry][3] &= ~CAPTURE_UPDATED;
        marked.table[entry][3] |= CAPTURE_UPDATED;
      }
      Output today;
      Output everywhere;
      if (!run(shipped, unmarked, &today) || !run(shipped, marked, &everywhere)) return false;
      expect(worst(today.vertices).first > 0, "CONTROL today's NaN", std::to_string(worst(today.vertices).first) + " NaN");
      expect(counts_equal(today.left_out, output.left_out), "the counts as without the mark", counted);
      if (marked.table != scene.table) {
        expect(!std::ranges::equal(everywhere.vertices, model), "CONTROL points in every capture", "differ from the model");
      }
      std::vector<uint32_t> own_first(model.begin(), model.end());
      const std::array<uint32_t, 3> camera = {scene.templates[0], scene.templates[1], scene.templates[2]};
      for (size_t index = 0; index < scene.updated_vertices.size(); ++index) {
        const uint32_t vertex = scene.updated_vertices[index];
        if (std::memcmp(own_first.data() + (size_t{vertex} * 4), camera.data(), 12) == 0) {
          std::copy_n(scene.vertices[scene.updated_vertices[index / 3 * 3]].begin(), 3, own_first.begin() + static_cast<ptrdiff_t>(size_t{vertex} * 4));
        }
      }
      expect(worst(own_first).second > MAX_COORDINATE, "CONTROL garbage at its own first vertex", "the farthest " + std::to_string(worst(own_first).second) + " m");
    }
    if (!scene.capture_clusters.empty()) {
      // The clusters with a NaN beside a triangle that stands or a place where none stands, and the metres the box of one grows by at most.
      const auto harm = [&](const std::vector<uint32_t>& vertices) {
        size_t beside = 0;
        float grown = 0.f;
        for (const Scene::CaptureCluster& cluster : scene.capture_clusters) {
          const bool none_stands = cluster.low[0] > cluster.high[0];
          bool empty = false;
          for (size_t word = size_t{cluster.first_vertex} * 4; word < (size_t{cluster.first_vertex} + cluster.vertices) * 4; ++word) {
            const size_t axis = word % 4;
            if (axis == 3) continue;
            const float place = std::bit_cast<float>(vertices[word]);
            if (none_stands || IsNaN(vertices[word])) {
              empty = empty || IsNaN(vertices[word]) != none_stands;
            } else {
              grown = std::max({grown, cluster.low[axis] - place, place - cluster.high[axis]});
            }
          }
          beside += empty ? 1 : 0;
        }
        return std::pair{beside, grown};
      };
      const auto text = [&](const std::pair<size_t, float>& found) {
        return std::to_string(found.first) + " of " + std::to_string(scene.capture_clusters.size()) + " clusters with a NaN beside one that stands or a place without one, a box grown by " + std::to_string(found.second) + " m";
      };
      expect(harm(output.vertices) == std::pair{size_t{0}, 0.f}, "left out of clusters", text(harm(output.vertices)));
      expect(std::ranges::any_of(scene.capture_clusters, [](const auto& cluster) { return cluster.low[0] > cluster.high[0]; }), "clusters with none that stands", "there");
      Scene unnamed = scene;
      Scene marked = scene;
      for (size_t entry = 0; entry < scene.table.size(); entry += 3) {
        unnamed.table[entry + 2][1] = 0;
        marked.table[entry + 2][1] = 0;
        if (scene.table[entry + 2][1] != 0) marked.table[entry + 1][3] |= CAPTURE_UPDATED;
      }
      Output today;
      Output camera;
      if (!run(shipped, unnamed, &today) || !run(shipped, marked, &camera)) return false;
      expect(harm(today.vertices).first > 0, "CONTROL today's NaN in clusters", text(harm(today.vertices)));
      expect(harm(camera.vertices).second > 100.f, "CONTROL points at the camera", text(harm(camera.vertices)));
      Output emptied;
      if (!run(shipped, scene, &emptied, false)) return false;
      expect(harm(emptied.vertices).first > 0, "CONTROL without the second dispatch", text(harm(emptied.vertices)));
      expect(counts_equal(today.left_out, output.left_out), "the counts as without clusters", counted);
      for (const Planted& planted : PLANTED_CLUSTERS) {
        Kernels faulty;
        Output wrong;
        if (!compile(helper, {}, &faulty, {&planted, 1}) || !run(faulty, scene, &wrong)) return false;
        expect(harm(wrong.vertices) != std::pair{size_t{0}, 0.f}, std::string("PLANTED ") + planted.name, text(harm(wrong.vertices)));
      }
    }
    // Part 10.
    if (scene.severed) {
      const bool sway_cut = (scene.templates[5] & 1u) != 0;
      Output counts;
      if (!run(counted_cuts, scene, &counts)) return false;
      expect(scene.cuts[0] > scene.cuts[1] && scene.cuts[1] != 0 && counts.left_out[CUT_WORDS[0]] == scene.cuts[0] && counts.left_out[CUT_WORDS[1]] == scene.cuts[1], "clusters cut, gone",
             std::to_string(counts.left_out[CUT_WORDS[0]]) + ", " + std::to_string(counts.left_out[CUT_WORDS[1]]) + "; the model " + std::to_string(scene.cuts[0]) + ", " + std::to_string(scene.cuts[1]));
      const std::string counting = differing(scene, counts, output, nullptr);
      expect(counting.empty(), "counting changes nothing", counting.empty() ? "the same bytes" : "differ:" + counting);
      for (const Plant& plant : severed_plants) {
        if (plant.vertices && scene.piece == 0) continue;
        if (plant.shows == Shows::WITH_SWAY_CUT && !sway_cut) continue;
        if (plant.shows == Shows::WITHOUT_SWAY_CUT && sway_cut) continue;
        Output wrong;
        if (!run(plant.kernels, scene, &wrong)) return false;
        if (plant.vertices) {
          expect(wrong.vertices != output.vertices, "PLANTED " + plant.name, "the own piece's words");
          continue;
        }
        if (plant.counts) {
          expect(wrong.left_out[17] != scene.left_out[4], "PLANTED " + plant.name, std::to_string(wrong.left_out[17]) + " repairs asked for, " + std::to_string(scene.left_out[4]) + " clusters with garbage");
          continue;
        }
        const auto expected = ExpectedArguments(scene, wrong.arguments);
        size_t words = 0;
        for (size_t word = 0; word < wrong.arguments.size(); ++word) words += (!expected || (*expected)[word] != wrong.arguments[word]) ? 1 : 0;
        expect(words != 0, "PLANTED " + plant.name, std::to_string(words) + " argument words off");
        if (&plant == severed_plants.data()) expect(words == scene.cuts[1], "a word for each cluster gone", std::to_string(scene.cuts[1]));
      }
    }
    if (test.severed_captures) {
      // How far the cut-off triangles' points lie outside their own triangle's box (metres).
      const auto outside = [&](const std::vector<uint32_t>& vertices) {
        float farthest = 0.f;
        for (const uint32_t first : scene.cut_off) {
          for (size_t word = 0; word < 12; ++word) {
            if (word % 4 == 3) continue;
            const float place = std::bit_cast<float>(vertices[(size_t{first} * 4) + word]);
            const auto own = [&](size_t corner) { return std::bit_cast<float>(scene.vertices[first + corner][word % 4]); };
            farthest = std::isnan(place) ? FLT_MAX : std::max({farthest, std::min({own(0), own(1), own(2)}) - place, place - std::max({own(0), own(1), own(2)})});
          }
        }
        return farthest;
      };
      if (!scene.updated_vertices.empty()) {
        expect(!scene.cut_off.empty() && outside(output.vertices) == 0.f, "what is cut off stays in the soldier's box", std::to_string(scene.cut_off.size()) + " triangles");
      }
      for (const Plant& plant : captured_plants) {
        if (plant.shows == Shows::UPDATED && scene.updated_vertices.empty()) continue;
        Output wrong;
        if (!run(plant.kernels, scene, &wrong)) return false;
        const std::string wrong_off = differing(scene, wrong, output, nullptr);
        expect(wrong_off == ((&plant == &captured_plants[1]) ? " records" : " vertices"), "PLANTED " + plant.name, "differ:" + wrong_off);
        if (&plant == &captured_plants[2]) expect(outside(wrong.vertices) > 0.f, "at the camera is outside the soldier's box", std::to_string(outside(wrong.vertices)) + " m");
      }
    }
    if (!other_helper.empty() && scene.updated_vertices.empty() && scene.capture_clusters.empty() && !scene.severed && !test.severed_captures) {
      Output others;
      if (!run(other, scene, &others)) return false;
      const std::string others_off = differing(scene, others, output, &scene.written);
      expect(others_off.empty(), "the other tree's kernels", others_off.empty() ? "the same bytes" : "differ:" + others_off);
    }
    // Part 4's controls.
    for (const Planted& planted : test.planted) {
      Kernels faulty;
      Output wrong;
      if (!compile(helper, {}, &faulty, {&planted, 1}) || !run(faulty, scene, &wrong)) return false;
      if (planted.vertices) {
        expect(wrong.vertices != output.vertices, std::string("CONTROL ") + planted.name, "the vertices off the model");
        continue;
      }
      expect(planted.uvs ? wrong.uvs != scene.uvs : !ArgumentsRight(scene, wrong.arguments), std::string("CONTROL ") + planted.name,
             planted.uvs ? "the UVs off the model" : "the arguments off the model");
    }
    return true;
  };

  for (const uint32_t seed : {1u, 2u, 3u}) {
    CHECK(judge({.name = "captures, seed " + std::to_string(seed), .scene = Captures(seed, 20000, false)}));
    CHECK(judge({.name = "compact draws, seed " + std::to_string(seed), .scene = Compact(seed, 160, 0, std::array{0u, 3u, 5u}[seed - 1], false)}));
  }
  CHECK(judge({.name = "one capture's few triangles", .scene = Captures(4, 1, false)}));
  CHECK(judge({.name = "captures past a row of groups", .scene = Captures(5, (ROW_GROUPS * 64) + 1000, true)}));
  CHECK(judge({.name = "compact clusters past a row of groups", .scene = Compact(6, 1, ROW_GROUPS + 2000, 4, false)}));
  CHECK(judge({.name = "left-out triangles on shared vertices", .scene = Compact(7, 160, 0, 3, true), .runs = 16}));
  CHECK(judge({.name = "left-out triangles on units' first vertices", .scene = Compact(8, 160, 0, 3, false, true), .runs = 16, .planted = PLANTED}));
  CHECK(judge({.name = "captures updated in place", .scene = Captures(8, 20000, false, true), .planted = PLANTED_CAPTURES}));
  for (const auto& [seed, quarters] : {std::array{9u, 4u}, std::array{10u, 3u}}) {
    CHECK(judge({.name = "soldiers who may be cut, seed " + std::to_string(seed), .scene = Compact(seed, 240, 0, quarters, false, false, true)}));
    CHECK(judge({.name = "those without rt_sway behind the pass, seed " + std::to_string(seed), .scene = Compact(seed, 240, 0, quarters, false, false, true, false)}));
  }
  CHECK(judge({.name = "captured soldiers who may be cut", .scene = Captures(11, 20000, false, false, true), .severed_captures = true}));
  CHECK(judge({.name = "those updated in place", .scene = Captures(12, 20000, false, true, true), .severed_captures = true}));
  CHECK(judge({.name = "captures built from clusters", .scene = Captures(13, 20000, false, false, false, true), .runs = 16}));
  CHECK(judge({.name = "captured soldiers who may be cut, built from clusters", .scene = Captures(14, 20000, false, false, true, true), .runs = 16, .severed_captures = true}));

  // Part 6.
  {
    random_bits.seed(9);
    double farthest = 0.0;
    double nearest_control = 1e30;
    for (int view = 0; view < 1000; ++view) {
      using Row = std::array<double, 4>;
      const double turn = Between(-3.14f, 3.14f);
      const double tilt = Between(-1.5f, 1.5f);
      const double distance = Between(0.f, 5000.f);
      const double around = Between(-3.14f, 3.14f);
      const std::array<double, 3> eye = {distance * std::cos(around), Between(-100.f, 800.f), distance * std::sin(around)};
      const std::array<double, 3> forward = {std::cos(tilt) * std::sin(turn), std::sin(tilt), std::cos(tilt) * std::cos(turn)};
      const std::array<double, 3> right = {std::cos(turn), 0.0, -std::sin(turn)};
      const std::array<double, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                        (forward[0] * right[1]) - (forward[1] * right[0])};
      const auto along = [&](const std::array<double, 3>& axis) { return Row{axis[0], axis[1], axis[2], -((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2]))}; };
      const Row x = along(right);
      const Row y = along(up);
      const Row w = along(forward);
      const double scale = 1.0 / std::tan(Between(0.2f, 0.8f));
      const std::array<double, 2> jitter = {Between(-1.f, 1.f) / 3840.0, Between(-1.f, 1.f) / 2160.0};
      std::array<float, 16> view_projection = {};
      for (size_t column = 0; column < 4; ++column) {
        view_projection[column] = static_cast<float>((x[column] * scale * 9.0 / 16.0) + (w[column] * jitter[0]));
        view_projection[4 + column] = static_cast<float>((y[column] * scale) + (w[column] * jitter[1]));
        view_projection[8 + column] = static_cast<float>((w[column] * 1.0001) - ((column == 3) ? 0.5 : 0.0));
        view_projection[12 + column] = static_cast<float>(w[column]);
      }
      const auto off = [&](const std::array<float, 3>& camera) { return std::hypot(camera[0] - eye[0], camera[1] - eye[1], camera[2] - eye[2]); };
      farthest = std::max(farthest, off(twattila::dlaa_helper::CameraAt(view_projection.data())));
      std::copy_n(view_projection.begin() + 8, 4, view_projection.begin() + 12);
      nearest_control = std::min(nearest_control, off(twattila::dlaa_helper::CameraAt(view_projection.data())));
    }
    std::printf("the host's camera\n");
    expect(farthest <= 0.01, "1000 views with jitter", std::to_string(farthest * 1000.0) + " mm off at most");
    expect(nearest_control > 0.01, "CONTROL row 2 for row 3", std::to_string(nearest_control * 1000.0) + " mm off at least");
    expect(twattila::dlaa_helper::CameraAt(std::array<float, 16>{}.data()) == std::array<float, 3>{}, "a view without a camera", "the origin");
  }

  // Part 7.
  if (GetEnvironmentVariableA("RENODX_TW_TEST_NO_RAYS", nullptr, 0) != 0) {
    std::printf("part 7 NOT RUN (-NoRays)\n");
  } else {
    std::printf("a structure updated while triangles become points and back\n");
    constexpr uint32_t TRIANGLES = 64;
    constexpr uint32_t UPDATES = 30;
    ComPtr<ID3D12Device5> device5;
    ComPtr<ID3D12GraphicsCommandList4> list4;
    CHECK(SUCCEEDED(device.As(&device5)) && SUCCEEDED(list.As(&list4)));
    constexpr char TRACE[] = "RaytracingAccelerationStructure scene : register(t0); RWStructuredBuffer<uint2> hits : register(u0);\n"
                             "[numthreads(64, 1, 1)] void main(uint ray : SV_DispatchThreadID) {\n"
                             "  RayDesc desc; desc.Origin = float3((ray % 8u) * 10.f + 1.f, (ray / 8u) * 10.f + 1.f, -5.f); desc.TMin = 0.f;\n"
                             "  desc.Direction = float3(0.f, 0.f, 1.f); desc.TMax = 100.f;\n"
                             "  RayQuery<RAY_FLAG_FORCE_OPAQUE> query; query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, desc); query.Proceed();\n"
                             "  const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;\n"
                             "  hits[ray] = hit ? uint2(query.CommittedPrimitiveIndex(), asuint(query.CommittedRayT())) : 0xFFFFFFFFu; }";
    ComPtr<ID3D12RootSignature> trace_signature;
    ComPtr<ID3D12PipelineState> trace_pipeline;
    {
      std::array<D3D12_ROOT_PARAMETER, 2> parameters = {};
      parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV};
      parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV};
      const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = 2, .pParameters = parameters.data()};
      ComPtr<ID3DBlob> blob;
      ComPtr<ID3DBlob> error;
      CHECK(SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)));
      CHECK(SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&trace_signature))));
      std::array<LPCWSTR, 5> arguments = {L"trace", L"-T", L"cs_6_5", L"-E", L"main"};
      const DxcBuffer text = {.Ptr = TRACE, .Size = sizeof(TRACE) - 1, .Encoding = DXC_CP_ACP};
      ComPtr<IDxcResult> result;
      ComPtr<IDxcBlob> code;
      HRESULT status = E_FAIL;
      CHECK(SUCCEEDED(compiler->Compile(&text, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result))));
      CHECK(SUCCEEDED(result->GetStatus(&status)) && SUCCEEDED(status) && SUCCEEDED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr)));
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = trace_signature.Get(), .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
      CHECK(SUCCEEDED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&trace_pipeline))));
    }
    const ComPtr<ID3D12Resource> vertices = buffer(uint64_t{TRIANGLES} * 48, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const ComPtr<ID3D12Resource> instances = buffer(sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * 2, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    CHECK(vertices && instances);
    std::array<std::array<float, 4>, TRIANGLES * 3>* placed = nullptr;
    D3D12_RAYTRACING_INSTANCE_DESC* placed_instances = nullptr;
    CHECK(SUCCEEDED(vertices->Map(0, nullptr, reinterpret_cast<void**>(&placed))) && SUCCEEDED(instances->Map(0, nullptr, reinterpret_cast<void**>(&placed_instances))));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = TRIANGLES * 3, .VertexBuffer = {vertices->GetGPUVirtualAddress(), 16}}};
    // As rt_d3d12.hpp's build_dynamic.
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom = {
        .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
        .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE,
        .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry};
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top_inputs = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1,
                                                                             .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottom_info = {};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_info = {};
    device5->GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bottom_info);
    device5->GetRaytracingAccelerationStructurePrebuildInfo(&top_inputs, &top_info);
    CHECK(bottom_info.ResultDataMaxSizeInBytes != 0 && top_info.ResultDataMaxSizeInBytes != 0);
    // Updated in place, then built anew each time; a scratch each, no two builds share one.
    std::array<ComPtr<ID3D12Resource>, 2> bottoms;
    std::array<ComPtr<ID3D12Resource>, 2> tops;
    std::array<ComPtr<ID3D12Resource>, 4> scratches;
    std::array<ComPtr<ID3D12Resource>, 2> hits;
    std::array<ComPtr<ID3D12Resource>, 2> hits_read;
    for (size_t form = 0; form < 2; ++form) {
      bottoms[form] = buffer(bottom_info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
      tops[form] = buffer(top_info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
      scratches[form] = buffer(std::max(bottom_info.ScratchDataSizeInBytes, bottom_info.UpdateScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
      scratches[2 + form] = buffer(top_info.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
      hits[form] = buffer(uint64_t{TRIANGLES} * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
      hits_read[form] = buffer(uint64_t{TRIANGLES} * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
      CHECK(bottoms[form] && tops[form] && scratches[form] && scratches[2 + form] && hits[form] && hits_read[form]);
      placed_instances[form] = {.InstanceMask = 0xFF, .AccelerationStructure = bottoms[form]->GetGPUVirtualAddress()};
      for (size_t axis = 0; axis < 3; ++axis) placed_instances[form].Transform[axis][axis] = 1.f;
    }
    random_bits.seed(10);
    size_t wrong_updated = 0;
    size_t wrong_fresh = 0;
    size_t became_points = 0;
    size_t became_triangles = 0;
    std::array<bool, TRIANGLES> was_point = {};
    for (uint32_t update = 0; update <= UPDATES; ++update) {
      std::array<bool, TRIANGLES> point = {};
      std::array<float, TRIANGLES> depth = {};
      for (uint32_t triangle = 0; triangle < TRIANGLES; ++triangle) {
        // Triangle 5 a point at the build, a triangle at the first update and so on; 6 the other way round; the others at random.
        point[triangle] = (triangle == 5) ? update % 2 == 0 : ((triangle == 6) ? update % 2 == 1 : Pick(0, 3) == 0);
        depth[triangle] = Between(0.f, 50.f);
        const float x = static_cast<float>(triangle % 8) * 10.f;
        const float y = static_cast<float>(triangle / 8) * 10.f;
        const std::array<std::array<float, 4>, 3> corners = {{{x, y, depth[triangle], 0.f}, {x + 4.f, y, depth[triangle], 0.f}, {x, y + 4.f, depth[triangle], 0.f}}};
        for (size_t corner = 0; corner < 3; ++corner) {
          (*placed)[(triangle * 3) + corner] = point[triangle] ? std::array<float, 4>{CAMERA[0], CAMERA[1], CAMERA[2], 0.f} : corners[corner];
        }
        if (update != 0 && point[triangle] != was_point[triangle]) ++(point[triangle] ? became_points : became_triangles);
      }
      was_point = point;
      const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      for (size_t form = 0; form < 2; ++form) {
        const bool refit = form == 0 && update != 0;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = bottoms[form]->GetGPUVirtualAddress(), .Inputs = bottom,
                                                                    .SourceAccelerationStructureData = refit ? bottoms[form]->GetGPUVirtualAddress() : 0,
                                                                    .ScratchAccelerationStructureData = scratches[form]->GetGPUVirtualAddress()};
        if (refit) build.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
        list4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
      }
      list4->ResourceBarrier(1, &built);
      for (size_t form = 0; form < 2; ++form) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = tops[form]->GetGPUVirtualAddress(), .Inputs = top_inputs,
                                                                    .ScratchAccelerationStructureData = scratches[2 + form]->GetGPUVirtualAddress()};
        build.Inputs.InstanceDescs += form * sizeof(D3D12_RAYTRACING_INSTANCE_DESC);
        list4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
      }
      list4->ResourceBarrier(1, &built);
      list4->SetComputeRootSignature(trace_signature.Get());
      list4->SetPipelineState(trace_pipeline.Get());
      for (size_t form = 0; form < 2; ++form) {
        D3D12_RESOURCE_BARRIER state = {};
        state.Transition = {.pResource = hits[form].Get(), .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        list4->ResourceBarrier(1, &state);
        list4->SetComputeRootShaderResourceView(0, tops[form]->GetGPUVirtualAddress());
        list4->SetComputeRootUnorderedAccessView(1, hits[form]->GetGPUVirtualAddress());
        list4->Dispatch(1, 1, 1);
        state.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        state.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list4->ResourceBarrier(1, &state);
        list4->CopyBufferRegion(hits_read[form].Get(), 0, hits[form].Get(), 0, uint64_t{TRIANGLES} * 8);
      }
      CHECK(SUCCEEDED(list4->Close()));
      ID3D12CommandList* lists[] = {list4.Get()};
      tw_test::EndIfAsked();
      queue->ExecuteCommandLists(1, lists);
      queue->Signal(fence.Get(), ++fence_value);
      fence->SetEventOnCompletion(fence_value, nullptr);
      CHECK(device->GetDeviceRemovedReason() == S_OK && SUCCEEDED(allocator->Reset()) && SUCCEEDED(list4->Reset(allocator.Get(), nullptr)));
      std::array<std::array<std::array<uint32_t, 2>, TRIANGLES>, 2> found = {};
      for (size_t form = 0; form < 2; ++form) {
        void* mapped = nullptr;
        CHECK(SUCCEEDED(hits_read[form]->Map(0, nullptr, &mapped)));
        std::memcpy(&found[form], mapped, sizeof(found[form]));
        hits_read[form]->Unmap(0, nullptr);
      }
      for (uint32_t ray = 0; ray < TRIANGLES; ++ray) {
        const auto& [primitive, distance] = found[1][ray];
        const bool right = point[ray] ? primitive == NONE : (primitive == ray && std::abs(std::bit_cast<float>(distance) - (depth[ray] + 5.f)) < 1e-3f);
        wrong_fresh += right ? 0u : 1u;
        wrong_updated += (found[0][ray] == found[1][ray]) ? 0u : 1u;
      }
    }
    expect(wrong_fresh == 0, "a fresh build's hits", std::to_string(wrong_fresh) + " off the triangles as placed");
    expect(wrong_updated == 0, "the updated structure's hits",
           std::to_string(wrong_updated) + " of " + std::to_string((UPDATES + 1) * TRIANGLES) + " not a fresh build's (" + std::to_string(became_points) + " triangles became points, "
               + std::to_string(became_triangles) + " points triangles)");
  }
  if (ComPtr<ID3D12InfoQueue> messages; SUCCEEDED(device.As(&messages))) {
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(messages->GetMessage(index, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) ++failures;
      if (index < 20) std::printf("  debug layer: %s\n", message->pDescription);
    }
    std::printf("the debug layer's messages: %llu\n", messages->GetNumStoredMessages());
  }
  std::printf(failures == 0 ? "PASSED\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
