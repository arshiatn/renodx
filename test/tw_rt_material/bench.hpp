#pragma once

// The game's G-buffer writers against a decode of the same words (decode_tests.cpp; tw_placed_materials reads them at a ray's hit): the cases,
// the draws of the game's own shaders and the comparison.

#include "../tw_device.hpp"
#include "../tw_hit_materials/truth.hpp"
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include "../../src/games/twattila/rt_material_form_table.hpp"

namespace decode_bench {

using Microsoft::WRL::ComPtr;
namespace material = twattila::rt_material;
using Vector = std::array<double, 3>;
using Words = std::array<uint32_t, 4>;
using Floats = std::array<float, 4>;


constexpr float COLOUR_BAR = 2.f / 255.f;
constexpr float NORMAL_BAR = 1.f;  // degrees
constexpr double MOVE = 1e-6;
constexpr size_t MOVED = 8;  // pictures: all inputs to one side, then each to its own, three times; there and back
constexpr double LEFT_OUT = 0.005;
constexpr size_t MAPS = MATERIAL_MAPS;
constexpr size_t SLICES = 16;
// The emblem sail's multisampled builds write a literal white (truth_tests.cpp's WHITE): their cut alone is compared.
constexpr std::array<uint32_t, 2> WHITE = {0x8575BBE1, 0xF7E3D5C9};
// It writes nothing.
constexpr std::array<uint32_t, 1> NO_MATERIAL = {0x3FE6A9E7};

struct Run {
  bool rain = false;
  bool other_weather = false;  // the game's weather 2, which is no rain
  float snow = 0;
  float time = 0;
  float fade = 1;  // of the instance
  bool untextured = false;
  bool dissolves = false;
  bool unlit = false;
  bool snows_on_it = true;  // the instance's own switch
  float highlight = 0;
  float grey = 0;
  float burn = -1;   // of the instance, 0 with no blood on it either; under 0: a random one
  uint32_t tinted = 0;  // 1 to 3: the layer that the instance's own colour takes; 0: none, the faction's stay
  uint32_t shroud = 0;  // 1, 2: the campaign's fog of war, with the map that grows to its far corner or to its first
};
constexpr float EARLY = 12.34f;
constexpr float LATE = 41.7f;
constexpr auto RUNS = std::to_array<Run>({
    {.rain = false, .snow = 0.f, .time = EARLY},
    {.rain = true, .snow = 0.f, .time = LATE, .fade = 0.7f},
    {.rain = false, .other_weather = true, .snow = 0.6f, .time = LATE, .highlight = 0.1f},
    {.rain = true, .snow = 0.6f, .time = EARLY, .untextured = true},
    {.rain = false, .snow = 1.f, .time = EARLY, .grey = 0.4f},
    {.rain = true, .snow = 1.f, .time = LATE, .fade = 0.56f},
    {.rain = false, .other_weather = true, .snow = 0.6f, .time = EARLY, .dissolves = true},
    {.rain = true, .snow = 0.f, .time = EARLY, .unlit = true, .highlight = 0.15f, .grey = 0.3f},
    {.rain = false, .snow = 1.f, .time = LATE, .untextured = true},
    {.rain = true, .snow = 1.f, .time = EARLY, .snows_on_it = false},
    {.rain = false, .other_weather = true, .snow = 0.f, .time = LATE, .fade = 0.48f},
    {.rain = true, .snow = 0.6f, .time = LATE},
    {.rain = false, .snow = 0.f, .time = EARLY, .burn = 0.f},
    {.rain = false, .snow = 0.05f, .time = EARLY},
    {.rain = false, .snow = 0.f, .time = EARLY, .burn = 0.019f},
    {.rain = false, .snow = 0.f, .time = EARLY, .burn = 0.3f},
});

// decode.hlsl's Parameters.
struct Parameters {
  uint32_t form = 0;
  uint32_t mutant = 0;
  uint32_t map_shift = 0;
  uint32_t missing = 0;
  std::array<Words, 3> low = {};
  std::array<Words, 3> high = {};
  std::array<uint32_t, material::INSTANCE_WORDS> instance = {};
  std::array<Floats, 3> own_rows = {};
  std::array<Floats, 3> placement = {};
  std::array<Floats, 3> corners = {};
  std::array<float, 3> camera = {};
  float time = 0;
  std::array<float, 2> wind = {};
  float snow = 0;
  uint32_t rain = 0;
  float rain_gloss = 0;
  float rain_specular = 0;
  float sail_scale = 0;
  float gamma = 0;
  uint32_t unlit = 0;
  uint32_t dissolves = 0;
  uint32_t untextured = 0;
  float campaign_tree_fade = 0;
  std::array<float, 2> tile_interval = {};
  std::array<float, 2> grass_far_scale = {};
  Floats decal_rect = {};
  std::array<Floats, 4> faction = {};
  std::array<Floats, 3> tints = {};
  Floats cloth_front = {};
  Floats cloth_back = {};
  std::array<float, 2> grass_middle_normal = {};
  float grass_far_addition = 0;
  float tree_begin = 0;
  Floats grass_middle = {};
  Floats grass_near = {};
  std::array<float, 3> tree_camera = {};
  float tree_end = 0;
  std::array<Floats, 9> blend_scale = {};
  std::array<Floats, 17> blend_constant = {};
  // The whole blade, none of the ground laid under it: what the game's writer hands to its blend (D1). D9 has the blend.
  std::array<float, 2> grass_alpha = {0.f, 1.f};
  float grass_fade = -1.f;
  float padding = 0;
  Floats shroud_bounds = {};
  std::array<float, 2> shroud_inset = {};
  float shroud = 0;
  uint32_t shroud_wraps = 0;  // a control's
};
static_assert(sizeof(Parameters) == 68 * 16);

struct Result {
  std::array<float, 3> colour;
  float alpha;
  std::array<float, 3> normal;
  float gloss;
  std::array<float, 3> specular;
  float reflectance;
  std::array<float, 3> f0;
  float cut_off;
  std::array<float, 3> base;
  float metalness;
  std::array<float, 3> surface_f0;
  float roughness;
};

// ---------------------------------------------------------------- the words, and the game's inputs made of them

inline float Random(std::mt19937* rng, float low, float high) { return std::uniform_real_distribution<float>(low, high)(*rng); }

inline Vector Normalized(const Vector& v) {
  const double length = std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
  return {v[0] / length, v[1] / length, v[2] / length};
}

inline uint32_t Bits(double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); }
inline double Number(uint32_t word) { return std::bit_cast<float>(word); }

inline uint32_t Octahedral(const Vector& v) {
  const double sum = std::abs(v[0]) + std::abs(v[1]) + std::abs(v[2]);
  double x = v[0] / sum;
  double y = v[1] / sum;
  if (v[2] < 0) {
    const double folded = (1 - std::abs(y)) * (x >= 0 ? 1 : -1);
    y = (1 - std::abs(x)) * (y >= 0 ? 1 : -1);
    x = folded;
  }
  const auto code = [](double value) { return static_cast<uint32_t>(static_cast<uint16_t>(static_cast<int16_t>(std::lround(value * 32767)))); };
  return code(x) | (code(y) << 16);
}

inline Vector FromOctahedral(uint32_t word) {
  const double x = double(static_cast<int16_t>(word & 0xFFFF)) / 32767;
  const double y = double(static_cast<int16_t>(word >> 16)) / 32767;
  const double z = 1 - std::abs(x) - std::abs(y);
  if (z >= 0) return Normalized({x, y, z});
  return Normalized({(1 - std::abs(y)) * (x >= 0 ? 1 : -1), (1 - std::abs(x)) * (y >= 0 ? 1 : -1), z});
}

