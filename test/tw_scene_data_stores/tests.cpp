// The helper's scene data passes (dlaa_helper/rt_scene_data.cs_6_5.hlsl and rt_compact.cs_6_5.hlsl, compiled as build.ps1
// compiles them) on the GPU against a CPU model of what they write (R-2363, R-2364): the position pool, normals, UVs,
// records, cluster arguments, the vertices with the left-out triangles emptied, the garbage counts. Every output starts as
// 0xCD bytes, so a store too many shows as much as one missing.
// 1. The position pool is the model's byte for byte: a still capture's triangle's three vertices at 36 x its normal's slot (garbage's
//    empty), none for what moves; behind them the place of its corners for each record of what moves (rt_corner_places.h): a
//    capture's first vertex, a cluster's and the first byte of its triangles in the sets.
// 2. The counts of left-out triangles are exact, their example is one of them; the vertices after the pass, UVs, records
//    and cluster arguments are the model's byte for byte, the normals within NORMAL_ANGLE.
// 3. The stores as whole lines (R-2364) write what a thread's own three stores do (CONTROL_LANE_POSITION_STORES).
// 4. A left-out triangle sharing vertices with good ones: the same bytes in every run (its NaN marks come after the
//    group's barrier).
// 5. Captures whose structure is updated in place (CAPTURE_UPDATED, R-2511): what is left out of them is a point, no NaN: past the
//    grass's range at its own first vertex, garbage and triangles that came empty at the camera; the counts as without the mark.
//    CONTROLS: the marks taken off the table (today's NaN), the marks on every capture (points everywhere), garbage at its own
//    first vertex (past MAX_COORDINATE).
// 6. The host's camera (rt_camera.hpp) from 1000 view-projections with jitter within 1 cm, 5 km from the origin. CONTROL: row 2 for
//    row 3.
// 7. A structure of 64 triangles updated 30 times while some become points and points become triangles: every ray's hit as a fresh
//    build's (the first run of a changed test 7 alone, -Alone, with D3D12's debug layer).
// 8. A unit's left-out triangle on its block's first vertex, its place for Units Ray Tracing Range (R-2525): every cluster
//    of the instance keeps the instance's one answer, also those that read the vertex after it was emptied (the pass run
//    twice, a barrier between: the second's marks are what the last group of the first could write), and an instance whose
//    first vertex came as a NaN (its bones gone) stays out.
// 9. A puff of smoke's square comes out as large as its opacity needs (rt_scene.hlsli SmokeReach) round its own middle, within PUFF_OFF.
//    CONTROL: the middle of the wrong side of its two triangles.
// 10. Soldiers who may be cut (RT_SEVERED, R-2939): a cluster with a cut corner takes its set's asking template (or the asking flag, built
//    from its triangles) and its record says so; one with nothing left lies at its own first corner and is marked, but only with rt_sway
//    behind the pass (SWAY_CUT): the mark is the high half of a 64-bit stride. A soldier captured as drawn: a solid part loses the
//    triangles with nothing left and its record says that the hit is tested (rt_scene.hlsli AlphaPasses), an alpha-tested part every
//    triangle with a cut corner. Whole men, a draw without the flag and an alpha-tested part taken as solid with the same fourth numbers: as before. COUNT_CUTS' numbers are the model's.
//    PLANTED, each must fail (by text, PLANTS): the mark without SWAY_CUT, the flag not asked, no asking template, every draw's arguments
//    behind the barrier, men left out by the range counted as gone, a copy left out by its rows
//    leaving before its arguments; a captured solid part's triangles with one cut corner left out, its record without the mark. No ray
//    structure is ever made from these arguments.
// Cases: captures of 1..200 triangles off the vertex texture's threes, slots adjacent and apart, unplaced and short ones, every
// kind, far-off and stretched triangles, grass past its range; clusters of 1, 85, 127 and 128 triangles, from templates and
// built, instances left out by their rows and by the units' range; over 65535 groups in both passes (a second row).
// CONTROLS, each must fail part 1: the model with two corners swapped (every written triangle), the model with positions for part
// 1's skipped triangles too (exactly those), the kernel with a cluster's place at its set's first triangle (MUTANT_PLACE_OF_SET:
// every cluster but the sets' first).
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [another tree's dlaa_helper folder]
// The third: its two kernels must write the same bytes (but part 1's skipped triangles, part 4's case and parts 5 and 8). Kernels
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
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_compact_draws.h"
#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

namespace dlaa_bridge = twattila::dlaa_bridge;
using twattila::dlaa_helper::CORNER_PLACES_OFFSET;
using twattila::dlaa_helper::CORNERS_IN_ORDER;
using twattila::dlaa_helper::RT_DRAW_ROWS;
using twattila::dlaa_helper::RT_SEVERED_UV;

using Uint4 = std::array<uint32_t, 4>;

constexpr uint32_t NONE = 0xFFFFFFFFu;
constexpr uint32_t UNWRITTEN = 0xCDCDCDCDu;
constexpr uint32_t EMPTY = 0x7FC00000u;       // a left-out vertex's coordinates
constexpr uint32_t EMPTY_IN_RANGE = 0x7FC00001u;  // a unit's inside its range
constexpr uint32_t ROW_GROUPS = 65535;        // D3D12's most along x
constexpr double PUFF_OFF = 1e-3;             // metres, part 9: floats near 1 km
constexpr double NORMAL_ANGLE = 1e-4;         // radians: two 16-bit octahedral halves
constexpr uint32_t RECORD_MASKED = 1;         // rt_scene.hlsli
constexpr uint32_t RECORD_SMOKE = 4;
constexpr uint32_t RECORD_SEVERED = 0x80000000u;  // in a record's last word
constexpr float RANGE = 500.f;                // the grass's, the units' and the sway's, along z (the views below)
constexpr uint32_t CAPTURE_UPDATED = 0x80000000u;  // rt_scene_data.cs_6_5.hlsl
constexpr std::array<float, 3> CAMERA = {12.5f, 30.f, -7.f};
constexpr float MAX_COORDINATE = 2.0e5f;

bool IsNaN(uint32_t bits) {
  return (bits & 0x7FFFFFFFu) > 0x7F800000u;
}

// What a run reads and what it must write.
struct Scene {
  bool compact = false;
  std::vector<Uint4> vertices;
  std::vector<Uint4> table;             // the captures' (3 a capture) or the compact draws' (RT_DRAW_ROWS a draw)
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
  std::vector<std::array<double, 3>> normals;  // by slot; all 0: none
  std::vector<uint32_t> uvs;
  std::vector<Uint4> records;
  std::vector<uint32_t> arguments;
  std::vector<Uint4> vertices_after;
  std::array<uint32_t, 3> left_out = {};
  std::vector<std::array<uint32_t, 13>> left_out_triangles;  // source, 3 x 4 words
  bool shared_garbage = false;          // part 4: another tree's kernels may race there
  std::vector<uint32_t> updated_vertices;  // part 5: the marked captures' vertices
  // Part 9: the puffs' vertices in the made square, three a triangle, and what they are with the middle of the triangle's other side.
  std::vector<uint32_t> puff_vertices;
  std::vector<std::array<double, 3>> puff_places;
  std::vector<std::array<double, 3>> puff_places_wrong;
  bool first_garbage = false;           // part 8: the same, on the units' first vertices
  bool severed = false;                 // part 10
  std::array<uint32_t, 2> cuts = {};    // its clusters with a cut corner, those with nothing left
};

struct Output {
  std::vector<uint32_t> positions;
  std::vector<uint32_t> normals;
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

enum class Garbage { NO, FAR_OFF, STRETCHED };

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
  if (garbage != Garbage::NO) {
    corners[Pick(0, 2)][Pick(0, 1)] = std::bit_cast<uint32_t>((garbage == Garbage::FAR_OFF) ? 3.0e6f : (part ? 1500.f : 9000.f));
  }
  return corners;
}

void Reserve(Scene* scene, uint32_t slots, uint32_t uvs, uint32_t records, uint32_t argument_bytes) {
  scene->positions.assign(size_t{slots} * 9, UNWRITTEN);
  scene->positions_of_all = scene->positions;
  scene->places.assign(std::max(records, 1u), {UNWRITTEN, UNWRITTEN});
  scene->normals.assign(slots, {});
  scene->uvs.assign(std::max(uvs, 1u), UNWRITTEN);
  scene->records.assign(std::max(records, 1u), {UNWRITTEN, UNWRITTEN, UNWRITTEN, UNWRITTEN});
  scene->arguments.assign(std::max(argument_bytes / 4, 64u), UNWRITTEN);
  scene->vertices_after = scene->vertices;
}

// rt_scene_data.hlsli's triangle in the model, every triangle from the vertices as they came.
void ModelTriangle(Scene* scene, const std::array<uint32_t, 3>& vertex, bool part, uint32_t source, uint32_t slot, uint32_t uv, bool positions,
                   uint32_t empty = EMPTY) {
  std::array<std::array<double, 3>, 3> at = {};
  bool far_off = false;
  for (size_t corner = 0; corner < 3; ++corner) {
    for (size_t axis = 0; axis < 3; ++axis) {
      at[corner][axis] = std::bit_cast<float>(scene->vertices[vertex[corner]][axis]);
      far_off = far_off || std::abs(at[corner][axis]) > 2.0e5;
    }
  }
  double longest = 0.0;
  for (size_t corner = 0; corner < 3; ++corner) {
    const auto& from = at[corner];
    const auto& to = at[(corner + 1) % 3];
    longest = std::max(longest, std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]));
  }
  const bool garbage = far_off || longest > (part ? 200.0 : 5000.0);
  if (garbage) {
    ++scene->left_out[far_off ? 0 : (part ? 1 : 2)];
    std::array<uint32_t, 13> example = {source};
    for (size_t corner = 0; corner < 3; ++corner) {
      std::copy_n(scene->vertices[vertex[corner]].begin(), 4, example.begin() + 1 + (corner * 4));
      std::fill_n(scene->vertices_after[vertex[corner]].begin(), 3, empty);
    }
    scene->left_out_triangles.push_back(example);
  }
  const std::array<double, 3> u = {at[1][0] - at[0][0], at[1][1] - at[0][1], at[1][2] - at[0][2]};
  const std::array<double, 3> v = {at[2][0] - at[0][0], at[2][1] - at[0][1], at[2][2] - at[0][2]};
  std::array<double, 3> normal = {(u[1] * v[2]) - (u[2] * v[1]), (u[2] * v[0]) - (u[0] * v[2]), (u[0] * v[1]) - (u[1] * v[0])};
  const double length = std::hypot(normal[0], normal[1], normal[2]);
  for (double& axis : normal) axis /= length;
  scene->normals[slot] = (length > 0.0) ? normal : std::array{0.0, 1.0, 0.0};  // one with a NaN: the kernel's for no area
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
};

