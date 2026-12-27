/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smoke's cards for rays (R-2553, R-2825) on the graphics card, the shipped files end to end: 200 particles through
// rt_smoke_cards.cs_5_0.hlsl, their quads and words through rt_smoke_boxes.cs_6_5.hlsl into a structure of triangles (mask 2) and of
// boxes (mask 4), then 64 x 64 rays, against a loop on the processor over every card, built by the game's own rule
// (vfx 0x6B5F2587, 0xACE33D5D; tw_smoke_cards holds that rule against the game's shader itself).
// words: every card's words read back: its cell and the next one to 1 / 1024, their mix to 1 / 31, opacity to 0.002, radius to 0.2 %,
//   the picture's id, the kind, the pivot, the light of its own; a behaviour without a picture is SMOKE_WHOLE; no picture at hand: id 0.
// sun: SmokeTransmittance toward the sun within 1 / 255 + 0.0015 of the loop.
// torch: SmokeAlong toward a torch, the torch the viewer, within 1 / 255 + 0.002. A card with an axis turns round it across the ray, as
//   RTX Remix's beams do; how far that is from the game's own turn toward the card's place is said, not judged.
// chance: rt_di_surface.hlsli's own TorchSmokeLeft: the mean of 1,024 frames within 0.5 % of the ray without chance; without DI_SMOKE
//   exactly 1.
// wires: the host's lines that no ray here runs through.
// fires: the game's big fire at 256 moments (sizes, numbers and curves of its effect file): its own light is all there behind its flames
//   alone, at least 0.8 of it 2, 5 and 10 m away with its smoke, there within 1 / 255 + 0.002 of the loop without the flames.
// tips: upright cards, square and 1 to 4, held in their middle and at their foot; rays that start just past the upper edge and go on up, nearly
//   along the card: within 1 / 255 + 0.002 of the loop. Planted: boxes to the farthest corner alone; boxes to the farthest edge and the soft
//   sphere's radius square to each other, too small for a card held at its foot.
// Planted, each caught by the part it is meant for: a mirrored card; the two triangles' places swapped; the squares drawn in as a
//   disc's; the next picture's id; a particle met twice; boxes of half the size; a leaning card taken as square; another record's
//   words; cards that do not turn; no switch; flames in the torches' rays; the wrong one of a card's two lights; the smoke left out too.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <RTXDI Include folder>
#include "../tw_planted.hpp"
#include "../tw_rt_neeat/gpu.hpp"

#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>

