/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The flat far soldiers in every ray (Sprite Soldiers in Ray Tracing): boxes made by the shipped rt_cards.hlsl, asked by the shipped loops
// and callbacks on the card (probe.hlsl), judged in doubles by the soldier as the game would draw him for who looks along the ray: a card of two
// triangles square to its flat way, with the one of his eight pictures, and its width, that he has on that side. Every part runs in both builds
// (with and without opacity micromaps) but where it says one.
//   T0   boxes are met and marked pixels named: before every part that needs them.
//   T1   the box's hit against the two triangles: the same yes / no 99.99 %, distance 1 mm, place in the picture 1 / 1000, the hit's place 1 mm,
//        its normal's dot 0.999. T1b: from 16 sides round him, 20 degrees beside each picture's middle: that side's own picture, 99.9 % each. Told:
//        how many lines answer the same there and back (his front's outline is not his back's turned round).
//   T1c  mirrored in water, the sun on his side and on the other: the picture where the mirror's ray meets him is the drawn one, never turned round.
//        A mirror that stands behind him shows the picture opposite the drawn one, 99.9 %.
//   T2   one man, his own pixels' rays to the open: at least 0.999; his pixels' rays to the sun past his own card of the sun's, which are the
//        boxes' at Sun Only: the same, and a man 3 m nearer to the sun blocks as with the true name. T3 the same from a ray's hit on him, by the paths' and by the reference's rays.
//   T2b  the sun asked of the boxes (rays from its side that begin close to him) says what its own cards say, 99.99 %.
//   T4   points stored on a card from random sides, asked from elsewhere through ReSTIR GI's and ReSTIR PT's own callbacks: all seen; a wall between: none.
//        A reflection's, found by its ray and kept as the paths keep it: all seen.
//   T5   a man 1 m behind another, one 0.42 m beside, the ground at his feet, at 90, 540 and 1,700 m: named right (behind, beside: 99 %; the ground:
//        none, all); the man behind still blocks. T5b overlapping men: the rays answer as with the true name, 99 %.
//   T12  two men side by side, on one line and one 0.2 m behind: a point one's path found, asked by a pixel of the other while the pass passes over the
//        one's card: as with the true name, 99 %. A man who stands beside a kept point, not on it, blocks its ray: 99 %.
//   T6   a ray through more than 64 boxes that meets no man: open.
//   T7   straight up and down, from inside a box, along the card; a wall before him; corners that are no numbers and a card of no height: no hit there.
//   T9   the level from the eye and from the map's zero: the same answers.
//   T10  a man on the ground: no box, the reason in its desc; elephants (a side 0.165 wider than the mean of side and front) as T1.
// A ray within 0.002 of a picture's edge has no answer: the capture packs how he stands to the sun in 1024 steps a picture.
// The bars were written before the first run (briefs of 2026-12-23; T1b, T1c's mirror, T2b and T12's man beside on 2026-12-26). PLANTED faults are texts of the shipped files changed for one build, or their
// own test switches: each has to turn its part red.
// Usage: rt_cards.exe <repository> <dxc's folder> <RTXDI's Include> [take.bin ...] (take.py: the cards of a recording)
#include <windows.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../../src/games/twattila/hit_textures.h"
#include "../tw_rt_pt/gpu.hpp"

namespace {
using Microsoft::WRL::ComPtr;
using tw_rt_pt::Bound;
using tw_rt_pt::Fault;
using tw_rt_pt::Kernel;
using Vector = std::array<double, 3>;
using Row4 = std::array<float, 4>;

int failures = 0;
std::mt19937_64 generator(20261225);

void Bar(bool holds, const std::string& text) {
  std::printf("  %s %s\n", holds ? "ok  " : "FAIL", text.c_str());
  failures += holds ? 0 : 1;
}
[[noreturn]] void Stop(const std::string& what) {
  std::printf("  FAIL %s\nRT CARDS: FAIL\n", what.c_str());
  std::exit(1);
}
double Uniform(double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator); }
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Along(const Vector& a, double s, const Vector& b) { return {a[0] + (s * b[0]), a[1] + (s * b[1]), a[2] + (s * b[2])}; }
double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
Vector Unit(const Vector& a) { return {a[0] / Length(a), a[1] / Length(a), a[2] / Length(a)}; }
Vector AnyWay() {
  std::normal_distribution<double> normal;
  return Unit({normal(generator), normal(generator), normal(generator)});
}
std::array<float, 3> Single(const Vector& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }
Vector Double(const std::array<float, 3>& a) { return {a[0], a[1], a[2]}; }

// The atlas: 16 x 4 pictures of 64 x 64 texels. A man's eight stand one after the other to the left; the second kind's go on over the edge,
// a picture higher at the other end, as the game's do.
constexpr int PICTURE = 64;
constexpr int ATLAS_ACROSS = 16;
constexpr int ATLAS_DOWN = 4;
struct Cell {
  int column;
  int row;
};
Cell CellOf(uint32_t kind, int picture) {
  const int column = ((kind == 0) ? 11 : 3) - picture;
  return (column >= 0) ? Cell{.column = column, .row = 3} : Cell{.column = column + ATLAS_ACROSS, .row = 2};
}
// An F, no two sides alike, turned another way in each of the eight.
bool PictureTexel(int picture, int x, int y) {
  if ((picture & 1) != 0) x = PICTURE - 1 - x;
  if ((picture & 2) != 0) y = PICTURE - 1 - y;
  if ((picture & 4) != 0) std::swap(x, y);
  return x < 20 || (y >= 4 && y < 20) || (x < 44 && y >= 28 && y < 42);
}
// What a picture shows at a card's place, -1 to 1 to the right and up: the card is 0.98 of it wide and 0.99 high, up to its right and its lower edge
// (the game's vertex shader). Not `clear` where another texel is so near that a texture coordinate of 16 bits may read it.
struct Shown {
  bool solid;
  bool clear;
};
Shown PictureAt(int picture, double right, double up) {
  const double x = PICTURE * (0.02 + (0.49 * (right + 1.0)));
  const double y = PICTURE * (0.01 + (0.495 * (1.0 - up)));
  const auto texel = [&](double column, double row) {
    return PictureTexel(picture, std::clamp(static_cast<int>(std::floor(column)), 0, PICTURE - 1), std::clamp(static_cast<int>(std::floor(row)), 0, PICTURE - 1));
  };
  constexpr double REACH = 0.85;  // half a texel for the filter, the rest for the 16 bits
  Shown shown = {.solid = texel(x, y), .clear = std::min({x, y, PICTURE - x, PICTURE - y}) > REACH};  // the next man's picture begins there
  for (const double beside : {-REACH, 0.0, REACH}) {
    for (const double under : {-REACH, 0.0, REACH}) shown.clear = shown.clear && texel(x + beside, y + under) == shown.solid;
  }
  return shown;
}

struct Man {
  Vector middle = {};
  double half_width = 0.35;  // the mean of his front's and his side's
  double half_height = 0.95;
  double facing = 0.0;  // where he looks: 0 along z, a quarter turn along x
  double deeper = 0.0;  // how much wider his side is than that mean and his front narrower, as a share of it
  uint32_t kind = 0;
  bool lies = false;
};
// From which side `way` (from him to who sees him) shows him, in pictures round him: the whole part is the picture's number, as the game numbers them.
double TurnOf(const Man& man, const Vector& way) {
  const double round = ((std::atan2(way[0], way[2]) - man.facing) / (2.0 * std::numbers::pi)) + 0.0625;
  return 8.0 * (round - std::floor(round));
}
double FromEdge(const Man& man, const Vector& way) {
  const double turn = TurnOf(man, way);
  return std::abs(turn - std::round(turn));
}
constexpr double EDGE_BETWEEN = 0.002;
double HalfWidth(const Man& man, int picture) {
  if (picture % 2 == 1) return man.half_width * std::numbers::sqrt2;
  return man.half_width * (1.0 + ((picture % 4 == 2) ? man.deeper : -man.deeper));
}
double WidthFrom(const Man& man, const Vector& way) { return HalfWidth(man, static_cast<int>(TurnOf(man, way))); }
// Where he has to look so that who stands in `way` sees the middle of `picture`.
double FacingFor(const Vector& way, int picture) { return std::atan2(way[0], way[2]) - (picture * std::numbers::pi / 4.0); }
// The side the game draws him with: square to the flat way to its camera.
Vector DrawnSide(const Man& man, const Vector& camera) {
  const Vector way = Along(camera, -1.0, man.middle);
  return Unit({-way[2], 0.0, way[0]});
}

// Where the ray meets him: a card of two triangles, square to the ray's flat way, the right of who looks along it, with his picture on that side.
struct Met {
  double t;
  double right;
  double up;
  bool solid;
  double edge;  // how near the card's rim the place is; 0 beside a texel of another kind in the picture and on the edge between two pictures
};
struct World;
std::optional<Met> MeetCard(const Man& man, const Vector& origin, const Vector& direction, double reach, bool picture) {
  const double flat = std::hypot(direction[0], direction[2]);
  if (flat < 1e-9) return std::nullopt;
  const Vector to_man = Along(man.middle, -1.0, origin);
  // Nearly every man is passed by here.
  if (std::abs((to_man[0] * direction[2]) - (to_man[2] * direction[0])) > man.half_width * flat * 1.43) return std::nullopt;
  const Vector from = {-direction[0], 0.0, -direction[2]};
  const auto number = static_cast<int>(TurnOf(man, from));
  const bool between = FromEdge(man, from) < EDGE_BETWEEN;
  const double half_width = HalfWidth(man, between ? 1 : number);  // the wider of the two
  const Vector side = {direction[2] / flat, 0.0, -direction[0] / flat};
  // The two triangles A B C and A C D, one after the other (Moeller and Trumbore).
  const auto corner = [&](double right, double up) { return Along(Along(man.middle, right * half_width, side), up * man.half_height, {0.0, 1.0, 0.0}); };
  for (const auto& [b, c] : {std::pair{std::pair{-1.0, 1.0}, std::pair{1.0, 1.0}}, std::pair{std::pair{1.0, 1.0}, std::pair{1.0, -1.0}}}) {
    const Vector a = corner(-1.0, -1.0);
    const Vector first = Along(corner(b.first, b.second), -1.0, a);
    const Vector second = Along(corner(c.first, c.second), -1.0, a);
    const Vector p = {(direction[1] * second[2]) - (direction[2] * second[1]), (direction[2] * second[0]) - (direction[0] * second[2]), (direction[0] * second[1]) - (direction[1] * second[0])};
    const double determinant = Dot(first, p);
    if (std::abs(determinant) < 1e-15) continue;
    const Vector s = Along(origin, -1.0, a);
    const double u = Dot(s, p) / determinant;
    const Vector q = {(s[1] * first[2]) - (s[2] * first[1]), (s[2] * first[0]) - (s[0] * first[2]), (s[0] * first[1]) - (s[1] * first[0])};
    const double v = Dot(direction, q) / determinant;
    const double t = Dot(second, q) / determinant;
    if (u < 0.0 || v < 0.0 || u + v > 1.0 || t < 0.0 || t > reach) continue;
    Met met = {.t = t, .right = -1.0 + (u * (b.first + 1.0)) + (v * (c.first + 1.0)), .up = -1.0 + (u * (b.second + 1.0)) + (v * (c.second + 1.0)), .solid = true};
    met.edge = std::min(1.0 - std::abs(met.right), 1.0 - std::abs(met.up));
    if (picture) {
      const Shown shown = PictureAt(number, met.right, met.up);
      met.solid = shown.solid;
      if (!shown.clear) met.edge = 0.0;
    }
    if (between) {
      met.solid = false;
      met.edge = 0.0;
    }
    return met;
  }
  return std::nullopt;
}