// A 16-bit float of a number of size 2^-14 to 2, and back.
inline uint32_t Half(double value) {
  if (std::abs(value) < 0.0001) return 0;
  int exponent = 0;
  const double fraction = std::frexp(std::abs(value), &exponent);
  const auto code = static_cast<uint32_t>(((exponent + 14) << 10) + std::lround((fraction - 0.5) * 2048));
  return code | (value < 0 ? 0x8000u : 0u);
}
inline double FromHalf(uint32_t code) {
  code &= 0xFFFF;
  if ((code & 0x7FFF) == 0) return 0;
  const double size = std::ldexp(static_cast<double>((code & 0x3FF) | 0x400), static_cast<int>((code >> 10) & 31) - 25);
  return (code & 0x8000) != 0 ? -size : size;
}

struct Case {
  std::array<std::array<uint32_t, material::VERTEX_WORDS>, 3> vertex = {};
  std::array<uint32_t, material::INSTANCE_WORDS> instance = {};
  std::array<double, 12> own_rows = {};   // three times four
  std::array<Vector, 3> placement = {};   // rows
  std::array<Vector, 3> places = {};
  Vector camera = {};
  Vector facing = {};  // the triangle's own normal, to the camera
  double distance = 0;
};

// Rows that skew, some mirrored; near enough to upright that snow and rain find level ground.
inline std::array<double, 12> SkewedRows(std::mt19937* rng) {
  std::array<double, 12> rows = {};
  const bool mirrored = ((*rng)() & 1) != 0;
  for (size_t row = 0; row < 3; ++row) {
    for (size_t i = 0; i < 4; ++i) rows[(row * 4) + i] = static_cast<float>((row == i ? (mirrored && row == 0 ? -1.2 : 1.2) : 0) + Random(rng, -0.35f, 0.35f));
  }
  return rows;
}

inline Case MakeCase(material::Layout layout, const Run& run, std::mt19937* rng) {
  Case made;
  const auto random = [&](float low, float high) { return Random(rng, low, high); };
  const bool tree = layout == material::Layout::CAMPAIGN_TREE;
  const bool grass = layout == material::Layout::GRASS;
  // The three frame vectors' own directions; each corner's lie round them.
  const std::array<Vector, 3> axes = {Vector{random(-0.4f, 0.4f), 1, random(-0.4f, 0.4f)}, Vector{1, random(-0.5f, 0.5f), random(-0.5f, 0.5f)},
                                      Vector{random(-0.5f, 0.5f), random(-0.5f, 0.5f), 1}};
  made.own_rows = SkewedRows(rng);
  const auto placement = SkewedRows(rng);
  for (size_t row = 0; row < 3; ++row) made.placement[row] = {placement[row * 4], placement[(row * 4) + 1], placement[(row * 4) + 2]};
  for (uint32_t& word : made.instance) word = Bits(random(0.1f, 0.9f));
  for (auto& words : made.vertex) {
    for (const material::Input& input : material::LAYOUT_INPUTS[static_cast<size_t>(layout)]) {
      if (input.source != material::Source::VERTEX) continue;
      uint32_t* word = &words[input.word];
      const Vector& axis = axes[input.encoding == material::Encoding::HALF_VECTOR ? (input.word - 1) / 2 : std::max(input.word - 5, 0)];
      Vector v = {axis[0] + random(-0.3f, 0.3f), axis[1] + random(-0.3f, 0.3f), axis[2] + random(-0.3f, 0.3f)};
      switch (input.encoding) {
        case material::Encoding::FLOAT:
          for (size_t i = 0; i < input.count; ++i) word[i] = Bits(grass ? random(0.05f, 0.25f) : random(0.1f, 0.9f));
          break;
        case material::Encoding::UNORM8:
          *word = static_cast<uint32_t>((*rng)());
          break;
        case material::Encoding::HALF:
          *word = Half(random(0.1f, 0.9f)) | (Half(random(0.1f, 0.9f)) << 16);
          break;
        case material::Encoding::CODES:
          v = Normalized(v);
          *word = 0;
          for (size_t i = 0; i < 3; ++i) *word |= static_cast<uint32_t>(std::lround((v[i] + 1) * 127.5)) << (8 * i);
          break;
        case material::Encoding::HALF_VECTOR:
          word[0] = Half(v[0]) | (Half(v[1]) << 16);
          word[1] = Half(v[2]) | (Half(random(0.01f, 0.2f)) << 16);
          break;
        case material::Encoding::FLOAT_VECTOR:
          for (size_t i = 0; i < 3; ++i) word[i] = Bits(v[i]);
          break;
        case material::Encoding::DIRECTION:
        case material::Encoding::VECTOR:
          *word = Octahedral(Normalized(v));
          if (input.encoding == material::Encoding::VECTOR) {
            uint64_t lengths = words[material::LENGTHS_WORD] | (uint64_t{words[material::LENGTHS_WORD + 1]} << 32);
            lengths |= uint64_t{Bits(random(0.5f, 1.5f)) >> 10} << (21 * input.length);
            words[material::LENGTHS_WORD] = static_cast<uint32_t>(lengths);
            // (A sail's one length leaves the next word to its scroll.)
            if (layout == material::Layout::UNIT) words[material::LENGTHS_WORD + 1] = static_cast<uint32_t>(lengths >> 32);
          }
          break;
      }
    }
  }
  const auto set = [&](size_t word, double value) { made.instance[word] = Bits(value); };
  switch (layout) {
    case material::Layout::RIGID:
      set(3, (run.fade * 1000) + 0.5);
      set(4, random(0.f, 15.4f));  // the decal's slice
      if (!run.snows_on_it) set(7, 0);
      set(9, run.highlight);
      set(10, run.grey);
      set(15, run.tinted);
      break;
    case material::Layout::UNIT:
      set(2, random(0.f, 15.4f));
      set(4, run.highlight);
      set(5, run.grey);
      set(8, random(0.f, 0.5f));
      set(15, run.tinted);
      break;
    case material::Layout::BLEND:
      set(0, run.highlight);
      set(1, run.grey);
      break;
    case material::Layout::BRANCH:
      set(2, run.snow == 0.f ? random(0.f, 0.1f) : random(0.1f, 0.9f));  // hardly burnt: soot fills the holes
      break;
    case material::Layout::LEAF:
      set(1, random(0.f, 0.2f));
      set(2, random(0.05f, 0.5f));
      break;
    case material::Layout::IMPOSTER:
      for (auto& words : made.vertex) {
        words[6] = Bits(run.highlight);
        words[7] = Bits(run.grey);
      }
      break;
    case material::Layout::BILLBOARD: {
      // One card: which of the four views, how far to the next, and its axes.
      const double angle = random(0.f, 6.28f);
      const std::array<double, 6> card = {static_cast<double>((*rng)() % 4), random(0.1f, 0.9f), std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle)};
      for (auto& words : made.vertex) {
        words[0] = Bits(random(0.f, 0.25f));
        for (size_t i = 0; i < card.size(); ++i) words[2 + i] = Bits(card[i]);
      }
      set(2, random(0.f, 0.2f));
      break;
    }
    case material::Layout::GRASS:
      set(1, random(0.6f, 0.9f));
      for (auto& words : made.vertex) {
        words[material::GRASS_BUILT_SHRINK] = Bits(0.8);
        words[4] = Bits(random(0.4f, 1.f));
      }
      break;
    default: break;
  }
  if (layout == material::Layout::BLEND || layout == material::Layout::BRANCH || layout == material::Layout::LEAF || tree) {
    const auto rows = SkewedRows(rng);
    for (size_t i = 0; i < rows.size(); ++i) set((tree ? 0 : material::OWN_ROWS) + i, rows[i]);
  }
  if (run.burn >= 0) {
    switch (layout) {
      case material::Layout::RIGID:     set(8, run.burn); break;
      case material::Layout::UNIT:      set(6, run.burn); break;
      case material::Layout::CLOTH:     set(10, run.burn); break;
      case material::Layout::BRANCH:
      case material::Layout::LEAF:      set(2, run.burn); break;
      case material::Layout::GRASS:
      case material::Layout::ROPE:      set(0, run.burn); break;
      case material::Layout::BILLBOARD: set(3, run.burn); break;
      default: break;
    }
    if (run.burn == 0 && layout == material::Layout::RIGID) set(11, 0);
    if (run.burn == 0 && layout == material::Layout::UNIT) set(7, 0);
  }
  // Three places, the camera over their middle: no surface is seen at a grazing angle (the game cuts by it; a hit has none).
  // A campaign tree's small, its distances one: the game interpolates them.
  for (Vector& place : made.places) {
    for (double& axis : place) axis = tree ? random(20.f, 20.5f) : random(10.f, 50.f);
  }
  Vector middle = {};
  Vector a = {};
  Vector b = {};
  for (size_t i = 0; i < 3; ++i) {
    middle[i] = (made.places[0][i] + made.places[1][i] + made.places[2][i]) / 3;
    a[i] = made.places[1][i] - made.places[0][i];
    b[i] = made.places[2][i] - made.places[0][i];
  }
  made.facing = Normalized({(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])});
  made.distance = random(70.f, 90.f);
  for (size_t i = 0; i < 3; ++i) made.camera[i] = static_cast<float>(middle[i] + (made.facing[i] * made.distance));
  return made;
}