namespace {

using gpu::ComPtr;
using Vector = std::array<double, 3>;

constexpr uint32_t CARDS = 200;
constexpr uint32_t GRID = 64;
constexpr uint32_t TEXELS = 64;            // a picture's side, 4 x 4 cells
constexpr uint32_t FIRST_PICTURE = 10;     // rt_smoke_picture
constexpr uint32_t RECORD_SMOKE = 4;       // rt_scene.hlsli
constexpr uint32_t RECORD_SMOKE_CARDS = 128;
constexpr uint32_t SMOKE_MET = 262144;
constexpr uint32_t SMOKE_WHOLE = 0xFFFF;   // smoke_words.hlsli
constexpr uint32_t DI_SMOKE = 32768;       // rt_di_settings.hpp
constexpr uint32_t SMOKE_RECORD = 2;
constexpr float LEAST = 0.05f;             // rt_smoke_least
constexpr double DARK = 1. / 255.;         // SMOKE_OPAQUE: less light than this is none

Vector operator+(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vector operator-(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector operator*(const Vector& a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
Vector Unit(const Vector& a) { return a * (1. / Length(a)); }

int failures = 0;
void Check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
  failures += ok ? 0 : 1;
}

// ---- The game's side: emitters, particles, pictures.
enum Way : uint32_t { FACING, UPRIGHT, FLAT, ALONG, STANDING, WAYS };
constexpr std::array<uint32_t, WAYS> KINDS = {0, 1, 2, 1, 2};  // smoke_card.hlsli SMOKE_FREE, SMOKE_AXIS, SMOKE_FIXED
enum Picture : uint32_t { FIRST, SECOND, NOT_AT_HAND, NONE, PICTURES };
constexpr std::array<uint32_t, PICTURES> SLICES = {2, 3, 4, 5};
constexpr std::array<std::array<float, 2>, 3> PIVOTS = {{{0.5f, 0.5f}, {0.5f, 0.f}, {0.f, 0.5f}}};

struct Particle {
  Vector place;
  Vector velocity;
  uint32_t way;
  uint32_t picture;
  uint32_t pivot;
  std::array<float, 2> size;
  std::array<float, 2> turn;  // cosine, sine
  std::array<float, 2> cell;
  std::array<float, 2> next;
  float mix;
  float opacity;
  float stretch;
  float scale;
  float own_light;
  [[nodiscard]] uint32_t Emitter() const { return (((way * PICTURES) + picture) * 3) + pivot; }
};
constexpr uint32_t EMITTERS = uint32_t{WAYS} * PICTURES * 3;
constexpr float CELL = 0.25f;

std::vector<Particle> MakeParticles() {
  std::mt19937 rng(25531);
  const auto range = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); };
  const auto whole = [&](uint32_t limit) { return std::uniform_int_distribution<uint32_t>(0, limit - 1)(rng); };
  std::vector<Particle> particles(CARDS);
  for (uint32_t index = 0; index < CARDS; ++index) {
    Particle& particle = particles[index];
    particle.way = index % WAYS;
    particle.picture = (index / WAYS) % PICTURES;
    particle.pivot = (index / (uint32_t{WAYS} * PICTURES)) % 3;
    particle.place = {range(-8.f, 8.f), range(2.f, 8.f), range(-8.f, 8.f)};
    particle.velocity = Unit({range(-1.f, 1.f), range(0.2f, 1.f), range(-1.f, 1.f)}) * range(0.5f, 3.f);
    particle.size = {range(1.f, 3.5f), range(1.f, 3.5f)};
    // A card with an axis keeps it only unturned; a long one that stands in the world leans when it is turned (the game shears it).
    const float angle = (particle.way == FACING || particle.way == FLAT || particle.way == STANDING) ? range(0.f, 6.2831f) : 0.f;
    particle.turn = {std::cos(angle), std::sin(angle)};
    particle.cell = {CELL * static_cast<float>(whole(4)), CELL * static_cast<float>(whole(4))};
    particle.next = {CELL * static_cast<float>(whole(4)), CELL * static_cast<float>(whole(4))};
    particle.mix = static_cast<float>(whole(32)) / 31.f;
    particle.opacity = range(0.1f, (index % 8 == 0) ? 1.2f : 0.5f);
    particle.stretch = 0.3f + (0.1f * static_cast<float>(particle.pivot));  // an emitter's
    particle.scale = particle.size[0];
    particle.own_light = std::array<float, 3>{0.f, 0.5f, 2.f}[particle.pivot];  // smoke's, dust's, a sand storm's: none is a flame
  }
  return particles;
}

// Two pictures, the second the first's mirror: no turn and no mirror of one looks the same, clear at each cell's rim.
std::array<std::vector<std::array<float, 4>>, 2> MakePictures() {
  std::array<std::vector<std::array<float, 4>>, 2> pictures;
  constexpr uint32_t SIDE = TEXELS / 4;
  for (uint32_t which = 0; which < 2; ++which) {
    for (uint32_t y = 0; y < TEXELS; ++y) {
      for (uint32_t x = 0; x < TEXELS; ++x) {
        const double u = ((x % SIDE) + 0.5) / SIDE;
        const double v = ((y % SIDE) + 0.5) / SIDE;
        const double across = (which == 0) ? u : 1. - u;
        const double cell = ((y / SIDE) * 4) + (x / SIDE);
        const double alpha = 1.6 * std::sin(3.14159265 * u) * std::sin(3.14159265 * v) * (0.2 + (0.8 * v)) * (0.3 + (0.7 * across)) * (0.6 + (cell / 40.));
        pictures[which].push_back({0.5f, 0.5f, 0.5f, static_cast<float>(std::clamp(alpha, 0., 1.))});
      }
    }
  }
  return pictures;
}
std::array<std::vector<std::array<float, 4>>, 2> pictures;

// Linear, clamped at the picture's edge.
double Alpha(uint32_t which, double u, double v) {
  const double x = (u * TEXELS) - 0.5;
  const double y = (v * TEXELS) - 0.5;
  const double left = std::floor(x);
  const double top = std::floor(y);
  const auto texel = [&](double column, double row) {
    return static_cast<double>(pictures[which][(static_cast<size_t>(std::clamp(row, 0., TEXELS - 1.)) * TEXELS) + static_cast<size_t>(std::clamp(column, 0., TEXELS - 1.))][3]);
  };
  return std::lerp(std::lerp(texel(left, top), texel(left + 1., top), x - left), std::lerp(texel(left, top + 1.), texel(left + 1., top + 1.), x - left), y - top);
}

// What one list of rays meets: its cards, the torch (`fires` of them, FirePlace apart, the rays shared out in turn).
struct Scene {
  std::vector<Particle> particles;
  Vector torch;
  std::vector<Vector> origins;
  uint32_t fires = 1;
};
Vector FirePlace(uint32_t fire) { return Vector{static_cast<double>(fire % 16), 0., static_cast<double>(fire / 16)} * 100.; }  // probe.hlsl's

struct Card {
  Vector middle;
  Vector side;  // halves
  Vector up;
};

// The game's geometry shader: `toward` from the particle to its viewer. `ray`: the way to the viewer, round which a card with an axis
// turns (Remix); null: the game's own.
Card Build(const Particle& particle, const Vector& toward, const Vector* ray) {
  const Vector right = Unit(Cross(toward, (std::abs(toward[1]) < 0.9901112) ? Vector{0., 1., 0.} : Vector{1., 0., 0.}));
  const Vector along = Unit(particle.velocity);
  Vector x = right;
  Vector y = Cross(right, toward);
  const Vector across = (ray == nullptr) ? toward : (Dot(*ray, toward) > 0. ? *ray : *ray * -1.);
  const double longer = 1. + (Length(particle.velocity) * particle.stretch / particle.scale);
  if (particle.way == UPRIGHT) {
    y = {0., 1., 0.};
    x = Unit(Cross(across, y));
  } else if (particle.way == FLAT) {
    x = {1., 0., 0.};
    y = {0., 0., 1.};
  } else if (particle.way == ALONG) {
    x = Unit(Cross(across, along));
    y = along * longer;
  } else if (particle.way == STANDING) {
    const Vector ground = Unit({along[0], 0., along[2]});
    x = {-ground[2], 0., ground[0]};
    y = {0., longer, 0.};
  }
  const Vector side = ((x * particle.turn[0]) + (y * particle.turn[1])) * particle.size[0];
  const Vector height = ((y * particle.turn[0]) - (x * particle.turn[1])) * particle.size[1];
  return {.middle = particle.place + (side * (0.5 - PIVOTS[particle.pivot][0])) + (height * (0.5 - PIVOTS[particle.pivot][1])), .side = side * 0.5, .up = height * 0.5};
}

double Opacity(const Particle& particle) {
  const double weight = std::min(double{particle.opacity}, 1.) * particle.size[0] * particle.size[1];
  return particle.opacity * std::clamp((weight / LEAST) - 1., 0., 1.);
}

double Radius(const Card& card) { return std::sqrt(Length(card.side) * Length(card.up)); }

// What a card takes of a ray's light, `end` its length (0: the sun's, no end).
double Takes(const Particle& particle, const Card& card, const Vector& origin, const Vector& direction, double end) {
  const Vector normal = Cross(card.side, card.up);
  const double along = Dot(card.middle - origin, normal) / Dot(direction, normal);
  const double radius = Radius(card);
  const Vector offset = origin + (direction * along) - card.middle;
  // A card that leans has its two directions apart by its own turn: solved for both.
  const double ss = Dot(card.side, card.side);
  const double uu = Dot(card.up, card.up);
  const double su = Dot(card.side, card.up);
  const double s = Dot(offset, card.side);
  const double u = Dot(offset, card.up);
  const double a = ((s * uu) - (u * su)) / ((ss * uu) - (su * su));
  const double b = ((u * ss) - (s * su)) / ((ss * uu) - (su * su));
  if (!(std::abs(a) < 1. && std::abs(b) < 1.) || along <= -radius || (end != 0. && along >= end)) return 0.;
  const double far_off = std::hypot(a, b);
  double alpha = 1.;
  if (particle.picture == FIRST || particle.picture == SECOND) {
    const double column = CELL * (a + 1.) * 0.5;
    const double row = CELL * (1. - ((b + 1.) * 0.5));
    alpha = std::lerp(Alpha(particle.picture, particle.cell[0] + column, particle.cell[1] + row), Alpha(particle.picture, particle.next[0] + column, particle.next[1] + row), double{particle.mix});
  } else if (particle.picture == NOT_AT_HAND) {
    const double step = std::clamp(far_off / 0.75, 0., 1.);
    alpha = 0.7 * (1. - (step * step * (3. - (2. * step)))) / std::max(Opacity(particle), 1.);
  }
  const double half_chord = radius * std::sqrt(std::max(1. - (far_off * far_off), 1e-4));
  const double ahead = std::clamp((along + half_chord) / (2. * half_chord), 0., 1.);
  return std::clamp(Opacity(particle) * alpha, 0., 1.) * ahead * ((end == 0.) ? 1. : std::clamp((end - along) / (end * 0.05), 0., 1.));
}

using tw_test::Planted;

// A run's faults: changes in the shaders' text, a define, or in what the host does.
struct Run {
  std::vector<Planted> make;
  std::vector<Planted> boxes;
  std::vector<Planted> rays;
  std::vector<std::string> defines;
  uint32_t picture = FIRST_PICTURE;
  double drawn_in = 1.;           // rt_scene_data draws a disc's square in; never a card's
  uint32_t record = SMOKE_RECORD;
};

struct Words {
  std::array<float, 4> cell;
  std::array<float, 4> next_mix_opacity;
  std::array<float, 4> radius_pivot;
  std::array<uint32_t, 4> picture_kind;
};

struct Lights {
  uint32_t quads = 0;
  std::vector<std::array<float, 4>> corners;
  std::vector<Words> words;
  std::vector<float> sun;
  std::vector<float> torch;
  std::vector<float> chance;
  std::vector<float> off;
};

class Bench {
 public:
  Bench(const std::string& repository, const std::string& dxc, std::string rtxdi)
      : device_(dxc, D3D12_TEXTURE_ADDRESS_MODE_CLAMP), probe_(repository + "\\test\\tw_smoke_rays\\probe.hlsl"), rtxdi_(std::move(rtxdi)) {
    sun_ = device_.Texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const std::array<std::array<float, 4>, 2> sun = {{{static_cast<float>(to_sun[0]), static_cast<float>(to_sun[1]), static_cast<float>(to_sun[2]), 1.f}, {}}};
    device_.WriteTexture(sun_.Get(), sun.data(), 16);
    // The hit textures' table: the two pictures at their ids, everything else not there yet.
    std::array<std::array<uint32_t, 4>, 32> table = {};
    for (uint32_t which = 0; which < 2; ++which) table[FIRST_PICTURE + SLICES[which]] = {which, 0u, 1u, TEXELS | (TEXELS << 16)};
    table_ = Filled(table.data(), sizeof(table));
    device_.Finish();
  }