struct Ask {
  std::array<float, 3> origin = {};
  float reach = 0.f;
  std::array<float, 3> direction = {};
  uint32_t kind = 0;
  std::array<float, 3> stored_normal = {};
  uint32_t card = 0xFFFFFFFFu;
  std::array<uint32_t, 2> pixel = {};
  uint32_t pass_card = 0xFFFFFFFFu;
  uint32_t unused = 0;
};
struct Answer {
  uint32_t status;
  uint32_t card;
  float t;
  uint32_t name;
  std::array<float, 3> place;
  float unused;
  std::array<float, 3> normal;
  float unused_too;
  std::array<float, 2> at;
  std::array<float, 2> unused_at;
};
constexpr uint32_t NEAREST = 0;
constexpr uint32_t BLOCKED = 1;
constexpr uint32_t TOWARD = 2;
constexpr uint32_t AGAIN = 3;
constexpr uint32_t SUN = 4;
constexpr uint32_t REFLECTED = 5;
constexpr uint32_t NO_CARD = 0xFFFFFFFFu;
constexpr uint32_t KNOWN = 0xFFFFFFFEu;
constexpr uint32_t FIRST_WORD = 600;  // the soldiers' first corner (a card's name is its first corner's place)
constexpr uint32_t PIXELS_ACROSS = 1024;
constexpr double NEAR_PLANE = 1.0;

struct World {
  std::vector<Man> men;
  Vector camera = {0.0, 20.0, 0.0};
  Vector toward_sun = {0.6, 0.6, 0.53};
  bool from_eye = true;
  bool picture = false;
  std::vector<std::array<Vector, 3>> walls;
  // One capture's corners left out by the scene data (no numbers), and one of no height.
  std::optional<uint32_t> no_numbers;
  std::optional<uint32_t> no_height;
  // The pixels that show a man: his number and where on his drawn card, the depth buffer's error with them.
  struct Pixel {
    uint32_t man = NO_CARD;  // NO_CARD: the ground, not marked
    Vector place = {};
  };
  std::vector<Pixel> pixels;
};
uint32_t NameOf(uint32_t man) { return FIRST_WORD + (6 * man); }

template <typename T>
std::vector<uint8_t> Bytes(const T& data) {
  const auto* first = reinterpret_cast<const uint8_t*>(&data);
  return {first, first + sizeof(data)};
}