// A world of the campaign's fog of war (x0, z0, x1, z1) a little smaller than what is drawn, a half of the parallelogram's sides each way: all
// four of its edges are in the picture.
inline Floats ShroudBounds(const Case& made) {
  Floats bounds = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
  for (size_t axis = 0; axis < 2; ++axis) {
    const size_t of = axis * 2;
    for (size_t corner = 0; corner < 4; ++corner) {
      double place = made.places[0][of];
      if ((corner & 1) != 0) place += (made.places[1][of] - made.places[0][of]) / 2;
      if ((corner & 2) != 0) place += (made.places[2][of] - made.places[0][of]) / 2;
      bounds[axis] = std::min(bounds[axis], static_cast<float>(place));
      bounds[axis + 2] = std::max(bounds[axis + 2], static_cast<float>(place));
    }
    const float edge = (bounds[axis + 2] - bounds[axis]) * 0.07f;
    bounds[axis] += edge;
    bounds[axis + 2] -= edge;
  }
  return bounds;
}

inline Vector TurnedVector(const material::Input& input, const Case& made, size_t corner) {
  const auto& words = made.vertex[corner];
  const uint32_t* word = &words[input.word];
  std::array<double, 4> kept = {};
  switch (input.encoding) {
    case material::Encoding::HALF_VECTOR:
      for (size_t i = 0; i < 4; ++i) kept[i] = FromHalf(word[i / 2] >> (16 * (i % 2)));
      break;
    case material::Encoding::FLOAT_VECTOR:
      for (size_t i = 0; i < 3; ++i) kept[i] = Number(word[i]);
      break;
    case material::Encoding::CODES:
      for (size_t i = 0; i < 3; ++i) kept[i] = (double((*word >> (8 * i)) & 0xFF) * 2 / 255) - 1;
      break;
    default: {
      double length = 1;
      if (input.encoding == material::Encoding::VECTOR) {
        const uint64_t lengths = words[material::LENGTHS_WORD] | (uint64_t{words[material::LENGTHS_WORD + 1]} << 32);
        length = Number(static_cast<uint32_t>((lengths >> (21 * input.length)) & 0x1FFFFF) << 10);
      }
      const Vector direction = FromOctahedral(*word);
      for (size_t i = 0; i < 3; ++i) kept[i] = direction[i] * length;
      break;
    }
  }
  Vector v = {};
  const auto rows = [&](size_t row, size_t i) {
    return input.turn == material::Turn::ROWS_BESIDE ? made.own_rows[(row * 4) + i]
                                                     : Number(made.instance[(input.turn == material::Turn::OWN_ROWS ? material::OWN_ROWS : 0) + (row * 4) + i]);
  };
  switch (input.turn) {
    case material::Turn::NONE: return {kept[0], kept[1], kept[2]};
    case material::Turn::BACK_BY_ROWS:
      for (size_t row = 0; row < 3; ++row) {
        for (size_t i = 0; i < 3; ++i) v[i] += kept[row] * rows(row, i);
      }
      return Normalized(v);
    case material::Turn::OWN_ROWS:
    case material::Turn::ROWS_BESIDE:
      for (size_t row = 0; row < 3; ++row) {
        for (size_t i = 0; i < 4; ++i) v[row] += rows(row, i) * kept[i];
      }
      return input.encoding == material::Encoding::CODES ? Normalized(v) : v;
    default: break;
  }
  for (size_t row = 0; row < 3; ++row) {
    for (size_t i = 0; i < 3; ++i) v[row] += made.placement[row][i] * kept[i];
  }
  if (input.turn == material::Turn::GRASS) {
    double along = 0;
    for (size_t i = 0; i < 3; ++i) along += Number(made.instance[material::GRASS_INVERSE_UP + i]) * v[i];
    along *= (Number(words[material::GRASS_BUILT_SHRINK]) / Number(made.instance[material::GRASS_SHRINK])) - 1;
    for (size_t i = 0; i < 3; ++i) v[i] += along * Number(made.instance[material::GRASS_UP + i]);
    return Normalized(v);
  }
  return input.encoding == material::Encoding::DIRECTION ? Normalized(v) : v;
}

// ---------------------------------------------------------------- the writers

struct Variable {
  UINT slot = 0;
  UINT offset = 0;  // bytes
  UINT size = 0;
  bool number = false;  // a float's
  bool used = false;    // (a buffer lists what the shader leaves alone too)
};

struct InputElement {
  std::string semantic;
  UINT index = 0;
  UINT place = 0;  // its register
  UINT mask = 0;
  UINT read = 0;  // the components of it that the shader reads
};

struct Shader {
  uint32_t hash = 0;
  uint32_t form = 0;
  material::Layout layout = {};
  material::Map map;
  std::vector<InputElement> inputs;
  std::map<std::string, Variable, std::less<>> variables;
  std::array<std::vector<uint32_t>, 14> constants;  // the painter's
  bool skin = false;
  float covers = 0;       // over 0: a writer of covered samples; the first of four has one from this alpha on
  float covers_to = 1e9;  // and to this one
  bool cut_before = false;  // CUT_BEFORE
  // s_shroud's slots.
  UINT shroud_texture = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
  UINT shroud_sampler = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
  UINT terrain_depth = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;  // s_depth_map's
};

// The texels of a draw as the lights read them (truth.hpp's Texel, without what this test does not use).
struct Truth {
  bool written = false;
  std::array<float, 3> colour = {};
  float reflectance = 0;
  std::array<float, 3> normal = {};
  float gloss = 0;
  std::array<float, 3> specular = {};
};

inline float Degrees(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  const std::array<double, 3> cross = {(double{a[1]} * b[2]) - (double{a[2]} * b[1]), (double{a[2]} * b[0]) - (double{a[0]} * b[2]), (double{a[0]} * b[1]) - (double{a[1]} * b[0])};
  return static_cast<float>(std::atan2(std::hypot(cross[0], cross[1], cross[2]), (double{a[0]} * b[0]) + (double{a[1]} * b[1]) + (double{a[2]} * b[2])) * 180 / std::numbers::pi);
}

struct Differences {
  size_t texels = 0;     // the game's written ones, without those left out
  size_t left_out = 0;
  size_t wrong = 0;      // of them, over a bar
  size_t cut_wrong = 0;
  size_t cut = 0;  // texels the game cut
  std::array<float, 6> worst = {};  // colour, specular colour, reflectance, F0, gloss, normal (degrees)
  float worst_metal = 0;            // D4