// Soldiers captured as drawn, who may be cut: solid, alpha-tested, alpha-tested taken as solid (no room for its UVs), and one without the flag.
constexpr uint32_t SOLDIER = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_UNIT;
constexpr std::array SEVERED_KINDS = {
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED},
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE, .record_flags = RECORD_MASKED},
    Kind{.flags = SOLDIER | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_FOLIAGE},
    Kind{.flags = SOLDIER},
};
// Whether such a capture's or draw's fourth numbers are read as a cut.
bool Severs(uint32_t flags, bool masked) {
  return (flags & dlaa_bridge::RT_SEVERED) != 0 && ((flags & dlaa_bridge::RT_FOLIAGE) != 0) == masked;
}

// Captures of every kind over `triangles` triangles or more; `shared`: all of them over the same few vertices (no garbage,
// none past the range), for a count past a row of groups; `updated`: those captured every frame marked but the sun-alone ones, some
// triangles of every capture come empty (whole, or one coordinate) and some start far off, past the grass's range; `severed`: SEVERED_KINDS
// instead of every kind.
Scene Captures(uint32_t seed, uint32_t triangles, bool shared, bool updated = false, bool severed = false) {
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
  uint32_t uvs = 0;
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
      const bool part = (capture.kind.flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_TERRAIN)) == dlaa_bridge::RT_DYNAMIC;
      for (uint32_t triangle = 0; triangle < capture.triangles; ++triangle) {
        const uint32_t garbage = Pick(0, 39);
        for (const Uint4& corner : Triangle(Between(-900.f, 900.f), Between(-900.f, 900.f), part,
                                            (garbage == 0) ? Garbage::FAR_OFF : ((garbage == 1) ? Garbage::STRETCHED : Garbage::NO))) {
          scene.vertices.push_back(corner);
          if ((capture.kind.record_flags & RECORD_SMOKE) != 0) scene.vertices.back()[3] |= 0xBC00u;  // -(1 + opacity), 0 to 1
          if (severed) {
            const bool masked = Severs(capture.kind.flags, false) == Severs(capture.kind.flags, true) ? Pick(0, 1) == 0 : Severs(capture.kind.flags, true);
            scene.vertices.back()[3] = Fourth(Pick(0, 3) == 0, masked);
          }
        }
        if (updated) {
          const std::span corners = std::span(scene.vertices).last(3);
          const uint32_t special = Pick(0, 29);
          if (special == 0) {
            for (Uint4& corner : corners) std::fill_n(corner.begin(), 3, EMPTY);
          } else if (special == 1) {
            corners[Pick(0, 2)][Pick(0, 2)] = 0xFFC00001u;
          } else if (special == 2 && garbage > 1) {  // two far corners' normal is past a float's
            corners[0][2] = std::bit_cast<uint32_t>(-3.0e6f);
          }
        }
      }
    }
    if ((capture.kind.record_flags & RECORD_MASKED) != 0) {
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
    scene.table.push_back({(masked ? std::bit_cast<uint32_t>(capture.cutoff) : 0u), 0, 0, 0});
    if (!capture.placed) continue;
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
      // InViewRange, its row 3 (0, 0, 1, 0): one NaN of the three is past the range.
      const bool in_range = std::abs(std::bit_cast<float>(scene.vertices[first][2])) <= RANGE
                            && std::ranges::none_of(std::span(scene.vertices[first]).first(3), IsNaN);
      if (drawn_grass && !in_range) {
        left_out = true;
        const std::span own = std::span(scene.vertices[first]).first(3);
        if (marked && std::ranges::all_of(own, [](uint32_t axis) { return std::abs(std::bit_cast<float>(axis)) <= MAX_COORDINATE; })) {
          std::ranges::copy(own, at.begin());
        }
      } else {
        const size_t garbage = scene.left_out_triangles.size();
        ModelTriangle(&scene, {first, first + 1, first + 2},
                      (capture.kind.flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_TERRAIN)) == dlaa_bridge::RT_DYNAMIC, index,
                      capture.slot + triangle, masked ? capture.uv + (triangle * 3) : NONE, (capture.kind.flags & dlaa_bridge::RT_DYNAMIC) == 0);
        left_out = scene.left_out_triangles.size() != garbage;
        for (uint32_t corner = 0; corner < 3 && marked; ++corner) {
          left_out = left_out || std::ranges::any_of(std::span(scene.vertices[first + corner]).first(3), IsNaN);
        }
        if (Severs(capture.kind.flags, masked)) {
          const auto cut_corners = std::ranges::count_if(std::span(scene.vertices).subspan(first, 3), [&](const Uint4& corner) { return Cut(corner[3], masked); });
          left_out = left_out || cut_corners >= (masked ? 1 : 3);
        }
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

// Compact draws: `draw_count` of every kind and cluster size, or one of a triangle's clusters past a row of groups
// (`instances`); `shared_garbage`: left-out triangles on vertices good ones use (part 4); `first_garbage`: units' on their
// blocks' first vertices, and units without a place (part 8); `severed`: part 10's draws alone; `sway_cut`: rt_sway behind the pass.
Scene Compact(uint32_t seed, uint32_t draw_count, uint32_t instances, bool shared_garbage, bool first_garbage = false, bool severed = false, bool sway_cut = true) {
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
    uint32_t uv = NONE;
    uint32_t slice = 0;
    float cutoff = 0.f;
    uint32_t template_first = 0;
    std::vector<bool> left_out;  // by instance
  };
  const std::span<const Draw> kinds = severed ? std::span<const Draw>(SEVERED_DRAWS) : std::span<const Draw>(DRAWS);
  Scene scene = {.compact = true, .shared_garbage = shared_garbage, .first_garbage = first_garbage, .severed = severed};
  std::vector<uint8_t> sets;
  std::vector<Made> draws;
  uint32_t slots = 3;
  uint32_t uvs = 0;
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
    // Its block: a run of vertices an instance (left-out triangles never on the first, a unit's place), its rows after.
    made.first_vertex = static_cast<uint32_t>(scene.vertices.size());
    const bool part = (made.kind.flags & dlaa_bridge::RT_TERRAIN) == 0;
    const bool unit = (made.kind.flags & dlaa_bridge::RT_UNIT) != 0;
    for (uint32_t instance = 0; instance < made.instances; ++instance) {
      const size_t block = scene.vertices.size();
      const float depth = (instances != 0) ? 100.f : (((Pick(0, 2) == 0) ? 700.f : 100.f) * ((Pick(0, 1) == 0) ? 1.f : -1.f));
      made.left_out.push_back(sway_cut && std::abs(depth) > RANGE && (made.kind.rows || (made.kind.flags & dlaa_bridge::RT_UNIT) != 0));
      for (size_t cluster = 0; cluster < made.clusters.size(); ++cluster) {
        const float x = Between(-900.f, 900.f);
        // A cluster of a soldier who may be cut: whole, cut in part, wholly, or wholly but with a garbage triangle.
        enum Cutting : uint32_t { WHOLE, PART, ALL, ALL_WITH_GARBAGE };
        const uint32_t cutting = severed ? Pick(WHOLE, ALL_WITH_GARBAGE) : WHOLE;
        for (uint32_t corners = 0; corners < made.clusters[cluster].desc[1]; corners += 3) {
          const bool first = first_garbage && unit && cluster == 0 && corners == 0;
          const bool garbage = cutting != ALL && ((cutting == ALL_WITH_GARBAGE && corners == 3)
                                                  || (first ? Pick(0, 1) == 0 : (instances == 0 && corners != 0 && corners < 36 && Pick(0, 11) == 0)));
          const std::array<Uint4, 3> triangle = Triangle(x + Between(-30.f, 30.f), depth, part, garbage ? ((Pick(0, 1) == 0) ? Garbage::FAR_OFF : Garbage::STRETCHED) : Garbage::NO);
          for (uint32_t corner = 0; corner < std::min(3u, made.clusters[cluster].desc[1] - corners); ++corner) {
            scene.vertices.push_back(triangle[corner]);
            if (severed) {
              const bool masked = Severs(made.kind.flags, false) == Severs(made.kind.flags, true) ? Pick(0, 1) == 0 : Severs(made.kind.flags, true);
              scene.vertices.back()[3] = Fourth(cutting >= ALL || (cutting == PART && Pick(0, 2) == 0), masked);
            }
          }
        }
      }
      // The first instance's triangles are written wherever it stands: only a later one is without a place.
      if (first_garbage && unit && instance != 0 && Pick(0, 3) == 0) {
        for (size_t vertex = block; vertex < scene.vertices.size(); ++vertex) std::fill_n(scene.vertices[vertex].begin(), 3, EMPTY);
        made.left_out.back() = true;
      }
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
    if ((made.kind.record_flags & RECORD_MASKED) != 0) {
      made.uv = uvs;
      uvs += made.triangles * made.instances * 3;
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
  const uint32_t built_arguments = (templated + 2) * 32;
  Reserve(&scene, slots + 3, uvs, FIRST_RECORD + clusters, built_arguments + ((clusters - templated) * 64));
  scene.groups = clusters;
  scene.dispatch = {draw_count, clusters, FIRST_RECORD, 0u, static_cast<uint32_t>(VERTICES_ADDRESS),
                    static_cast<uint32_t>(VERTICES_ADDRESS >> 32), static_cast<uint32_t>(SETS_ADDRESS), static_cast<uint32_t>(SETS_ADDRESS >> 32)};
  scene.templates = {static_cast<uint32_t>(TEMPLATES_ADDRESS), static_cast<uint32_t>(TEMPLATES_ADDRESS >> 32), TEMPLATE_BYTES, templated, built_arguments,
                     (sway_cut ? 1u : 0u) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(RANGE)} << 16), std::bit_cast<uint32_t>(RANGE), std::bit_cast<uint32_t>(RANGE)};
  scene.templates[8 + 8 + 2] = std::bit_cast<uint32_t>(1.f);  // the view's row 3: z

  uint32_t cluster_index = 0;
  for (uint32_t index = 0; index < draws.size(); ++index) {
    const Made& made = draws[index];
    const bool masked = made.uv != NONE;
    const uint32_t mask = made.slice | (made.kind.record_flags << 16);
    scene.table.push_back({cluster_index, made.first_vertex, made.set_bytes, static_cast<uint32_t>(made.clusters.size())});
    scene.table.push_back({made.vertices, made.triangles, made.slot, made.uv});
    scene.table.push_back({mask, 1000 + index, made.kind.flags, made.template_first});
    scene.table.push_back({made.rows, (masked ? std::bit_cast<uint32_t>(made.cutoff) : 0u), 0, 0});
    const uint32_t twin_first = made.template_first + 1000;
    scene.table.push_back({0, 0, 0, made.kind.twin ? twin_first : NONE});
    const bool severs = Severs(made.kind.flags, masked);
    for (uint32_t instance = 0; instance < made.instances; ++instance) {
      for (uint32_t local = 0; local < made.clusters.size(); ++local, ++cluster_index) {
        const Cluster& cluster = made.clusters[local];
        const uint32_t first_vertex = made.first_vertex + (instance * made.vertices) + cluster.desc[0];
        const uint32_t first_triangle = (instance * made.triangles) + cluster.desc[2];
        const uint64_t vertices_at = VERTICES_ADDRESS + (uint64_t{first_vertex} * 16);
        const uint64_t corners_at = SETS_ADDRESS + made.set_bytes + (made.clusters.size() * 16) + (cluster.desc[2] * 3);
        // Its triangles, and what they say of the man's cut.
        bool cut = false;
        bool stands = false;
        for (uint32_t triangle = 0; triangle < cluster.triangles.size() && (!made.left_out[instance] || instance == 0); ++triangle) {
          const auto& corners = cluster.triangles[triangle];
          const size_t garbage = scene.left_out_triangles.size();
          ModelTriangle(&scene, {first_vertex + corners[0], first_vertex + corners[1], first_vertex + corners[2]}, (made.kind.flags & dlaa_bridge::RT_TERRAIN) == 0,
                        1000 + index, made.slot + first_triangle + triangle, masked ? made.uv + ((first_triangle + triangle) * 3) : NONE, false,
                        (sway_cut && (made.kind.flags & dlaa_bridge::RT_UNIT) != 0 && !made.left_out[instance]) ? EMPTY_IN_RANGE : EMPTY);
          if (!severs) continue;
          const auto cut_corners = std::ranges::count_if(corners, [&](uint32_t corner) { return Cut(scene.vertices[first_vertex + corner][3], masked); });
          cut = cut || cut_corners != 0;
          stands = stands || scene.left_out_triangles.size() != garbage || cut_corners < (masked ? 1 : 3);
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
        if (cluster_index < templated) {
          const uint64_t template_at = TEMPLATES_ADDRESS + (uint64_t{((cut && made.kind.twin) ? twin_first : made.template_first) + local} * TEMPLATE_BYTES);
          const std::array<uint32_t, 8> arguments = {cluster_index, cluster_index, static_cast<uint32_t>(template_at), static_cast<uint32_t>(template_at >> 32),
                                                     static_cast<uint32_t>(vertices_at), static_cast<uint32_t>(vertices_at >> 32), 16, mark};
          std::ranges::copy(arguments, scene.arguments.begin() + (cluster_index * 8));
        } else {
          const std::array<uint32_t, 16> arguments = {cluster_index, 0, cluster.desc[3] | (cluster.desc[1] << 9) | (1u << 24), cluster_index | ((masked || cut) ? 1u << 30 : 1u << 31),
                                                      1u | (16u << 16), 0, static_cast<uint32_t>(corners_at), static_cast<uint32_t>(corners_at >> 32),
                                                      static_cast<uint32_t>(vertices_at), static_cast<uint32_t>(vertices_at >> 32), 0, 0, 0, 0, 0, mark};
          std::ranges::copy(arguments, scene.arguments.begin() + (built_arguments / 4) + ((cluster_index - templated) * 16));
        }
        scene.records[FIRST_RECORD + cluster_index] = {
            masked ? made.uv + (first_triangle * 3) : NONE, made.slot + first_triangle, mask,
            (masked ? std::bit_cast<uint32_t>(made.cutoff) : 0) | (cut ? RECORD_SEVERED : 0u)};
        scene.places[FIRST_RECORD + cluster_index] = {first_vertex, static_cast<uint32_t>(corners_at - SETS_ADDRESS)};
        scene.later_clusters += (cluster.desc[2] != 0) ? 1 : 0;
      }
    }
  }
  return scene;
}

// rt_scene.hlsli OctahedralDecode.
std::array<double, 3> Decode(uint32_t packed) {
  const double x = static_cast<int16_t>(packed & 0xFFFFu) / 32767.0;
  const double y = static_cast<int16_t>(packed >> 16) / 32767.0;
  std::array<double, 3> normal = {x, y, 1.0 - std::abs(x) - std::abs(y)};
  if (normal[2] < 0.0) {
    normal[0] = (1.0 - std::abs(y)) * ((x >= 0.0) ? 1.0 : -1.0);
    normal[1] = (1.0 - std::abs(x)) * ((y >= 0.0) ? 1.0 : -1.0);
  }
  const double length = std::hypot(normal[0], normal[1], normal[2]);
  for (double& axis : normal) axis /= length;
  return normal;
}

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
  for (const std::string* folder : {&helper, &other_helper}) {
    if (folder->empty()) continue;
    for (const auto& [file, reads] : {std::pair{"rt_scene_data.cs_6_5.hlsl", "capture_table[low * 3u + 2u].x"}, std::pair{"rt_compact.cs_6_5.hlsl", "uint4 rest = draws[low * RT_DRAW_ROWS + 3u]"}}) {
      std::ifstream source(*folder + "\\" + file, std::ios::binary);
      const std::string text(std::istreambuf_iterator<char>(source), {});
      // Before RT_SEVERED a draw had the first four of its rows (`four_rows` below).
      if (text.find(reads) != std::string::npos || (folder == &other_helper && text.find("draws[low * 4u + 3u].xy") != std::string::npos)) continue;
      std::printf("REFUSED, nothing run: %s\\%s does not read this test's table (%s)\n", folder->c_str(), file, reads);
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
  ComPtr<IDxcIncludeHandler> includes;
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
  // position pool) and a table of the typed u3..u5 (records, UVs, normals).
  ComPtr<ID3D12RootSignature> root_signature;
  {
    std::array<D3D12_ROOT_PARAMETER, 9> parameters = {};
    parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}};
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 2, .Num32BitValues = 20}};
    parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}};
    parameters[3] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 8}};
    parameters[4] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 6}};
    parameters[5] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 7}};
    parameters[6] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 8}};
    parameters[7] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 1}};
    const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 3, .BaseShaderRegister = 3};
    parameters[8] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    CHECK(SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)));
    CHECK(SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_signature))));
  }

  using Kernels = std::array<ComPtr<ID3D12PipelineState>, 2>;  // rt_scene_data, rt_compact
  // `plants`: a fault each, a line of one of the two kernels in place of another.
  using Plants = std::vector<std::array<std::string, 2>>;
  const auto compile = [&](const std::string& folder, const std::vector<LPCWSTR>& defines, Kernels* kernels, const Plants& plants = {}) {
    std::vector<size_t> planted(plants.size());
    for (size_t index = 0; index < kernels->size(); ++index) {
      const std::string file = folder + ((index == 0) ? "\\rt_scene_data.cs_6_5.hlsl" : "\\rt_compact.cs_6_5.hlsl");
      const std::wstring path(file.begin(), file.end());
      ComPtr<IDxcBlobEncoding> source;
      if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) {
        std::printf("%s did not load\n", file.c_str());
        return false;
      }
      std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
      for (const LPCWSTR define : defines) arguments.insert(arguments.end(), {L"-D", define});
      std::string code_text(static_cast<const char*>(source->GetBufferPointer()), source->GetBufferSize());
      for (size_t plant = 0; plant < plants.size(); ++plant) {
        const auto& [right, wrong] = plants[plant];
        for (size_t at = code_text.find(right); at != std::string::npos; at = code_text.find(right, at + wrong.size())) {
          code_text.replace(at, right.size(), wrong);
          ++planted[plant];
        }
      }
      const DxcBuffer text = {.Ptr = code_text.data(), .Size = code_text.size(), .Encoding = DXC_CP_ACP};
      ComPtr<IDxcResult> result;
      HRESULT status = E_FAIL;
      if (FAILED(compiler->Compile(&text, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)))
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
    if (std::ranges::any_of(planted, [](size_t times) { return times != 1; })) {
      std::printf("a fault is not planted once: the kernels' text has changed\n");
      return false;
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
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 3, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> descriptors;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&descriptors))));

  // One dispatch of the scene's pass, as the host sends it (rows of 65535 groups); `twice`: part 8's second one.
  const auto run = [&](const Kernels& kernels, const Scene& scene, Output* output, bool twice = false) {
    enum : size_t { POSITIONS, NORMALS, UVS, RECORDS, ARGUMENTS, VERTICES, LEFT_OUT, PLACES, OUTPUTS };  // PLACES: in POSITIONS' buffer
    const std::array<uint64_t, OUTPUTS> sizes = {scene.positions.size() * 4, scene.normals.size() * 4, scene.uvs.size() * 4, scene.records.size() * 16,
                                                 scene.arguments.size() * 4, scene.vertices.size() * 16, 80, scene.places.size() * 8};
    std::array<uint32_t, 20> left_out_start = {};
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
      if (index == VERTICES) {
        std::memcpy(mapped, scene.vertices.data(), sizes[index]);
      } else if (index == LEFT_OUT) {
        std::memcpy(mapped, left_out_start.data(), sizes[index]);
      } else {
        std::memset(mapped, 0xCD, sizes[index]);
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
    if (!table || !sets) return false;
    const auto barriers = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      std::array<D3D12_RESOURCE_BARRIER, PLACES> all = {};
      for (size_t index = 0; index < all.size(); ++index) {
        all[index].Transition = {.pResource = written[index].Get(), .StateBefore = before, .StateAfter = after};
      }
      list->ResourceBarrier(static_cast<UINT>(all.size()), all.data());
    };
    barriers(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (const auto& [place, index, format, bytes] : {std::tuple{0u, RECORDS, DXGI_FORMAT_R32G32B32A32_UINT, 16u}, std::tuple{1u, UVS, DXGI_FORMAT_R32_UINT, 4u},
                                                      std::tuple{2u, NORMALS, DXGI_FORMAT_R32_UINT, 4u}}) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = static_cast<UINT>(sizes[index] / bytes)}};
      device->CreateUnorderedAccessView(written[index].Get(), nullptr, &view, {descriptors->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{place} * step)});
    }
    ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_signature.Get());
    list->SetPipelineState(kernels[scene.compact ? 1 : 0].Get());
    list->SetComputeRoot32BitConstants(0, 8, scene.dispatch.data(), 0);
    list->SetComputeRoot32BitConstants(1, 20, scene.templates.data(), 0);
    list->SetComputeRootShaderResourceView(2, sets->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(3, table->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(4, written[VERTICES]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(5, written[LEFT_OUT]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(6, written[ARGUMENTS]->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(7, written[POSITIONS]->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(8, descriptors->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch(std::min(scene.groups, ROW_GROUPS), (scene.groups + ROW_GROUPS - 1) / ROW_GROUPS, 1);
    if (twice) {
      const D3D12_RESOURCE_BARRIER written_before = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list->ResourceBarrier(1, &written_before);
      list->Dispatch(std::min(scene.groups, ROW_GROUPS), (scene.groups + ROW_GROUPS - 1) / ROW_GROUPS, 1);
    }
    barriers(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (size_t index = 0; index < OUTPUTS; ++index) {
      list->CopyBufferRegion(readback[index].Get(), 0, written[index].Get(), (index == PLACES) ? CORNER_PLACES_OFFSET : 0, sizes[index]);
    }
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    if (device->GetDeviceRemovedReason() != S_OK || FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(), nullptr))) return false;
    const std::array<std::vector<uint32_t>*, OUTPUTS> read = {&output->positions, &output->normals, &output->uvs, &output->records,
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
  // The buffers of `output` that differ from `reference`'s, left_out's example (whichever triangle came first) apart; the
  // positions only at the slots of `written` and no places (another tree's kernels may have none).
  const auto differing = [](const Output& output, const Output& reference, const std::vector<uint32_t>* written) {
    std::string names;
    if (written == nullptr) {
      if (output.positions != reference.positions) names += " positions";
      if (output.places != reference.places) names += " places";
    } else if (std::ranges::any_of(*written, [&](uint32_t slot) {
                 return std::memcmp(output.positions.data() + (size_t{slot} * 9), reference.positions.data() + (size_t{slot} * 9), 36) != 0;
               })) {
      names += " positions";
    }
    if (output.normals != reference.normals) names += " normals";
    if (output.uvs != reference.uvs) names += " uvs";
    if (output.records != reference.records) names += " records";
    if (output.arguments != reference.arguments) names += " arguments";
    if (output.vertices != reference.vertices) names += " vertices";
    if (!std::equal(output.left_out.begin(), output.left_out.begin() + 3, reference.left_out.begin())) names += " left_out";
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
  // A tree before RT_SEVERED has four rows a draw.
  const bool four_rows = !other_helper.empty() && GetFileAttributesA((other_helper + "\\rt_compact_draws.h").c_str()) == INVALID_FILE_ATTRIBUTES;
  // Part 10's.
  Kernels counted;
  CHECK(compile(helper, {L"COUNT_CUTS"}, &counted));
  struct Plant {
    std::string name;
    Plants lines;
    bool counts = false;  // shown by COUNT_CUTS' numbers
    Kernels kernels = {};
  };
  const std::string severs_line = "const bool severs = Severs(kind.z, masked);";
  std::array<Plant, 7> planted = {{
      {.name = "marked without SWAY_CUT (the 4 GB stride)", .lines = {{"left_out || (gone && (sway_flags & SWAY_CUT) != 0u));", "left_out || gone);"}}},
      {.name = "the flag not asked", .lines = {{severs_line, "const bool severs = true;"}}},
      {.name = "no asking template", .lines = {{"((cut && twin != NO_TWIN) ? twin : kind.w)", "kind.w"}}},
      {.name = "the asking template of a set without", .lines = {{"((cut && twin != NO_TWIN) ? twin : kind.w)", "(cut ? twin : kind.w)"}}},
      {.name = "every draw's arguments behind the barrier",
       .lines = {{"if (thread.x == 0u && !severs) {", "if (false) {"},
                 {"bool gone = false;", "bool gone = false; if (thread.x == 0u && !severs) WriteCluster(cluster, kind.w + set_cluster, desc, block, kind, rest.y, first_vertex, first_triangle, corners, false, left_out);"}}},
      {.name = "men left out by the range counted as gone", .lines = {{"gone = said == CORNER_CUT;", "gone = (said & STANDS) == 0u;"}}, .counts = true},
      {.name = "a severed copy left out by its rows leaves before its arguments", .lines = {{"if (rows != NO_ROWS && !written && !severs) return;", "if (rows != NO_ROWS && !written) return;"}}},
  }};
  for (Plant& plant : planted) {
    CHECK(compile(helper, plant.counts ? std::vector<LPCWSTR>{L"COUNT_CUTS"} : std::vector<LPCWSTR>{}, &plant.kernels, plant.lines));
  }

  // The same for the soldiers captured as drawn.
  std::array<Plant, 2> planted_captures = {{
      {.name = "a solid triangle left out for one cut corner", .lines = {{"NothingLeft(CutCorners(fourth, masked), masked));", "any(CutCorners(fourth, masked)));"}}},
      {.name = "a solid record without its mark", .lines = {{"(Severs(placement.w, false) ? RECORD_SEVERED : 0u)", "0u"}}},
  }};
  for (Plant& plant : planted_captures) CHECK(compile(helper, {}, &plant.kernels, plant.lines));

  struct Case {
    std::string name;
    Scene scene;
    uint32_t runs = 1;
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
    expect(std::equal(scene.left_out.begin(), scene.left_out.end(), output.left_out.begin()), "left out",
           std::to_string(output.left_out[0]) + " / " + std::to_string(output.left_out[1]) + " / " + std::to_string(output.left_out[2]) + ", the model "
               + std::to_string(scene.left_out[0]) + " / " + std::to_string(scene.left_out[1]) + " / " + std::to_string(scene.left_out[2]));
    const bool example = scene.left_out_triangles.empty()
                             ? output.left_out[3] == NONE
                             : std::ranges::any_of(scene.left_out_triangles, [&](const auto& triangle) { return std::equal(triangle.begin(), triangle.end(), output.left_out.begin() + 3); });
    expect(example, "left-out example", "source " + std::to_string(static_cast<int32_t>(output.left_out[3])));
    size_t normals_off = 0;
    double widest = 0.0;
    for (size_t slot = 0; slot < scene.normals.size(); ++slot) {
      const auto& expected = scene.normals[slot];
      if (expected == std::array<double, 3>{}) {
        if (output.normals[slot] != UNWRITTEN) ++normals_off;
        continue;
      }
      const std::array<double, 3> decoded = Decode(output.normals[slot]);
      const double chord = std::hypot(decoded[0] - expected[0], decoded[1] - expected[1], decoded[2] - expected[2]);
      widest = std::max(widest, chord);
      if (!(chord <= NORMAL_ANGLE)) ++normals_off;
    }
    expect(normals_off == 0, "normals", std::to_string(normals_off) + " off, the widest " + std::to_string(widest * 1e6) + " urad");
    expect(output.uvs == scene.uvs, "uvs", std::to_string(scene.uvs.size()) + " words");
    expect(std::memcmp(output.records.data(), scene.records.data(), scene.records.size() * 16) == 0, "records", std::to_string(scene.records.size()));
    expect(output.arguments == scene.arguments, "cluster arguments", std::to_string(scene.arguments.size()) + " words");
    // Part 9, its places then as written: the rest byte for byte.
    std::vector<Uint4> vertices_after = scene.vertices_after;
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
    const std::string lanes_off = differing(output, lanes, nullptr);
    expect(lanes_off.empty(), "a thread's own stores", lanes_off.empty() ? "the same bytes" : "differ:" + lanes_off);
    // Part 4.
    for (uint32_t again = 1; again < test.runs; ++again) {
      Output repeated;
      if (!run(shipped, scene, &repeated)) return false;
      if (const std::string off_again = differing(repeated, output, nullptr); !off_again.empty()) expect(false, "run " + std::to_string(again), "differ:" + off_again);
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
      expect(std::equal(today.left_out.begin(), today.left_out.begin() + 3, output.left_out.begin()), "the counts as without the mark",
             std::to_string(today.left_out[0]) + " / " + std::to_string(today.left_out[1]) + " / " + std::to_string(today.left_out[2]));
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
    // Part 8.
    const auto marks_off = [&](const std::vector<uint32_t>& arguments) {
      size_t off = 0;
      for (size_t word = 0; word < arguments.size(); ++word) off += (arguments[word] != scene.arguments[word]) ? 1 : 0;
      return std::to_string(off) + " marks off the model";
    };
    // Part 10.
    if (scene.severed) {
      const bool sway_cut = (scene.templates[5] & 1u) != 0;
      Output counts;
      if (!run(counted, scene, &counts)) return false;
      expect(scene.cuts[0] > scene.cuts[1] && scene.cuts[1] != 0 && counts.left_out[16] == scene.cuts[0] && counts.left_out[17] == scene.cuts[1], "clusters cut, gone",
             std::to_string(counts.left_out[16]) + ", " + std::to_string(counts.left_out[17]) + "; the model " + std::to_string(scene.cuts[0]) + ", " + std::to_string(scene.cuts[1]));
      counts.left_out.resize(16);
      Output uncounted = output;
      uncounted.left_out.resize(16);
      const std::string counting = differing(counts, uncounted, nullptr);
      expect(counting.empty(), "counting changes nothing", counting.empty() ? "the same bytes" : "differ:" + counting);
      for (const Plant& plant : planted) {
        // With rt_sway behind the pass the mark may stand, without it no copy is left out.
        const bool shows = (&plant == &planted[0]) ? !sway_cut : (((&plant == &planted[4]) || (&plant == &planted[6]) || plant.counts) ? sway_cut : true);
        if (!shows) continue;
        Output wrong;
        if (!run(plant.kernels, scene, &wrong)) return false;
        const size_t words = plant.counts ? ((wrong.left_out[17] != scene.cuts[1]) ? 1 : 0) : std::stoul(marks_off(wrong.arguments));
        expect(words != 0, "PLANTED " + plant.name, std::to_string(words) + (plant.counts ? " count off (" + std::to_string(wrong.left_out[17]) + " gone)" : " argument words off"));
        if (&plant == &planted[0]) expect(words == scene.cuts[1], "a word for each cluster gone", std::to_string(scene.cuts[1]));
      }
    }
    if (test.severed_captures) {
      for (const Plant& plant : planted_captures) {
        Output wrong;
        if (!run(plant.kernels, scene, &wrong)) return false;
        const std::string wrong_off = differing(wrong, output, nullptr);
        expect(wrong_off == ((&plant == &planted_captures[0]) ? " vertices" : " records"), "PLANTED " + plant.name, "differ:" + wrong_off);
      }
    }
    if (scene.first_garbage) {
      Output second;
      if (!run(shipped, scene, &second, true)) return false;
      expect(second.arguments == scene.arguments, "marks after the first vertices were emptied", marks_off(second.arguments));
    }
    if (!other_helper.empty() && scene.updated_vertices.empty() && !scene.severed && !test.severed_captures) {
      Scene older;
      if (four_rows && scene.compact) {
        older = scene;
        older.table.clear();
        for (size_t row = 0; row < scene.table.size(); ++row) {
          if (row % RT_DRAW_ROWS < 4) older.table.push_back(scene.table[row]);
        }
      }
      const Scene& others_scene = older.table.empty() ? scene : older;
      Output others;
      if (!run(other, others_scene, &others)) return false;
      // An older kernel's empty units have one NaN.
      std::ranges::replace(output.vertices, EMPTY_IN_RANGE, EMPTY);
      std::ranges::replace(others.vertices, EMPTY_IN_RANGE, EMPTY);
      const std::string others_off = differing(output, others, &scene.written);
      if (scene.first_garbage) {
        Output second;
        if (!run(other, others_scene, &second, true)) return false;
        std::printf("  info the other tree's kernels: %s, %s in the second pass\n", others_off.empty() ? "the same bytes" : ("differ (its race):" + others_off).c_str(),
                    marks_off(second.arguments).c_str());
      } else if (scene.shared_garbage) {
        std::printf("  info the other tree's kernels: %s\n", others_off.empty() ? "the same bytes" : ("differ (its race):" + others_off).c_str());
      } else {
        expect(others_off.empty(), "the other tree's kernels", others_off.empty() ? "the same bytes" : "differ:" + others_off);
      }
    }
    return true;
  };

  for (const uint32_t seed : {1u, 2u, 3u}) {
    CHECK(judge({.name = "captures, seed " + std::to_string(seed), .scene = Captures(seed, 20000, false)}));
    CHECK(judge({.name = "compact draws, seed " + std::to_string(seed), .scene = Compact(seed, 160, 0, false)}));
  }
  CHECK(judge({.name = "one capture's few triangles", .scene = Captures(4, 1, false)}));
  CHECK(judge({.name = "captures past a row of groups", .scene = Captures(5, (ROW_GROUPS * 64) + 1000, true)}));
  CHECK(judge({.name = "compact clusters past a row of groups", .scene = Compact(6, 1, ROW_GROUPS + 2000, false)}));
  CHECK(judge({.name = "left-out triangles on shared vertices", .scene = Compact(7, 160, 0, true), .runs = 16}));
  CHECK(judge({.name = "left-out triangles on units' first vertices", .scene = Compact(8, 160, 0, false, true), .runs = 16}));
  CHECK(judge({.name = "captures updated in place", .scene = Captures(8, 20000, false, true)}));
  for (const uint32_t seed : {9u, 10u}) {
    CHECK(judge({.name = "soldiers who may be cut, seed " + std::to_string(seed), .scene = Compact(seed, 240, 0, false, false, true)}));
    CHECK(judge({.name = "those without rt_sway behind the pass, seed " + std::to_string(seed), .scene = Compact(seed, 240, 0, false, false, true, false)}));
  }
  CHECK(judge({.name = "captured soldiers who may be cut", .scene = Captures(11, 20000, false, false, true), .severed_captures = true}));
  CHECK(judge({.name = "those updated in place", .scene = Captures(12, 20000, false, true, true), .severed_captures = true}));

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