class Cards {
 public:
  Cards(tw_rt_pt::Gpu* gpu, std::string repository, std::string include, bool micromaps)
      : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)), micromaps_(micromaps) {}

  std::string fault_define;       // a test switch of the shipped files, for the next worlds
  std::optional<Fault> fault;     // a text of theirs changed
  bool cards_met = true;
  bool sun_cards = false;  // the sun's own cards too (smoke_scene), and SMOKE_MET
  std::vector<std::array<uint32_t, 16>> descs;  // the last Build's
  std::vector<Vector> middles;  // its men where float32 leaves them on their way into the level: 0.1 mm off at 1.7 km, 2 mm along a steep ray

  // The level: the walls, then a box a man by the shipped pass.
  void Build(const World& world) {
    world_ = &world;
    const auto count = static_cast<uint32_t>(world.men.size());
    std::vector<Row4> corners((size_t{count} * 6) + FIRST_WORD);
    std::vector<uint32_t> words(corners.size());
    const Vector sun = Unit(world.toward_sun);
    const Vector sun_side = Unit({-sun[2], 0.0, sun[0]});
    constexpr std::array<std::array<double, 2>, 6> PLACES = {{{-1, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, 1}, {1, -1}}};
    for (uint32_t index = 0; index < count; ++index) {
      const Man& man = world.men[index];
      // The corners' fourth numbers as rt_capture_imposter.vs_4_0.hlsl packs them (dlaa_bridge.h RT_STANDING_CARDS), in its float32.
      const float round = ((std::atan2(static_cast<float>(sun[0]), static_cast<float>(sun[2])) - static_cast<float>(man.facing)) * 0.159154937f) + 0.0625f;
      const float turn = std::min(8.f * (round - std::floor(round)), 7.9999995f);
      const auto sunlit = static_cast<int>(turn);
      const Cell cell = CellOf(man.kind, sunlit);
      const auto halves = [](double low, double high) {
        return DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(low)) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(high))} << 16);
      };
      const uint32_t low_left = halves((cell.column + 0.02) / ATLAS_ACROSS, (cell.row + 1.0) / ATLAS_DOWN);
      const uint32_t high_right = halves((cell.column + 1.0) / ATLAS_ACROSS, (cell.row + 0.01) / ATLAS_DOWN);
      const std::array<uint32_t, 6> fourth = {low_left, halves(1.0 / ATLAS_ACROSS, 1.0 / ATLAS_DOWN), high_right, low_left, high_right,
                                              halves(man.deeper, 0.0) | ((0x2000u | static_cast<uint32_t>(turn * 1024.f)) << 16)};
      for (size_t corner = 0; corner < 6; ++corner) {
        const Vector place = Along(Along(man.middle, PLACES[corner][0] * HalfWidth(man, sunlit), sun_side), PLACES[corner][1] * man.half_height, {0.0, 1.0, 0.0});
        std::array<float, 3> stored = Single(place);
        stored[0] = std::bit_cast<float>((std::bit_cast<uint32_t>(stored[0]) & ~1u) | (man.lies ? 1u : 0u));  // rt_capture_imposter's bit
        if (world.no_numbers == index) stored = {std::bit_cast<float>(0x7FC00000u), std::bit_cast<float>(0x7FC00000u), std::bit_cast<float>(0x7FC00000u)};
        if (world.no_height == index) stored[1] = static_cast<float>(man.middle[1]);
        const size_t at = FIRST_WORD + (size_t{index} * 6) + corner;
        corners[at] = {stored[0], stored[1], stored[2], std::bit_cast<float>(fourth[corner])};
        words[at] = fourth[corner];
      }
    }
    corners_ = gpu_->Upload(corners.data(), corners.size() * sizeof(Row4));
    words_ = gpu_->Upload(words.data(), words.size() * 4);
    // Record 0 the walls, 1 the men: no place of their picture words (nobody may ask it: memory step 7 gives what moves none), no normals of their
    // own, a tested picture's flags (masked, standing cards, the alpha channel).
    constexpr uint32_t PICTURE_ID = 1;
    const std::array<std::array<uint32_t, 4>, 2> records = {{{0, 0, 0, 0}, {0xFFFFFFFFu, 0, PICTURE_ID | ((world.picture ? (1u | 8u | 16u | (3u << 5)) : 0u) << 16), std::bit_cast<uint32_t>(0.5f)}}};
    records_ = gpu_->Upload(records.data(), sizeof(records));
    if (!picture_) {
      picture_ = gpu_->Texture(ATLAS_ACROSS * PICTURE, ATLAS_DOWN * PICTURE, DXGI_FORMAT_R8G8B8A8_UNORM);
      std::vector<uint32_t> texels(size_t{ATLAS_ACROSS} * PICTURE * ATLAS_DOWN * PICTURE, 0x00FFFFFFu);
      for (const uint32_t kind : {0u, 1u}) {
        for (int picture = 0; picture < 8; ++picture) {
          const Cell cell = CellOf(kind, picture);
          for (int index = 0; index < PICTURE * PICTURE; ++index) {
            const int x = index % PICTURE;
            const int y = index / PICTURE;
            if (PictureTexel(picture, x, y)) {
              texels[(static_cast<size_t>((cell.row * PICTURE) + y) * ATLAS_ACROSS * PICTURE) + (cell.column * PICTURE) + x] = 0xFFFFFFFFu;
            }
          }
        }
      }
      gpu_->Fill(picture_.Get(), 0, texels.data(), 4);
      const std::array<HitTextureEntry, 2> table = {{{}, {.descriptor = 0, .first_mip = 0, .mips = 1, .size = (ATLAS_ACROSS * PICTURE) | ((ATLAS_DOWN * PICTURE) << 16)}}};
      // rt_scene_data.cs_6_5.hlsl's place of a moving record's first corner, behind the room of the still meshes'.
      const std::array<uint32_t, 2> place = {FIRST_WORD, twattila::dlaa_helper::CORNERS_IN_ORDER};
      const uint64_t men_place = twattila::dlaa_helper::CORNER_PLACES_OFFSET + 8;
      pool_ = gpu_->Buffer(men_place + sizeof(place), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
      const ComPtr<ID3D12Resource> written_place = gpu_->Upload(place.data(), sizeof(place));
      gpu_->List()->CopyBufferRegion(pool_.Get(), men_place, written_place.Get(), 0, sizeof(place));
      if (!gpu_->Execute()) Stop("the picture was not filled");
      table_ = gpu_->Upload(table.data(), sizeof(table));
    }
    eye_ = world.from_eye ? Double(Single(world.camera)) : Vector{};  // a float's, as the host sends it
    middles.resize(count);
    for (size_t index = 0; index < middles.size(); ++index) {
      const Row4& low_left = corners[FIRST_WORD + (index * 6)];
      const Row4& high_right = corners[FIRST_WORD + (index * 6) + 2];
      for (size_t axis = 0; axis < 3; ++axis) {
        const float middle = 0.5f * (low_left[axis] + high_right[axis]);
        const float place = middle - static_cast<float>(eye_[axis]);
        middles[index][axis] = place + eye_[axis];
      }
    }
    if (!box_) {
      constexpr D3D12_RAYTRACING_AABB BOX = {.MinX = -1.f, .MinY = -1.f, .MinZ = -1.f, .MaxX = 1.f, .MaxY = 1.f, .MaxZ = 1.f};
      box_corners_ = gpu_->Upload(&BOX, sizeof(BOX));
      box_ = Bottom({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS,
                     .AABBs = {.AABBCount = 1, .AABBs = {.StartAddress = box_corners_->GetGPUVirtualAddress(), .StrideInBytes = sizeof(BOX)}}});
    }
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> before;
    if (!world.walls.empty()) {
      std::vector<std::array<float, 3>> vertices;
      for (const auto& triangle : world.walls) {
        for (const Vector& corner : triangle) vertices.push_back(Single(corner));
      }
      wall_vertices_ = gpu_->Upload(vertices.data(), vertices.size() * 12);
      walls_ = Bottom({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                       .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(vertices.size()),
                                     .VertexBuffer = {.StartAddress = wall_vertices_->GetGPUVirtualAddress(), .StrideInBytes = 12}}});
      D3D12_RAYTRACING_INSTANCE_DESC wall = {.InstanceMask = 0x01, .AccelerationStructure = walls_->GetGPUVirtualAddress()};
      for (size_t axis = 0; axis < 3; ++axis) {
        wall.Transform[axis][axis] = 1.f;
        wall.Transform[axis][3] = static_cast<float>(-eye_[axis]);
      }
      before.push_back(wall);
    }
    const auto first = static_cast<uint32_t>(before.size());
    const uint64_t bytes = (uint64_t{first} + count) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC);
    instances_ = gpu_->Writable(bytes);
    struct {
      uint32_t first_vertex, cards, record, first_instance, box_low, box_high;
    } const dispatch = {FIRST_WORD, count, 1, first, static_cast<uint32_t>(box_->GetGPUVirtualAddress()), static_cast<uint32_t>(box_->GetGPUVirtualAddress() >> 32)};
    const std::array<float, 4> places = {static_cast<float>(eye_[0]), static_cast<float>(eye_[1]), static_cast<float>(eye_[2]), 0.f};
    if (!gpu_->Run(Built("src\\games\\twattila\\dlaa_helper\\rt_cards.hlsl", {}), {{"vertex_positions", {corners_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(corners.size() * 4)}},
                              {"instances", {instances_.Get(), DXGI_FORMAT_UNKNOWN, first + count, 64}}},
                   {{"Dispatch", Bytes(dispatch)}, {"Places", Bytes(places)}}, {(count + 63) / 64, 1, 1})) {
      Stop("rt_cards did not run");
    }
    std::vector<uint8_t> written = gpu_->ReadBuffer(instances_.Get(), bytes);
    if (!before.empty()) std::memcpy(written.data(), before.data(), before.size() * sizeof(before[0]));
    descs.resize(first + count);
    std::memcpy(descs.data(), written.data(), written.size());
    descs.erase(descs.begin(), descs.begin() + first);
    level_descs_ = gpu_->Upload(written.data(), written.size());
    level_ = Structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                        .NumDescs = first + count, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = level_descs_->GetGPUVirtualAddress()});
    if (sun_cards) {
      sun_cards_ = Bottom({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                           .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = count * 6,
                                         .VertexBuffer = {.StartAddress = corners_->GetGPUVirtualAddress() + (uint64_t{FIRST_WORD} * sizeof(Row4)), .StrideInBytes = sizeof(Row4)}}});
      D3D12_RAYTRACING_INSTANCE_DESC all = {.InstanceID = 1, .InstanceMask = 0x01, .Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE, .AccelerationStructure = sun_cards_->GetGPUVirtualAddress()};
      for (size_t axis = 0; axis < 3; ++axis) {
        all.Transform[axis][axis] = 1.f;
        all.Transform[axis][3] = static_cast<float>(-eye_[axis]);
      }
      sun_descs_ = gpu_->Upload(&all, sizeof(all));
      sun_level_ = Structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                              .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = sun_descs_->GetGPUVirtualAddress()});
    }
    FillPixels(world);
  }

  // `caller`: "" rt_scene's own loops, ASK_GI, ASK_PT, ASK_REFERENCE. Origins are the map's; answers' places too.
  std::vector<Answer> Send(std::vector<Ask> asks, const std::vector<Vector>& origins, const std::string& caller = "") {
    const auto count = static_cast<uint32_t>(asks.size());
    for (size_t index = 0; index < asks.size(); ++index) asks[index].origin = Single(Along(origins[index], -1.0, eye_));
    const ComPtr<ID3D12Resource> input = gpu_->Upload(asks.data(), asks.size() * sizeof(Ask));
    const ComPtr<ID3D12Resource> output = gpu_->Writable(asks.size() * sizeof(Answer));
    std::vector<std::string> defines;
    if (!caller.empty()) defines.push_back(caller);
    if (caller == "ASK_PT") defines.insert(defines.end(), {"UNIFIED_PT", "PATH_REGIR"});
    std::array<uint32_t, 12> settings = {0, (cards_met ? 1024u : 0u) | (sun_cards ? 262144u : 0u)};
    settings[4] = PIXELS_ACROSS;
    settings[5] = rows_;
    // The camera's rows: any with this near plane; the places' w is their distance.
    struct {
      std::array<Row4, 8> rows = {};
      std::array<uint32_t, 32> words = {};
      Row4 eye = {};
      std::array<Row4, 5> steps = {};
    } paths;
    static_assert(offsetof(decltype(paths), eye) == 256);
    for (const size_t frame : {0u, 4u}) {
      paths.rows[frame] = {1.f, 0.f, 0.f, 0.f};
      paths.rows[frame + 1] = {0.f, 1.f, 0.f, 0.f};
      paths.rows[frame + 2] = {0.f, 0.f, 1.f, static_cast<float>(-NEAR_PLANE)};
      paths.rows[frame + 3] = {0.f, 0.f, 1.f, 0.f};
    }
    paths.words[6] = std::bit_cast<uint32_t>(1.0e4f);
    if (world_->from_eye) paths.eye = {static_cast<float>(eye_[0]), static_cast<float>(eye_[1]), static_cast<float>(eye_[2]), 1.f};
    const uint32_t groups = (count + 63) / 64;
    const std::map<std::string, Bound> bound = {
        {"scene", {level_.Get()}},
        {"smoke_scene", {sun_cards ? sun_level_.Get() : nullptr}},
        {"records", {records_.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2}},
        {"position_pool", {pool_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(pool_->GetDesc().Width / 4)}},
        {"uv_pool", {words_.Get(), DXGI_FORMAT_R32_UINT, static_cast<UINT>(words_->GetDesc().Width / 4)}},
        {"scene_vertices", {corners_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(corners_->GetDesc().Width / 4)}},
        {"hit_texture_table", {table_.Get(), DXGI_FORMAT_UNKNOWN, 2, sizeof(HitTextureEntry)}},
        {"hit_texture_views", {picture_.Get(), DXGI_FORMAT_R8G8B8A8_UNORM}},
        {"positions", {positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"geo_normals", {marks_.Get(), DXGI_FORMAT_R32_UINT}},
        {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"asks", {input.Get(), DXGI_FORMAT_UNKNOWN, count, sizeof(Ask)}},
        {"answers", {output.Get(), DXGI_FORMAT_UNKNOWN, count, sizeof(Answer)}},
    };
    if (!gpu_->Run(Built("test\\tw_rt_cards\\probe.hlsl", defines), bound, {{"Settings", Bytes(settings)}, {"Paths", Bytes(paths)}}, {std::min(groups, 1024u), (groups + 1023) / 1024, 1})) {
      Stop("the probe did not run");
    }
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(output.Get(), asks.size() * sizeof(Answer));
    std::vector<Answer> answers(asks.size());
    if (bytes.size() != answers.size() * sizeof(Answer)) Stop("the graphics card was lost");
    std::memcpy(answers.data(), bytes.data(), bytes.size());
    for (Answer& answer : answers) answer.place = Single(Along(Double(answer.place), 1.0, eye_));
    return answers;
  }
  // The place float32 leaves of an origin on its way to the card: the oracle starts there too.
  Vector Given(const Vector& origin) const { return Along(Double(Single(Along(origin, -1.0, eye_))), 1.0, eye_); }
  const char* Form() const { return micromaps_ ? "with micromaps" : "plain"; }

 private:
  const Kernel& Built(const std::string& file, std::vector<std::string> defines) {
    if (micromaps_ && file.ends_with("probe.hlsl")) defines.push_back(tw_rt_pt::MICROMAPS_DEFINE);
    if (!fault_define.empty()) defines.push_back(fault_define);
    std::string key = file;
    for (const std::string& define : defines) key += "|" + define;
    if (fault) key += "|" + fault->from + "|" + fault->to;
    const auto [entry, added] = kernels_.try_emplace(key);
    if (added && !gpu_->Compile(repository_ + "\\" + file, include_, defines, &entry->second, fault ? std::vector{*fault} : std::vector<Fault>{})) Stop("no build of " + key);
    return entry->second;
  }

  ComPtr<ID3D12Resource> Structure(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    gpu_->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    const ComPtr<ID3D12Resource> scratch = gpu_->Writable(info.ScratchDataSizeInBytes);
    ComPtr<ID3D12Resource> made = gpu_->Buffer(info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = made->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                      .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu_->List()->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    if (!gpu_->Execute()) Stop("a structure was not built");
    return made;
  }
  ComPtr<ID3D12Resource> Bottom(const D3D12_RAYTRACING_GEOMETRY_DESC& geometry) {
    return Structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                      .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  }

  void FillPixels(const World& world) {
    rows_ = static_cast<uint32_t>((std::max<size_t>(world.pixels.size(), 1) + PIXELS_ACROSS - 1) / PIXELS_ACROSS);
    std::vector<Row4> places(size_t{rows_} * PIXELS_ACROSS);
    std::vector<uint32_t> marks(places.size());
    for (size_t index = 0; index < world.pixels.size(); ++index) {
      const World::Pixel& pixel = world.pixels[index];
      const std::array<float, 3> place = Single(Along(pixel.place, -1.0, eye_));
      places[index] = {place[0], place[1], place[2], static_cast<float>(Length(Along(pixel.place, -1.0, world.camera)))};
      marks[index] = (pixel.man != NO_CARD) ? 0xFFFFFFFEu : 0u;
    }
    positions_ = gpu_->Texture(PIXELS_ACROSS, rows_, DXGI_FORMAT_R32G32B32A32_FLOAT);
    marks_ = gpu_->Texture(PIXELS_ACROSS, rows_, DXGI_FORMAT_R32_UINT);
    sun_ = gpu_->Texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const std::array<float, 3> toward_sun = Single(Unit(world.toward_sun));
    const std::array<float, 3> camera = Single(Along(world.camera, -1.0, eye_));
    const std::array<Row4, 2> sun = {{{toward_sun[0], toward_sun[1], toward_sun[2], 1.f}, {camera[0], camera[1], camera[2], 1.f}}};
    gpu_->Fill(positions_.Get(), 0, places.data(), 16);
    gpu_->Fill(marks_.Get(), 0, marks.data(), 4);
    gpu_->Fill(sun_.Get(), 0, sun.data(), 16);
    if (!gpu_->Execute()) Stop("the pixels were not filled");
  }

  tw_rt_pt::Gpu* gpu_;
  std::string repository_;
  std::string include_;
  bool micromaps_;
  std::map<std::string, Kernel> kernels_;
  const World* world_ = nullptr;
  Vector eye_ = {};
  uint32_t rows_ = 1;
  ComPtr<ID3D12Resource> corners_, words_, records_, picture_, table_, pool_, box_, box_corners_, wall_vertices_, walls_, instances_, level_descs_, level_;
  ComPtr<ID3D12Resource> positions_, marks_, sun_, sun_cards_, sun_descs_, sun_level_;
};

double Percent(size_t part, size_t whole) { return 100.0 * static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); }

// A place on a man's card as the camera sees it, and the place its pixel keeps: a step of the 24-bit depth beside it along the view.
Vector DrawnPlace(const Man& man, const Vector& camera, double right, double up) {
  return Along(Along(man.middle, right * WidthFrom(man, Along(camera, -1.0, man.middle)), DrawnSide(man, camera)), up * man.half_height, {0.0, 1.0, 0.0});
}
Vector KeptPlace(const Vector& place, const Vector& camera) {
  const Vector way = Along(place, -1.0, camera);
  const double distance = Length(way);
  return Along(place, Uniform(-1.0, 1.0) * distance / (16777216.0 * NEAR_PLANE), way);
}
std::vector<std::array<Vector, 3>> Quad(const Vector& corner, const Vector& first, const Vector& second) {
  const Vector a = Along(corner, 1.0, first);
  const Vector b = Along(corner, 1.0, second);
  return {{corner, a, b}, {a, Along(a, 1.0, second), b}};
}

// A troop on a plain: `count` men, `apart` metres between them, the first rank `distance` from the camera (never `far`: windows.h defines that word
// as nothing, and the troop stood round the camera's foot, where a card turned to a ray is not the drawn one: 99.86 to 99.95 % in T1c). They look
// anywhere, or so that the camera sees the middle of any of their pictures.
World Troop(uint32_t count, double apart, double distance, bool middles = false) {
  World world;
  world.camera = {100.0, 40.0, -300.0};
  const auto across = static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(count))));
  for (uint32_t index = 0; index < count; ++index) {
    Man man = {.middle = {100.0 + (((index % across) - (across * 0.5)) * apart) + Uniform(-0.2, 0.2) * apart, 0.95 + Uniform(-1.0, 1.0),
                          -300.0 + distance + ((index / across) * apart) + Uniform(-0.2, 0.2) * apart}};
    man.half_width = Uniform(0.3, 0.6);
    man.half_height = Uniform(0.8, 1.1);
    man.facing = middles ? FacingFor(Along(world.camera, -1.0, man.middle), static_cast<int>(index % 8)) : Uniform(-std::numbers::pi, std::numbers::pi);
    man.kind = (index / 8) % 2;
    world.men.push_back(man);
  }
  return world;
}