  // The scene of the next traces: Attila's two streamed buffers, its emitters' tables, the pictures.
  void Show(const Scene& scene) {
    cards_shown_ = static_cast<uint32_t>(scene.particles.size());
    torch_ = scene.torch;
    std::vector<std::array<float, 4>> stream;
    std::vector<std::array<float, 4>> cards;
    for (const Particle& particle : scene.particles) {
      const auto single = [](double value) { return static_cast<float>(value); };
      stream.push_back({single(particle.place[0]), single(particle.place[1]), single(particle.place[2]), 0.5f});
      stream.push_back({1.f, 1.f, 1.f, particle.opacity});
      stream.push_back({particle.size[0], particle.size[1], particle.scale, static_cast<float>(particle.Emitter())});
      cards.push_back({particle.cell[0], particle.cell[1], CELL, CELL});
      cards.push_back({particle.turn[0], particle.turn[1], particle.next[0], particle.next[1]});
      cards.push_back({particle.mix, single(particle.velocity[0]), single(particle.velocity[1]), single(particle.velocity[2])});
      auto& behaviour = behaviours_[particle.Emitter()];
      constexpr std::array<uint32_t, WAYS> BITS = {256, 256, 256, 512, 512};
      constexpr std::array<float, WAYS> MODES = {0.f, 1.f, 2.f, 2.f, 3.f};
      behaviour = {BITS[particle.way] | 0x200000u | (particle.picture == NONE ? 0u : 0x20000u), SLICES[particle.picture], 0u, 0u};
      legacy_[particle.Emitter()] = {0.f, 0.f, particle.own_light, 0.4f};
      translation_[particle.Emitter()] = {PIVOTS[particle.pivot][0], PIVOTS[particle.pivot][1], MODES[particle.way], particle.stretch};
    }
    stream_ = Filled(stream.data(), stream.size() * 16);
    cards_ = Filled(cards.data(), cards.size() * 16);
    for (uint32_t which = 0; which < 2; ++which) {
      pictures_[which] = device_.Texture(TEXELS, TEXELS, DXGI_FORMAT_R32G32B32A32_FLOAT);
      device_.WriteTexture(pictures_[which].Get(), pictures[which].data(), 16);
    }
    std::vector<std::array<float, 4>> origins;
    for (const Vector& origin : scene.origins) {
      const size_t fire = origins.size() * scene.fires / scene.origins.size();
      origins.push_back({static_cast<float>(origin[0]), static_cast<float>(origin[1]), static_cast<float>(origin[2]), static_cast<float>(fire)});
    }
    origins_ = Filled(origins.data(), origins.size() * 16);
    device_.Finish();
  }

