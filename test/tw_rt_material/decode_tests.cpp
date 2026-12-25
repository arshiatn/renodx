// rt_material.hlsli's decode against the game's own G-buffer pixel shaders on the GPU (R-2386, the design's section 9). Each of
// the game's writers with a form (rt_material_form_table.hpp; vanilla's and TDD's) draws one triangle over 64 x 64 pixels from
// its pack's bytes (tw_hit_materials/truth.hpp binds it), its inputs made of the words a hit keeps, by the rules of
// rt_material_inputs.hpp, in doubles; decode.hlsl unpacks the same words at the same points.
// D1 every texel the game writes: colour, specular colour, reflectance, F0 and gloss within 2/255, the normal within 1 degree.
//    Left out: texels where the game's own answer moves by more than half of that when each input moves by one part in a million
//    (all to one side, or each to its own), 0.5 % of a writer's at most.
// D2 the alpha cuts where the game's shader cuts; the writers whose depth pre-pass cut them (CUT_BEFORE) have the form of the
//    sibling that cuts; the game cuts something with every other writer that can.
// D3 is RUNS: weather, snow, time, the editor's view without maps, fades.
// D4 skin converts to metalness 0, F0 0.04 and its own gloss (roughness 1 - it as its map stores it, R-3030); grass and the floor to Remix's legacy surface.
// D5 CONTROLS (Fault): each fails on every writer that has the part.
// D6 what the G-buffer does not show: FireWeight of the inputs a hit hands on is the glow in the colour of D1, within 2/255 of the
//    brightest one's; the fire map is read where FireUv of the form it hands on says; an instance dissolves and fades by its words.
// D7 a layer's map that is not on the card (MaterialMissing) leaves the layer out; grass whose writer binds no dissolve map is not
//    cut away. CONTROLS: 0 for the dirt map, 0 for the dissolve map.
// D8 each map is read at the level of its own place: the area it covers as the hit moves. CONTROL: the first UV's level for all.
// L3 the address modes: a texture through the sampler that the four bits beside its number name (address.hlsl), and through the
//    game's own, from UV -2 to 3, within 1/255. CONTROLS: a clamped texture read with wrap; U and V the other way round. A decal
//    array's layer by MaterialTexture is the one D3D reads, slices from -2 to 14 of 5. CONTROL: not held to the last.
// B1 (only with a folder of pair_*.cso, run.ps1 -Old) the decode of the tree given there and this one's, both without rearranged
//    sums: the same numbers, the normal within 1e-6 a component. CONTROLS (pair_formula, pair_turned): a layer left out under a
//    burn of 0.02, not at 0 alone; the trees' burnt map read at no burn alone.
// B3 (with B1) a layer whose factor is 0 is not read: the reads of a decode, before and now.
// decode_tests.exe <the census's packs: the shaders the dump lacks> <the dump of the game's shaders> <decode.cso> <address.cso>
//    [one writer's hash, 0: all] [the folder of B1]
#include "../tw_device.hpp"

#include "../tw_hit_materials/truth.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <optional>

#include "../../src/games/twattila/rt_material_form_table.hpp"

using Microsoft::WRL::ComPtr;
namespace material = twattila::rt_material;
using Vector = std::array<double, 3>;
using Words = std::array<uint32_t, 4>;
using Floats = std::array<float, 4>;

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

constexpr float COLOUR_BAR = 2.f / 255.f;
constexpr float NORMAL_BAR = 1.f;  // degrees
constexpr double MOVE = 1e-6;
constexpr size_t MOVED = 8;  // pictures: all inputs to one side, then each to its own, three times; there and back
constexpr double LEFT_OUT = 0.005;
constexpr float LAYER_BAR = 1e-4f;  // D7
constexpr float LEVEL_BAR = 0.05f;  // D8
constexpr size_t MAPS = MATERIAL_MAPS;
constexpr size_t SLICES = 16;
// The emblem sail's multisampled builds write a literal white (truth_tests.cpp's WHITE): their cut alone is compared.
constexpr std::array<uint32_t, 2> WHITE = {0x8575BBE1, 0xF7E3D5C9};
// These three write no G-buffer of a material: the terrain's rocks add to its sums (rt_terrain_join.hlsli), one writes nothing.
constexpr std::array<uint32_t, 3> NO_MATERIAL = {0x17F0F5DC, 0x41741DC5, 0x3FE6A9E7};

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
  uint32_t tinted = 0;  // 1 to 3: the layer that the instance's own colour takes; 0: none, the faction's stay
  float burn = -1;      // from 0 on: the instance's, with no blood on it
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
    {.rain = false, .snow = 0.05f, .time = EARLY},  // the snow's cover 0 on part of a picture
});

enum class Fault : uint8_t {
  NONE,
  NO_FACTION,
  NO_DECAL,
  NO_DIRT,
  NO_BLOOD,
  NO_FIRE,
  NO_RAIN,
  NO_SNOW,
  REFLECTANCE_ONE,
  F0_WITHOUT_REFLECTANCE,
  OTHER_TIME,
  MADE_BITANGENT,
  MAPS_ONE_OFF,
  BLACK_FACTIONS,
  OTHER_INSTANCE,
  RAIN_WITH_ANY_WEATHER,
  WHOLE_FAR_TREES,
  COUNT,
};
constexpr std::array<const char*, static_cast<size_t>(Fault::COUNT)> FAULT_NAMES = {
    "none", "no faction colours", "no decal", "no dirt", "no blood", "no fire", "no rain", "no snow", "reflectance 1", "F0 without the reflectance",
    "the other run's time", "a bitangent made of the other two", "the maps one off", "faction colours 0", "another instance's values",
    "rain with any weather", "far trees whole beside the camera"};

// decode.hlsl's.
constexpr uint32_t MUTANT_BITANGENT = 1;
constexpr uint32_t MUTANT_REFLECTANCE = 2;
constexpr uint32_t MUTANT_F0 = 3;
constexpr uint32_t MUTANT_FIRE = 4;
constexpr uint32_t MUTANT_HALF_FIRE = 5;
constexpr uint32_t MUTANT_LEVELS = 6;
// Beside a map's number + 1: the game binds nothing to it, else it is not on the card; its texels are 0, whatever it is.
constexpr uint32_t MISSING_UNBOUND = 0x100;
constexpr uint32_t MISSING_ZERO = 0x200;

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
};
static_assert(sizeof(Parameters) == 65 * 16);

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