constexpr size_t RAYS = 100000;

struct Judged {
  size_t rays = 0;
  size_t met = 0;
  size_t apart = 0;  // another yes / no
  size_t off = 0;    // met, but not at the same place
  double worst = 0.0;
};
// Rays among the men against the two triangles of each.
Judged Compare(Cards* cards, const World& world, size_t count) {
  std::vector<Ask> asks(count);
  std::vector<Vector> origins(count);
  for (size_t index = 0; index < count; ++index) {
    const Man& man = world.men[std::uniform_int_distribution<size_t>(0, world.men.size() - 1)(generator)];
    const Vector target = Along(Along(man.middle, Uniform(-1.8, 1.8) * man.half_width, Unit({Uniform(-1.0, 1.0), 0.0, Uniform(-1.0, 1.0)})), Uniform(-1.2, 1.2) * man.half_height, {0.0, 1.0, 0.0});
    Vector way = AnyWay();
    if (index % 4 == 1) way = Unit(Along(world.toward_sun, 0.01, way));
    if (index % 4 == 2) way = Unit(Along({}, -1.0, Unit(Along(world.toward_sun, 0.01, way))));
    if (index % 4 == 3) way = Unit(Along(world.camera, -1.0, target));
    if (std::hypot(way[0], way[2]) < 0.05) way = Unit({way[0] + 0.3, way[1], way[2] + 0.1});
    const double length = Uniform(1.0, 60.0);
    origins[index] = cards->Given(Along(target, length, way));
    asks[index].direction = Single(Along({}, -1.0, way));
    asks[index].reach = 200.f;
    asks[index].kind = NEAREST;
  }
  const std::vector<Answer> answers = cards->Send(asks, origins);
  std::vector<Man> men = world.men;
  for (size_t man = 0; man < men.size(); ++man) men[man].middle = cards->middles[man];
  Judged judged = {.rays = count};
  for (size_t index = 0; index < count; ++index) {
    const Vector direction = Double(asks[index].direction);
    std::optional<Met> nearest;
    uint32_t name = NO_CARD;
    double edge = 1.0;
    for (uint32_t man = 0; man < world.men.size(); ++man) {
      const auto met = MeetCard(men[man], origins[index], direction, 200.0, world.picture);
      if (!met) continue;
      if (!nearest || met->t < nearest->t) edge = std::min(edge, met->edge);
      if (met->solid && (!nearest || met->t < nearest->t)) {
        nearest = met;
        name = NameOf(man);
      }
    }
    // A ray through the rim itself has no answer in float32 (1 / 1000 of a card), nor one between two texels of another kind.
    const Answer& answer = answers[index];
    judged.met += nearest ? 1u : 0u;
    if (nearest.has_value() != (answer.status == 1)) {
      judged.apart += (edge > 1e-3) ? 1u : 0u;
      continue;
    }
    if (!nearest) continue;
    const Vector place = Along(origins[index], nearest->t, direction);
    const Vector level = Unit({-direction[0], 0.0, -direction[2]});
    const double off = std::max(std::abs(answer.t - nearest->t), Length(Along(place, -1.0, Double(answer.place))));
    const double at = std::max(std::abs(answer.at[0] - nearest->right), std::abs(answer.at[1] - nearest->up)) * 0.5;
    if (answer.card == name) judged.worst = std::max(judged.worst, off);
    const bool same = off <= 1e-3 && at <= 1e-3 && Dot(level, Double(answer.normal)) >= 0.999;
    judged.off += (same || (answer.card != name && edge <= 1e-3)) ? 0u : 1u;
  }
  return judged;
}
bool Good(const Judged& judged) { return judged.met > judged.rays / 10 && (judged.apart + judged.off) * 10000 <= judged.rays; }

void TestShape(Cards* cards, const World& given, const std::string& name) {
  World world = given;
  // The world's own sun, then the eight made ones together: 100,000 rays each.
  std::array<Judged, 2> parts;
  for (int sun = 0; sun < 9; ++sun) {
    if (sun != 0) world.toward_sun = Unit({std::cos(sun * 0.78), 0.25 + (0.08 * sun), std::sin(sun * 0.78)});
    cards->Build(world);
    const Judged judged = Compare(cards, world, RAYS / (sun == 0 ? 1 : 8));
    std::printf("       T1  %s, %s, sun %d: %zu rays, %zu met a man, another yes / no %zu, another place %zu\n", name.c_str(), cards->Form(), sun, judged.rays,
                judged.met, judged.apart, judged.off);
    Judged& part = parts[(sun == 0) ? 0 : 1];
    part = {.rays = part.rays + judged.rays, .met = part.met + judged.met, .apart = part.apart + judged.apart, .off = part.off + judged.off, .worst = std::max(part.worst, judged.worst)};
  }
  const auto& [own, made] = parts;
  Bar(Good(own) && Good(made), std::format("T1  {}, {}: {} of {} rays met a man; another yes / no {} + {}, another place {} + {} (the own sun's + the made ones'); at most {:.2g} m off", name,
                                           cards->Form(), own.met + made.met, own.rays + made.rays, own.apart, made.apart, own.off, made.off, std::max(own.worst, made.worst)));
}

// From 16 sides round each man, 20 degrees beside the middle of each of his pictures, to places all over his card there: the least share of a side's
// rays that meet that side's own picture where the two triangles do.
double SidesShare(Cards* cards, const World& world) {
  constexpr size_t SIDES = 16;
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  std::vector<Man> men = world.men;
  for (size_t man = 0; man < men.size(); ++man) men[man].middle = cards->middles[man];
  const auto man_of = [&](size_t index) { return (index / SIDES) % men.size(); };
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = men[man_of(index)];
    const size_t side = index % SIDES;
    const double angle = man.facing + ((static_cast<double>(side / 2) + ((side % 2 == 0) ? -20.0 / 45.0 : 20.0 / 45.0)) * std::numbers::pi / 4.0);
    const Vector way = Unit({std::sin(angle), Uniform(-0.4, 0.4), std::cos(angle)});  // from him to where the ray begins; the others stand farther off
    const Vector right = Unit({-way[2], 0.0, way[0]});
    const Vector place = Along(Along(man.middle, Uniform(-0.999, 0.999) * WidthFrom(man, way), right), Uniform(-0.999, 0.999) * man.half_height, {0.0, 1.0, 0.0});
    origins[index] = cards->Given(Along(place, Uniform(0.5, 8.0), way));
    asks[index] = {.reach = 9.f, .direction = Single(Along({}, -1.0, way)), .kind = NEAREST};
  }
  std::array<size_t, SIDES> judged = {};
  std::array<size_t, SIDES> right = {};
  const std::vector<Answer> answers = cards->Send(asks, origins);
  for (size_t index = 0; index < RAYS; ++index) {
    const auto met = MeetCard(men[man_of(index)], origins[index], Double(asks[index].direction), asks[index].reach, world.picture);
    if (!met || met->edge <= 1e-3) continue;
    const Answer& answer = answers[index];
    ++judged[index % SIDES];
    right[index % SIDES] += (met->solid ? (answer.status == 1 && std::abs(answer.at[0] - met->right) <= 2e-3 && std::abs(answer.at[1] - met->up) <= 2e-3) : answer.status == 0) ? 1u : 0u;
  }
  double least = 100.0;
  for (size_t side = 0; side < SIDES; ++side) least = std::min(least, (judged[side] > RAYS / SIDES / 2) ? Percent(right[side], judged[side]) : 0.0);
  return least;
}

// A mirror stands 3 m behind each man, square to the camera's flat way to him: the share of the camera's rays off it that find the picture opposite
// the drawn one.
double BehindShare(Cards* cards, const World& world) {
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  std::vector<Shown> wanted(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const Vector to_camera = Along(world.camera, -1.0, man.middle);
    const Vector away = Unit({-to_camera[0], 0.0, -to_camera[2]});
    const Vector mirrored = Along(world.camera, 2.0 * (3.0 - Dot(to_camera, away)), away);
    const int opposite = (static_cast<int>(TurnOf(man, to_camera)) + 4) % 8;
    const double right = Uniform(-0.98, 0.98);
    const double up = Uniform(-0.98, 0.98);
    const Vector place = Along(Along(man.middle, right * HalfWidth(man, opposite), {-away[2], 0.0, away[0]}), up * man.half_height, {0.0, 1.0, 0.0});
    const Vector way = Unit(Along(place, -1.0, mirrored));
    origins[index] = Along(place, 3.0 / Dot(way, away), way);
    asks[index] = {.reach = 4.f, .direction = Single(way), .kind = NEAREST};
    wanted[index] = PictureAt(opposite, right, up);
  }
  size_t same = 0;
  size_t judged = 0;
  const std::vector<Answer> answers = cards->Send(asks, origins);
  for (size_t index = 0; index < RAYS; ++index) {
    if (!wanted[index].clear) continue;
    ++judged;
    same += ((answers[index].status == 1) == wanted[index].solid) ? 1u : 0u;
  }
  return (judged > RAYS / 2) ? Percent(same, judged) : 0.0;
}

// Rays from the sun's side that begin close to a man, asked of the boxes and of the sun's own cards: the share with the same answer.
double SunOfBoxShare(Cards* cards, const World& world) {
  const Vector sun = Unit(world.toward_sun);
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const Vector place = Along(Along(man.middle, Uniform(-1.05, 1.05) * WidthFrom(man, sun), Unit({-sun[2], 0.0, sun[0]})), Uniform(-1.05, 1.05) * man.half_height, {0.0, 1.0, 0.0});
    origins[index] = Along(place, Uniform(0.05, 1.0), sun);
    asks[index] = {.reach = 2.f, .direction = Single(Along({}, -1.0, sun)), .kind = SUN};
  }
  const std::vector<Answer> of_the_sun = cards->Send(asks, origins);
  for (Ask& ask : asks) ask.kind = BLOCKED;
  cards->sun_cards = false;
  const std::vector<Answer> of_boxes = cards->Send(asks, origins);
  cards->sun_cards = true;
  size_t same = 0;
  size_t judged = 0;
  size_t met_him = 0;
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const auto met = MeetCard(man, origins[index], Double(asks[index].direction), asks[index].reach, world.picture);
    if (!met || met->edge <= 2e-3) continue;
    ++judged;
    met_him += (of_the_sun[index].status == 1) ? 1u : 0u;
    same += (of_the_sun[index].status == of_boxes[index].status && of_boxes[index].status < 2 && (of_boxes[index].status == 1) == met->solid) ? 1u : 0u;
  }
  return (judged > RAYS / 3 && met_him > judged / 5) ? Percent(same, judged) : 0.0;
}

// The share of lines that answer the same there and back, but those through a rim.
double ThereAndBack(Cards* cards, const World& world) {
  std::vector<Ask> there(RAYS), back(RAYS);
  std::vector<Vector> starts(RAYS), ends(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const Vector place = Along(DrawnPlace(man, world.camera, Uniform(-1.0, 1.0), Uniform(-1.0, 1.0)), 0.1, AnyWay());
    const Vector way = Unit({Uniform(-1.0, 1.0), Uniform(-0.4, 0.4), Uniform(-1.0, 1.0)});
    starts[index] = Along(place, Uniform(1.0, 3.0), way);
    ends[index] = Along(place, -Uniform(1.0, 3.0), way);
    const double length = Length(Along(ends[index], -1.0, starts[index]));
    there[index] = {.reach = static_cast<float>(length), .direction = Single(Unit(Along(ends[index], -1.0, starts[index]))), .kind = BLOCKED};
    back[index] = {.reach = static_cast<float>(length), .direction = Single(Unit(Along(starts[index], -1.0, ends[index]))), .kind = BLOCKED};
  }
  const std::vector<Answer> first = cards->Send(there, starts);
  const std::vector<Answer> second = cards->Send(back, ends);
  size_t same = 0;
  size_t judged = 0;
  for (size_t index = 0; index < RAYS; ++index) {
    double edge = 1.0;
    for (const Man& man : world.men) {
      if (const auto met = MeetCard(man, starts[index], Double(there[index].direction), there[index].reach, world.picture)) edge = std::min(edge, met->edge);
    }
    if (edge <= 1e-3) continue;
    ++judged;
    same += (first[index].status == second[index].status && first[index].status < 2) ? 1u : 0u;
  }
  return Percent(same, judged);
}