  Lights Trace(const Run& run) {
    const uint32_t room = cards_shown_ + 1;  // one empty quad more, which the planted record reads
    Lights lights;
    // The quads, as the add-on writes them.
    gpu::Pass make = Compile("main", {"-D", "PROBE_MAKE"}, run.make);
    constexpr uint32_t WIDTH = 1024;
    const auto vertices = device_.Texture(WIDTH, ((room * 6) + WIDTH - 1) / WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto taken = device_.Buffer(8);
    const std::array<uint32_t, 2> none = {};
    device_.Write(taken.Get(), none.data(), sizeof(none));
    device_.Finish();
    device_.Bind(&make, {{"particles", {stream_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, cards_shown_ * 3}},
                         {"cards", {cards_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, cards_shown_ * 3}},
                         {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                         {"vertices", {vertices.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                         {"quads_taken", {taken.Get(), DXGI_FORMAT_R32_UINT, 2}}});
    // A constant buffer of one array is found by its own name.
    std::memcpy(make.constants.at("cb_vfx_emitter_constants_common").data(), behaviours_.data(), sizeof(behaviours_));
    std::memcpy(make.constants.at("cb_vfx_gs_translation").data(), translation_.data(), sizeof(translation_));
    std::memcpy(make.constants.at("cb_vfx_ps_legacy").data(), legacy_.data(), sizeof(legacy_));
    std::memcpy(make.constants.at("cb_vfx_ps_lighting").data(), lighting_.data(), sizeof(lighting_));
    const std::array<uint32_t, 6> settings = {0u, cards_shown_, WIDTH, room, std::bit_cast<uint32_t>(LEAST), run.picture};
    std::memcpy(make.constants.at("rt_smoke").data(), settings.data(), sizeof(settings));
    device_.Dispatch(&make, (cards_shown_ + 63) / 64, 1, 1);
    device_.Finish();
    lights.quads = device_.Read<uint32_t>(taken.Get(), 1)[0];
    lights.corners = device_.ReadTexture<std::array<float, 4>>(vertices.Get());
    lights.corners.resize(size_t{room} * 6, {NAN, NAN, NAN, 0.f});
    for (size_t corner = size_t{lights.quads} * 6; corner < lights.corners.size(); ++corner) lights.corners[corner] = {NAN, NAN, NAN, 0.f};

    // The helper's pools: places with the triangles, the words in the UVs' pool, both behind room for another record's.
    constexpr uint32_t BEFORE = 6;
    std::vector<std::array<float, 3>> places(BEFORE + lights.corners.size());
    std::vector<uint32_t> words(BEFORE + lights.corners.size());
    for (size_t corner = 0; corner < lights.corners.size(); ++corner) {
      places[BEFORE + corner] = {lights.corners[corner][0], lights.corners[corner][1], lights.corners[corner][2]};
      words[BEFORE + corner] = std::bit_cast<uint32_t>(lights.corners[corner][3]);
    }
    for (size_t triangle = 0; run.drawn_in != 1. && triangle < places.size() / 3; ++triangle) {
      std::array<float, 3>* corner = &places[triangle * 3];
      const std::array<size_t, 2> shared = (triangle % 2 == 0) ? std::array<size_t, 2>{0, 2} : std::array<size_t, 2>{0, 1};
      std::array<float, 3> middle = {};
      for (size_t axis = 0; axis < 3; ++axis) middle[axis] = (corner[shared[0]][axis] + corner[shared[1]][axis]) * 0.5f;
      for (size_t each = 0; each < 3; ++each) {
        for (size_t axis = 0; axis < 3; ++axis) corner[each][axis] = middle[axis] + ((corner[each][axis] - middle[axis]) * static_cast<float>(run.drawn_in));
      }
    }
    // The record before the smoke's (the planted one) starts a quad further on.
    const std::array<std::array<uint32_t, 4>, 3> records = {{{0u, 0u, (RECORD_SMOKE | RECORD_SMOKE_CARDS) << 16, 0u},
                                                             {BEFORE + 6u, (BEFORE / 3u) + 2u, (RECORD_SMOKE | RECORD_SMOKE_CARDS) << 16, 0u},
                                                             {BEFORE, BEFORE / 3u, (RECORD_SMOKE | RECORD_SMOKE_CARDS) << 16, 0u}}};
    // Room for that record's last quad.
    places.resize(places.size() + 6, {NAN, NAN, NAN});
    words.resize(words.size() + 6);
    const auto place_buffer = device_.Upload(places.data(), places.size() * 12);
    const auto word_buffer = device_.Upload(words.data(), words.size() * 4);
    const auto record_buffer = device_.Upload(records.data(), sizeof(records));
    gpu::Views pools = {{"records", {record_buffer.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 3}},
                        {"uv_pool", {word_buffer.Get(), DXGI_FORMAT_R32_UINT, static_cast<UINT>(words.size())}},
                        {"position_pool", {place_buffer.Get(), DXGI_FORMAT_R32_TYPELESS, static_cast<UINT>(places.size() * 3)}},
                        {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"origins", {origins_.Get(), DXGI_FORMAT_UNKNOWN, GRID * GRID, 16}},
                        {"hit_texture_table", {table_.Get(), DXGI_FORMAT_UNKNOWN, 32, 16}},
                        {"hit_texture_views[0]", {pictures_[0].Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                        {"hit_texture_views[1]", {pictures_[1].Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}};

    // The boxes.
    gpu::Pass boxes = Compile("main", {"-D", "PROBE_BOXES"}, run.boxes);
    const auto box_buffer = device_.Buffer(size_t{room} * 24);
    gpu::Views box_views = pools;
    box_views["boxes_written"] = {box_buffer.Get(), DXGI_FORMAT_R32_TYPELESS, room * 6};
    device_.Bind(&boxes, box_views);
    const std::array<uint32_t, 2> dispatch = {SMOKE_RECORD, room};
    std::memcpy(boxes.constants.at("Dispatch").data(), dispatch.data(), sizeof(dispatch));
    device_.Dispatch(&boxes, (room + 63) / 64, 1, 1);
    device_.Finish();

    // The smoke's own scene: its triangles and its boxes, one record.
    const D3D12_RAYTRACING_GEOMETRY_DESC triangles = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = room * 6,
                      .VertexBuffer = {.StartAddress = place_buffer->GetGPUVirtualAddress() + (uint64_t{BEFORE} * 12), .StrideInBytes = 12}}};
    const D3D12_RAYTRACING_GEOMETRY_DESC aabbs = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
        .AABBs = {.AABBCount = room, .AABBs = {.StartAddress = box_buffer->GetGPUVirtualAddress(), .StrideInBytes = 24}}};
    std::vector<ComPtr<ID3D12Resource>> kept;
    const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      device_.device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                        .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      ComPtr<ID3D12Resource> made;
      if (FAILED(device_.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&made)))) {
        gpu::Fail("a structure's buffer");
      }
      const auto scratch = device_.Buffer(sizes.ScratchDataSizeInBytes);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc_build = {.DestAccelerationStructureData = made->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                             .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
      device_.list->BuildRaytracingAccelerationStructure(&desc_build, 0, nullptr);
      device_.Finish();
      kept.push_back(made);
      return made->GetGPUVirtualAddress();
    };
    std::array<D3D12_RAYTRACING_INSTANCE_DESC, 2> instances = {};
    for (uint32_t index = 0; index < 2; ++index) {
      auto& instance = instances[index];
      instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
      instance.InstanceID = run.record;
      instance.InstanceMask = (index == 0) ? 0x02 : 0x04;
      instance.AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                              .pGeometryDescs = (index == 0) ? &triangles : &aabbs});
    }
    const auto instance_buffer = device_.Upload(instances.data(), sizeof(instances));
    const auto scene = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 2, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                              .InstanceDescs = instance_buffer->GetGPUVirtualAddress()});