static float Random(std::mt19937* rng, float low, float high) { return std::uniform_real_distribution<float>(low, high)(*rng); }

static Vector Normalized(const Vector& v) {
  const double length = std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
  return {v[0] / length, v[1] / length, v[2] / length};
}

static uint32_t Bits(double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); }
static double Number(uint32_t word) { return std::bit_cast<float>(word); }

static uint32_t Octahedral(const Vector& v) {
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

static Vector FromOctahedral(uint32_t word) {
  const double x = double(static_cast<int16_t>(word & 0xFFFF)) / 32767;
  const double y = double(static_cast<int16_t>(word >> 16)) / 32767;
  const double z = 1 - std::abs(x) - std::abs(y);
  if (z >= 0) return Normalized({x, y, z});
  return Normalized({(1 - std::abs(y)) * (x >= 0 ? 1 : -1), (1 - std::abs(x)) * (y >= 0 ? 1 : -1), z});
}

// A 16-bit float of a number of size 2^-14 to 2, and back.
static uint32_t Half(double value) {
  if (std::abs(value) < 0.0001) return 0;
  int exponent = 0;
  const double fraction = std::frexp(std::abs(value), &exponent);
  const auto code = static_cast<uint32_t>(((exponent + 14) << 10) + std::lround((fraction - 0.5) * 2048));
  return code | (value < 0 ? 0x8000u : 0u);
}
static double FromHalf(uint32_t code) {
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
static std::array<double, 12> SkewedRows(std::mt19937* rng) {
  std::array<double, 12> rows = {};
  const bool mirrored = ((*rng)() & 1) != 0;
  for (size_t row = 0; row < 3; ++row) {
    for (size_t i = 0; i < 4; ++i) rows[(row * 4) + i] = static_cast<float>((row == i ? (mirrored && row == 0 ? -1.2 : 1.2) : 0) + Random(rng, -0.35f, 0.35f));
  }
  return rows;
}

// The instance's word that says how much it burns.
static std::optional<size_t> BurnWord(material::Layout layout) {
  switch (layout) {
    case material::Layout::RIGID:     return 8;
    case material::Layout::UNIT:      return 6;
    case material::Layout::CLOTH:     return 10;
    case material::Layout::BRANCH:
    case material::Layout::LEAF:      return 2;
    case material::Layout::GRASS:
    case material::Layout::ROPE:      return 0;
    case material::Layout::BILLBOARD: return 3;
    default:                          return std::nullopt;
  }
}

static Case MakeCase(material::Layout layout, const Run& run, std::mt19937* rng) {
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
    if (const auto word = BurnWord(layout)) set(*word, run.burn);
    if (layout == material::Layout::RIGID) set(11, 0);
    if (layout == material::Layout::UNIT) set(7, 0);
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

static Vector TurnedVector(const material::Input& input, const Case& made, size_t corner) {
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

static float Degrees(const std::array<float, 3>& a, const std::array<float, 3>& b) {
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

  [[nodiscard]] bool Made() const { return kernel_ && maps_view_ && results_view_ && target_staging_.back(); }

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
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) {
      ComPtr<ID3D11SamplerState> bound;
      context_->PSGetSamplers(slot, 1, bound.GetAddressOf());
      if (!bound) continue;
      D3D11_SAMPLER_DESC bound_desc = {};
      bound->GetDesc(&bound_desc);
      if (!D3D11_DECODE_IS_COMPARISON_FILTER(bound_desc.Filter)) context_->PSSetSamplers(slot, 1, sampler_.GetAddressOf());
    }
    context_->CSSetShader(kernel_.Get(), nullptr, 0);
    context_->CSSetShaderResources(0, 1, maps_view_.GetAddressOf());
    context_->CSSetSamplers(0, 1, sampler_.GetAddressOf());
    context_->CSSetConstantBuffers(0, 1, parameters_.GetAddressOf());
    context_->CSSetUnorderedAccessViews(0, 1, results_view_.GetAddressOf(), nullptr);
    return true;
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

  std::vector<Truth> ReadTruth(size_t which, bool skin) {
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

  // `kernel`: another build of decode.hlsl than this program's.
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
  }

  ID3D11Device* device_;
  ID3D11DeviceContext* context_;
  truth::Painter painter_;
  ComPtr<ID3D11ComputeShader> kernel_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11ShaderResourceView> maps_view_;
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
static Compared WhatOf(const Shader& shader) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  const bool grass = kind == MATERIAL_KIND_GRASS;  // its gloss and reflectance are blend weights
  return {.normal = kind != MATERIAL_KIND_BLEND && kind != MATERIAL_KIND_IMPOSTER && (shader.form & MATERIAL_UNLIT) == 0,
          .f0 = !grass && (shader.form & MATERIAL_SKIN) == 0,
          .gloss = !grass,
          .colours = std::ranges::find(WHITE, shader.hash) == WHITE.end()};
}

static float Largest(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  float largest = 0;
  // (A number that is none is the largest of all.)
  for (size_t i = 0; i < 3; ++i) largest = (std::abs(a[i] - b[i]) <= largest ? largest : std::isnan(a[i] - b[i]) ? 1e9f : std::abs(a[i] - b[i]));
  return largest;
}

// A gloss as its map stores it, of what the map's sRGB view reads there.
static float StoredGloss(float gloss) { return (gloss <= 0.0031308f) ? (12.92f * gloss) : ((1.055f * std::pow(gloss, 1.f / 2.4f)) - 0.055f); }

// Remix's legacy surface, of the floor and of grass [NV: rtx_materials.h:631-638]: roughness 0.7, metalness 0.1.
static float LegacyOff(const Result& result) {
  std::array<float, 3> f0 = {};
  for (size_t c = 0; c < 3; ++c) f0[c] = 0.04f + (0.1f * (result.colour[c] - 0.04f));
  return std::max({std::abs(result.roughness - 0.7f), std::abs(result.metalness - 0.1f), Largest(result.base, result.colour), Largest(result.surface_f0, f0)});
}

static std::vector<uint8_t> LeftOut(const Shader& shader, const std::vector<Truth>& truth, const std::array<std::vector<Truth>, MOVED>& moved) {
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

static Differences Compare(const Shader& shader, const std::vector<Truth>& truth, const std::vector<uint8_t>& left_out, const std::vector<Result>& results) {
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
      differences.worst_metal = std::max({differences.worst_metal, std::abs(b.metalness), std::abs(b.roughness - (1.f - StoredGloss(b.gloss))), Largest(b.surface_f0, {0.04f, 0.04f, 0.04f}),
                                          Largest(b.base, b.colour)});
    }
    if (grass) differences.worst_metal = std::max({differences.worst_metal, Largest(b.f0, {}), LegacyOff(b)});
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

// Whether the writer has the part a fault takes, in this run.
static bool Applies(Fault fault, const Shader& shader, const Run& run) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  const auto has = [&](uint32_t layer) { return (shader.form & layer) != 0; };
  const bool object = kind == MATERIAL_KIND_RIGID || kind == MATERIAL_KIND_UNIT;
  const bool tree = kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF;
  const bool white = std::ranges::find(WHITE, shader.hash) != WHITE.end();
  const bool burns = has(MATERIAL_FIRE) || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_ROPE;
  const bool lit = !has(MATERIAL_UNLIT);
  switch (fault) {
    case Fault::NO_FACTION:
    case Fault::BLACK_FACTIONS:  return has(MATERIAL_FACTION);
    case Fault::NO_DECAL:        return has(MATERIAL_DECAL);
    case Fault::NO_DIRT:         return has(MATERIAL_DIRT) || has(MATERIAL_TILED_DIRT);
    case Fault::NO_BLOOD:        return has(MATERIAL_BLOOD);
    case Fault::NO_FIRE:         return burns || kind == MATERIAL_KIND_BILLBOARD;
    case Fault::NO_RAIN:         return run.rain && (has(MATERIAL_RAIN) || tree);
    case Fault::NO_SNOW:         return run.snow == 1.f && run.snows_on_it && (has(MATERIAL_SNOW) || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_BILLBOARD);
    case Fault::REFLECTANCE_ONE: return !white && kind != MATERIAL_KIND_GRASS;
    // (No specular colour, no difference.)
    case Fault::F0_WITHOUT_REFLECTANCE:
      return !white && lit && !has(MATERIAL_SKIN) && (object || tree || kind == MATERIAL_KIND_CLOTH || kind == MATERIAL_KIND_ROPE || kind == MATERIAL_KIND_IMPOSTER
                                                    || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_TREE || has(MATERIAL_SYMBOL));
    case Fault::OTHER_TIME:      return burns || has(MATERIAL_WIND) || (run.rain && has(MATERIAL_RAIN) && !has(MATERIAL_TDD_WEATHER));
    case Fault::MADE_BITANGENT:  return lit && (object || tree || kind == MATERIAL_KIND_CAMPAIGN_TREE);
    case Fault::MAPS_ONE_OFF:    return true;
    case Fault::RAIN_WITH_ANY_WEATHER: return run.other_weather && (has(MATERIAL_RAIN) || tree);
    case Fault::WHOLE_FAR_TREES: return has(MATERIAL_CAMERA_CUT);
    // (The unlit limbs and the texture-less plants, cloth, sails and imposters read none.)
    case Fault::OTHER_INSTANCE:  return lit && (object || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_ROPE || kind == MATERIAL_KIND_BILLBOARD
                                               || kind == MATERIAL_KIND_BLEND || kind == MATERIAL_KIND_CAMPAIGN_TREE);
    default:                     return false;
  }
}

static Parameters Faulty(Fault fault, const Shader& shader, Parameters parameters, const Case& other) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  switch (fault) {
    case Fault::NO_FACTION:  parameters.form &= ~MATERIAL_FACTION; break;
    case Fault::NO_DECAL:    parameters.form &= ~MATERIAL_DECAL; break;
    case Fault::NO_DIRT:     parameters.form &= ~(MATERIAL_DIRT | MATERIAL_TILED_DIRT); break;
    case Fault::NO_BLOOD:    parameters.form &= ~MATERIAL_BLOOD; break;
    case Fault::NO_FIRE:
      if ((shader.form & MATERIAL_FIRE) != 0) {
        parameters.form &= ~(MATERIAL_FIRE | MATERIAL_WIND);
      } else {
        parameters.instance[kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF ? 2 : kind == MATERIAL_KIND_BILLBOARD ? 3 : 0] = 0;
      }
      break;
    case Fault::NO_RAIN:                parameters.rain = 0; break;
    case Fault::RAIN_WITH_ANY_WEATHER:  parameters.rain = 1; break;
    case Fault::WHOLE_FAR_TREES:        parameters.tree_end = 0; break;
    case Fault::NO_SNOW:                parameters.snow = 0; break;
    case Fault::REFLECTANCE_ONE:        parameters.mutant = MUTANT_REFLECTANCE; break;
    case Fault::F0_WITHOUT_REFLECTANCE: parameters.mutant = MUTANT_F0; break;
    case Fault::OTHER_TIME:             parameters.time = (parameters.time == EARLY ? LATE : EARLY); break;
    case Fault::MADE_BITANGENT:         parameters.mutant = MUTANT_BITANGENT; break;
    case Fault::MAPS_ONE_OFF:           parameters.map_shift = 1; break;
    case Fault::BLACK_FACTIONS:         parameters.faction = {}; break;
    case Fault::OTHER_INSTANCE:         parameters.instance = other.instance; break;
    default: break;
  }
  return parameters;
}

// D6. A decode of MUTANT_FIRE (MUTANT_HALF_FIRE: the control) against the glow, the fire map's place and the instance's words.
struct Hidden {
  size_t glowing = 0;
  float glow = 0;
  float place = 0;
  float words = 0;
};
static Hidden CompareHidden(const Shader& shader, const Parameters& parameters, const std::vector<Result>& results) {
  const bool rigid = (shader.form & MATERIAL_KIND) == MATERIAL_KIND_RIGID;
  const bool shows_maps = parameters.untextured == 0 || (shader.form & MATERIAL_UNLIT) != 0;
  Hidden hidden;
  for (const Result& result : results) {
    if (result.normal[2] != 0 && result.colour[2] == 0) {
      const float off = std::abs(result.colour[0] - result.colour[1]);
      hidden.glow = (off <= hidden.glow ? hidden.glow : off);
      hidden.glowing += (result.colour[0] > 0.01f ? 1 : 0);
    }
    hidden.place = std::max(hidden.place, result.normal[0]);
    const bool dissolves = rigid && parameters.dissolves != 0 && shows_maps;
    hidden.words = std::max(hidden.words, std::abs(result.alpha - (dissolves ? 1.f : 0.f)));
    if (dissolves) hidden.words = std::max(hidden.words, std::abs(result.normal[1] - (std::floor(static_cast<float>(Number(parameters.instance[3]))) * 0.001f)));
  }
  return hidden;
}
// The run's parameters without weather and the campaign's colours.
static Parameters HiddenParameters(const Shader& shader, Parameters parameters, uint32_t mutant) {
  const bool unit = (shader.form & MATERIAL_KIND) == MATERIAL_KIND_UNIT;
  parameters.mutant = mutant;
  parameters.rain = 0;
  parameters.snow = 0;
  if (unit) {
    for (const size_t word : {4, 5, 7}) parameters.instance[word] = 0;
  } else if ((shader.form & MATERIAL_KIND) == MATERIAL_KIND_RIGID) {
    for (const size_t word : {9, 10}) parameters.instance[word] = 0;
  }
  return parameters;
}

// D7. The maps whose layer is out when they are not there, and the layer. (Not a unit's skin's faction mask: it has a fourth colour
// over it.)
constexpr std::array<std::pair<uint32_t, uint32_t>, 7> LAYER_MAPS = {{{MATERIAL_MAP_COLOUR_MASK, MATERIAL_FACTION}, {MATERIAL_MAP_DECAL_MASK, MATERIAL_DECAL},
                                                                      {MATERIAL_MAP_DECAL_DIFFUSE, MATERIAL_DECAL}, {MATERIAL_MAP_DECAL_DIFFUSES, MATERIAL_DECAL},
                                                                      {MATERIAL_MAP_DIRT, MATERIAL_DIRT}, {MATERIAL_MAP_DIRT_MASK, MATERIAL_DIRT},
                                                                      {MATERIAL_MAP_BLOOD, MATERIAL_BLOOD}}};
// The largest difference of two decodes in what the lights read.
static float Apart(const std::vector<Result>& a, const std::vector<Result>& b) {
  float largest = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    const float off = std::max({Largest(a[i].colour, b[i].colour), Largest(a[i].specular, b[i].specular), Largest(a[i].normal, b[i].normal), std::abs(a[i].gloss - b[i].gloss),
                                std::abs(a[i].reflectance - b[i].reflectance)});
    largest = (off <= largest ? largest : off);
  }
  return largest;
}

// B1. The texels where two decodes differ in a number, the normal by more than 1e-6 a component.
static size_t OtherTexels(const std::vector<Result>& a, const std::vector<Result>& b) {
  using Numbers = std::array<float, sizeof(Result) / sizeof(float)>;
  constexpr size_t NORMAL = offsetof(Result, normal) / sizeof(float);
  size_t other = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    const auto left = std::bit_cast<Numbers>(a[i]);
    const auto right = std::bit_cast<Numbers>(b[i]);
    bool same = true;
    for (size_t k = 0; k < left.size(); ++k) {
      const bool is_normal = k >= NORMAL && k < NORMAL + 3;
      same = same && (left[k] == right[k] || (std::isnan(left[k]) && std::isnan(right[k])) || (is_normal && std::abs(left[k] - right[k]) <= 1e-6f));
    }
    other += (same ? 0 : 1);
  }
  return other;
}