// The camera's ray mirrored in water (its height `water`) to a place of a man's card: the share that meets him where the camera sees that place.
// `shown`: so many of the others are told.
double MirrorShare(Cards* cards, const World& world, double water, size_t shown = 0) {
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  std::vector<std::array<double, 2>> places(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    places[index] = {Uniform(-0.98, 0.98), Uniform(-0.98, 0.98)};
    const Vector place = DrawnPlace(man, world.camera, places[index][0], places[index][1]);
    Vector mirrored = place;
    mirrored[1] = (2.0 * water) - place[1];
    const double share = (world.camera[1] - water) / (world.camera[1] - mirrored[1]);
    origins[index] = Along(world.camera, share, Along(mirrored, -1.0, world.camera));
    const Vector way = Along(place, -1.0, origins[index]);
    asks[index] = {.reach = static_cast<float>(Length(way) + 1.0), .direction = Single(Unit(way)), .kind = NEAREST};
  }
  size_t same = 0;
  size_t judged = 0;
  size_t wrong = 0;
  const std::vector<Answer> answers = cards->Send(asks, origins);
  for (size_t index = 0; index < RAYS; ++index) {
    // Where another man stands before him the mirror shows that one.
    const Vector direction = Double(asks[index].direction);
    const bool hidden = std::ranges::any_of(world.men, [&](const Man& man) { return MeetCard(man, origins[index], direction, asks[index].reach - 1.01, false).has_value(); });
    if (hidden) continue;
    ++judged;
    const Answer& answer = answers[index];
    const bool right = answer.status == 1 && std::abs(answer.at[0] - places[index][0]) < 0.02 && std::abs(answer.at[1] - places[index][1]) < 0.02;
    same += right ? 1u : 0u;
    if (!right && wrong++ < shown) {
      // The first man by the two triangles: another than the card's says the card is wrong, the card's own that the place wanted is.
      size_t first = world.men.size();
      double first_t = asks[index].reach;
      for (size_t other = 0; other < world.men.size(); ++other) {
        const auto met = MeetCard(world.men[other], origins[index], direction, first_t, false);
        if (met) std::tie(first, first_t) = std::pair{other, met->t};
      }
      std::printf("       man %zu, wanted (%.4f, %.4f) at %.4f m: status %u, card %u, (%.4f, %.4f) at %.4f m; the triangles: man %zu at %.4f m\n", index % world.men.size(),
                  places[index][0], places[index][1], asks[index].reach - 1.0, answer.status, (answer.card - FIRST_WORD) / 6, answer.at[0], answer.at[1], answer.t, first, first_t);
    }
  }
  return (judged > RAYS / 2) ? Percent(same, judged) : 0.0;
}

// A man's own pixels, their places as the depth buffer keeps them. With pictures the drawn ones alone: no other man solid before him there.
void AddPixels(World* world, size_t count, size_t men) {
  for (size_t index = 0; index < count; ++index) {
    const auto man = static_cast<uint32_t>(index % men);
    double right = 0.0;
    double up = 0.0;
    do {
      right = Uniform(-0.97, 0.97);
      up = Uniform(-0.97, 0.97);
    } while (world->picture && !PictureAt(static_cast<int>(TurnOf(world->men[man], Along(world->camera, -1.0, world->men[man].middle))), right, up).solid);
    const Vector place = DrawnPlace(world->men[man], world->camera, right, up);
    const Vector way = Along(place, -1.0, world->camera);
    if (world->picture && std::ranges::any_of(world->men, [&](const Man& other) {
          const auto met = MeetCard(other, world->camera, Unit(way), Length(way) - 1e-6, true);
          return &other != &world->men[man] && met.has_value() && met->solid;
        })) {
      continue;
    }
    world->pixels.push_back({.man = man, .place = KeptPlace(place, world->camera)});
  }
}
Ask OfPixel(size_t index) { return {.card = KNOWN, .pixel = {static_cast<uint32_t>(index % PIXELS_ACROSS), static_cast<uint32_t>(index / PIXELS_ACROSS)}}; }

double OpenShare(Cards* cards, const World& world) {
  std::vector<Ask> asks(world.pixels.size());
  std::vector<Vector> origins(world.pixels.size());
  for (size_t index = 0; index < asks.size(); ++index) {
    asks[index] = OfPixel(index);
    asks[index].kind = BLOCKED;
    asks[index].reach = 1e4f;
    asks[index].direction = Single(AnyWay());
    origins[index] = world.pixels[index].place;
  }
  size_t open = 0;
  for (const Answer& answer : cards->Send(asks, origins)) open += (answer.status == 0) ? 1u : 0u;
  return Percent(open, asks.size());
}

// A way from him at most `steep` up or down, not on the edge between two of his pictures.
Vector WayFrom(const Man& man, double steep = 0.3) {
  while (true) {
    const double angle = Uniform(0.0, 2.0 * std::numbers::pi);
    const Vector way = Unit({std::cos(angle), Uniform(-steep, steep), std::sin(angle)});
    if (FromEdge(man, way) > 0.01) return way;
  }
}

double AgainShare(Cards* cards, const World& world, const std::string& caller) {
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[0];
    const Vector way = WayFrom(man, 0.5);
    const Vector side = Unit({way[2], 0.0, -way[0]});
    const Vector place = Along(Along(man.middle, Uniform(-0.95, 0.95) * WidthFrom(man, way), side), Uniform(-0.95, 0.95) * man.half_height, {0.0, 1.0, 0.0});
    origins[index] = Along(place, Uniform(2.0, 50.0), way);
    asks[index] = {.reach = 100.f, .direction = Single(Along({}, -1.0, way)), .kind = AGAIN, .stored_normal = Single(AnyWay())};
  }
  size_t open = 0;
  for (const Answer& answer : cards->Send(asks, origins, caller)) open += (answer.status == 2) ? 1u : 0u;
  return Percent(open, RAYS);
}

// A way near the ground's level: at most 0.3 up or down.
Vector LevelWay() {
  const double angle = Uniform(0.0, 2.0 * std::numbers::pi);
  return Unit({std::cos(angle), Uniform(-0.3, 0.3), std::sin(angle)});
}

// Points on the cards that a reflection's ray found and kept (KeepsHitNormal), asked from elsewhere: the share seen.
double ReflectedShare(Cards* cards, const World& world) {
  constexpr size_t POINTS = 10000;
  std::vector<Ask> asks(POINTS);
  std::vector<Vector> origins(POINTS);
  for (size_t index = 0; index < POINTS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const Vector found_by = WayFrom(man);  // from the point to where the ray that found it began
    const Vector side = Unit({found_by[2], 0.0, -found_by[0]});
    const Vector point = Along(Along(man.middle, Uniform(-0.95, 0.95) * WidthFrom(man, found_by), side), Uniform(-0.95, 0.95) * man.half_height, {0.0, 1.0, 0.0});
    origins[index] = Along(point, Uniform(3.0, 8.0), found_by);
    asks[index] = {.reach = 20.f, .direction = Single(Along({}, -1.0, found_by)), .kind = REFLECTED, .stored_normal = Single(Along({}, Uniform(3.0, 8.0), LevelWay()))};
  }
  return Percent(std::ranges::count(cards->Send(asks, origins), 2u, &Answer::status), POINTS);
}

// Points kept on the cards from random sides, asked from random places: the share seen.
double KeptShare(Cards* cards, const World& world, const std::string& caller) {
  constexpr size_t POINTS = 10000;
  std::vector<Ask> asks;
  std::vector<Vector> origins;
  while (asks.size() < POINTS) {
    const Man& man = world.men[asks.size() % world.men.size()];
    const Vector found_by = WayFrom(man);  // from the point to where the ray that found it began
    const Vector side = Unit({found_by[2], 0.0, -found_by[0]});
    const Vector point = Along(Along(man.middle, Uniform(-0.95, 0.95) * WidthFrom(man, found_by), side), Uniform(-0.95, 0.95) * man.half_height, {0.0, 1.0, 0.0});
    const Vector from = Along(point, Uniform(3.0, 8.0), LevelWay());
    const Vector way = Along(point, -1.0, from);
    // Nothing else between: the other men stand too far apart (Troop at 20 m).
    asks.push_back({.reach = static_cast<float>(Length(way)), .direction = Single(Unit(way)), .kind = TOWARD, .stored_normal = Single(Unit({found_by[0], 0.0, found_by[2]}))});
    origins.push_back(from);
  }
  size_t seen = 0;
  for (const Answer& answer : cards->Send(asks, origins, caller)) seen += (answer.status == 0) ? 1u : 0u;
  return Percent(seen, POINTS);
}

struct Named {
  double right = 0.0;
  double same = 0.0;  // the rays answer as with the true name
};
Named NamedShare(Cards* cards, const World& world) {
  std::vector<Ask> known(world.pixels.size());
  std::vector<Vector> origins(world.pixels.size());
  for (size_t index = 0; index < known.size(); ++index) {
    known[index] = OfPixel(index);
    known[index].kind = BLOCKED;
    known[index].reach = 1e4f;
    known[index].direction = Single(AnyWay());
    origins[index] = world.pixels[index].place;
  }
  std::vector<Ask> told = known;
  for (size_t index = 0; index < told.size(); ++index) told[index].card = (world.pixels[index].man == NO_CARD) ? NO_CARD : NameOf(world.pixels[index].man);
  const std::vector<Answer> by_pixel = cards->Send(known, origins);
  const std::vector<Answer> by_name = cards->Send(told, origins);
  Named named;
  size_t right = 0;
  size_t same = 0;
  for (size_t index = 0; index < known.size(); ++index) {
    right += (by_pixel[index].name == told[index].card) ? 1u : 0u;
    same += (by_pixel[index].status == by_name[index].status) ? 1u : 0u;
  }
  return {.right = Percent(right, known.size()), .same = Percent(same, known.size())};
}

World OneMan(double distance = 540.0) {
  World world;
  world.camera = {100.0, 40.0, -300.0};
  world.men = {{.middle = {100.0, 0.95, -300.0 + distance}, .facing = std::numbers::pi}};  // he looks to the camera
  return world;
}

const Fault NAMED_BY_PICTURE_WORD = {"rt_scene.hlsli", "return position_pool.Load(CORNER_PLACES_OFFSET + record_index * 8u) + 6u * number;", "return records[record_index].x + 6u * number;"};

void TestOwn(Cards* cards) {
  World world = OneMan();
  AddPixels(&world, RAYS, 1);
  cards->Build(world);
  const double open = OpenShare(cards, world);
  Bar(open >= 99.9, std::format("T2  {}: {:.3f} % of his own pixels' rays reach the open", cards->Form(), open));
  cards->fault_define = "MUTANT_SOLDIER_UNKNOWN";
  const double unknown = OpenShare(cards, world);
  cards->fault_define.clear();
  Bar(unknown < 90.0, std::format("T2  PLANTED his own card not known is found: {:.1f} %", unknown));
  for (const std::string caller : {"", "ASK_REFERENCE"}) {
    const double again = AgainShare(cards, world, caller);
    Bar(again >= 99.9, std::format("T3  {}{}: {:.3f} % of the rays that leave a hit on him reach the open", cards->Form(), caller.empty() ? "" : ", the reference's", again));
  }
  cards->fault = Fault{"probe.hlsl", "        start_card = hit.card;\n", ""};
  const double lost = AgainShare(cards, world, "");
  cards->fault.reset();
  Bar(lost < 99.0, std::format("T3  PLANTED the hit's card not kept is found: {:.1f} %", lost));
}