    // The rays. The unbounded array of pictures gets the size of the test's.
    std::vector<Planted> changes = run.rays;
    changes.push_back({"rt_hit_textures.hlsli", "Texture2D<float4> hit_texture_views[] :", "Texture2D<float4> hit_texture_views[2] :"});
    std::vector<std::string> flags = {"-D", "PATH_DI", "-D", "PATH_REGIR", "-I", rtxdi_};
    for (const std::string& define : run.defines) flags.insert(flags.end(), {"-D", define});
    const auto left = device_.Buffer(size_t{GRID} * GRID * 4);
    const auto read = device_.Buffer(size_t{cards_shown_} * sizeof(Words));
    pools["light_left"] = {left.Get(), DXGI_FORMAT_UNKNOWN, GRID * GRID, 4};
    pools["words_read"] = {read.Get(), DXGI_FORMAT_UNKNOWN, cards_shown_, sizeof(Words)};
    gpu::Pass words_pass = Compile("Words", flags, changes);
    device_.Bind(&words_pass, pools);
    gpu::Device::Set(&words_pass, "Probe", "probe_quads", cards_shown_);
    gpu::Device::Set(&words_pass, "Probe", "probe_record", SMOKE_RECORD);
    device_.Dispatch(&words_pass, (cards_shown_ + 63) / 64, 1, 1);
    device_.Finish();
    lights.words = device_.Read<Words>(read.Get(), cards_shown_);
    gpu::Pass rays = Compile("Rays", flags, changes);
    device_.Bind(&rays, pools, scene);
    const auto ask = [&](uint32_t mode, const Vector& place, uint32_t di_flags) {
      gpu::Device::Set(&rays, "Settings", "flags", SMOKE_MET);
      gpu::Device::Set(&rays, "DiPass", "di_flags", di_flags);
      gpu::Device::Set(&rays, "Probe", "probe_place", std::array<float, 4>{static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), 0.f});
      gpu::Device::Set(&rays, "Probe", "ask_mode", mode);
      constexpr uint32_t PROBE_FRAMES = 1024;
      gpu::Device::Set(&rays, "Probe", "probe_frames", PROBE_FRAMES);
      // 64 frames a submission: all of a big fire's in one lost the device on a busy card (Windows waits 2 s for a submission).
      for (uint32_t turn = 0; turn < (mode == 2 ? PROBE_FRAMES : 1u); turn += 64) {
        gpu::Device::Set(&rays, "Probe", "probe_turn", turn);
        device_.Dispatch(&rays, GRID / 8, GRID / 8, 1);
        device_.Finish();
      }
      return device_.Read<float>(left.Get(), size_t{GRID} * GRID);
    };
    lights.sun = ask(0, to_sun, 0);
    lights.torch = ask(1, torch_, 0);
    lights.chance = ask(2, torch_, DI_SMOKE);
    lights.off = ask(2, torch_, 0);
    return lights;
  }

  Vector to_sun = Unit({0.48, 0.6, 0.64});

 private:
  ComPtr<ID3D12Resource> Filled(const void* data, size_t size) {
    const auto buffer = device_.Buffer(size);
    device_.Write(buffer.Get(), data, size);
    device_.Finish();  // a list's upload memory holds one of them
    return buffer;
  }

  gpu::Pass Compile(const std::string& entry, const std::vector<std::string>& flags, std::span<const Planted> changes) {
    std::string key = entry;
    for (const std::string& flag : flags) key += "|" + flag;
    for (const Planted& change : changes) key += "|" + change.file + "|" + change.from + "|" + change.to;
    if (const auto made = passes_.find(key); made != passes_.end()) return made->second;
    tw_test::PlantedIncludes includes(changes);
    gpu::Pass pass = device_.Compile(probe_, entry, flags, &includes);
    for (size_t index = 0; index < changes.size(); ++index) {
      if (!includes.Applied(index)) gpu::Fail(entry + " never read " + changes[index].file);
    }
    passes_.emplace(key, pass);
    return pass;
  }

  gpu::Device device_;
  std::string probe_;
  std::string rtxdi_;
  std::array<std::array<uint32_t, 4>, 512> behaviours_ = {};
  std::array<std::array<float, 4>, 512> translation_ = {};
  std::array<std::array<float, 4>, 512> legacy_ = {};
  std::array<std::array<float, 4>, 512> lighting_ = [] {
    std::array<std::array<float, 4>, 512> table = {};
    table.fill({0.6f, 1.f, 0.1f, 0.5f});  // as most of the game's: smoke's and flames' alike
    return table;
  }();
  std::map<std::string, gpu::Pass> passes_;
  uint32_t cards_shown_ = 0;
  Vector torch_ = {};
  ComPtr<ID3D12Resource> stream_;
  ComPtr<ID3D12Resource> cards_;
  ComPtr<ID3D12Resource> sun_;
  std::array<ComPtr<ID3D12Resource>, 2> pictures_;
  ComPtr<ID3D12Resource> table_;
  ComPtr<ID3D12Resource> origins_;
};

struct Verdict {
  bool words = false;
  bool sun = false;
  bool torch = false;
  bool chance = false;
};

double Worst(const std::vector<float>& have, const std::vector<double>& want) {
  double worst = 0.;
  for (size_t index = 0; index < want.size(); ++index) worst = std::max(worst, std::isfinite(have[index]) ? std::abs(have[index] - want[index]) : 1.);
  return worst;
}

// Every card's words against the particle whose quad it is (found by its middle).
bool JudgeWords(const Bench& bench, const Scene& scene, const Lights& lights, uint32_t picture) {
  int wrong = 0;
  std::vector<bool> found(CARDS);
  for (uint32_t quad = 0; quad < std::min(lights.quads, CARDS); ++quad) {
    const auto corner = [&](size_t index) { return Vector{lights.corners[(quad * 6) + index][0], lights.corners[(quad * 6) + index][1], lights.corners[(quad * 6) + index][2]}; };
    const Vector middle = (corner(0) + corner(2)) * 0.5;
    uint32_t nearest = 0;
    double off = 1e30;
    for (uint32_t index = 0; index < CARDS; ++index) {
      const Card card = Build(scene.particles[index], bench.to_sun, nullptr);
      const double away = Length(middle - (card.middle + (bench.to_sun * Radius(card))));
      if (away < off) {
        off = away;
        nearest = index;
      }
    }
    const Particle& particle = scene.particles[nearest];
    const Card card = Build(particle, bench.to_sun, nullptr);
    const Vector place = card.middle + (bench.to_sun * Radius(card));
    const std::array<Vector, 6> want = {place - card.side - card.up, place + card.side - card.up, place + card.side + card.up,
                                        place - card.side - card.up, place + card.side + card.up, place - card.side + card.up};
    bool right = !found[nearest];
    found[nearest] = true;
    for (size_t index = 0; index < 6; ++index) right = right && Length(corner(index) - want[index]) < 1e-3;
    const Words& words = lights.words[quad];
    const std::array<float, 4> cell = {particle.cell[0], particle.cell[1], CELL, CELL};
    for (size_t index = 0; index < 4; ++index) right = right && std::abs(words.cell[index] - cell[index]) <= 1.f / 1024.f;
    const uint32_t id = (particle.picture == NONE) ? SMOKE_WHOLE : (picture == 0 ? 0u : picture + SLICES[particle.picture]);
    right = right && std::abs(words.next_mix_opacity[0] - particle.next[0]) <= 1.f / 1024.f && std::abs(words.next_mix_opacity[1] - particle.next[1]) <= 1.f / 1024.f
            && std::abs(words.next_mix_opacity[2] - particle.mix) <= 1.f / 31.f && std::abs(words.next_mix_opacity[3] - Opacity(particle)) <= 0.002
            && std::abs((words.radius_pivot[0] / Radius(card)) - 1.) <= 0.002 && std::abs(words.radius_pivot[1] - PIVOTS[particle.pivot][0]) < 1e-4f
            && std::abs(words.radius_pivot[2] - PIVOTS[particle.pivot][1]) < 1e-4f && std::abs(words.radius_pivot[3] - particle.own_light) < 1e-3f && words.picture_kind[0] == id && words.picture_kind[1] == KINDS[particle.way];
    wrong += right ? 0 : 1;
  }
  std::printf("  words: %u quads of %u, %d wrong\n", lights.quads, CARDS, wrong);
  return lights.quads == CARDS && wrong == 0;
}