// L3. The game's sampler as a capture finds it at a draw: its description.
static void CheckAddresses(ID3D11Device* device, ID3D11DeviceContext* context, const std::vector<uint8_t>& code) {
  constexpr UINT SIDE = 8;
  constexpr std::array<const char*, 4> MODES = {"wrap", "mirror", "clamp", "border"};
  std::mt19937 rng(3);
  std::vector<uint32_t> texels(size_t{SIDE} * SIDE);
  for (uint32_t& texel : texels) texel = static_cast<uint32_t>(rng());
  const D3D11_TEXTURE2D_DESC texture_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA texture_init = {texels.data(), SIDE * 4, 0};
  const D3D11_BUFFER_DESC results_desc = {truth::TEXELS * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
  const D3D11_BUFFER_DESC staging_desc = {truth::TEXELS * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  const D3D11_BUFFER_DESC parameters_desc = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  ComPtr<ID3D11ComputeShader> kernel;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11Texture2D> layers;
  ComPtr<ID3D11ShaderResourceView> layers_view;
  ComPtr<ID3D11Buffer> results;
  ComPtr<ID3D11UnorderedAccessView> results_view;
  ComPtr<ID3D11Buffer> staging;
  ComPtr<ID3D11Buffer> parameters;
  device->CreateComputeShader(code.data(), code.size(), nullptr, kernel.GetAddressOf());
  device->CreateTexture2D(&texture_desc, &texture_init, texture.GetAddressOf());
  device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  constexpr std::array<uint32_t, 5> LAYERS = {0, 1, 2, 3, 4};  // each its own number
  const D3D11_TEXTURE2D_DESC layers_desc = {1, 1, 1, static_cast<UINT>(LAYERS.size()), DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  std::array<D3D11_SUBRESOURCE_DATA, LAYERS.size()> layers_init = {};
  for (size_t i = 0; i < LAYERS.size(); ++i) layers_init[i] = {&LAYERS[i], 4, 0};
  device->CreateTexture2D(&layers_desc, layers_init.data(), layers.GetAddressOf());
  device->CreateShaderResourceView(layers.Get(), nullptr, layers_view.GetAddressOf());
  device->CreateBuffer(&results_desc, nullptr, results.GetAddressOf());
  device->CreateUnorderedAccessView(results.Get(), nullptr, results_view.GetAddressOf());
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  device->CreateBuffer(&parameters_desc, nullptr, parameters.GetAddressOf());
  const auto sampler = [&](uint32_t u, uint32_t v) {
    const std::array<float, 4> border = {};
    const CD3D11_SAMPLER_DESC desc(D3D11_FILTER_MIN_MAG_MIP_LINEAR, static_cast<D3D11_TEXTURE_ADDRESS_MODE>(u), static_cast<D3D11_TEXTURE_ADDRESS_MODE>(v), D3D11_TEXTURE_ADDRESS_WRAP, 0, 1,
                                   D3D11_COMPARISON_NEVER, border.data(), 0, D3D11_FLOAT32_MAX);
    ComPtr<ID3D11SamplerState> made;
    device->CreateSamplerState(&desc, made.GetAddressOf());
    return made;
  };
  // The helper's samplers: U by the number's low two bits, V by its high two.
  std::array<ComPtr<ID3D11SamplerState>, MATERIAL_SAMPLERS> owned;
  std::array<ID3D11SamplerState*, MATERIAL_SAMPLERS> samplers = {};
  for (uint32_t i = 0; i < MATERIAL_SAMPLERS; ++i) {
    owned[i] = sampler((i & 3) + 1, (i >> 2) + 1);
    samplers[i] = owned[i].Get();
  }
  context->ClearState();
  context->CSSetShader(kernel.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 2> views = {view.Get(), layers_view.Get()};
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSSetConstantBuffers(0, 1, parameters.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, results_view.GetAddressOf(), nullptr);
  const auto read = [&](uint32_t word, ID3D11SamplerState* game, uint32_t array = 0) {
    context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    if (game != nullptr) context->CSSetSamplers(0, 1, &game);
    const std::array<uint32_t, 4> values = {word, game != nullptr ? 1u : 0u, array, 0};
    context->UpdateSubresource(parameters.Get(), 0, nullptr, values.data(), 0, 0);
    context->Dispatch(truth::SIDE / 8, truth::SIDE / 8, 1);
    context->CopyResource(staging.Get(), results.Get());
    std::vector<Floats> texels_read(truth::TEXELS);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(texels_read.data(), mapped.pData, texels_read.size() * sizeof(Floats));
      context->Unmap(staging.Get(), 0);
    }
    return texels_read;
  };
  const auto apart = [](const std::vector<Floats>& a, const std::vector<Floats>& b) {
    float largest = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      for (size_t c = 0; c < 4; ++c) largest = std::max(largest, std::abs(a[i][c] - b[i][c]));
    }
    return largest;
  };
  constexpr float BAR = 1.f / 255.f;
  float worst = 0;
  float wrapped = 1;  // the least that a clamped texture read with wrap is off
  float swapped = 1;
  std::string which;
  for (uint32_t u = 1; u <= 4; ++u) {
    for (uint32_t v = 1; v <= 4; ++v) {
      const auto made = sampler(u, v);
      D3D11_SAMPLER_DESC found = {};
      made->GetDesc(&found);
      const auto game = read(0, made.Get());
      const float off = apart(game, read(material::PackMaterialTexture(77, found.AddressU, found.AddressV, 1), nullptr));
      worst = std::max(worst, off);
      if (off > BAR) which += std::format(" {}-{}", MODES[u - 1], MODES[v - 1]);
      if (u == D3D11_TEXTURE_ADDRESS_CLAMP || v == D3D11_TEXTURE_ADDRESS_CLAMP) {
        wrapped = std::min(wrapped, apart(game, read(material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 1), nullptr)));
      }
      if (u != v) swapped = std::min(swapped, apart(game, read(material::PackMaterialTexture(77, found.AddressV, found.AddressU, 1), nullptr)));
    }
  }
  Check(worst <= BAR && kernel && view && results_view, std::format("L3 16 pairs of address modes against the game's own sampler: {:.4f} off at most{}", worst, which));
  Check(wrapped > BAR, std::format("L3 control, a clamped texture read with wrap: {:.2f} off at least", wrapped));
  Check(swapped > BAR, std::format("L3 control, U and V the other way round: {:.2f} off at least", swapped));
  // x: the layer that the game's array is read at, y: MaterialTexture's, z: without its limit; w: of the two numbers that are none.
  size_t other_layers = 0;
  size_t past = 0;
  for (const Floats& slice : read(material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, static_cast<uint32_t>(LAYERS.size())), nullptr, 1)) {
    other_layers += (slice[0] != slice[1] || slice[3] != 0 ? 1 : 0);
    past += (slice[0] != slice[2] ? 1 : 0);
  }
  constexpr uint32_t CLAMPED = material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 1);
  constexpr bool CLAMPS = material::PackMaterialTexture(77, 0, 0, 1) == CLAMPED && material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_MIRROR_ONCE, D3D11_TEXTURE_ADDRESS_MIRROR_ONCE, 1) == CLAMPED;
  Check(other_layers == 0 && CLAMPS && layers_view, std::format("L3 {} slices of an array of {}: another layer than D3D11's {} times; no sampler clamps", truth::TEXELS, LAYERS.size(), other_layers));
  Check(past > 0, std::format("L3 control, the slice without the array's limit: another layer {} times", past));
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::filesystem::path packs = argv[1];
  const std::filesystem::path dump = argv[2];
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))) {
    std::printf("FAIL no device\n");
    return 1;
  }
  Bench bench(device.Get(), context.Get(), Load(argv[3]));
  if (!bench.Made()) {
    std::printf("FAIL the kernel or its buffers\n");
    return 1;
  }
  // (One writer alone, by its hash: for a look at its differences.)
  const uint32_t only = (argc > 5 ? static_cast<uint32_t>(std::strtoul(argv[5], nullptr, 16)) : 0);
  // B1 and B3: the other tree's decode, this one's, and this one's with a fault each.
  constexpr std::array<const char*, 4> PAIR = {"pair_old.cso", "pair_new.cso", "pair_formula.cso", "pair_turned.cso"};
  std::array<ComPtr<ID3D11ComputeShader>, PAIR.size()> pair;
  const bool has_pair = argc > 6;
  for (size_t i = 0; i < pair.size() && has_pair; ++i) {
    const auto code = Load(std::filesystem::path(argv[6]) / PAIR[i]);
    if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, pair[i].GetAddressOf()))) {
      std::printf("FAIL no %s\n", PAIR[i]);
      return 1;
    }
  }
  size_t pair_decodes = 0;
  size_t other_texels = 0;
  size_t formula_writers = 0;
  size_t turned_writers = 0;
  size_t trees = 0;
  size_t leaves = 0;
  size_t wrong_reads = 0;
  const ULONGLONG start = GetTickCount64();
  size_t compared = 0;
  size_t floor = 0;
  size_t failed_bind = 0;
  size_t wrong_writers = 0;
  size_t cut_writers = 0;
  size_t uncut_writers = 0;  // that can cut, but the game never did
  size_t loose_writers = 0;  // more left out than LEFT_OUT
  size_t metal_writers = 0;
  size_t empty_writers = 0;
  size_t fires = 0;
  Hidden hidden;
  float least_control = 1e9f;
  size_t left_layers = 0;  // D7
  float layer_off = 0;
  float least_tilt = 1e9f;
  size_t kept_grass = 0;
  size_t control_grass = 0;
  double level_reads = 0;  // D8
  float level_off = 0;
  size_t scaled_writers = 0;
  size_t unscaled_reads = 0;  // of them, with no map that is off by the first UV's level
  double most_left_out = 0;
  std::array<size_t, static_cast<size_t>(Fault::COUNT)> tried = {};
  std::array<std::vector<uint32_t>, static_cast<size_t>(Fault::COUNT)> missed;
  std::map<uint32_t, Differences> kinds;
  std::map<uint32_t, size_t> printed;  // by form
  for (const auto& [hash, form] : material::WRITER_FORMS) {
    if ((form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR) {
      ++floor;
      continue;
    }
    if (only != 0 && hash != only) continue;
    std::vector<uint8_t> code;
    for (const char* model : {"4_0", "4_1", "5_0"}) {
      const std::string name = std::format("0x{:08X}.ps_{}.cso", hash, model);
      for (const auto& folder : {dump, packs / "twattila" / "cso", packs / "twattila_tdd" / "cso"}) {
        if (code.empty() && std::filesystem::exists(folder / name)) code = Load(folder / name);
      }
    }
    Shader shader;
    std::string error;
    if (code.empty() || !bench.Bind(hash, form, code, &shader, &error)) {
      ++failed_bind;
      std::printf("  0x%08X not drawn: %s\n", hash, error.c_str());
      continue;
    }
    ++compared;
    shader.cut_before = std::ranges::find(CUT_BEFORE, hash, &std::pair<uint32_t, uint32_t>::first) != CUT_BEFORE.end();
    float first_level_off = 0;
    Differences all;
    std::array<bool, static_cast<size_t>(Fault::COUNT)> applied = {};
    std::array<bool, static_cast<size_t>(Fault::COUNT)> caught = {};
    std::string line;
    bool formula_caught = false;
    bool turned_caught = false;
    for (size_t r = 0; r < RUNS.size(); ++r) {
      Run run = RUNS[r];
      run.tinted = static_cast<uint32_t>(r % 4);
      std::mt19937 rng((static_cast<uint32_t>(r + 1) * 7919u) ^ hash);
      const Case made = MakeCase(shader.layout, run, &rng);
      const auto constants = Bench::MakeConstants(shader, run, made, &rng);
      const Parameters parameters = Bench::MakeParameters(shader, made, constants);
      std::array<Floats, 96> values = {};
      if (!Bench::MakeValues(shader, made, parameters, &values, &error)) {
        ++failed_bind;
        std::printf("  0x%08X reads inputs without words:%s\n", hash, error.c_str());
        break;
      }
      bench.DrawTruth(0, values, shader, constants, 0, 0);
      for (uint32_t i = 0; i < MOVED; ++i) bench.DrawTruth(i + 1, values, shader, constants, (i & 1) == 0 ? 1 : -1, i / 2);
      const auto results = bench.Decode(parameters);
      const auto truth = bench.ReadTruth(0, shader.skin);
      std::array<std::vector<Truth>, MOVED> moved;
      for (size_t i = 0; i < MOVED; ++i) moved[i] = bench.ReadTruth(i + 1, shader.skin);
      const auto left_out = LeftOut(shader, truth, moved);
      const Differences differences = Compare(shader, truth, left_out, results);
      all.Add(differences);
      if (differences.wrong != 0 || differences.cut_wrong != 0) {
        line += std::format(" run {}: {} of {}, {} cuts, off {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.1f};", r, differences.wrong, differences.texels, differences.cut_wrong,
                            differences.worst[0], differences.worst[1], differences.worst[2], differences.worst[3], differences.worst[4], differences.worst[5]);
      }
      if (only != 0) {
        for (size_t i = 0, shown = 0; i < truth.size() && shown < 4; ++i) {
          const Differences one = Compare(shader, {truth[i]}, {left_out[i]}, {results[i]});
          if (one.wrong + one.cut_wrong == 0) continue;
          ++shown;
          const Truth& a = truth[i];
          const Result& b = results[i];
          std::printf("  run %zu texel %zu written %d\n    game colour %.4f %.4f %.4f spec %.4f %.4f %.4f refl %.4f gloss %.4f normal %.3f %.3f %.3f\n"
                      "    ours colour %.4f %.4f %.4f spec %.4f %.4f %.4f refl %.4f gloss %.4f normal %.3f %.3f %.3f alpha %.4f\n",
                      r, i, a.written ? 1 : 0, a.colour[0], a.colour[1], a.colour[2], a.specular[0], a.specular[1], a.specular[2], a.reflectance, a.gloss, a.normal[0],
                      a.normal[1], a.normal[2], b.colour[0], b.colour[1], b.colour[2], b.specular[0], b.specular[1], b.specular[2], b.reflectance, b.gloss, b.normal[0],
                      b.normal[1], b.normal[2], b.alpha);
        }
      }
      if (has_pair) {
        const auto old = bench.Decode(parameters, pair[0].Get());
        const size_t other = OtherTexels(old, bench.Decode(parameters, pair[1].Get()));
        ++pair_decodes;
        other_texels += other;
        if (other != 0 && printed[form]++ < 2) std::printf("  0x%08X run %zu: %zu texels are not the other tree's\n", hash, r, other);
        turned_caught |= OtherTexels(old, bench.Decode(parameters, pair[3].Get())) != 0;
        const auto word = BurnWord(shader.layout);
        if (run.burn == 0.f && word) {
          Parameters burning = parameters;
          burning.instance[*word] = Bits(0.019);
          burning.grass_near[0] = 40;  // every point is farther off: grass without its near detail
          const auto old_burning = bench.Decode(burning, pair[0].Get());
          ++pair_decodes;
          other_texels += OtherTexels(old_burning, bench.Decode(burning, pair[1].Get()));
          formula_caught |= OtherTexels(old_burning, bench.Decode(burning, pair[2].Get())) != 0;
        }
        // The reads of the building most seen and of the leaves, dry.
        const bool leaf = (form & MATERIAL_KIND) == MATERIAL_KIND_LEAF;
        if (r == 0 && (hash == 0x066ED02C || leaf)) {
          const auto reads = [&](double burn, size_t kernel) {
            Parameters counted = parameters;
            counted.mutant = MUTANT_LEVELS;
            counted.instance[*word] = Bits(burn);
            const auto results = bench.Decode(counted, pair[kernel].Get());
            const auto [least, most] = std::ranges::minmax(results, {}, [](const Result& result) { return result.normal[0]; });
            return least.normal[0] == most.normal[0] ? static_cast<int>(least.normal[0]) : -1;
          };
          const std::array<int, 4> counts = {reads(0, 0), reads(0, 1), reads(0.3, 0), reads(0.3, 1)};
          const std::array<int, 4> expected = (leaf ? std::array{8, 5, 8, 8} : std::array{7, 5, 7, 7});
          leaves += (leaf ? 1 : 0);
          wrong_reads += (counts == expected ? 0 : 1);
          std::printf("  0x%08X reads: %d -> %d at burn 0, %d -> %d at 0.3 (-1: not one number for all points)\n", hash, counts[0], counts[1], counts[2], counts[3]);
        }
      }
      const Hidden shown = CompareHidden(shader, parameters, bench.Decode(HiddenParameters(shader, parameters, MUTANT_FIRE)));
      hidden = {hidden.glowing + shown.glowing, std::max(hidden.glow, shown.glow), std::max(hidden.place, shown.place), std::max(hidden.words, shown.words)};
      if (r == 0 && shown.glowing > 0) {
        ++fires;
        least_control = std::min(least_control, CompareHidden(shader, parameters, bench.Decode(HiddenParameters(shader, parameters, MUTANT_HALF_FIRE))).glow);
      }
      for (const auto& [map, layer] : LAYER_MAPS) {
        const bool fourth = map == MATERIAL_MAP_COLOUR_MASK && (form & MATERIAL_BODY) != 0;
        if (r != 0 || (form & layer) == 0 || fourth || shader.map.Slot(static_cast<material::Role>(map)) == material::NO_SLOT) continue;
        Parameters other = parameters;
        // (Burning cloth: the dirt's layer makes the map's normal a unit one before the wind's is added to it. The same without dirt
        // is the game's picture where the mask is 0.)
        if (map == MATERIAL_MAP_DIRT && (form & MATERIAL_WIND) != 0) {
          other.missing = (MATERIAL_MAP_DIRT_MASK + 1) | MISSING_ZERO;
        } else if (map != MATERIAL_MAP_DIRT_MASK || (form & MATERIAL_WIND) == 0) {
          other.form &= ~layer;
        } else {
          continue;
        }
        const auto without = bench.Decode(other);
        other = parameters;
        other.missing = map + 1;
        const float off = Apart(bench.Decode(other), without);
        ++left_layers;
        layer_off = std::max(layer_off, off);
        if (off > LAYER_BAR && printed[form]++ < 2) std::printf("  0x%08X without its map %u: %.4f off the form without the layer\n", hash, map, off);
        if (map != MATERIAL_MAP_DIRT) continue;
        other.missing |= MISSING_ZERO;
        const auto tilted = bench.Decode(other);
        float most = 0;
        for (size_t i = 0; i < tilted.size(); ++i) most = std::max(most, Degrees(tilted[i].normal, without[i].normal));
        least_tilt = std::min(least_tilt, most);
      }
      if ((form & MATERIAL_KIND) == MATERIAL_KIND_GRASS && shader.cut_before) {
        const auto kept = [&](uint32_t missing) {
          Parameters other = parameters;
          other.missing = missing;
          other.instance[0] = 0;  // not burning: fire fills the pattern
          const auto grass = bench.Decode(other);
          return static_cast<size_t>(std::ranges::count_if(grass, [](const Result& result) { return result.alpha >= result.cut_off; }));
        };
        kept_grass += kept((MATERIAL_MAP_DISSOLVE + 1) | MISSING_UNBOUND);
        control_grass += kept((MATERIAL_MAP_DISSOLVE + 1) | MISSING_ZERO);
      }
      Parameters stepped = parameters;
      stepped.mutant = MUTANT_LEVELS;
      for (const Result& result : bench.Decode(stepped)) {
        level_reads += result.colour[2];
        if (!(result.colour[0] <= LEVEL_BAR) && printed[form]++ < 2) std::printf("  0x%08X run %zu: map %.0f is read %.2f levels off\n", hash, r, result.alpha, result.colour[0]);
        level_off = (result.colour[0] <= level_off ? level_off : result.colour[0]);
        first_level_off = std::max(first_level_off, result.colour[1]);
      }
      std::mt19937 other_rng((static_cast<uint32_t>(r + 1) * 104729u) ^ hash);
      Run other_run = RUNS[(r + 1) % RUNS.size()];
      other_run.highlight = (run.highlight == 0 ? 0.3f : 0.f);
      const Case other = MakeCase(shader.layout, other_run, &other_rng);
      for (size_t f = 1; f < caught.size(); ++f) {
        const auto fault = static_cast<Fault>(f);
        if (caught[f] || !Applies(fault, shader, run)) continue;
        applied[f] = true;
        const Differences faulty = Compare(shader, truth, left_out, bench.Decode(Faulty(fault, shader, parameters, other)));
        caught[f] = double(faulty.wrong + faulty.cut_wrong) > LEFT_OUT * double(truth::TEXELS);
      }
    }
    for (size_t f = 1; f < caught.size(); ++f) {
      tried[f] += (applied[f] ? 1 : 0);
      if (applied[f] && !caught[f]) missed[f].push_back(hash);
    }
    formula_writers += (formula_caught ? 1 : 0);
    const uint32_t tree_kind = form & MATERIAL_KIND;
    if (tree_kind == MATERIAL_KIND_BRANCH || tree_kind == MATERIAL_KIND_LEAF) {
      ++trees;
      turned_writers += (turned_caught ? 1 : 0);
    }
    kinds[form & MATERIAL_KIND].Add(all);
    const double left_out = double(all.left_out) / double(RUNS.size() * truth::TEXELS);
    most_left_out = std::max(most_left_out, left_out);
    wrong_writers += (all.wrong != 0 ? 1 : 0);
    cut_writers += (all.cut_wrong != 0 ? 1 : 0);
    if ((form & MATERIAL_CUTS) != 0 && shader.covers == 0 && !shader.cut_before && all.cut == 0) {
      ++uncut_writers;
      std::printf("  0x%08X never cut by the game\n", hash);
    }
    const uint32_t kind = form & MATERIAL_KIND;
    const bool scaled = (form & (MATERIAL_DECAL | MATERIAL_DIRT | MATERIAL_TILED_DIRT | MATERIAL_BLOOD | MATERIAL_FIRE | MATERIAL_SNOW)) != 0 || kind == MATERIAL_KIND_BRANCH
                        || kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_SAIL || kind == MATERIAL_KIND_ROPE
                        || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_TREE;
    scaled_writers += (scaled ? 1 : 0);
    unscaled_reads += (scaled && first_level_off <= LEVEL_BAR ? 1 : 0);
    loose_writers += (left_out > LEFT_OUT ? 1 : 0);
    metal_writers += (all.worst_metal > 1e-5f ? 1 : 0);
    empty_writers += (all.texels < truth::TEXELS ? 1 : 0);
    if ((all.wrong != 0 || all.cut_wrong != 0 || left_out > LEFT_OUT || all.texels < truth::TEXELS) && printed[form]++ < 2) {
      std::printf("  0x%08X form %06X: %zu texels, %.2f %% left out;%s\n", hash, form, all.texels, left_out * 100, line.c_str());
    }
  }
  for (const auto& [kind, differences] : kinds) {
    std::printf("  kind %2u: %zu texels, %zu wrong, %zu cut otherwise, %zu left out; at most off: colour %.4f, specular colour %.4f, reflectance %.4f, F0 %.4f, gloss %.4f, normal %.2f deg\n",
                kind, differences.texels, differences.wrong, differences.cut_wrong, differences.left_out, differences.worst[0], differences.worst[1], differences.worst[2],
                differences.worst[3], differences.worst[4], differences.worst[5]);
  }
  size_t unnamed = 0;
  for (const auto& [hash, family] : material::WRITERS) {
    const auto found = std::ranges::lower_bound(material::WRITER_FORMS, hash, {}, &material::WriterForm::hash);
    const bool formed = found != material::WRITER_FORMS.end() && found->hash == hash;
    const bool none = material::LayoutOf(family) == material::Layout::NONE || std::ranges::find(NO_MATERIAL, hash) != NO_MATERIAL.end();
    unnamed += (formed == none ? 1 : 0);
  }
  Check(wrong_writers == 0 && failed_bind == 0 && loose_writers == 0 && empty_writers == 0,
        std::format("D1 {} writers' materials; {} with a texel over the bar, {} not drawn, {} with more than 0.5 % left out (at most {:.3f} %), {} with too few texels", compared,
                    wrong_writers, failed_bind, loose_writers, most_left_out * 100, empty_writers));
  Check(cut_writers == 0 && uncut_writers == 0, std::format("D2 the alpha cuts where the game's shader does: otherwise in {} writers; {} that can cut never did", cut_writers, uncut_writers));
  const auto form_of = [](uint32_t hash) { return std::ranges::find(material::WRITER_FORMS, hash, &material::WriterForm::hash)->form; };
  Check(std::ranges::all_of(CUT_BEFORE, [&](const auto& pair) { return form_of(pair.first) == form_of(pair.second) && (form_of(pair.first) & MATERIAL_CUTS) != 0; }),
        "D2 the writers after a depth pre-pass have the form of the sibling that cuts");
  float floor_off = 0;
  for (const Result& result : bench.Decode({.form = MATERIAL_KIND_FLOOR, .own_rows = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}})) floor_off = std::max(floor_off, LegacyOff(result));
  Check(metal_writers == 0 && floor_off <= 1e-5f, std::format("D4 skin a plain dielectric with its gloss, grass and the floor Remix's legacy surface: not in {} writers, the floor {:.1e} off", metal_writers, floor_off));
  constexpr float GLOW_BAR = COLOUR_BAR * 0.0855f;  // of FIRE_BRIGHTEST
  Check((fires > 0 || only != 0) && hidden.glow <= GLOW_BAR && hidden.place <= 1e-5f && hidden.words <= 1e-6f,
        std::format("D6 {} glowing texels of {} writers: FireWeight {:.1e} off the colour's glow (bar {:.1e}), the fire map's UV {:.1e}, the words {:.1e}", hidden.glowing, fires, hidden.glow, GLOW_BAR,
                    hidden.place, hidden.words));
  Check(least_control > GLOW_BAR || only != 0, std::format("D6 control, half the burn: {:.1e} off at least", least_control));
  Check((left_layers > 0 || only != 0) && layer_off <= LAYER_BAR && (kept_grass > 0 || only != 0),
        std::format("D7 {} layers whose map is not on the card: {:.1e} off the form without the layer; grass without a dissolve map keeps {} texels", left_layers, layer_off, kept_grass));
  Check((least_tilt > NORMAL_BAR && control_grass == 0) || only != 0, std::format("D7 controls, 0 for the dirt map: {:.0f} degrees off at least; 0 for the dissolve map: {} texels of grass left", least_tilt, control_grass));
  Check(level_reads > 0 && level_off <= LEVEL_BAR, std::format("D8 {:.0f} reads at the level of their own place: {:.4f} off at most", level_reads, level_off));
  Check(unscaled_reads == 0, std::format("D8 control, the first UV's level for all maps: off in {} of {} writers with a scaled map", scaled_writers - unscaled_reads, scaled_writers));
  Check(unnamed == 0, std::format("D writers: {} compared, {} of the game's debug views take the floor, {} neither", compared, floor, unnamed));
  for (size_t f = 1; f < missed.size(); ++f) {
    std::string which;
    for (size_t i = 0; i < std::min<size_t>(missed[f].size(), 12); ++i) which += std::format(" {:08X}", missed[f][i]);
    Check(missed[f].empty() && (tried[f] != 0 || only != 0), std::format("D5 control, {}: fails on {} of {} writers{}", FAULT_NAMES[f], tried[f] - missed[f].size(), tried[f], which));
  }
  if (has_pair) {
    Check(pair_decodes > 0 && other_texels == 0, std::format("B1 {} decodes against the other tree's: {} texels differ", pair_decodes, other_texels));
    Check(formula_writers > 0 || only != 0, std::format("B1 control, no fire under a burn of 0.02: differs in {} writers", formula_writers));
    Check((trees > 0 && turned_writers == trees) || only != 0, std::format("B1 control, the trees' burnt map read at no burn alone: differs in {} of {} writers", turned_writers, trees));
    Check((leaves > 0 || only != 0) && wrong_reads == 0, std::format("B3 the reads of 0x066ED02C (7 -> 5) and of {} leaves (8 -> 5) without fire: otherwise in {}", leaves, wrong_reads));
  }
  CheckAddresses(device.Get(), context.Get(), Load(argv[4]));
  std::printf("%s: %d failed; %.1f s, peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, double(GetTickCount64() - start) / 1000.0, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