// At Sun Only and at Every Ray: his pixels' rays to the sun past his own card of the sun's.
void TestSunOwn(Cards* cards) {
  cards->sun_cards = true;
  for (const bool every_ray : {false, true}) {
    cards->cards_met = every_ray;
    for (const bool against : {false, true}) {
      World world = OneMan();
      const Vector way = Along(world.men[0].middle, -1.0, world.camera);
      world.toward_sun = Unit(against ? Vector{way[0] + 200.0, 250.0, way[2]} : Vector{-way[0] + 200.0, 250.0, -way[2]});
      const Vector sun = Unit(world.toward_sun);
      AddPixels(&world, RAYS, 1);
      const auto shaded = [&](uint32_t card) {
        std::vector<Ask> asks(world.pixels.size());
        std::vector<Vector> origins(asks.size());
        for (size_t index = 0; index < asks.size(); ++index) {
          asks[index] = OfPixel(index);
          asks[index].kind = SUN;
          asks[index].reach = 1e4f;
          asks[index].direction = Single(sun);
          asks[index].card = card;
          origins[index] = world.pixels[index].place;
        }
        const std::vector<Answer> answers = cards->Send(asks, origins);
        return Percent(std::ranges::count(answers, 1u, &Answer::status), answers.size()) + (std::ranges::count(answers, 3u, &Answer::status) * 1000.0);
      };
      const std::string where = std::format("{}, {}, the sun {}", cards->Form(), every_ray ? "Every Ray" : "Sun Only", against ? "against the camera" : "behind it");
      cards->Build(world);
      const double own = shaded(KNOWN);
      Bar(own <= 0.1, std::format("T2s {}: {:.3f} % of his own pixels in the shade of his own card", where, own));
      cards->fault_define = "MUTANT_SUN_CARD_OWN";
      const double planted = shaded(KNOWN);
      cards->fault_define.clear();
      Bar(planted > 1.0, std::format("T2s PLANTED his own card asked is found: {:.1f} %", planted));
      cards->fault = NAMED_BY_PICTURE_WORD;
      const double misnamed = shaded(KNOWN);
      cards->fault.reset();
      Bar(misnamed > 1.0, std::format("T2s PLANTED a card named by its picture words' place is found: {:.1f} %", misnamed));
      world.men.push_back({.middle = Along(world.men[0].middle, 3.0, sun)});
      cards->Build(world);
      const double other = shaded(KNOWN);
      const double told = shaded(NameOf(0));
      Bar(other > 1.0 && std::abs(other - told) <= 0.1, std::format("T2s {}: a man 3 m nearer to the sun shades {:.2f} % of him, with the true name {:.2f} %", where, other, told));
    }
  }
  cards->cards_met = true;
  World world = Troop(100, 20.0, 300.0);
  world.picture = true;
  for (Man& man : world.men) {
    while (FromEdge(man, world.toward_sun) < 0.01) man.facing += 0.05;
  }
  cards->Build(world);
  const double same = SunOfBoxShare(cards, world);
  Bar(same >= 99.99, std::format("T2b {}: the sun asked of the boxes says what its own cards say, {:.3f} %", cards->Form(), same));
  for (const auto& [name, fault] : {std::pair{"the sun's cards read as any triangle", Fault{"rt_scene.hlsli", "  if (((record.z >> 16) & RECORD_STANDING_CARDS) != RECORD_STANDING_CARDS) return AlphaPasses(", "  if (true) return AlphaPasses("}},
                                    std::pair{"the picture by where the ray begins, not by its way", Fault{"rt_scene.hlsli", "  if (all(side == 0.f)) return false;\n", "  if (all(side == 0.f)) return false;\n  picture = uint(RtSpritePicture(0.f, origin.xz));\n"}}}) {
    cards->fault = fault;
    const double planted = SunOfBoxShare(cards, world);
    cards->fault.reset();
    Bar(planted < 99.0, std::format("T2b PLANTED {} is found: {:.1f} %", name, planted));
  }
  cards->sun_cards = false;
}

void TestKept(Cards* cards) {
  World world = Troop(64, 20.0, 200.0);
  world.picture = false;
  cards->Build(world);
  for (const std::string caller : {"", "ASK_GI", "ASK_PT"}) {
    const double seen = KeptShare(cards, world, caller);
    Bar(seen == 100.0, std::format("T4  {}, {}: {:.2f} % of the points kept on a man are seen", cards->Form(), caller.empty() ? "the own reuse" : caller, seen));
    cards->fault_define = "MUTANT_CARD_END_RULE_OFF";
    const double blind = KeptShare(cards, world, caller);
    cards->fault_define.clear();
    Bar(blind < 90.0, std::format("T4  PLANTED the end's rule off is found: {:.1f} %", blind));
  }
  const double reflected = ReflectedShare(cards, world);
  Bar(reflected == 100.0, std::format("T4  {}, a reflection's: {:.2f} % of the points kept on a man are seen", cards->Form(), reflected));
  cards->fault = Fault{"rt_scene.hlsli", "return bounce || start_card != NO_CARD;", "return bounce;"};
  const double nameless = ReflectedShare(cards, world);
  cards->fault.reset();
  Bar(nameless < 90.0, std::format("T4  PLANTED a reflection's point without his normal is found: {:.1f} %", nameless));
  // A closed box of walls round each man, 1 m off him, every start outside it: no point is seen through it.
  for (const Man& man : world.men) {
    for (const double side : {-1.0, 1.0}) {
      for (const auto& triangle : Quad(Along(man.middle, 1.0, {side, -5.0, -1.0}), {0.0, 10.0, 0.0}, {0.0, 0.0, 2.0})) world.walls.push_back(triangle);
      for (const auto& triangle : Quad(Along(man.middle, 1.0, {-1.0, -5.0, side}), {0.0, 10.0, 0.0}, {2.0, 0.0, 0.0})) world.walls.push_back(triangle);
    }
  }
  cards->Build(world);
  for (const std::string caller : {"", "ASK_GI", "ASK_PT"}) {
    const double seen = KeptShare(cards, world, caller);
    Bar(seen == 0.0, std::format("T4  {}, {}: walls round him, {:.2f} % seen", cards->Form(), caller.empty() ? "the own reuse" : caller, seen));
  }
}

void TestNames(Cards* cards) {
  for (const double distance : {90.0, 540.0, 1700.0}) {
    for (const bool behind : {true, false}) {
      World world = OneMan(distance);
      const Vector way = Unit(Along(world.men[0].middle, -1.0, world.camera));
      const Vector away = Unit({way[0], 0.0, way[2]});
      Man second = world.men[0];
      second.middle = behind ? Along(second.middle, 1.0, away) : Along(second.middle, 0.42, {away[2], 0.0, -away[0]});
      world.men.push_back(second);
      if (behind) {
        // The man behind, where the one before him does not hide him: all of him counts as drawn here.
        AddPixels(&world, RAYS, 2);
      } else {
        // Side by side they overlap: a pixel shows either; the name of the one it was taken from.
        AddPixels(&world, RAYS, 2);
        std::erase_if(world.pixels, [&](const World::Pixel& pixel) {
          const Man& other = world.men[1 - pixel.man];
          return std::abs(Dot(Along(pixel.place, -1.0, other.middle), DrawnSide(other, world.camera))) < other.half_width;
        });
      }
      cards->Build(world);
      const Named named = NamedShare(cards, world);
      Bar(named.right >= 99.0, std::format("T5  {}, {:.0f} m, two men {}: {:.2f} % named right, {:.2f} % of the rays as with the true name", cards->Form(), distance, behind ? "1 m behind" : "0.42 m beside",
                                           named.right, named.same));
      if (behind && distance == 540.0) {
        cards->fault = NAMED_BY_PICTURE_WORD;
        const double misnamed = NamedShare(cards, world).right;
        cards->fault.reset();
        Bar(misnamed < 90.0, std::format("T5  PLANTED a card named by its picture words' place is found: {:.1f} %", misnamed));
      }
      if (behind) {
        // From the man before him toward the one behind: he blocks.
        std::vector<Ask> asks(world.pixels.size() / 2);
        std::vector<Vector> origins(asks.size());
        for (size_t index = 0; index < asks.size(); ++index) {
          const World::Pixel& pixel = world.pixels[index * 2];
          asks[index] = OfPixel(index * 2);
          asks[index].kind = BLOCKED;
          asks[index].reach = 100.f;
          asks[index].direction = Single(Unit(Along(Along(second.middle, Uniform(-0.3, 0.3), {away[2], 0.0, -away[0]}), -1.0, pixel.place)));
          origins[index] = pixel.place;
        }
        size_t blocked = 0;
        for (const Answer& answer : cards->Send(asks, origins)) blocked += (answer.status == 1) ? 1u : 0u;
        Bar(blocked == asks.size(), std::format("T5  {}, {:.0f} m: the man 1 m behind blocks {:.2f} %", cards->Form(), distance, Percent(blocked, asks.size())));
        cards->fault = Fault{"rt_scene.hlsli", "  OCCLUDED_REACHING(query, ray, instances)\n  return query.CommittedStatus() != COMMITTED_NOTHING;",
                             "  OCCLUDED_REACHING(query, ray, instances)\n  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;"};
        size_t lost = 0;
        for (const Answer& answer : cards->Send(asks, origins)) lost += (answer.status != 1) ? 1u : 0u;
        cards->fault.reset();
        Bar(lost == asks.size(), std::format("T5  PLANTED a shadow ray that counts triangles alone is found: {} of {} free", lost, asks.size()));
      }
    }
    for (const double before : {0.2, -0.2}) {
      World world = OneMan(distance);
      const Vector way = Along(world.men[0].middle, -1.0, world.camera);
      const Vector toward = Unit({-way[0], 0.0, -way[2]});
      for (size_t index = 0; index < 1024; ++index) {
        world.pixels.push_back({.place = KeptPlace(Along(Along(world.men[0].middle, before, toward), Uniform(-0.94, 0.0), {0.0, 1.0, 0.0}), world.camera)});
      }
      cards->Build(world);
      const auto ground = [&] { return NamedShare(cards, world).right; };
      const double none = ground();
      Bar(none == 100.0, std::format("T5  {}, {:.0f} m, the ground {:.1f} m {} him: {:.2f} % named nobody", cards->Form(), distance, 0.2, before > 0.0 ? "before" : "behind", none));
      if (distance == 1700.0 && before > 0.0) {
        cards->fault = Fault{"rt_scene.hlsli", "  if (texel == TEXEL_FLAT_SOLDIER) face.soldier", "  face.soldier"};
        const double all = ground();
        cards->fault.reset();
        Bar(all < 99.0, std::format("T5  PLANTED the mark not asked is found: {:.1f} %", all));
      }
    }
    for (const auto& [name, back, beside] : {std::tuple{"0.1 m behind", 0.1, 0.0}, std::tuple{"0.3 m behind", 0.3, 0.0}, std::tuple{"0.3 m beside, 0.2 m behind", 0.2, 0.3}}) {
      World world = OneMan(distance);
      world.picture = true;
      const Vector way = Along(world.men[0].middle, -1.0, world.camera);
      const Vector away = Unit({way[0], 0.0, way[2]});
      Man second = world.men[0];
      second.middle = Along(Along(second.middle, back, away), beside, {away[2], 0.0, -away[0]});
      world.men.push_back(second);
      AddPixels(&world, RAYS, 2);
      cards->Build(world);
      const Named named = NamedShare(cards, world);
      Bar(named.same >= 99.0, std::format("T5b {}, {:.0f} m, {}: {:.2f} % of the rays as with the true name ({:.2f} % named right)", cards->Form(), distance, name, named.same, named.right));
    }
  }
}