struct Truth {
  std::vector<double> sun;
  std::vector<double> torch;
  std::vector<double> game;  // the torch's with the game's own turn for cards with an axis
};

Truth Loop(const Bench& bench, const Scene& scene) {
  Truth truth;
  for (const Vector& origin : scene.origins) {
    const Vector to_torch = scene.torch - origin;
    const double end = Length(to_torch) - 0.02;  // rt_scene.hlsli VisibilityReach at SHADE_RAY_OFFSET
    const Vector direction = Unit(to_torch);
    std::array<double, 3> left = {1., 1., 1.};
    for (const Particle& particle : scene.particles) {
      left[0] *= 1. - Takes(particle, Build(particle, bench.to_sun, nullptr), origin, bench.to_sun, 0.);
      const Vector toward = Unit(scene.torch - particle.place);
      left[1] *= 1. - Takes(particle, Build(particle, toward, &direction), origin, direction, end);
      left[2] *= 1. - Takes(particle, Build(particle, toward, nullptr), origin, direction, end);
    }
    truth.sun.push_back(left[0] > DARK ? left[0] : 0.);
    truth.torch.push_back(left[1] > DARK ? left[1] : 0.);
    truth.game.push_back(left[2] > DARK ? left[2] : 0.);
  }
  return truth;
}

// The game's big fire (enviro_vfx_fire_smoke_heavy_loop at scale 1: sizes, numbers and curves of its effect file) at 256 moments, each 100 m
// from the next, its own light 2 m up; 16 rays to each light, from 45 degrees below it to 20 above, `metres` long. `smoke`: with its
// smoke, else its flames alone.
constexpr uint32_t FIRES = 256;
Scene BigFires(double metres, bool smoke) {
  constexpr uint32_t FLAMES = 57;  // 27.5 a second for 2.1 seconds
  constexpr uint32_t SMOKES = 95;  // 10 a second for 9.5 seconds
  std::mt19937 rng(28251);
  const auto range = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); };
  Scene scene = {.torch = {0., 2., 0.}, .fires = FIRES};
  for (uint32_t fire = 0; fire < FIRES; ++fire) {
    const Vector foot = FirePlace(fire);
    for (uint32_t index = 0; index < FLAMES + (smoke ? SMOKES : 0u); ++index) {
      const bool flame = index < FLAMES;
      const float share = range(0.f, 1.f);  // of its life
      const float age = share * (flame ? range(1.7f, 2.5f) : range(8.f, 11.f));
      const float faster = flame ? range(1.f, 2.f) : 0.f;
      const float speed = flame ? 0.1f + (faster * age) : range(3.f, 4.f);
      const float around = range(0.f, 6.2831f);
      const float ring = flame ? range(0.2f, 1.2f) : range(0.1f, 0.5f);
      const float risen = flame ? (0.1f * age) + (faster * age * age * 0.5f) + range(-0.1f, 0.15f) : speed * age;
      const float size = flame ? std::lerp(1.3f, 1.8f, share) * range(0.6f, 1.4f) : std::lerp(4.f, 12.f, share) * range(0.8f, 1.2f);
      const float turned = flame ? 0.f : range(0.f, 6.2831f);
      const float opacity = flame ? range(0.8f, 1.2f) * std::min(share / 0.3f, (1.f - share) / 0.7f)
                                  : range(0.63f, 0.77f) * std::min({share / 0.15f, 1.f, (1.f - share) / 0.64f});
      scene.particles.push_back({
          .place = foot + Vector{ring * std::cos(around), risen, ring * std::sin(around)},
          .velocity = {0., speed, 0.},
          .way = flame ? ALONG : FACING,
          .picture = flame ? FIRST : SECOND,
          .pivot = flame ? 1u : 0u,
          .size = {size, size},
          .turn = {std::cos(turned), std::sin(turned)},
          .opacity = opacity,
          .stretch = 2.5f,
          .scale = 1.f,
          .own_light = flame ? 40.f : 0.5f,
      });
    }
    for (uint32_t way = 0; way < GRID * GRID / FIRES; ++way) {
      const double around = range(0.f, 6.2831f);
      const double up = range(-0.3491f, 0.7854f);
      const Vector direction = {std::cos(up) * std::cos(around), std::sin(up), std::cos(up) * std::sin(around)};  // toward the light
      scene.origins.push_back(foot + scene.torch - (direction * metres));
    }
  }
  return scene;
}

// Whole upright cards 100 m from each other, 16 rays to each that start past its upper edge, inside its soft sphere, toward a light 12 m up and
// 1.5 m aside: nearly along the card, which stands across the ray.
Scene Tips() {
  std::mt19937 rng(28255);
  const auto range = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(rng); };
  Scene scene = {.torch = {1.5, 12., 0.}, .fires = FIRES};
  for (uint32_t card = 0; card < FIRES; ++card) {
    const double half_side = ((card / 2) % 2 == 0) ? 0.5 : 1.;
    const double half_height = ((card / 2) % 2 == 0) ? 2. : 1.;
    const uint32_t pivot = card % 2;  // PIVOTS: its middle, its foot
    const double middle = (pivot == 1) ? half_height : 0.;
    scene.particles.push_back({
        .place = FirePlace(card),
        .velocity = {0., 1., 0.},
        .way = UPRIGHT,
        .picture = NONE,
        .pivot = pivot,
        .size = {static_cast<float>(half_side * 2.), static_cast<float>(half_height * 2.)},
        .turn = {1.f, 0.f},
        .opacity = 1.f,
        .stretch = 0.3f,
        .scale = 1.f,
        .own_light = 0.5f,
    });
    const double radius = std::sqrt(half_side * half_height);
    for (uint32_t ray = 0; ray < GRID * GRID / FIRES; ++ray) {
      const double x = range(-0.3, 0.3);
      const double y = range(0.5, 0.95);
      const double across = x * half_side / scene.torch[0];  // the side has no part along the ray
      const Vector met = Vector{across, 0., std::sqrt(1. - (across * across))} * (x * half_side) + Vector{0., middle + (y * half_height), 0.};
      scene.origins.push_back(FirePlace(card) + met + (Unit(scene.torch - met) * (radius * std::sqrt(1. - (x * x) - (y * y)) * range(0.3, 1.))));
    }
  }
  return scene;
}