  void Add(const Differences& other) {
    texels += other.texels;
    left_out += other.left_out;
    wrong += other.wrong;
    cut_wrong += other.cut_wrong;
    cut += other.cut;
    for (size_t i = 0; i < worst.size(); ++i) worst[i] = std::max(worst[i], other.worst[i]);
    worst_metal = std::max(worst_metal, other.worst_metal);
  }
};

class Bench {
 public:
  Bench(ID3D11Device* device, ID3D11DeviceContext* context, const std::vector<uint8_t>& kernel) : device_(device), context_(context), painter_(device, context) {
    device_->CreateComputeShader(kernel.data(), kernel.size(), nullptr, kernel_.GetAddressOf());
    // Point sampling: a rounding of the UV shows as another texel, never as a slightly other mix that a steep function of the
    // game's makes large. How a hit filters is rt_material.hlsli's texture level's test.
    const CD3D11_SAMPLER_DESC point(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 1,
                                    D3D11_COMPARISON_NEVER, nullptr, 0, D3D11_FLOAT32_MAX);
    device_->CreateSamplerState(&point, sampler_.GetAddressOf());
    // The fog of war's map is smooth, and its own sampler clamps.
    for (const bool clamps : {true, false}) {
      const auto address = (clamps ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP);
      const CD3D11_SAMPLER_DESC linear(D3D11_FILTER_MIN_MAG_MIP_LINEAR, address, address, address, 0, 1, D3D11_COMPARISON_NEVER, nullptr, 0, D3D11_FLOAT32_MAX);
      device_->CreateSamplerState(&linear, (clamps ? clamp_ : wrap_).GetAddressOf());
    }
    MakeMaps();
    const D3D11_BUFFER_DESC parameters = {sizeof(Parameters), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    device_->CreateBuffer(&parameters, nullptr, parameters_.GetAddressOf());
    const D3D11_BUFFER_DESC results = {sizeof(Result) * truth::TEXELS, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Result)};
    device_->CreateBuffer(&results, nullptr, results_.GetAddressOf());
    device_->CreateUnorderedAccessView(results_.Get(), nullptr, results_view_.GetAddressOf());
    const D3D11_BUFFER_DESC staging = {sizeof(Result) * truth::TEXELS, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    device_->CreateBuffer(&staging, nullptr, results_staging_.GetAddressOf());
    const D3D11_TEXTURE2D_DESC target = {truth::SIDE, truth::SIDE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
    for (auto& texture : target_staging_) device_->CreateTexture2D(&target, nullptr, texture.GetAddressOf());
  }

  [[nodiscard]] bool Made() const { return kernel_ && maps_view_ && shrouds_.back() && results_view_ && target_staging_.back(); }

  // Its pipeline, bound by the painter, with this test's textures at the slots the role map names.
  bool Bind(uint32_t hash, uint32_t form, const std::vector<uint8_t>& code, Shader* shader, std::string* error) {
    const auto drawn = painter_.Draw(hash, code, {});
    if (!drawn.made) {
      *error = drawn.error;
      return false;
    }
    const auto definitions = twattila::dxbc::ReadReflection(code);
    const auto family = material::FamilyOf(hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (!definitions || !family || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) return false;
    *shader = {.hash = hash, .form = form, .layout = material::LayoutOf(*family), .map = material::ReadMap(*definitions, *family), .skin = drawn.skin};
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(i, &input);
      if (input.SystemValueType == D3D_NAME_UNDEFINED) shader->inputs.push_back({input.SemanticName, input.SemanticIndex, input.Register, input.Mask, input.ReadWriteMask});
    }
    for (UINT i = 0; i < desc.ConstantBuffers; ++i) {
      ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByIndex(i);
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      D3D11_SHADER_INPUT_BIND_DESC binding = {};
      if (FAILED(buffer->GetDesc(&buffer_desc)) || buffer_desc.Type != D3D_CT_CBUFFER || FAILED(reflection->GetResourceBindingDescByName(buffer_desc.Name, &binding))) continue;
      for (UINT v = 0; v < buffer_desc.Variables; ++v) {
        D3D11_SHADER_VARIABLE_DESC variable = {};
        D3D11_SHADER_TYPE_DESC type = {};
        buffer->GetVariableByIndex(v)->GetDesc(&variable);
        buffer->GetVariableByIndex(v)->GetType()->GetDesc(&type);
        shader->variables[variable.Name] = {binding.BindPoint, variable.StartOffset, variable.Size, type.Type == D3D_SVT_FLOAT, (variable.uFlags & D3D_SVF_USED) != 0};
      }
      ComPtr<ID3D11Buffer> bound;
      context_->PSGetConstantBuffers(binding.BindPoint, 1, bound.GetAddressOf());
      if (!bound) continue;
      D3D11_BUFFER_DESC bound_desc = {};
      bound->GetDesc(&bound_desc);
      const D3D11_BUFFER_DESC staging_desc = {bound_desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
      ComPtr<ID3D11Buffer> staging;
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      device_->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
      context_->CopyResource(staging.Get(), bound.Get());
      if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
      const auto* data = static_cast<const uint32_t*>(mapped.pData);
      shader->constants[binding.BindPoint].assign(data, data + (bound_desc.ByteWidth / 4));
      context_->Unmap(staging.Get(), 0);
    }
    if (const auto samples = shader->variables.find("g_num_of_samples"); samples != shader->variables.end() && samples->second.used) {
      const uint32_t kind = form & MATERIAL_KIND;
      // Leaves, grass and far trees: uint(5 x 1.11111 x alpha) of the four, the first (this target's one) from 1 on. The others:
      // uint(4 x (alpha + 0.1)), whose masks are 4, 3, 7, 15 for 1 to 4, so the first from 2 on; and 0 from 5 on, past their
      // table's row: the game's own pinholes where a burning soldier's alpha is over 1.15. A ray keeps the soldier there.
      const bool counts = kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_BILLBOARD;
      shader->covers = counts ? 0.18f : 0.4f;
      if (!counts) shader->covers_to = 1.15f;
    }
    for (size_t map = 0; map < MAPS; ++map) {
      constexpr std::array<material::Role, MAPS - MATERIAL_MAP_MIDDLE_COLOUR> LAST = {material::Role::TERRAIN_MIDDLE_COLOUR, material::Role::TERRAIN_MIDDLE_NORMAL,
                                                                                    material::Role::TERRAIN_NEAR_COLOUR, material::Role::TERRAIN_FAR_DIFFUSE};
      const auto role = (map < MATERIAL_MAP_MIDDLE_COLOUR ? static_cast<material::Role>(map) : LAST[map - MATERIAL_MAP_MIDDLE_COLOUR]);
      if (shader->map.Slot(role) != material::NO_SLOT) context_->PSSetShaderResources(shader->map.Slot(role), 1, map_views_[map].GetAddressOf());
    }
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D11_SHADER_INPUT_BIND_DESC binding = {};
      if (FAILED(reflection->GetResourceBindingDesc(i, &binding)) || std::string_view(binding.Name) != "s_shroud") {
        if (binding.Type == D3D_SIT_TEXTURE && std::string_view(binding.Name) == "s_depth_map") shader->terrain_depth = binding.BindPoint;
        continue;
      }
      (binding.Type == D3D_SIT_SAMPLER ? shader->shroud_sampler : shader->shroud_texture) = binding.BindPoint;
    }
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) {
      ComPtr<ID3D11SamplerState> bound;
      context_->PSGetSamplers(slot, 1, bound.GetAddressOf());
      if (!bound) continue;
      D3D11_SAMPLER_DESC bound_desc = {};
      bound->GetDesc(&bound_desc);
      if (!D3D11_DECODE_IS_COMPARISON_FILTER(bound_desc.Filter)) context_->PSSetSamplers(slot, 1, (slot == shader->shroud_sampler ? clamp_ : sampler_).GetAddressOf());
    }
    BindShroud(*shader, 1);
    context_->CSSetShader(kernel_.Get(), nullptr, 0);
    context_->CSSetShaderResources(0, 1, maps_view_.GetAddressOf());
    const std::array<ID3D11SamplerState*, 3> samplers = {sampler_.Get(), clamp_.Get(), wrap_.Get()};
    context_->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    context_->CSSetConstantBuffers(0, 1, parameters_.GetAddressOf());
    context_->CSSetUnorderedAccessViews(0, 1, results_view_.GetAddressOf(), nullptr);
    return true;
  }

  // The run's map of the fog of war, for the game's shader and for ours.
  void BindShroud(const Shader& shader, uint32_t which) {
    if (shader.shroud_texture < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) context_->PSSetShaderResources(shader.shroud_texture, 1, shrouds_[which - 1].GetAddressOf());
    context_->CSSetShaderResources(1, 1, shrouds_[which - 1].GetAddressOf());
  }

  // Grass: the terrain behind it is the triangle's own plane (MakeConstants has the view). Where the terrain lies more than 15 m behind a
  // blade the game keeps the whole blade.
  void BindTerrain(const Shader& shader, const Case& made) {
    if (shader.layout != material::Layout::GRASS || shader.terrain_depth >= D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) return;
    const D3D11_TEXTURE2D_DESC desc = {1, 1, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const auto depth = static_cast<float>(made.distance);
    const D3D11_SUBRESOURCE_DATA init = {&depth, sizeof(depth), 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    device_->CreateTexture2D(&desc, &init, texture.GetAddressOf());
    device_->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
    context_->PSSetShaderResources(shader.terrain_depth, 1, view.GetAddressOf());
  }

  // The run's constants, over random ones.
  static std::array<std::vector<uint32_t>, 14> MakeConstants(const Shader& shader, const Run& run, const Case& made, std::mt19937* rng) {
    auto constants = shader.constants;
    const auto random = [&](float low, float high) { return Random(rng, low, high); };
    const auto set = [&](std::string_view name, std::initializer_list<double> values) {
      const auto found = shader.variables.find(name);
      if (found == shader.variables.end()) return;
      size_t word = found->second.offset / 4;
      for (const double value : values) constants[found->second.slot][word++] = (found->second.number ? Bits(value) : static_cast<uint32_t>(value));
    };
    for (const auto& [name, variable] : shader.variables) {
      for (UINT i = 0; i < variable.size / 4 && variable.number && name != "g_shroud_enabled"; ++i) {
        constants[variable.slot][(variable.offset / 4) + i] = Bits(random(0.05f, 0.95f));
      }
    }
    set("time_in_sec", {run.time});
    set("g_snowing_intensity", {run.snow});
    set("g_weather_type", {run.rain ? 1. : run.other_weather ? 2. : 0.});
    set("g_wind", {random(-0.5f, 0.5f), random(-0.5f, 0.5f)});
    set("g_unlit", {run.unlit ? 1. : 0.});
    set("g_dissolve_enable", {run.dissolves ? 1. : 0.});
    set("g_untextured", {run.untextured ? 1. : 0.});
    set("camera_position", {made.camera[0], made.camera[1], made.camera[2]});
    set("g_decal_uv_rect_coords", {random(0.1f, 0.3f), random(0.1f, 0.3f), random(0.6f, 0.9f), random(0.6f, 0.9f)});
    set("g_inv_lod_distance", {0.004});
    set("g_mid_distance_details", {random(90.f, 200.f), random(5.f, 9.f), 1, random(0.3f, 1.f)});
    set("g_mid_distance_slope", {0.3});
    set("g_near_distance_details", {random(110.f, 200.f), random(5.f, 9.f), random(0.3f, 1.f)});
    set("g_far_scale", {random(90.f, 200.f), random(90.f, 200.f)});
    set("g_far_addition", {0.1});
    set("g_gamma_output", {2.2});
    set("sail_scale", {1.5});
    // The camera beside a far tree's card, which a hit has where it is (the game measures from the point its atlas pushes out).
    set("g_tree_displacement_radius", {0});
    set("g_billboard_cull_camera_position", {made.camera[0], made.camera[1], made.camera[2]});
    set("g_billboard_cull_distance_begin", {60});
    set("g_billboard_cull_distance_end", {made.distance + 5});
    for (int i = 0; i < 8; ++i) {
      set(std::format("g_texture{}_offset_scale", i), {random(0.f, 0.3f), random(0.f, 0.3f), random(0.4f, 1.f), random(0.4f, 1.f)});
      set(std::format("global_alpha{}", i), {random(0.02f, 0.12f)});
      set(std::format("height{}_vertical", i), {double((*rng)() % 2)});
    }
    set("fake_ui_light_direction", {random(-1.f, 1.f), random(-1.f, 0.f), random(-1.f, 1.f)});
    if (run.highlight != 0) {
      // Cloth of one colour on both sides shows its own map. (Whole numbers: moved, they were no longer the same.)
      set("g_fore_colour", {1, 1, 1, 1});
      set("g_back_colour", {1, 1, 1, 1});
    }
    if (shader.layout == material::Layout::GRASS) {  // it looks straight at the triangle
      set("inv_view", {1, 0, -made.facing[0], 0, 0, 1, -made.facing[1], 0, 0, 0, -made.facing[2], 0, 0, 0, 0, 1});
    }
    if (run.shroud != 0) {
      const Floats bounds = ShroudBounds(made);
      set("g_shroud_enabled", {1});
      set("g_campaign_world_bounds", {bounds[0], bounds[1], bounds[2], bounds[3]});
      set("g_uv_offset", {0.02, 0.03});
    }
    return constants;
  }

  // What the decode reads of them, by the role map; `missing`: by name, what the map does not name.
  static Parameters MakeParameters(const Shader& shader, const Case& made, const std::array<std::vector<uint32_t>, 14>& constants) {
    Parameters parameters = {.form = shader.form, .instance = made.instance};
    for (size_t corner = 0; corner < 3; ++corner) {
      for (size_t i = 0; i < 4; ++i) {
        parameters.low[corner][i] = made.vertex[corner][i];
        parameters.high[corner][i] = made.vertex[corner][4 + i];
        parameters.own_rows[corner][i] = static_cast<float>(made.own_rows[(corner * 4) + i]);
      }
      for (size_t i = 0; i < 3; ++i) {
        parameters.placement[corner][i] = static_cast<float>(made.placement[corner][i]);
        parameters.corners[corner][i] = static_cast<float>(made.places[corner][i]);
      }
    }
    const auto copy = [&](UINT slot, UINT offset, void* to, size_t bytes) {
      if (slot < constants.size()) std::memcpy(to, &constants[slot][offset / 4], std::min(bytes, (constants[slot].size() * 4) - offset));
    };
    const auto read = [&](material::Constant constant, void* to, size_t bytes) {
      const material::Place place = shader.map.constants[static_cast<size_t>(constant)];
      if (place.slot != material::NO_SLOT) copy(place.slot, place.offset, to, bytes);
    };
    const auto missing = [&](std::string_view name, void* to, size_t bytes) {
      if (const auto found = shader.variables.find(name); found != shader.variables.end()) copy(found->second.slot, found->second.offset, to, bytes);
    };
    read(material::Constant::TIME, &parameters.time, 4);
    read(material::Constant::WIND, parameters.wind.data(), 8);
    read(material::Constant::SNOW, &parameters.snow, 4);
    uint32_t weather = 0;
    read(material::Constant::WEATHER, &weather, 4);
    parameters.rain = (weather == 1 ? 1 : 0);
    read(material::Constant::RAIN_GLOSS, &parameters.rain_gloss, 4);
    read(material::Constant::RAIN_SPECULAR, &parameters.rain_specular, 4);
    read(material::Constant::SAIL_SCALE, &parameters.sail_scale, 4);
    read(material::Constant::OUTPUT_GAMMA, &parameters.gamma, 4);
    read(material::Constant::UNLIT, &parameters.unlit, 4);
    read(material::Constant::DISSOLVE_ENABLE, &parameters.dissolves, 4);
    read(material::Constant::UNTEXTURED, &parameters.untextured, 4);
    read(material::Constant::CAMPAIGN_TREE_FADE, &parameters.campaign_tree_fade, 4);
    read(material::Constant::SECOND_UV_TILE_INTERVAL, parameters.tile_interval.data(), 8);
    read(material::Constant::DECAL_UV_RECT, parameters.decal_rect.data(), 16);
    read(material::Constant::FACTION_COLOURS, parameters.faction.data(), 64);
    read(material::Constant::TREE_TINTS, parameters.tints.data(), 48);
    read(material::Constant::LEAF_TINTS, parameters.tints.data(), 48);
    read(material::Constant::CLOTH_FRONT_COLOUR, parameters.cloth_front.data(), 12);
    read(material::Constant::CLOTH_BACK_COLOUR, parameters.cloth_back.data(), 12);
    read(material::Constant::GRASS_FAR_ADDITION, &parameters.grass_far_addition, 4);
    read(material::Constant::GRASS_FAR_SCALE, parameters.grass_far_scale.data(), 8);
    read(material::Constant::BLEND_SCALES_BUFFER, parameters.blend_scale.data(), sizeof(parameters.blend_scale));
    read(material::Constant::BLEND_BUFFER, parameters.blend_constant.data(), sizeof(parameters.blend_constant));
    for (size_t i = 0; i < 3; ++i) parameters.camera[i] = static_cast<float>(made.camera[i]);
    missing("g_mid_distance_details", parameters.grass_middle.data(), 16);
    missing("g_mid_distance_slope", parameters.grass_middle_normal.data(), 4);
    missing("g_mid_distance_normal_strength", &parameters.grass_middle_normal[1], 4);
    missing("g_near_distance_details", parameters.grass_near.data(), 12);
    missing("g_billboard_cull_camera_position", parameters.tree_camera.data(), 12);
    missing("g_billboard_cull_distance_begin", &parameters.tree_begin, 4);
    missing("g_billboard_cull_distance_end", &parameters.tree_end, 4);
    missing("g_shroud_enabled", &parameters.shroud, 4);
    missing("g_campaign_world_bounds", parameters.shroud_bounds.data(), 16);
    missing("g_uv_offset", parameters.shroud_inset.data(), 8);
    return parameters;
  }

  // The pixel shader's inputs at the three corners, by rt_material_inputs.hpp. False: it reads one the table does not have.
  static bool MakeValues(const Shader& shader, const Case& made, const Parameters& parameters, std::array<Floats, 96>* values, std::string* error) {
    const auto inputs = material::LAYOUT_INPUTS[static_cast<size_t>(shader.layout)];
    for (const InputElement& element : shader.inputs) {
      for (UINT component = 0; component < 4; ++component) {
        if ((element.mask >> component & 1) == 0) continue;
        const auto input = std::ranges::find_if(inputs, [&](const material::Input& candidate) {
          return candidate.semantic == element.semantic && candidate.index == element.index && component >= candidate.first && component < candidate.first + candidate.count;
        });
        if (input == inputs.end()) {
          // (An emblem's own place and colour have no words, a hit shows the sail without it: its texture is empty here.)
          const bool known = (element.read >> component & 1) == 0 || (shader.form & MATERIAL_SYMBOL) != 0;
          if (!known) *error += std::format(" {}{}[{}]", element.semantic, element.index, component);
          for (size_t corner = 0; corner < 3; ++corner) (*values)[(corner * 32) + element.place][component] = 0.5f;
          continue;
        }
        const size_t i = component - input->first;
        for (size_t corner = 0; corner < 3; ++corner) {
          const auto& words = made.vertex[corner];
          double value = 0;
          switch (input->source) {
            case material::Source::VERTEX:
              if (input->encoding == material::Encoding::FLOAT) {
                value = Number(words[input->word + i]);
              } else if (input->encoding == material::Encoding::UNORM8) {
                value = double((words[input->word] >> (8 * (input->byte + i))) & 0xFF) / 255;
              } else if (input->encoding == material::Encoding::HALF) {
                value = FromHalf(words[input->word] >> (8 * (input->byte + (2 * i))));
              } else {
                value = TurnedVector(*input, made, corner)[i];
              }
              break;
            case material::Source::INSTANCE: value = Number(made.instance[input->word + i]); break;
            case material::Source::POSITION:
              value = (shader.layout == material::Layout::CAMPAIGN_TREE && element.index == 6) ? (i == 3 ? made.distance : made.facing[i]) : made.places[corner][i];
              break;
            case material::Source::DERIVED: {
              const Floats& frame = parameters.blend_scale[(element.index * 2) + (i / 2)];
              value = (Number(words[i % 2]) - frame[i % 2]) / frame[2 + (i % 2)];
              break;
            }
            default: value = 0.5; break;  // the screen's, where only a dissolving instance looks; the picking id
          }
          (*values)[(corner * 32) + element.place][component] = static_cast<float>(value);
        }
      }
    }
    return error->empty();
  }

  // The game's own answer; for `side` not 0 every number that is no whole one moved by one part in a million, all to that side or
  // (`apart`, a seed) each to its own.
  void DrawTruth(size_t which, const std::array<Floats, 96>& values, const Shader& shader, const std::array<std::vector<uint32_t>, 14>& constants, double side, uint32_t apart) {
    std::mt19937 sides(apart);
    const auto moved = [&](float value) {
      const double step = ((sides() & 1) != 0 || apart == 0 ? MOVE : -MOVE) * side;
      return (std::floor(value) == value) ? value : static_cast<float>(value * (1 + step));
    };
    std::array<Floats, 96> moved_values = values;
    for (Floats& row : moved_values) std::ranges::transform(row, row.begin(), moved);
    const D3D11_BUFFER_DESC values_desc = {sizeof(moved_values), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA values_init = {moved_values.data(), 0, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_SRV_DIMENSION_BUFFER};
    view_desc.Buffer.NumElements = static_cast<UINT>(moved_values.size());
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> view;
    device_->CreateBuffer(&values_desc, &values_init, buffer.GetAddressOf());
    device_->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf());
    context_->VSSetShaderResources(0, 1, view.GetAddressOf());
    for (UINT slot = 0; slot < constants.size(); ++slot) {
      if (constants[slot].empty()) continue;
      auto data = constants[slot];
      for (const auto& [name, variable] : shader.variables) {
        for (UINT i = 0; i < variable.size / 4 && variable.number && variable.slot == slot; ++i) {
          uint32_t& word = data[(variable.offset / 4) + i];
          word = std::bit_cast<uint32_t>(moved(std::bit_cast<float>(word)));
        }
      }
      const D3D11_BUFFER_DESC desc = {static_cast<UINT>(data.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {data.data(), 0, 0};
      ComPtr<ID3D11Buffer> made;
      device_->CreateBuffer(&desc, &init, made.GetAddressOf());
      context_->PSSetConstantBuffers(slot, 1, made.GetAddressOf());
    }
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    context_->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    constexpr Floats CLEAR = {truth::UNTOUCHED, truth::UNTOUCHED, truth::UNTOUCHED, truth::UNTOUCHED};
    for (auto* target : targets) {
      if (target != nullptr) context_->ClearRenderTargetView(target, CLEAR.data());
    }
    context_->Draw(3, 0);
    for (size_t i = 0; i < targets.size(); ++i) {
      if (targets[i] == nullptr) continue;
      if (i < 3) {
        ComPtr<ID3D11Resource> resource;
        targets[i]->GetResource(resource.GetAddressOf());
        context_->CopyResource(target_staging_[(which * 3) + i].Get(), resource.Get());
      }
      targets[i]->Release();
    }
  }

  // The three targets as the shader wrote them.
  std::array<std::vector<Floats>, 3> ReadTargets(size_t which) {
    std::array<std::vector<Floats>, 3> raw;
    for (size_t i = 0; i < 3; ++i) {
      raw[i].resize(truth::TEXELS);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      auto* texture = target_staging_[(which * 3) + i].Get();
      if (FAILED(context_->Map(texture, 0, D3D11_MAP_READ, 0, &mapped))) return {};
      for (size_t row = 0; row < truth::SIDE; ++row) {
        std::memcpy(&raw[i][row * truth::SIDE], static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch), truth::SIDE * sizeof(Floats));
      }
      context_->Unmap(texture, 0);
    }
    return raw;
  }

  std::vector<Truth> ReadTruth(size_t which, bool skin) {
    const auto raw = ReadTargets(which);
    if (raw[2].empty()) return {};
    std::vector<Truth> texels(truth::TEXELS);
    for (size_t i = 0; i < texels.size(); ++i) {
      Truth& texel = texels[i];
      texel.written = raw[0][i][0] != truth::UNTOUCHED;
      for (size_t c = 0; c < 3; ++c) {
        texel.normal[c] = (raw[0][i][c] * 2.f) - 1.f;
        texel.colour[c] = skin ? raw[1][i][c] : raw[1][i][c] * raw[1][i][c];
        texel.specular[c] = raw[2][i][c];
      }
      texel.gloss = raw[0][i][3];
      texel.reflectance = raw[1][i][3];
    }
    return texels;
  }

  // `kernel`: another build of decode.hlsl.
  std::vector<Result> Decode(const Parameters& parameters, ID3D11ComputeShader* kernel = nullptr) {
    context_->CSSetShader(kernel != nullptr ? kernel : kernel_.Get(), nullptr, 0);
    context_->UpdateSubresource(parameters_.Get(), 0, nullptr, &parameters, 0, 0);
    context_->Dispatch(truth::SIDE / 8, truth::SIDE / 8, 1);
    context_->CopyResource(results_staging_.Get(), results_.Get());
    std::vector<Result> results(truth::TEXELS);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(results_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    std::memcpy(results.data(), mapped.pData, results.size() * sizeof(Result));
    context_->Unmap(results_staging_.Get(), 0);
    return results;
  }

 private:
  // Random texels, one texture a role and 16 slices for the arrays: apart for the game's shaders, in one array for the kernel.
  void MakeMaps() {
    std::mt19937 rng(4242);
    constexpr size_t TEXTURE = truth::TEXELS;
    std::vector<uint32_t> data((MAPS + (2 * SLICES)) * TEXTURE);
    for (uint32_t& texel : data) texel = static_cast<uint32_t>(rng());
    for (size_t i = 0; i < TEXTURE; ++i) {
      // Colour maps: most alphas over the cut-offs. The emblem, which a hit never shows: none.
      for (const size_t map : {size_t{MATERIAL_MAP_DIFFUSE}, size_t{MATERIAL_MAP_BURNT}, size_t{MATERIAL_MAP_DAMAGED}, size_t{MATERIAL_MAP_ALPHA}}) {
        uint32_t& texel = data[(map * TEXTURE) + i];
        const uint32_t channel = (map == MATERIAL_MAP_ALPHA ? 0 : 24);
        const uint32_t alpha = 80 + (((texel >> channel) & 0xFF) * 175 / 255);
        texel = (texel & ~(0xFFu << channel)) | (alpha << channel);
      }
      data[(size_t{MATERIAL_MAP_SYMBOL} * TEXTURE) + i] = 0;
      for (size_t map = MATERIAL_MAP_BLEND_0; map < MATERIAL_MAP_BLEND_0 + 8; ++map) data[(map * TEXTURE) + i] |= 0x80000000u;
    }
    const auto make = [&](size_t first, size_t count, bool array, ComPtr<ID3D11ShaderResourceView>* view) {
      const D3D11_TEXTURE2D_DESC desc = {truth::SIDE, truth::SIDE, 1, static_cast<UINT>(count), DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE,
                                         D3D11_BIND_SHADER_RESOURCE, 0, 0};
      std::vector<D3D11_SUBRESOURCE_DATA> init(count);
      for (size_t slice = 0; slice < count; ++slice) init[slice] = {&data[(first + slice) * TEXTURE], truth::SIDE * 4, 0};
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {DXGI_FORMAT_R8G8B8A8_UNORM, array ? D3D11_SRV_DIMENSION_TEXTURE2DARRAY : D3D11_SRV_DIMENSION_TEXTURE2D};
      if (array) {
        view_desc.Texture2DArray = {0, 1, 0, static_cast<UINT>(count)};
      } else {
        view_desc.Texture2D = {0, 1};
      }
      ComPtr<ID3D11Texture2D> texture;
      device_->CreateTexture2D(&desc, init.data(), texture.GetAddressOf());
      device_->CreateShaderResourceView(texture.Get(), &view_desc, view->GetAddressOf());
    };
    for (size_t map = 0; map < MAPS; ++map) {
      if (map == MATERIAL_MAP_DECAL_DIFFUSES || map == MATERIAL_MAP_DECAL_NORMALS) {
        make(MAPS + (map == MATERIAL_MAP_DECAL_NORMALS ? SLICES : 0), SLICES, true, &map_views_[map]);
      } else {
        make(map, 1, false, &map_views_[map]);
      }
    }
    make(0, MAPS + (2 * SLICES), true, &maps_view_);
    for (size_t which = 0; which < shrouds_.size(); ++which) {
      std::vector<uint8_t> sight(TEXTURE);
      for (size_t i = 0; i < TEXTURE; ++i) {
        const auto grown = static_cast<uint8_t>(((i % truth::SIDE) + (i / truth::SIDE)) * 255 / (2 * (truth::SIDE - 1)));
        sight[i] = (which == 0 ? grown : static_cast<uint8_t>(255 - grown));
      }
      const D3D11_TEXTURE2D_DESC desc = {truth::SIDE, truth::SIDE, 1, 1, DXGI_FORMAT_A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {sight.data(), truth::SIDE, 0};
      ComPtr<ID3D11Texture2D> texture;
      device_->CreateTexture2D(&desc, &init, texture.GetAddressOf());
      device_->CreateShaderResourceView(texture.Get(), nullptr, shrouds_[which].GetAddressOf());
    }
  }

  ID3D11Device* device_;
  ID3D11DeviceContext* context_;
  truth::Painter painter_;
  ComPtr<ID3D11ComputeShader> kernel_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11SamplerState> clamp_;
  ComPtr<ID3D11SamplerState> wrap_;
  ComPtr<ID3D11ShaderResourceView> maps_view_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> shrouds_;
  std::array<ComPtr<ID3D11ShaderResourceView>, MAPS> map_views_;
  ComPtr<ID3D11Buffer> parameters_;
  ComPtr<ID3D11Buffer> results_;
  ComPtr<ID3D11UnorderedAccessView> results_view_;
  ComPtr<ID3D11Buffer> results_staging_;
  std::array<ComPtr<ID3D11Texture2D>, 3 * (MOVED + 1)> target_staging_;
};

// ---------------------------------------------------------------- the comparison

struct Compared {
  bool normal = true;
  bool f0 = true;
  bool gloss = true;  // and the reflectance
  bool colours = true;
};
inline Compared WhatOf(const Shader& shader) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  const bool grass = kind == MATERIAL_KIND_GRASS;  // its gloss and reflectance are blend weights
  return {.normal = kind != MATERIAL_KIND_BLEND && kind != MATERIAL_KIND_IMPOSTER && (shader.form & MATERIAL_UNLIT) == 0,
          .f0 = !grass && (shader.form & MATERIAL_SKIN) == 0,
          .gloss = !grass,
          .colours = std::ranges::find(WHITE, shader.hash) == WHITE.end()};
}

inline float Largest(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  float largest = 0;
  // (A number that is none is the largest of all.)
  for (size_t i = 0; i < 3; ++i) largest = (std::abs(a[i] - b[i]) <= largest ? largest : std::isnan(a[i] - b[i]) ? 1e9f : std::abs(a[i] - b[i]));
  return largest;
}

// A gloss as its map stores it, of what the map's sRGB view reads there.
inline float StoredGloss(float gloss) { return (gloss <= 0.0031308f) ? (12.92f * gloss) : ((1.055f * std::pow(gloss, 1.f / 2.4f)) - 0.055f); }

// Remix's legacy surface, of the floor [NV: rtx_materials.h:631-638]: roughness 0.7, metalness 0.1.
inline float LegacyOff(const Result& result) {
  std::array<float, 3> f0 = {};
  for (size_t c = 0; c < 3; ++c) f0[c] = 0.04f + (0.1f * (result.colour[c] - 0.04f));
  return std::max({std::abs(result.roughness - 0.7f), std::abs(result.metalness - 0.1f), Largest(result.base, result.colour), Largest(result.surface_f0, f0)});
}

// D4b. The matte light that a hit's surface keeps beside its shine, against what the game's lights make of the texel that its own writer stored:
// colour x (1 - reflectance), skin's colour whole. `results`: decode.hlsl's MUTANT_MATTE. Grass stores blend weights in place of a reflectance.
struct Matte {
  size_t texels = 0;
  size_t wrong = 0;
  size_t telling = 0;  // texels where the weight 1 - the largest F0 would be off by twice the bar, by the game's numbers alone
  float worst = 0;
};
inline Matte CompareMatte(const Shader& shader, const std::vector<Truth>& truth, const std::vector<uint8_t>& left_out, const std::vector<Result>& results) {
  const Compared what = WhatOf(shader);
  Matte matte;
  if (!what.colours || !what.gloss) return matte;
  const bool skin = (shader.form & MATERIAL_SKIN) != 0;
  for (size_t i = 0; i < truth.size(); ++i) {
    const Truth& a = truth[i];
    const Result& b = results[i];
    if (!a.written || left_out[i] != 0) continue;
    const float left = 1.f - std::min(std::ranges::max(b.surface_f0), 0.04f);
    const float kept = (skin ? 1.f : (1.f - std::clamp(a.reflectance, 0.f, 1.f)));
    const float by_f0 = 1.f - std::clamp(a.reflectance * (skin ? 1.f : std::ranges::max(a.specular)), 0.f, 1.f);
    std::array<float, 3> game = {};
    std::array<float, 3> ours = {};
    for (size_t c = 0; c < 3; ++c) {
      game[c] = std::min(a.colour[c] * kept, left);  // (a burning colour over 1: a surface's is at most 1)
      ours[c] = b.base[c] * left;
    }
    ++matte.texels;
    matte.telling += (std::min(std::ranges::max(a.colour), 1.f) * std::abs(by_f0 - kept) > 2 * COLOUR_BAR ? 1 : 0);
    const float off = Largest(ours, game);
    matte.wrong += (off <= COLOUR_BAR ? 0 : 1);
    matte.worst = std::max(matte.worst, off);
  }
  return matte;
}

inline std::vector<uint8_t> LeftOut(const Shader& shader, const std::vector<Truth>& truth, const std::array<std::vector<Truth>, MOVED>& moved) {
  const Compared what = WhatOf(shader);
  std::vector<uint8_t> left_out(truth.size());
  for (size_t i = 0; i < truth.size(); ++i) {
    for (const auto& other : moved) {
      const Truth& a = truth[i];
      const Truth& b = other[i];
      bool moves = a.written != b.written;
      if (a.written && b.written && what.colours) {
        moves |= Largest(a.colour, b.colour) > COLOUR_BAR / 2 || Largest(a.specular, b.specular) > COLOUR_BAR / 2;
        moves |= what.gloss && std::max(std::abs(a.gloss - b.gloss), std::abs(a.reflectance - b.reflectance)) > COLOUR_BAR / 2;
        moves |= what.normal && Degrees(a.normal, b.normal) > NORMAL_BAR / 2;
      }
      left_out[i] |= (moves ? 1 : 0);
    }
  }
  return left_out;
}

// Drawn after a depth pre-pass that cut them (rt_material_form_table.hpp): their own discards are not the game's cut. Each beside
// the sibling that cuts for itself, whose cut D2 compares.
constexpr std::array<std::pair<uint32_t, uint32_t>, 6> CUT_BEFORE = {{{0x109870CB, 0x21D2EC72}, {0x22F7372A, 0x1018EC96}, {0x75F9138C, 0xC220BF1E},
                                                                      {0x7B0FF908, 0x39F985CD}, {0x99C223BF, 0x613FCA73}, {0xA196A465, 0x23A8968D}}};

inline Differences Compare(const Shader& shader, const std::vector<Truth>& truth, const std::vector<uint8_t>& left_out, const std::vector<Result>& results) {
  const Compared what = WhatOf(shader);
  const bool skin = (shader.form & MATERIAL_SKIN) != 0;
  const bool grass = (shader.form & MATERIAL_KIND) == MATERIAL_KIND_GRASS;
  Differences differences;
  for (size_t i = 0; i < truth.size(); ++i) {
    if (left_out[i] != 0) {
      ++differences.left_out;
      continue;
    }
    const Truth& a = truth[i];
    const Result& b = results[i];
    const float cut_off = (shader.covers > 0 ? shader.covers : b.cut_off);
    const bool kept = b.alpha >= cut_off && b.alpha < shader.covers_to;
    if (!shader.cut_before && a.written != kept && !(std::abs(b.alpha - cut_off) <= COLOUR_BAR || std::abs(b.alpha - shader.covers_to) <= COLOUR_BAR)) ++differences.cut_wrong;
    if (!a.written) {
      ++differences.cut;
      continue;
    }
    ++differences.texels;
    if (skin) {
      differences.worst_metal = std::max({differences.worst_metal, std::abs(b.roughness - (1.f - StoredGloss(b.gloss))), Largest(b.surface_f0, {b.reflectance, b.reflectance, b.reflectance})});
      // From 0.04 up a share of it counts as metal: its matte colour is D4b's.
      if (b.reflectance < 0.04f) {
        std::array<float, 3> base = {};
        for (size_t c = 0; c < 3; ++c) base[c] = std::min(b.colour[c] / (1.f - b.reflectance), 1.f);
        differences.worst_metal = std::max({differences.worst_metal, b.metalness, Largest(b.base, base)});
      }
    }
    if (grass) {
      const std::array<float, 3> whole = {std::min(b.colour[0], 1.f), std::min(b.colour[1], 1.f), std::min(b.colour[2], 1.f)};
      differences.worst_metal = std::max({differences.worst_metal, Largest(b.f0, {}), Largest(b.surface_f0, {}), b.metalness, std::abs(b.roughness - 1.f), Largest(b.base, whole)});
    }
    if (!what.colours) continue;
    const std::array<float, 6> off = {
        Largest(a.colour, b.colour),
        Largest(a.specular, b.specular),
        what.gloss ? std::abs(a.reflectance - b.reflectance) : 0.f,
        what.f0 ? Largest({a.reflectance * a.specular[0], a.reflectance * a.specular[1], a.reflectance * a.specular[2]}, b.f0) : 0.f,
        what.gloss ? std::abs(a.gloss - b.gloss) : 0.f,
        what.normal ? Degrees(a.normal, b.normal) : 0.f,
    };
    bool wrong = false;
    for (size_t k = 0; k < off.size(); ++k) {
      wrong |= !(off[k] <= (k == 5 ? NORMAL_BAR : COLOUR_BAR));
      differences.worst[k] = (off[k] <= differences.worst[k] ? differences.worst[k] : off[k]);
    }
    differences.wrong += (wrong ? 1 : 0);
  }
  return differences;
}

}  // namespace decode_bench