// Reuse between two men who stand together: the share of the other's points that a pixel sees as with its own man's true name.
void TestBeside(Cards* cards) {
  for (const auto& [name, back, beside] : {std::tuple{"0.42 m beside", 0.0, 0.42}, std::tuple{"0.3 m beside, 0.2 m behind", 0.2, 0.3}}) {
    World world = OneMan();
    world.picture = true;
    const Vector way = Along(world.men[0].middle, -1.0, world.camera);
    const Vector away = Unit({way[0], 0.0, way[2]});
    Man second = world.men[0];
    second.middle = Along(Along(second.middle, back, away), beside, {away[2], 0.0, -away[0]});
    world.men.push_back(second);
    AddPixels(&world, RAYS, 2);
    cards->Build(world);
    std::array<std::vector<Vector>, 2> places;
    for (const World::Pixel& pixel : world.pixels) places[pixel.man].push_back(pixel.place);
    std::vector<Ask> known(world.pixels.size());
    std::vector<Vector> origins(known.size());
    for (size_t index = 0; index < known.size(); ++index) {
      const World::Pixel& pixel = world.pixels[index];
      const uint32_t other = 1 - pixel.man;
      const Vector found_by = LevelWay();  // from the point to the other man's pixel, whose ray found it
      const Vector point = Along(places[other][index % places[other].size()], -Uniform(3.0, 8.0), found_by);
      const Vector to_point = Along(point, -1.0, pixel.place);
      known[index] = OfPixel(index);
      known[index].kind = TOWARD;
      known[index].reach = static_cast<float>(Length(to_point));
      known[index].direction = Single(Unit(to_point));
      known[index].stored_normal = Single(found_by);
      known[index].pass_card = NameOf(other);
      origins[index] = pixel.place;
    }
    std::vector<Ask> told = known;
    for (size_t index = 0; index < told.size(); ++index) told[index].card = NameOf(world.pixels[index].man);
    for (const auto& [caller, passed_over] : {std::pair{std::string(), Fault{"rt_camera.hlsli", "  start_card = face.soldier - 1u;\n  EndOn(hit, hit_normal);", "  EndOn(hit, hit_normal);"}},
                                              std::pair{std::string("ASK_GI"), Fault{"rt_gi_bridge.hlsli", "  start_card = surface.face.soldier - 1u;\n  const float3 to_sample = GiToSample(surface, sample_position);",
                                                                                     "  const float3 to_sample = GiToSample(surface, sample_position);"}},
                                              std::pair{std::string("ASK_PT"), Fault{"rt_rtxdi_pt_bridge.hlsli", "  start_card = surface.face.soldier - 1u;\n  const float3 start = PtVertexStart(surface, position);", "  const float3 start = PtVertexStart(surface, position);"}}}) {
      const std::vector<Answer> truth = cards->Send(told, origins, caller);
      const auto same_as_truth = [&] {
        const std::vector<Answer> answers = cards->Send(known, origins, caller);
        size_t same = 0;
        for (size_t index = 0; index < answers.size(); ++index) same += (answers[index].status == truth[index].status) ? 1u : 0u;
        return Percent(same, answers.size());
      };
      const double seen = Percent(std::ranges::count(truth, 0u, &Answer::status), truth.size());
      const double same = same_as_truth();
      const std::string where = std::format("{}, {}, two men {}", cards->Form(), caller.empty() ? "the own reuse" : caller, name);
      Bar(same >= 99.0 && seen > 50.0, std::format("T12 {}: {:.2f} % of the other's points as with the true name, which sees {:.1f} % of them", where, same, seen));
      cards->fault = passed_over;
      const double planted = same_as_truth();
      cards->fault.reset();
      Bar(planted < 90.0, std::format("T12 PLANTED the pass's card in place of the surface's is found: {:.1f} %", planted));
    }
  }
}

// Points kept on a man's near rim, asked from past the man beside him in one rank, who stands so close that the point lies within his box's width but
// not on his card: he blocks as his two triangles do.
void TestBesidePoint(Cards* cards) {
  World world = OneMan();
  const Vector ahead = {0.0, 0.0, -1.0};  // both look there, and the rays that found the points came from there
  const Vector along = {1.0, 0.0, 0.0};
  Man second = world.men[0];
  second.middle = Along(second.middle, 0.72, along);
  world.men.push_back(second);
  cards->Build(world);
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  std::vector<uint32_t> wanted(RAYS);
  size_t blocked = 0;
  for (size_t index = 0; index < RAYS; ++index) {
    const Vector point = Along(Along(second.middle, Uniform(-0.345, -0.28), along), Uniform(-0.5, 0.5), {0.0, 1.0, 0.0});
    double edge = 0.0;
    do {
      const double angle = Uniform(-1.2, 1.2);
      const Vector way = Unit({-std::cos(angle), Uniform(-0.1, 0.1), std::sin(angle)});  // from the point past the first man
      const double length = Uniform(3.0, 8.0);
      origins[index] = Along(point, length, way);
      asks[index] = {.reach = static_cast<float>(length), .direction = Single(Along({}, -1.0, way)), .kind = TOWARD, .stored_normal = Single(ahead)};
      const auto met = MeetCard(world.men[0], origins[index], Along({}, -1.0, way), length, false);
      wanted[index] = met ? 1u : 0u;
      edge = met ? met->edge : ((FromEdge(world.men[0], way) < EDGE_BETWEEN) ? 0.0 : 1.0);
    } while (edge <= 1e-3);
    blocked += wanted[index];
  }
  const auto as_wanted = [&](const std::string& caller) {
    const std::vector<Answer> answers = cards->Send(asks, origins, caller);
    size_t same = 0;
    for (size_t index = 0; index < RAYS; ++index) same += (answers[index].status == wanted[index]) ? 1u : 0u;
    return Percent(same, RAYS);
  };
  for (const std::string caller : {"", "ASK_GI", "ASK_PT"}) {
    const double same = as_wanted(caller);
    Bar(same >= 99.0 && blocked > RAYS / 2, std::format("T12 {}, {}: a man beside the kept point blocks as his card does, {:.2f} % ({:.1f} % blocked)", cards->Form(),
                                                         caller.empty() ? "the own reuse" : caller, same, Percent(blocked, RAYS)));
    cards->fault = Fault{"rt_scene.hlsli", "abs(dot(place.xz, side)) < dot(side, side)", "abs(dot(place.xz, normalize(side))) < 1.f"};
    const double planted = as_wanted(caller);
    cards->fault.reset();
    Bar(planted < 90.0, std::format("T12 PLANTED the box's width for the card's is found: {:.1f} %", planted));
  }
}

void TestLines(Cards* cards) {
  // T6: a long file of men seen past their shoulders: a level ray at 0.55 m beside their middles crosses each box (0.65 m to each side), no card.
  World file;
  file.camera = {0.0, 5.0, -100.0};
  for (int index = 0; index < 200; ++index) file.men.push_back({.middle = {0.0, 1.0, static_cast<double>(index)}, .half_width = 0.5, .facing = std::numbers::pi});
  cards->Build(file);
  std::vector<Ask> asks(4096);
  std::vector<Vector> origins(asks.size());
  for (size_t index = 0; index < asks.size(); ++index) {
    asks[index] = {.reach = 400.f, .direction = {0.f, 0.f, 1.f}, .kind = BLOCKED};
    origins[index] = {Uniform(0.52, 0.6), Uniform(0.3, 1.7), -10.0};
  }
  size_t open = 0;
  for (const Answer& answer : cards->Send(asks, origins)) open += (answer.status == 0) ? 1u : 0u;
  Bar(open == asks.size(), std::format("T6  {}: past 200 men through their boxes, {} of {} rays open", cards->Form(), open, asks.size()));

  // T7: one man, a wall 0.15 m before him (toward -z, inside his box), a capture without numbers and one without height beside him.
  World world = OneMan(300.0);
  world.men.push_back({.middle = Along(world.men[0].middle, 10.0, {1.0, 0.0, 0.0})});
  world.men.push_back({.middle = Along(world.men[0].middle, 20.0, {1.0, 0.0, 0.0})});
  world.no_numbers = 1;
  world.no_height = 2;
  world.walls = Quad(Along(world.men[0].middle, 1.0, {-5.0, -5.0, -0.15}), {0.0, 10.0, 0.0}, {10.0, 0.0, 0.0});
  cards->Build(world);
  Bar(cards->descs[0][14] != 0 && cards->descs[1][14] == 0 && cards->descs[1][15] == 0 && cards->descs[1][12] == 1 && cards->descs[2][14] == 0 && cards->descs[2][15] == 0 && cards->descs[2][12] == 2,
      std::format("T7  {}: a box for the man, none without numbers (reason {}) and none without height (reason {})", cards->Form(), cards->descs[1][12], cards->descs[2][12]));
  asks.assign(4096, {});
  std::vector<uint32_t> wanted(asks.size());
  const Vector middle = world.men[0].middle;
  for (size_t index = 0; index < asks.size(); ++index) {
    const double beside = Uniform(-0.3, 0.3);
    Ask& ask = asks[index];
    ask.kind = NEAREST;
    ask.reach = 50.f;
    switch (index % 7) {
      case 0:  // straight down and up on him
        origins[index] = Along(middle, 1.0, {beside, (index % 14 == 0) ? 5.0 : -5.0, 0.1});
        ask.direction = {0.f, (index % 14 == 0) ? -1.f : 1.f, 0.f};
        break;
      case 1:  // from behind the wall: the wall, not him
        origins[index] = Along(middle, 1.0, {beside, 0.0, -5.0});
        ask.direction = {0.f, 0.f, 1.f};
        wanted[index] = 1;
        break;
      case 2:  // from his other side: him, not the wall
        origins[index] = Along(middle, 1.0, {beside, 0.0, 5.0});
        ask.direction = {0.f, 0.f, -1.f};
        wanted[index] = 2;
        break;
      case 3:  // from inside the box, before the card and away from it: nothing but the open
        origins[index] = Along(middle, 1.0, {beside * 0.5, 0.0, 0.2});
        ask.direction = {0.f, 0.f, 1.f};
        break;
      case 4:  // where the one without numbers and the one without height stand
      case 5:
        origins[index] = Along(middle, 1.0, {((index % 7 == 4) ? 10.0 : 20.0) + beside, 0.0, 5.0});
        ask.direction = {0.f, 0.f, -1.f};
        break;
      case 6:  // a reach that ends in his box, 0.1 m before the card
        origins[index] = Along(middle, 1.0, {beside, 0.0, 5.0});
        ask.direction = {0.f, 0.f, -1.f};
        ask.reach = 4.9f;
        break;
    }
  }
  const auto wrong = [&] {
    size_t bad = 0;
    const std::vector<Answer> answers = cards->Send(asks, origins);
    for (size_t index = 0; index < asks.size(); ++index) {
      const Answer& answer = answers[index];
      const uint32_t what = (answer.status == 0) ? 0 : (answer.card == NO_CARD ? 1 : 2);
      const bool number = std::isfinite(answer.t) && std::isfinite(answer.place[0]) && std::isfinite(answer.normal[0]);
      bad += (what != wanted[index] || !number) ? 1u : 0u;
    }
    return bad;
  };
  const size_t bad = wrong();
  Bar(bad == 0, std::format("T7  {}: straight up and down, a wall before him, from inside, no numbers, no height: {} of {} wrong", cards->Form(), bad, asks.size()));
  cards->fault = Fault{"rt_scene.hlsli", "(query).RayTMin(), (query).CommittedRayT(), card_at, card_t, card_picture)", "(query).RayTMin(), 1e30f, card_at, card_t, card_picture)"};
  const size_t through = wrong();
  cards->fault.reset();
  Bar(through != 0, std::format("T7  PLANTED the nearest hit so far not asked is found: {} wrong", through));
}