// The game's flame and smoke as eight rings from a cell's middle to its rim: the mean over the 64 cells of fire_single_6_pm and
// smoke_dense_a_anim, every cell the same.
std::array<std::vector<std::array<float, 4>>, 2> FirePictures() {
  constexpr std::array<std::array<double, 8>, 2> RINGS = {{{0.106, 0.106, 0.099, 0.086, 0.069, 0.055, 0.037, 0.009}, {0.963, 0.863, 0.516, 0.196, 0.065, 0.019, 0.004, 0.}}};
  std::array<std::vector<std::array<float, 4>>, 2> made;
  constexpr uint32_t SIDE = TEXELS / 4;
  for (uint32_t which = 0; which < 2; ++which) {
    for (uint32_t texel = 0; texel < TEXELS * TEXELS; ++texel) {
      const double u = (((texel % SIDE) + 0.5) * 2. / SIDE) - 1.;
      const double v = ((((texel / TEXELS) % SIDE) + 0.5) * 2. / SIDE) - 1.;
      const double off = std::hypot(u, v);
      const double at = std::clamp((off * 8.) - 0.5, 0., 7.);
      const auto ring = static_cast<size_t>(std::min(at, 6.));
      const double alpha = (off < 1.) ? std::lerp(RINGS[which][ring], RINGS[which][ring + 1], at - static_cast<double>(ring)) : 0.;
      made[which].push_back({0.5f, 0.5f, 0.5f, static_cast<float>(alpha)});
    }
  }
  return made;
}

// The torches' light by the loop over each fire's own cards; the flames are not in it.
std::vector<double> FireLoop(const Scene& scene) {
  std::vector<double> light;
  const size_t cards = scene.particles.size() / FIRES;
  for (size_t ray = 0; ray < scene.origins.size(); ++ray) {
    const size_t fire = ray * FIRES / scene.origins.size();
    const Vector torch = scene.torch + FirePlace(static_cast<uint32_t>(fire));
    const Vector to_torch = torch - scene.origins[ray];
    const Vector direction = Unit(to_torch);
    double left = 1.;
    for (const Particle& card : std::span(scene.particles).subspan(fire * cards, cards)) {
      if (card.picture == FIRST) continue;
      left *= 1. - Takes(card, Build(card, Unit(torch - card.place), &direction), scene.origins[ray], direction, Length(to_torch) - 0.02);
    }
    light.push_back(left > DARK ? left : 0.);
  }
  return light;
}

double Mean(const auto& values) {
  double sum = 0.;
  for (const auto value : values) sum += value;
  return sum / static_cast<double>(values.size());
}

Verdict Judge(const Bench& bench, const Scene& scene, const Lights& lights, const Truth& truth, uint32_t picture) {
  Verdict verdict;
  verdict.words = JudgeWords(bench, scene, lights, picture);
  const double sun = Worst(lights.sun, truth.sun);
  const double torch = Worst(lights.torch, truth.torch);
  const double chance = Worst(lights.chance, std::vector<double>(lights.torch.begin(), lights.torch.end()));
  const double mean_off = std::abs((Mean(lights.chance) / Mean(lights.torch)) - 1.);
  verdict.sun = sun <= DARK + 0.0015;
  verdict.torch = torch <= DARK + 0.002;
  // The roulette's noise is at most half of SMOKE_FAINT a frame, and a light under SMOKE_OPAQUE is none without chance.
  verdict.chance = mean_off <= 0.005 && chance <= DARK + 0.005 && std::ranges::all_of(lights.off, [](float value) { return value == 1.f; });
  std::printf("  the sun's worst %.5f, the torch's %.5f, by chance %.5f, its mean off by %.3f %%\n", sun, torch, chance, mean_off * 100.);
  return verdict;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  pictures = MakePictures();
  Bench bench(repository, argv[2], argv[3]);
  Scene cards = {.particles = MakeParticles(), .torch = {1., 10.5, 0.5}};
  // The ground, every fourth row 4 m up: rays that start inside the smoke.
  for (uint32_t y = 0; y < GRID; ++y) {
    for (uint32_t x = 0; x < GRID; ++x) cards.origins.push_back({-11.03 + (0.3 * x), (y % 4 == 3) ? 4. : 0., -11.07 + (0.3 * y)});
  }
  bench.Show(cards);
  const Truth truth = Loop(bench, cards);
  const auto shaded = [](const std::vector<double>& light) { return std::ranges::count_if(light, [](double left) { return left < 0.95 && left > 0.05; }); };
  Check(shaded(truth.sun) > 1000 && shaded(truth.torch) > 1000, std::format("the loop: {} and {} of {} rays through smoke, their mean light {:.3f} and {:.3f}", shaded(truth.sun),
                                                                              shaded(truth.torch), truth.sun.size(), Mean(truth.sun), Mean(truth.torch)));
  double turn = 0.;
  for (size_t index = 0; index < truth.torch.size(); ++index) turn += std::abs(truth.torch[index] - truth.game[index]) / static_cast<double>(truth.torch.size());
  std::printf("  told: a card with an axis turned across the ray (RTX Remix), not toward its own place (the game): %.4f of the light on average\n", turn);

  const Verdict shipped = Judge(bench, cards, bench.Trace({}), truth, FIRST_PICTURE);
  Check(shipped.words, "the words: every card's own");
  Check(shipped.sun, "the sun's rays: the loop's light");
  Check(shipped.torch, "a torch's rays: the loop's light");
  Check(shipped.chance, "a torch's rays by chance: the same light on average, 1 without DI_SMOKE");
  Check(JudgeWords(bench, cards, bench.Trace({.picture = 0}), 0), "no picture at hand: id 0, and SMOKE_WHOLE where the game draws none");

  const auto caught = [&](const char* what, const Run& run, bool Verdict::*by) {
    std::printf("planted: %s\n", what);
    Check(!(Judge(bench, cards, bench.Trace(run), truth, FIRST_PICTURE).*by), std::format("CAUGHT {}", what));
  };
  caught("a mirrored card", {.make = {{"smoke_card.hlsli", "const float3 height = (y * turn.x - x * turn.y) * size.y;", "const float3 height = -(y * turn.x - x * turn.y) * size.y;"}}}, &Verdict::sun);
  caught("the two triangles' places swapped",
         {.rays = {{"rt_scene.hlsli", "float2(hit.x + hit.y, hit.y) : float2(hit.x, hit.x + hit.y)", "float2(hit.x, hit.x + hit.y) : float2(hit.x + hit.y, hit.y)"}}}, &Verdict::sun);
  caught("the squares drawn in as a disc's", {.drawn_in = 0.75}, &Verdict::sun);
  caught("the next picture's id", {.picture = FIRST_PICTURE + 1}, &Verdict::sun);
  caught("a particle met twice", {.defines = {"CONTROL_SMOKE_TWICE"}}, &Verdict::torch);
  caught("boxes of half the size", {.boxes = {{"rt_smoke_boxes.cs_6_5.hlsl", "const float half_side = sqrt(", "const float half_side = 0.5f * sqrt("}}}, &Verdict::torch);
  caught("a leaning card taken as square",
         {.rays = {{"rt_smoke_rays.hlsli", "(shares * squares.yx - shares.yx * leaning) / (squares.x * squares.y - leaning * leaning)", "shares / squares"}}}, &Verdict::torch);
  caught("another record's words", {.record = SMOKE_RECORD - 1}, &Verdict::torch);
  caught("cards that do not turn to the torch", {.rays = {{"rt_smoke_rays.hlsli", "if (smoke.kind == 0u) {", "if (false) {"}}}, &Verdict::torch);
  caught("no switch", {.rays = {{"rt_di_surface.hlsli", "(di_flags & DI_SMOKE) == 0u || !(ray_length", "!(ray_length"}}}, &Verdict::chance);

  // A big fire's own light: past its flames, dimmed by its smoke alone.
  pictures = FirePictures();
  const auto keeps = [&](const Run& run, const Scene& scene) {
    const Lights lights = bench.Trace(run);
    const double mean = Mean(lights.torch);
    const double worst = Worst(lights.torch, FireLoop(scene));
    std::printf("  its light left: %.3f, by chance %.3f, the worst ray %.5f from the loop's\n", mean, Mean(lights.chance), worst);
    return mean >= 0.8 && Mean(lights.chance) >= 0.8 && worst <= DARK + 0.002;
  };
  const auto all_left = [](const Lights& lights) {
    return std::ranges::all_of(lights.torch, [](float left) { return left == 1.f; }) && std::ranges::all_of(lights.chance, [](float left) { return left == 1.f; });
  };
  const Scene flames = BigFires(5., false);
  bench.Show(flames);
  Check(all_left(bench.Trace({})), "a big fire's flames alone: all of its own light left at 5 m");
  Check(std::ranges::any_of(bench.Trace({}).sun, [](float left) { return left < 0.9f; }), "the sun's rays still meet them");
  for (const double metres : {2., 10., 5.}) {
    const Scene fire = BigFires(metres, true);
    bench.Show(fire);
    Check(keeps({}, fire), std::format("a big fire with its smoke: at least 0.8 of its own light left at {:.0f} m", metres));
  }
  // The last scene shown.
  const Scene fire = BigFires(5., true);
  const std::string shipped_line = "if (smoke.own_light > SMOKE_FLAME) continue;";
  const auto fire_caught = [&](const char* what, const std::string& to) {
    std::printf("planted: %s\n", what);
    Check(!keeps({.rays = {{"rt_smoke_rays.hlsli", shipped_line, to}}}, fire), std::format("CAUGHT {}", what));
  };
  fire_caught("flames in the torches' rays", "");
  fire_caught("a card's other light asked (the same for smoke and flames)", "if (smoke.glow > SMOKE_FLAME) continue;");
  fire_caught("the smoke left out with the flames", "if (smoke.own_light > 0.f) continue;");

  // Rays that start past a card's upper edge.
  const Scene tips = Tips();
  const std::vector<double> tips_light = FireLoop(tips);
  bench.Show(tips);
  const auto tips_off = [&](const Run& run) { return Worst(bench.Trace(run).torch, tips_light); };
  const double tips_shipped = tips_off({});
  Check(tips_shipped <= DARK + 0.002 && std::ranges::count_if(tips_light, [](double left) { return left < 0.9; }) > 1000,
        std::format("rays that start past a card's edge meet it: the worst {:.5f} from the loop's, whose mean light is {:.3f}", tips_shipped, Mean(tips_light)));
  const auto tips_caught = [&](const char* what, const std::string& to) {
    const double worst = tips_off({.boxes = {{"rt_smoke_boxes.cs_6_5.hlsl", "max(past_edge.x * past_edge.x, past_edge.y * past_edge.y)", to}}});
    Check(worst > DARK + 0.002, std::format("CAUGHT {}: {:.3f} from the loop's", what, worst));
  };
  tips_caught("boxes to the farthest corner alone", "0.f");
  tips_caught("boxes to the farthest edge, the sphere's radius square to it",
              "max(squares.x * far_corner.x * far_corner.x, squares.y * far_corner.y * far_corner.y) + smoke.radius * smoke.radius");

  // The host's lines.
  const auto once = [&](const std::string& file, const std::string& line) {
    std::ifstream stream(repository + "\\src\\games\\twattila\\" + file, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return !line.empty() && text.contains(line) && text.find(line) == text.rfind(line);
  };
  Check(once("dlaa_helper\\rt_d3d12.hpp", "boxes_dispatch = {smoke_record + sun_cards_count, quads};")
            && once("dlaa_helper\\rt_d3d12.hpp", "smoke_boxes_blas_->GetGPUVirtualAddress(), smoke_record + sun_cards_count, true, nullptr, SMOKE_PLACE, SMOKE_BOXES_INSTANCE);")
            && once("dlaa_helper\\rt_d3d12.hpp", "((smoke_boxes_built && smoke_scene) ? DI_SMOKE : 0u)"),
        "wires: the boxes' record, their mask, the torches' switch");
  Check(once("dlaa_helper\\rt_di_shade.hlsl", "weight *= TorchSmokeLeft(surface.origin, light_sample.position, uint4(id.xy, frame, DIM_SMOKE_TORCH));")
            && once("dlaa_helper\\rt_neeat_first.hlsl", "pick.arriving *= TorchSmokeLeft(origin, pick.light_point, uint4(id.xy, frame, DIM_SMOKE_TORCH + ray));")
            && once("dlaa_helper\\rt_di_gradient.hlsl", "TorchSmokeLeft(surface.origin, light_sample.position, uint4(uint2(picked), picked_last ? frame - 1u : frame, DIM_SMOKE_TORCH))"),
        "wires: each of the torches' passes asks it once, the light that is held against another trace's by that trace's number");
  Check(once("rt_core.hpp", "      if (runtime.settings.smoke_shadows) {\n        runtime.particles = 0;")
            && once("dlaa_helper\\rt_d3d12.hpp", "BindTraced(list, slot, decided.scene, decided.smoke, torch_settings,"),
        "wires: the map keeps its particles; the torches' request has the smoke at its address");
  Check(once("rt_core.hpp", "const bool cards_for_rays = runtime.settings.smoke_cards && (runtime.di_frame + 1 == runtime.frame || SmokeInPaths(runtime.settings));")
            && once("rt_core.hpp", "(runtime.settings.smoke_shadows || (cards_for_rays && cards)) && smoke_quads != 0"),
        "wires: beside the smoke's map no cards while neither torches nor paths ask");
  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