void TestEye(Cards* cards) {
  World world = Troop(400, 1.5, 300.0);
  world.picture = true;
  std::vector<Ask> asks(RAYS);
  std::vector<Vector> origins(RAYS);
  for (size_t index = 0; index < RAYS; ++index) {
    const Man& man = world.men[index % world.men.size()];
    const Vector way = Unit({Uniform(-1.0, 1.0), Uniform(-0.3, 0.3), Uniform(-1.0, 1.0)});
    origins[index] = Along(Along(man.middle, Uniform(-0.5, 0.5), {0.0, 1.0, 0.0}), Uniform(2.0, 30.0), way);
    asks[index] = {.reach = 100.f, .direction = Single(Along({}, -1.0, way)), .kind = NEAREST};
  }
  const auto apart = [&] {
    std::array<std::vector<Answer>, 2> answers;
    for (const bool from_eye : {true, false}) {
      world.from_eye = from_eye;
      cards->Build(world);
      answers[from_eye ? 0 : 1] = cards->Send(asks, origins);
    }
    size_t count = 0;
    for (size_t index = 0; index < RAYS; ++index) {
      const Answer& a = answers[0][index];
      const Answer& b = answers[1][index];
      count += (a.status != b.status || a.card != b.card || std::abs(a.t - b.t) > 2e-3f) ? 1u : 0u;
    }
    return count;
  };
  const size_t count = apart();
  Bar(count * 1000 <= RAYS, std::format("T9  {}: from the eye and from the map's zero, {} of {} answers apart (float32 at a rim: at most 1 of 1,000)", cards->Form(), count, RAYS));
  cards->fault_define = "MUTANT_CARDS_EYE_TWICE";
  const size_t twice = apart();
  cards->fault_define.clear();
  Bar(twice > RAYS / 10, std::format("T9  PLANTED the eye taken off twice is found: {} apart", twice));
}

void TestLying(Cards* cards) {
  World world = OneMan();
  world.men.push_back({.middle = Along(world.men[0].middle, 5.0, {1.0, 0.0, 0.0}), .lies = true});
  cards->Build(world);
  Bar(cards->descs[0][14] != 0 && cards->descs[1][14] == 0 && cards->descs[1][15] == 0 && cards->descs[1][12] == 3,
      std::format("T10 {}: no box for the man on the ground (reason {})", cards->Form(), cards->descs[1][12]));
  cards->fault_define = "CONTROL_CARDS_FALLEN_TOO";
  cards->Build(world);
  cards->fault_define.clear();
  Bar(cards->descs[1][14] != 0, "T10 PLANTED his bit not asked is found");
  World wide = Troop(64, 8.0, 300.0);
  for (Man& man : wide.men) std::tie(man.half_width, man.deeper) = std::pair{2.22, 0.165};
  TestShape(cards, wide, "elephants");
  cards->fault = Fault{"rt_cards.hlsl", "const float deeper = f16tof32(card_word);", "const float deeper = 0.f;"};
  cards->Build(wide);
  const Judged planted = Compare(cards, wide, RAYS);
  cards->fault.reset();
  Bar(!Good(planted), std::format("T10 PLANTED a box that does not know how deep he is is found: {} + {} rays", planted.apart, planted.off));
}

void TestSides(Cards* cards, const World& given, const std::string& name) {
  World world = given;
  const Vector way = Along(world.men[0].middle, -1.0, world.camera);
  // The sun behind the camera, on its other side, and as given.
  for (const auto& [sun, where] : {std::pair{Vector{-way[0], 200.0, -way[2]}, "behind the camera"}, std::pair{Vector{way[0], 200.0, way[2]}, "against it"}, std::pair{given.toward_sun, "as it stood"}}) {
    world.toward_sun = Unit(sun);
    cards->Build(world);
    const double same = MirrorShare(cards, world, -10.0, 4);
    Bar(same >= 99.9, std::format("T1c {}, {}, the sun {}: mirrored in water {:.3f} % meet him where he is drawn", name, cards->Form(), where, same));
  }
}

void TestPictures(Cards* cards) {
  World middles = Troop(96, 20.0, 300.0, true);
  middles.picture = true;
  World any = Troop(100, 20.0, 300.0);
  any.picture = true;
  cards->Build(any);
  const double sides = SidesShare(cards, any);
  Bar(sides >= 99.9, std::format("T1b {}: from 16 sides round him each its own picture, at least {:.3f} % of a side's rays", cards->Form(), sides));
  std::printf("       T1b %s, told: %.2f %% of the lines answer the same there and back\n", cards->Form(), ThereAndBack(cards, any));
  cards->Build(middles);
  const double behind = BehindShare(cards, middles);
  Bar(behind >= 99.9, std::format("T1c {}: a mirror behind him shows the picture opposite the drawn one, {:.3f} %", cards->Form(), behind));
  struct Planted {
    const char* name;
    std::optional<Fault> fault;
    bool sides = false;   // T1b has to see it too
    bool behind = false;  // and the mirror behind him
  };
  for (const auto& [name, fault, by_sides, by_mirror] : {
           Planted{.name = "the sun's picture for every ray", .fault = Fault{"rt_scene.hlsli", "picture = uint(RtSpritePicture(0.f, from));", "picture = (turn >> 26) & 7u;"}, .sides = true, .behind = true},
           Planted{.name = "the drawn picture for every ray (RTX Remix's form)", .sides = true, .behind = true},
           Planted{.name = "the sun's number not taken off the place in the atlas", .fault = Fault{"rt_scene.hlsli", "(float((turn >> 26) & 7u) - float(picture))", "(0.f - float(picture))"}, .sides = true},
           Planted{.name = "the step over the atlas' edge left out", .fault = Fault{"rt_scene.hlsli", "  low_left += float2(row, -row * cell.y);\n", ""}, .sides = true},
           Planted{.name = "the box turned the other way from the sun", .fault = Fault{"rt_cards.hlsl", "float2(toward_sun.x * cos(angle) - toward_sun.y * sin(angle), toward_sun.y * cos(angle) + toward_sun.x * sin(angle))",
                                                                                       "float2(toward_sun.x * cos(angle) + toward_sun.y * sin(angle), toward_sun.y * cos(angle) - toward_sun.x * sin(angle))"}, .sides = true},
           Planted{.name = "a box as large as the narrow picture", .fault = Fault{"rt_capture_imposter_picture.hlsli", "return max(1.30656296f, 1.f + abs(deeper));", "return 1.f;"}, .sides = true},
           Planted{.name = "every soldier turned round", .fault = Fault{"rt_scene.hlsli", "return float2(-from.y, from.x) * (sense", "return float2(from.y, -from.x) * (sense"}, .sides = true, .behind = true},
           Planted{.name = "his box passed over by the one ray loop", .fault = Fault{"rt_scene.hlsli", "  SCENE_QUERY(query_flags) query;", "  SCENE_QUERY((query_flags) | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;"}, .sides = true, .behind = true},
       }) {
    cards->fault = fault;
    if (!fault) cards->fault_define = "CONTROL_CARDS_DRAWN_PICTURE";
    cards->Build(any);
    const Judged shape = Compare(cards, any, RAYS);
    const double planted_sides = SidesShare(cards, any);
    cards->Build(middles);
    const double planted_behind = BehindShare(cards, middles);
    cards->fault.reset();
    cards->fault_define.clear();
    Bar(!Good(shape) && (!by_sides || planted_sides < 99.0) && (!by_mirror || planted_behind < 99.0),
        std::format("T1  PLANTED {} is found: {} + {} rays; T1b {:.1f} %, the mirror behind {:.1f} %", name, shape.apart, shape.off, planted_sides, planted_behind));
  }
  // The sun against the camera: his card for the sun is the drawn one turned round.
  const Vector way = Along(middles.men[0].middle, -1.0, middles.camera);
  middles.picture = false;
  middles.toward_sun = Unit({way[0], 200.0, way[2]});
  cards->fault = Fault{"rt_scene.hlsli", "return float2(-from.y, from.x) * (sense", "return float2(from.y, -from.x) * (sense"};
  cards->Build(middles);
  const double turned = MirrorShare(cards, middles, -10.0);
  cards->fault.reset();
  Bar(turned < 50.0, std::format("T1c PLANTED every soldier turned round is found in the water: {:.1f} %", turned));
}

// take.py's file: the count, the camera, the way to the sun, then a man's middle, half sizes, where he looks, how much deeper than wide (as doubles).
std::optional<World> ReadTake(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  if (bytes.size() < 56) return std::nullopt;
  std::vector<double> numbers(bytes.size() / 8);
  std::memcpy(numbers.data(), bytes.data(), numbers.size() * 8);
  World world;
  world.camera = {numbers[1], numbers[2], numbers[3]};
  world.toward_sun = {numbers[4], numbers[5], numbers[6]};
  for (size_t at = 7; at + 7 <= numbers.size(); at += 7) {
    world.men.push_back({.middle = {numbers[at], numbers[at + 1], numbers[at + 2]}, .half_width = numbers[at + 3], .half_height = numbers[at + 4], .facing = numbers[at + 5],
                         .deeper = numbers[at + 6], .kind = static_cast<uint32_t>(world.men.size() % 2)});
  }
  if (world.men.size() != static_cast<size_t>(numbers[0])) return std::nullopt;
  return world;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) Stop("rt_cards.exe <repository> <dxc's folder> <RTXDI's Include> [take.bin ...]");
  tw_rt_pt::Gpu gpu;
  if (!gpu.Create(argv[2])) Stop("the graphics card and DXC");
  for (const bool micromaps : {false, true}) {
    if (micromaps && !gpu.HasMicromaps()) {
      Bar(false, "the build with micromaps can not run here (DXR 1.2 and the Agility SDK's runtime)");
      continue;
    }
    Cards cards(&gpu, argv[1], argv[3], micromaps);
    const World troop = Troop(900, 2.0, 400.0);
    TestShape(&cards, troop, "made men");
    World close = Troop(400, 0.5, 400.0);
    close.picture = true;
    TestShape(&cards, close, "men in a crowd, their pictures");
    generator.seed(35);  // the same men in both builds, some before others (about 560 of 100,000 rays)
    TestSides(&cards, Troop(100, 20.0, 300.0, true), "made men");
    TestPictures(&cards);
    TestOwn(&cards);
    TestSunOwn(&cards);
    TestKept(&cards);
    TestNames(&cards);
    TestBeside(&cards);
    TestBesidePoint(&cards);
    TestLines(&cards);
    TestEye(&cards);
    TestLying(&cards);
    for (int take = 4; take < argc; ++take) {
      const std::optional<World> world = ReadTake(argv[take]);
      if (!world) Stop(std::format("no take in {}", argv[take]));
      const std::string name = std::string(argv[take]).substr(std::string(argv[take]).find_last_of("\\/") + 1);
      TestShape(&cards, *world, name);
      World marked = *world;
      marked.picture = true;
      AddPixels(&marked, RAYS, marked.men.size());
      cards.Build(marked);
      const Named named = NamedShare(&cards, marked);
      Bar(named.same >= 99.0, std::format("T5b {}, {}: {:.2f} % of the rays as with the true name ({:.2f} % named right)", name, cards.Form(), named.same, named.right));
    }
  }
  gpu.PrintMessages();
  std::printf("RT CARDS: %s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
