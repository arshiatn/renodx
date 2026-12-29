/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The paths' environment map (R-2383): the helper's own rt_env_bake.hlsl, rt_env.hlsli and bc6u_compress.hlsl (RTXPT's encoder,
// unchanged) on the GPU, at the helper's sizes (a 1024 cube with 8 MIPs, packed as BC6U, a 1024 importance map), over 8 made
// ambient cubes, the 3 distinct ones of the day1 / night1 / sea1 recordings and a Warhammer III one.
// The format's own error: an end colour is stored as its half's bits h over 31, rounded down, and reads 31 (h / 31) + 15 (0
// stays 0): at most 15 steps of the half off (30 below h = 31), 1.47 % of the value.
// First bars: E-4, E-5, E-5b and E-5c as first written leave out a step of RTXPT's own. Where its form is over one the test
// prints FAIL and the reason, and judges a second bar with that step in it. The last line counts them.
// E-1: Game's Look: a plane under the map, times the shader's own EnvReceiver, gets the game's OpenSky(n) (the shipped one,
//   cut out of rt_path.hlsli) within 1 % per channel, 1,006 normals. The map alone against it is printed, not judged. A cube of
//   one colour passes by its colour: with every texel off alike, 8 % of the halves from 0.01 to 1,000 would be over 1 % by the
//   format alone, up to 1.5 %. S0's are 0.98 %; a sky of several colours averages that out.
// E-1b: the plane under the map alone gets the fit's closed form (OpenSky's part up to degree 2, by the test's own quadrature,
//   windowed) within 1 % of the channel's mean.
// E-1d: EnvEval at the MIP of 0 to 3 diffuse bounces is the map's formula within 1.47 % of it + 1 % of the mean.
// E-1e: a made cube with a colour for each face and MIP: 0 and 1 bounces read MIP 0's, 2 and 3 MIP 2's, along the six axes.
// The window is off where the map without it is above 0, else its lowest light is 0 to 2 % of the mean.
// E-2: the map's mean from 4,096 stratified draws by importance and by uniform directions, within 0.5 % per channel; the
//   luminance's variance at 1 sample at most x0.05 by importance (not judged for one colour).
// E-2b: each importance texel is the mean of luminance and average of the formula at its 16 directions, within 0.1 % of it +
//   0.01 % of the mean.
// E-3: the density's integral 1 within 0.1 %; the draws in 6 x 8 x 8 direction bins against it, the cubes' chi-squares
//   summed per seed (each cube its own numbers), p > 0.01 for 3 seeds.
// E-4: each RGBA16F MIP's energy (exact solid angles) within 0.1 % of MIP 0's; second: its share of MIP 0's within 0.1 % of the
//   test's own chain's, which has RTXPT's plain store in it: toward zero on each MIP, as D3D11.3 3.2.2 says it must.
//   E-4b: each BC6U MIP's within 1.47 % of that.
// E-4c: a bright texel in a face's corner, one and two MIPs on: the test's own weighted mean within 0.2 %.
// E-5: a cube of one colour: every texel of every MIP that colour's nearest half before the packing, the format's reading of
//   it after; second, before: MIP n's at most n steps under the colour rounded toward zero (after: E-5b's second). Its
//   importance one value.
// E-5b: no packed texel further off, in steps of the half, than 15 (30 below h = 31) + its block's range; second: one step more,
//   + the error D3D11.3 allows exp2(log2(v + 1)) - 1, by which RTXPT's encoder draws a block's ends in and which nothing holds
//   in the block's range where it has one colour.
// E-5c: made blocks, 16 even steps of grey in shuffled places: 17 + the range x (1 / 30 + 1 / 128); second: the same for light
//   from 1 up, and every ramp with 1 / 15 of its range more. The encoder draws the ends in by 1/32 of log2(light + 1): below 1
//   that moves a texel's place on a wide ramp by up to one of its 15.
// E-6: an unchanged cube skips the bake (the predicate), one fp32 step in one colour of one side runs it; each of the 18 colours
//   a step up alone, and the 4x's flag, are changes.
// E-7: a black sky: every draw's density and light 0, its direction finite.
// NVIDIA's Sky Light (R-3362), from two made sky cubes of 64 a side: one smooth with x y, y z and z x terms, and the same with its
// straight-down face one colour brighter than any sky, as the game's cube has it.
// E-8: EnvEval is the cube read by direction, y at least 0 (the test's own linear read), within 1.47 % of it + 1 % of the mean. Under the
//   horizon each direction has the horizon's light, so all of it meets in one point straight down, and the format draws each 4 x 4 block
//   there on one line between two colours. So the same bar is judged on the map before the packing, by the test's own read of it; second,
//   after it: the range of the blocks read there more, as E-5b allows a packed texel.
//   E-8b: an open plane under the map gets that read's cosine mean within 1 %, 1,006 normals. E-8c: EnvPlane gets the nine numbers' light
//   of the same read within 1 % of the channel's mean. E-8d: EnvReceiver and the scale are 1.
// E-9: the same cube 60 times: no bake. E-9b: one texel's green a half's step up, two texels changed places, Game's Look and back: one
//   bake each. E-9c: a cube of 32 a side: one bake.
// The game's fog in that map (R-3362), its cube in the picture's faces 6 to 11 and its numbers in the sun's texels 9 to 12:
// F-1: a fog that leaves half at the far plane, its own light 1.5 over the way: sky 2 with the bare sky 2 behind it all seen gives 2.5, a cloud
//   of 5 with a quarter of it seen 5.125, a dark one of 0.1 with none 0.1, within 1.5 % (the format's step).
// F-2: E-8's bars against the test's own fog in doubles, the way alone from height 0, with a recorded night's and a recorded sea's numbers over a
//   smooth sky, cover and bare sky. Directions within 0.3 degrees of the horizon are left out, their number printed: the night's fog of 30 m
//   ends there within one texel, 41 of the 65,536 are over the bar on right code.
// F-3: E-8b's and E-8c's bars under F-2's skies, no direction left out.
// F-4: without the mark, with Warhammer III's, with no bare sky seen: to the bit the map without the fog. (Without the fog's cube the helper
//   does not ask for it: tw_helper_lifetime.)
// F-5: the same weather 60 times: no bake. F-6: one step of each of the fog's numbers (the add-on's Fog Strength and the mark among them),
//   Warhammer III's mark, one texel's cover, one of the fog's cube, the fog off and on again: one bake each way.
// Mutants, one text of the shaders changed each, must fail their bar.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll>
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t CUBE = 1024;    // RTXPT's side for a sky made in the shader [NV: EnvMapBaker.cpp:399]
constexpr uint32_t CUBE_MIPS = 8;  // down to 8 x 8 [NV: EnvMapBaker.cpp:310]
constexpr uint32_t IMPORTANCE = 1024;
constexpr uint32_t IMPORTANCE_MIPS = 11;
constexpr uint32_t NORMALS = 1000;  // and the six axes
constexpr uint32_t PLANE_DIRECTIONS = 1u << 16;
constexpr uint32_t PDF_DIRECTIONS = 1u << 22;
constexpr uint32_t DRAWS = 1u << 18;
constexpr uint32_t MEAN_DRAWS = 4096;
constexpr uint32_t BIN_SIDE = 8;
constexpr uint32_t BINS = 6 * BIN_SIDE * BIN_SIDE;
constexpr float SCALE = 1.44f;
constexpr double ONE = 0x3C00;  // the bits of the half 1
constexpr uint32_t DESCRIPTORS = 15;  // t1, t2, t21, t22, t24, u0-u6, t19, t20, t34; of the encoder's: t0, u0

using Vector = std::array<double, 3>;
using Colour = std::array<float, 3>;
using Terms = std::array<double, 6>;
using Bits = std::array<uint16_t, 3>;  // three halves

struct Cube {
  const char* name;
  std::array<Colour, 6> sides;  // +x, -x, +y, -y, +z, -z
  bool stretched = true;        // texel 6's w: OpenSky's 4x on y
};

const std::array<Cube, 12> CUBES = {{
    {.name = "S0 one colour (halves)", .sides = {{{0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}}}},
    {.name = "S1 one colour", .sides = {{{0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}}}},
    {.name = "S2 blue over brown", .sides = {{{0.5f, 0.9f, 1.6f}, {0.5f, 0.9f, 1.6f}, {1.f, 2.f, 4.f}, {0.2f, 0.15f, 0.1f}, {0.5f, 0.9f, 1.6f}, {0.5f, 0.9f, 1.6f}}}},
    {.name = "S3 one bright side", .sides = {{{4.f, 3.f, 2.f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}}}},
    {.name = "S4 only the top", .sides = {{{}, {}, {2.f, 3.f, 5.f}, {}, {}, {}}}},
    {.name = "S5 equal pairs, no 4x", .sides = {{{1.f, 1.2f, 1.5f}, {1.f, 1.2f, 1.5f}, {1.4f, 1.8f, 2.6f}, {1.4f, 1.8f, 2.6f}, {0.9f, 1.f, 1.2f}, {0.9f, 1.f, 1.2f}}}, .stretched = false},
    {.name = "S6 near pairs, no 4x", .sides = {{{1.f, 1.1f, 1.2f}, {1.f, 1.1f, 1.2f}, {1.2f, 1.3f, 1.5f}, {1.2f, 1.3f, 1.5f}, {0.9f, 1.f, 1.1f}, {0.9f, 1.f, 1.1f}}}, .stretched = false},
    {.name = "day1",
     .sides = {{{2.07259202f, 2.72962141f, 3.90284348f}, {0.715525508f, 1.51283288f, 3.38623786f}, {1.78072095f, 3.19075537f, 6.37649298f},
                {1.64380097f, 1.99736691f, 3.00157118f}, {2.47167373f, 3.19075537f, 4.57592058f}, {0.803382993f, 1.51283288f, 3.38623786f}}}},
    {.name = "night1",
     .sides = {{{0.0183568373f, 0.113147244f, 0.302028179f}, {0.0843458772f, 0.25140965f, 0.329249382f}, {0.113147244f, 0.14661482f, 0.302028179f},
                {0.0716555119f, 0.0981725156f, 0.113147244f}, {0.227990538f, 0.357749164f, 0.556306243f}, {0.357749164f, 0.484819651f, 0.673664808f}}}},
    {.name = "sea1",
     .sides = {{{1.24938297f, 2.65296006f, 4.08957958f}, {1.81052768f, 4.08957958f, 8.47760963f}, {1.87992179f, 4.41778469f, 7.70094156f},
                {2.73829269f, 4.5302825f, 8.47760963f}, {2.82507896f, 5.2377367f, 8.16202545f}, {2.56911969f, 5.61255884f, 8.63781166f}}}},
    {.name = "wh3 forest",
     .sides = {{{0.842020452f, 1.11528826f, 1.70806956f}, {0.142266318f, 0.318722725f, 0.660016835f}, {0.480104566f, 0.941109419f, 2.02065897f},
                {0.113108993f, 0.110311747f, 0.0286051743f}, {0.301111698f, 0.507900715f, 0.885145485f}, {0.165051371f, 0.335167825f, 0.702948034f}}},
     .stretched = false},
    {.name = "S7 -z a step below +z", .sides = {{{1.f, 1.1f, 1.2f}, {1.f, 1.1f, 1.2f}, {1.2f, 1.3f, 1.5f}, {1.2f, 1.3f, 1.5f}, {0.900000036f, 1.00000012f, 1.10000014f}, {0.9f, 1.f, 1.1f}}}, .stretched = false},
}};

// The bake's record, as the shader has it.
struct Fit {
  std::array<uint32_t, 4> changed;
  std::array<float, 4> base;  // w: the window's share
  std::array<std::array<float, 4>, 3> linear;
  std::array<std::array<float, 4>, 3> quadratic;
  std::array<std::array<float, 4>, 3> crossed;
  std::array<uint32_t, 4> picture;
  std::array<std::array<float, 4>, 6> cube;
};
static_assert(sizeof(Fit) == 288);

struct Drawn {
  Colour direction;
  float pdf;
  Colour light;
  float unused;
};

// probe.hlsl's root constants.
struct Constants {
  uint32_t count = 0;
  uint32_t seed = 0;
  uint32_t across = 0;
  uint32_t uniform_draws = 0;
  uint32_t bounces = 0;
  uint32_t pattern = 0;
  uint32_t mip = 0;
  uint32_t face = 0;
};

enum Pass : size_t { FIT, BASE, MIP, IMPORTANCE_BASE, IMPORTANCE_MIP, PICTURE_HASH, PICTURE, PICTURE_FIT, PASSES };
enum Source : size_t { BAKE, ENVIRONMENT, ENCODER, FOG, SOURCES };  // rt_env_bake.hlsl, rt_env.hlsli, bc6u_compress.hlsl, rt_battle_fog.hlsli
constexpr size_t FLATS = 3;  // F-1's one-colour pictures
constexpr uint32_t PICTURE_SIDE = 64;

struct Shaders {
  std::array<ComPtr<ID3D12PipelineState>, PASSES> bake;
  ComPtr<ID3D12PipelineState> encoder;
  ComPtr<ID3D12PipelineState> read;
  ComPtr<ID3D12PipelineState> receiver;
  ComPtr<ID3D12PipelineState> plane;
  ComPtr<ID3D12PipelineState> draw;
  ComPtr<ID3D12PipelineState> pattern;
  ComPtr<ID3D12PipelineState> unpack;
};

// What the bars judge: of one cube, and of the made maps, the trigger and a black sky (judge_made's). *_off with a bar of its
// own: over it; *_second: over the second one.
struct Result {
  double look = 0.0;           // E-1, the largest relative error
  double alone = 0.0;          // the same without EnvReceiver
  double alone_mean = 0.0;
  double closed = 0.0;         // E-1b
  double direction_off = 0.0;  // E-1d
  double share = 1.0;          // the window's
  double lowest = 0.0;         // the map's lowest light over its mean, unclamped
  double unwindowed = 0.0;     // the same without the window
  double mean_apart = 0.0;     // E-2
  double variance_ratio = 0.0;
  double importance_off = 0.0;  // E-2b
  double density = 0.0;         // E-3's integral
  std::array<double, 3> chi_squared = {};
  std::array<int, 3> freedom = {};
  double energy = 0.0;  // E-4
  double chain_off = 0.0;  // its second bar
  double packed_energy = 0.0;  // E-4b
  uint64_t off_colour = 0;     // E-5: the RGBA16F cube's channels, the BC6U one's, the importance's texels
  uint64_t off_colour_second = 0;
  uint64_t packed_off_colour = 0;
  uint64_t off_importance = 0;
  double packed_off = 0.0;  // E-5b
  double packed_off_second = 0.0;
  uint64_t wrong_mip = 0;  // E-1e
  double corner_off = 0.0;  // E-4c
  double ramp_off = 0.0;    // E-5c
  double ramp_off_second = 0.0;
  double ramp_off_drawn = 0.0;  // every ramp, the drawing in counted
  bool skipped_same = false;  // E-6
  bool skipped_stepped = false;
  bool skipped_other = false;
  uint32_t missed_changes = 0;  // of 19
  uint64_t wrong_black = 0;     // E-7
  double picture_off = 0.0;       // E-8, of its bar
  double picture_unpacked = 0.0;  // before the packing
  double picture_off_second = 0.0;
  double picture_worst = 0.0;     // degrees from straight down of the direction furthest off, and of the farthest one over the bar
  double picture_farthest = 0.0;
  double picture_plane = 0.0;     // E-8b
  double picture_numbers = 0.0;   // E-8c
  double picture_factor = 0.0;    // E-8d, off 1
  uint32_t picture_idle = 0;      // E-9: bakes of 60
  uint32_t picture_missed = 0;    // E-9b, E-9c: of 4
  uint32_t picture_left_out = 0;  // F-2's directions at the horizon
  std::array<double, FLATS> fog_flat = {};  // F-1
  uint32_t fog_changed = 0;       // F-4, a bit a case
  uint32_t fog_idle = 0;          // F-5: bakes of 60
  uint32_t fog_missed = 0;        // F-6: of 16
};

bool Window(const Result& result) {
  if (result.unwindowed >= 0.0) return result.share == 1.0;
  return result.share < 1.0 && result.lowest >= -1e-4 && result.lowest <= 0.02;
}

double Dot(const Vector& a, const Vector& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// The direction at (u, v) of a cube's face, -1 to 1 across and down it.
Vector FaceDirection(uint32_t face, double u, double v) {
  return std::array<Vector, 6>{{{1.0, -v, -u}, {-1.0, -v, u}, {u, 1.0, v}, {u, -1.0, -v}, {u, -v, 1.0}, {-u, -v, -1.0}}}[face];
}

// A sky cube made by the test, its texels as the halves the card has.
struct Picture {
  uint32_t side = 0;
  std::vector<Colour> texels;  // the six faces' rows; behind them the fog's cube's, where the picture has it
  std::vector<Colour> seen;    // how much of the bare sky is seen (all three alike)
  ComPtr<ID3D12Resource> texture;
};

// That cube along `direction` (of any length), filtered linearly, past a face's edge the neighbour's texel.
Colour ReadPicture(const Picture& picture, const Vector& direction) {
  const auto place = [&](const Vector& along) {
    int axis = 0;
    for (int other = 1; other < 3; ++other) {
      if (std::abs(along[other]) > std::abs(along[axis])) axis = other;
    }
    const double reach = std::abs(along[axis]);
    const bool negative = along[axis] < 0.0;
    const double u = (axis == 0) ? (negative ? along[2] : -along[2]) : ((axis == 2 && negative) ? -along[0] : along[0]);
    const double v = (axis == 1) ? (negative ? -along[2] : along[2]) : -along[1];
    return std::tuple{static_cast<uint32_t>(axis * 2 + (negative ? 1 : 0)), (u / reach + 1.0) * 0.5 * picture.side - 0.5, (v / reach + 1.0) * 0.5 * picture.side - 0.5};
  };
  const auto [face, x, y] = place(direction);
  Colour light = {};
  for (int corner = 0; corner < 4; ++corner) {
    const double column = std::floor(x) + (corner & 1);
    const double row = std::floor(y) + (corner >> 1);
    const double weight = (1.0 - std::abs(x - column)) * (1.0 - std::abs(y - row));
    const auto [on, across, down] = place(FaceDirection(face, (column + 0.5) * 2.0 / picture.side - 1.0, (row + 0.5) * 2.0 / picture.side - 1.0));
    const auto texel = [&](double at) { return static_cast<size_t>(std::clamp(std::lround(at), 0l, static_cast<long>(picture.side) - 1)); };
    const Colour& of = picture.texels[(on * size_t{picture.side} + texel(down)) * picture.side + texel(across)];
    for (int channel = 0; channel < 3; ++channel) light[channel] += static_cast<float>(weight * of[channel]);
  }
  return light;
}

// How much of the bare sky F-2's clouds let through: smooth, 0.1 to 0.9.
float WeatherSeen(uint32_t face, uint32_t x, uint32_t y) {
  const Vector along = FaceDirection(face % 6, (x + 0.5) * 2.0 / PICTURE_SIDE - 1.0, (y + 0.5) * 2.0 / PICTURE_SIDE - 1.0);
  return static_cast<float>(0.5 + 0.4 * along[0] / std::sqrt(Dot(along, along)));
}

// The game's fog as the sun's texels hold it (rt_battle_fog.hlsli): 9's w, then 10 to 12.
struct Fog {
  float leg = 0.f;  // Warhammer III's mark
  std::array<float, 4> a = {};
  std::array<float, 4> b = {};
  std::array<float, 4> c = {};
};
constexpr Fog HALF_FOG = {.a = {3.f, 3.f, 3.f, 30.f}, .b = {0.f, 0.005f, 0.f, 0.5f}, .c = {1.f, 0.f, 1.f, 2.f}};
// Two recordings' weathers (12-23): scale 1 / (1000 (1 - strength)) and start 8 (1 - start) - 4, as rt_fog_numbers.cs_5_0.hlsl writes them.
constexpr Fog NIGHT = {.a = {0.012f, 0.023f, 0.047f, 30.f}, .b = {0.24f, 1.f / 240.f, 1.52f, 0.93f}, .c = {1.f / 700.f, 0.37f, 1.f, 2.f}};
constexpr Fog SEA = {.a = {2.257f, 3.285f, 3.512f, 60.f}, .b = {0.06f, 0.001f, -0.4f, 1.f}, .c = {1.f / 200.f, 0.41f, 1.f, 2.f}};

// battlefog00 over the 13,000 m to the far plane along the unit direction `along`, from height 0, on the share `seen` of the bare sky `bare`
// in `sky` (which has its clouds): the test's own writing of the game's curve, at Fog Strength 1.
Colour ThroughFog(const Fog& fog, const Vector& along, const Colour& sky, double seen, const Colour& bare) {
  constexpr double FAR_PLANE = 13000.0;
  const auto within = [](double value) { return std::clamp(value, 0.0, 1.0); };
  const auto step = [](double value) { return value * value * (3.0 - 2.0 * value); };
  const double low = within((fog.a[3] - FAR_PLANE * along[1]) / fog.a[3]);
  const double amount = fog.b[0] * step(low) + within(fog.b[3] * (1.0 - std::exp(-(FAR_PLANE * fog.b[1] + fog.b[2]))));
  const double hidden = within(step(within(FAR_PLANE * std::hypot(along[0], along[2]) * fog.c[0])) * amount);
  const double toward_sky = within(2.0 * amount * fog.c[1]);
  Colour light;
  for (int channel = 0; channel < 3; ++channel) {
    const double own = fog.a[channel] + (bare[channel] - fog.a[channel]) * toward_sky;
    light[channel] = static_cast<float>(std::max(sky[channel] + seen * hidden * (own - bare[channel]), 0.0));
  }
  return light;
}

// A direction's terms up to degree 2 that a cube's light has: 1, x, y, z, (3 y^2 - 1) / 2, x^2 - z^2.
Terms TermsOf(const Vector& along) {
  return {1.0, along[0], along[1], along[2], 1.5 * along[1] * along[1] - 0.5, along[0] * along[0] - along[2] * along[2]};
}

// A colour's nearest halves.
Bits HalfBits(const Colour& light) {
  return {DirectX::PackedVector::XMConvertFloatToHalf(light[0]), DirectX::PackedVector::XMConvertFloatToHalf(light[1]), DirectX::PackedVector::XMConvertFloatToHalf(light[2])};
}

// How far, in steps of the half, exp2(log2(v + 1)) - 1 may lie from v, the half of `bits`: D3D11.3 allows log2 2^-21 (absolute
// from 0.5 to 2, else relative) and exp2 2^-21 relative.
double DrawnInError(double bits) {
  const double light = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(bits));
  const double step = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(bits + 1.0)) - light;
  return (light + 1.0) * std::ldexp(1.0 + std::numbers::ln2 * std::max(1.0, std::log2(light + 1.0)), -21) / step;
}

// E-5b's bars, E-5c's formula, by a block's least and largest bits.
double PackedFirst(double least, double largest) {
  return ((least < 31.0) ? 30.0 : 15.0) + largest - least;
}
double PackedSecond(double least, double largest) {
  const double error = std::max(DrawnInError(least), DrawnInError(largest));
  return ((least - error - 1.0 < 31.0) ? 31.0 : 16.0) + largest - least + error;
}
double Ramp(double least, double largest) {
  return 17.0 + (largest - least) * (1.0 / 30.0 + 1.0 / 128.0);
}

// The equal-area octahedral square's direction (Clarberg 2008, sec. 2), the test's own.
Vector SquareDirection(double x, double y) {
  const double across = 2.0 * x - 1.0;
  const double down = 2.0 * y - 1.0;
  const double past = 1.0 - std::abs(across) - std::abs(down);
  const double radius = 1.0 - std::abs(past);
  const double angle = (radius > 0.0) ? ((std::abs(down) - std::abs(across)) / radius + 1.0) * std::numbers::pi / 4.0 : 0.0;
  const double reach = radius * std::sqrt(2.0 - radius * radius);
  return {std::copysign(std::cos(angle) * reach, across), std::copysign(std::sin(angle) * reach, down), std::copysign(1.0 - radius * radius, past)};
}

double Luminance(const Colour& light) {
  return 0.2126 * light[0] + 0.7152 * light[1] + 0.0722 * light[2];
}

// probe.hlsl's.
Vector EvenDirection(uint32_t index, uint32_t count) {
  const double height = 1.0 - (2.0 * index + 1.0) / count;
  const double turn = static_cast<double>(index * 2654435769u) * (2.0 * std::numbers::pi / 4294967296.0);
  const double across = std::sqrt(1.0 - height * height);
  return {std::cos(turn) * across, std::sin(turn) * across, height};
}

// rt_sky.hlsli's OpenSky, without the scale.
double OpenSky(const Cube& cube, const Vector& normal, int channel) {
  const double stretch = cube.stretched ? 4.0 : 1.0;
  const Vector squared = {normal[0] * normal[0], normal[1] * normal[1] * stretch * stretch, normal[2] * normal[2]};
  double light = 0.0;
  for (int axis = 0; axis < 3; ++axis) light += squared[axis] * cube.sides[axis * 2 + ((normal[axis] < 0.0) ? 1 : 0)][channel];
  return light / (squared[0] + squared[1] + squared[2]);
}

uint32_t Bin(const Vector& direction) {
  int axis = 0;
  for (int other = 1; other < 3; ++other) {
    if (std::abs(direction[other]) > std::abs(direction[axis])) axis = other;
  }
  const double reach = std::abs(direction[axis]);
  const auto place = [&](int other) {
    return std::min(static_cast<uint32_t>((direction[other % 3] / reach * 0.5 + 0.5) * BIN_SIDE), BIN_SIDE - 1);
  };
  return (axis * 2 + ((direction[axis] < 0.0) ? 1 : 0)) * BIN_SIDE * BIN_SIDE + place(axis + 1) * BIN_SIDE + place(axis + 2);
}

// The chance of a chi-square at least this large (Wilson & Hilferty 1931).
double ChiSquaredTail(double value, int freedom) {
  const double spread = 2.0 / (9.0 * freedom);
  return 0.5 * std::erfc((std::cbrt(value / freedom) - (1.0 - spread)) / std::sqrt(2.0 * spread));
}

std::string ReadText(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text(std::istreambuf_iterator<char>(file), {});
  std::erase(text, '\r');
  return text;
}

// The helper's own files for an #include of them, as the test has them (a mutant's text), and the game's ambient.
class Includes : public IDxcIncludeHandler {
 public:
  using Files = std::array<std::pair<const wchar_t*, const std::string*>, 4>;  // the end of its name, its text
  Includes(IDxcUtils* utils, const Files& files) : utils_(utils), files_(files) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const auto file = std::ranges::find_if(files_, [name](const auto& known) { return std::wstring_view(name).ends_with(known.first); });
    if (file == files_.end()) return E_FAIL;
    const std::string& text = *file->second;
    ComPtr<IDxcBlobEncoding> blob;
    const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &blob);
    *source = blob.Detach();
    return made;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    *object = (id == __uuidof(IDxcIncludeHandler) || id == __uuidof(IUnknown)) ? this : nullptr;
    return (*object != nullptr) ? S_OK : E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  IDxcUtils* utils_;
  Files files_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler)));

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

  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = DESCRIPTORS * 64,
                                                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  // The importance map's mark (E-6) needs its view in a heap the CPU reads, too.
  const D3D12_DESCRIPTOR_HEAP_DESC plain_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1};
  ComPtr<ID3D12DescriptorHeap> plain;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&plain_desc, IID_PPV_ARGS(&plain))));
  const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  uint32_t next_table = 0;

  uint64_t fence_value = 0;
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    next_table = 0;
    return device->GetDeviceRemovedReason() == S_OK;
  };
  tw_test::ResourcePool pool;
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap_type, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    if (heap_type != D3D12_HEAP_TYPE_DEFAULT) return pool.Buffer(device.Get(), size, heap_type);
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap_type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1,
                                      .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto texture = [&](uint32_t width, uint32_t height, uint16_t slices, uint16_t mips, DXGI_FORMAT format, D3D12_RESOURCE_STATES state,
                           D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices,
                                      .MipLevels = mips, .Format = format, .SampleDesc = {.Count = 1}, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  };
  const auto written = [&]() {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &barrier);
  };

  // The helper's shapes: its table's registers, b0, its static sampler (rt_d3d12.hpp).
  const std::array<D3D12_DESCRIPTOR_RANGE, 6> ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 1, .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 21, .OffsetInDescriptorsFromTableStart = 2},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 24, .OffsetInDescriptorsFromTableStart = 4},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 7, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 5},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 19, .OffsetInDescriptorsFromTableStart = 12},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 34, .OffsetInDescriptorsFromTableStart = 14},
  }};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
       .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 0, .Num32BitValues = sizeof(Constants) / 4}},
  }};
  const D3D12_STATIC_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                             .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                             .MaxLOD = D3D12_FLOAT32_MAX};
  const auto signature = [&](const D3D12_ROOT_SIGNATURE_DESC& desc) {
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3D12RootSignature> made;
    if (SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr))) {
      device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&made));
    }
    return made;
  };
  const ComPtr<ID3D12RootSignature> root = signature({.NumParameters = 2, .pParameters = parameters.data(), .NumStaticSamplers = 1, .pStaticSamplers = &sampler});
  // The encoder's own, RTXPT's layout: t0, u0, a point sampler [NV: EnvMapBaker.cpp:173-179].
  const std::array<D3D12_DESCRIPTOR_RANGE, 2> encoder_ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 1},
  }};
  const D3D12_ROOT_PARAMETER encoder_table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                              .DescriptorTable = {.NumDescriptorRanges = 2, .pDescriptorRanges = encoder_ranges.data()}};
  const D3D12_STATIC_SAMPLER_DESC point = {.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                           .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, .MaxLOD = D3D12_FLOAT32_MAX};
  const ComPtr<ID3D12RootSignature> encoder_root = signature({.NumParameters = 1, .pParameters = &encoder_table, .NumStaticSamplers = 1, .pStaticSamplers = &point});
  CHECK(root != nullptr && encoder_root != nullptr);

  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper\\";
  const std::array<std::string, SOURCES> texts = {ReadText(helper + "rt_env_bake.hlsl"), ReadText(helper + "rt_env.hlsli"), ReadText(helper + "bc6u_compress.hlsl"),
                                                   ReadText(helper + "..\\rt_battle_fog.hlsli")};
  const std::string leg_fog_text = ReadText(helper + "..\\rt_leg_fog.hlsli");
  const std::string probe_text = ReadText(repository + "\\test\\tw_rt_env\\probe.hlsl");
  CHECK(std::ranges::none_of(texts, &std::string::empty) && !probe_text.empty() && !leg_fog_text.empty());
  // The game's ambient as the paths have it, out of rt_sky.hlsli: AmbientCube and OpenSky, one after the other there.
  const std::string path_text = ReadText(helper + "rt_sky.hlsli");
  const size_t open_sky_start = path_text.find("float3 AmbientCube(float3 direction) {");
  const size_t open_sky_last = path_text.find("float3 OpenSky(float3 normal) {");
  CHECK(open_sky_start != std::string::npos && open_sky_last != std::string::npos && open_sky_start < open_sky_last);
  const std::string open_sky_text = path_text.substr(open_sky_start, path_text.find("\n}\n", open_sky_last) + 3 - open_sky_start);

  const auto pipeline = [&](const std::string& text, const std::array<std::string, SOURCES>& from, const wchar_t* entry, ID3D12RootSignature* with) {
    Includes includes(utils.Get(), {{{L"open_sky.hlsli", &open_sky_text}, {L"rt_env.hlsli", &from[ENVIRONMENT]}, {L"rt_battle_fog.hlsli", &from[FOG]},
                                     {L"rt_leg_fog.hlsli", &leg_fog_text}}});
    const DxcBuffer source = {.Ptr = text.data(), .Size = text.size(), .Encoding = DXC_CP_UTF8};
    std::array<LPCWSTR, 7> arguments = {L"-T", L"cs_6_5", L"-E", entry, L"-O3", L"-D", L"QUALITY=0"};  // the encoder's "Fast"
    ComPtr<IDxcResult> compiled;
    compiler->Compile(&source, arguments.data(), static_cast<UINT32>(arguments.size()), &includes, IID_PPV_ARGS(&compiled));
    ComPtr<ID3D12PipelineState> state;
    HRESULT status = E_FAIL;
    if (compiled) compiled->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      if (compiled) compiled->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("%ls: %s\n", entry, errors ? errors->GetStringPointer() : "no compiler result");
      return state;
    }
    ComPtr<IDxcBlob> code;
    compiled->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr);
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = with, .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
    device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&state));
    return state;
  };
  Shaders probes;  // the test's own two, which no mutant changes
  probes.pattern = pipeline(probe_text, texts, L"PatternMain", root.Get());
  probes.unpack = pipeline(probe_text, texts, L"UnpackMain", root.Get());
  CHECK(probes.pattern != nullptr && probes.unpack != nullptr);
  const auto shaders = [&](const std::array<std::string, SOURCES>& from, Shaders* made) {
    const std::array<const wchar_t*, PASSES> passes = {L"FitMain", L"BaseMain", L"MipMain", L"ImportanceMain", L"ImportanceMipMain", L"PictureHashMain", L"PictureMain", L"PictureFitMain"};
    for (size_t pass = 0; pass < passes.size(); ++pass) made->bake[pass] = pipeline(from[BAKE], from, passes[pass], root.Get());
    made->encoder = pipeline(from[ENCODER], from, L"CSMain", encoder_root.Get());
    made->read = pipeline(probe_text, from, L"ReadMain", root.Get());
    made->receiver = pipeline(probe_text, from, L"ReceiverMain", root.Get());
    made->plane = pipeline(probe_text, from, L"PlaneMain", root.Get());
    made->draw = pipeline(probe_text, from, L"DrawMain", root.Get());
    made->pattern = probes.pattern;
    made->unpack = probes.unpack;
    return std::ranges::all_of(made->bake, [](const auto& state) { return state != nullptr; }) && made->encoder != nullptr && made->read != nullptr && made->receiver != nullptr
           && made->plane != nullptr && made->draw != nullptr;
  };

  constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  constexpr D3D12_RESOURCE_STATES WRITE = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  constexpr D3D12_RESOURCE_STATES FIT_READ = READ | D3D12_RESOURCE_STATE_PREDICATION;
  constexpr D3D12_RESOURCE_FLAGS WRITABLE = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  const ComPtr<ID3D12Resource> sun = texture(14, 1, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, READ, WRITABLE);
  const ComPtr<ID3D12Resource> cube_map = texture(CUBE, CUBE, 6, CUBE_MIPS, DXGI_FORMAT_R16G16B16A16_FLOAT, WRITE, WRITABLE);
  const ComPtr<ID3D12Resource> blocks = texture(CUBE / 4, CUBE / 4, 6, CUBE_MIPS, DXGI_FORMAT_R32G32B32A32_UINT, WRITE, WRITABLE);
  const ComPtr<ID3D12Resource> packed_map = texture(CUBE, CUBE, 6, CUBE_MIPS, DXGI_FORMAT_BC6H_UF16, READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> importance = texture(IMPORTANCE, IMPORTANCE, 1, IMPORTANCE_MIPS, DXGI_FORMAT_R32_FLOAT, WRITE, WRITABLE);
  const ComPtr<ID3D12Resource> fit = buffer(sizeof(Fit), D3D12_HEAP_TYPE_DEFAULT, WRITE, WRITABLE);
  const ComPtr<ID3D12Resource> lights = buffer(uint64_t{PDF_DIRECTIONS} * 16, D3D12_HEAP_TYPE_DEFAULT, WRITE, WRITABLE);
  const ComPtr<ID3D12Resource> draws = buffer(uint64_t{DRAWS} * sizeof(Drawn), D3D12_HEAP_TYPE_DEFAULT, WRITE, WRITABLE);
  CHECK(sun && cube_map && blocks && packed_map && importance && fit && lights && draws);

  ID3D12Resource* sky_cube = nullptr;  // what NVIDIA's bake reads (t19, t20, with twelve faces t34); none for Game's Look

  // Descriptor `index` of the next dispatch's table.
  const auto place = [&](UINT index) {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{next_table * DESCRIPTORS + index} * increment;
    return handle;
  };
  const auto six_faces = [&](ID3D12Resource* resource, uint32_t mip, UINT index) {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = resource->GetDesc().Format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY,
                                                   .Texture2DArray = {.MipSlice = std::min(mip, CUBE_MIPS - 1), .ArraySize = 6}};
    device->CreateUnorderedAccessView(resource, nullptr, &view, place(index));
  };
  // The table is complete: the dispatch with it.
  const auto start = [&](ID3D12RootSignature* with, ID3D12PipelineState* state, const Constants* constants, std::array<UINT, 3> groups) {
    ID3D12DescriptorHeap* heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(with);
    D3D12_GPU_DESCRIPTOR_HANDLE table = heap->GetGPUDescriptorHandleForHeapStart();
    table.ptr += UINT64{next_table++ * DESCRIPTORS} * increment;
    list->SetComputeRootDescriptorTable(0, table);
    if (constants != nullptr) list->SetComputeRoot32BitConstants(1, sizeof(Constants) / 4, constants, 0);
    list->SetPipelineState(state);
    list->Dispatch(groups[0], groups[1], groups[2]);
    written();
  };
  // The MIPs `cube_mip` / `importance_mip` and the ones after them as the finer and coarser.
  const auto dispatch = [&](ID3D12PipelineState* state, uint32_t cube_mip, uint32_t importance_mip, const Constants& constants, std::array<UINT, 3> groups,
                            bool before_packing = false) {
    const auto structured = [&](ID3D12Resource* resource, UINT elements, UINT stride, UINT index) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = elements, .StructureByteStride = stride}};
      device->CreateUnorderedAccessView(resource, nullptr, &view, place(index));
    };
    const D3D12_SHADER_RESOURCE_VIEW_DESC packed_view = {.Format = DXGI_FORMAT_BC6H_UF16, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                                                         .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                         .Texture2DArray = {.MipLevels = CUBE_MIPS, .ArraySize = 6}};
    device->CreateShaderResourceView(packed_map.Get(), &packed_view, place(0));
    device->CreateShaderResourceView(sun.Get(), nullptr, place(1));
    // The rays' map; for the importance, the one it was packed from.
    ID3D12Resource* const map = before_packing ? cube_map.Get() : packed_map.Get();
    const D3D12_SHADER_RESOURCE_VIEW_DESC cube_view = {.Format = map->GetDesc().Format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE,
                                                       .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .TextureCube = {.MipLevels = CUBE_MIPS}};
    device->CreateShaderResourceView(map, &cube_view, place(2));
    device->CreateShaderResourceView(importance.Get(), nullptr, place(3));
    const D3D12_SHADER_RESOURCE_VIEW_DESC fit_view = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .Buffer = {.NumElements = 1, .StructureByteStride = sizeof(Fit)}};
    device->CreateShaderResourceView(fit.Get(), &fit_view, place(4));
    structured(fit.Get(), 1, sizeof(Fit), 5);
    for (uint32_t coarser = 0; coarser < 2; ++coarser) {
      six_faces(cube_map.Get(), cube_mip + coarser, 6 + coarser);
      const D3D12_UNORDERED_ACCESS_VIEW_DESC level_view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
                                                           .Texture2D = {.MipSlice = std::min(importance_mip + coarser, IMPORTANCE_MIPS - 1)}};
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &level_view, place(8 + coarser));
    }
    structured(lights.Get(), PDF_DIRECTIONS, 16, 10);
    structured(draws.Get(), DRAWS, sizeof(Drawn), 11);
    const D3D12_SHADER_RESOURCE_VIEW_DESC whole = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE,
                                                   .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .TextureCube = {.MipLevels = 1}};
    const UINT faces = (sky_cube != nullptr) ? sky_cube->GetDesc().DepthOrArraySize : 6u;
    const D3D12_SHADER_RESOURCE_VIEW_DESC sides = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                                                   .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2DArray = {.MipLevels = 1, .ArraySize = faces}};
    const D3D12_SHADER_RESOURCE_VIEW_DESC fog_sky = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY,
                                                     .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                     .TextureCubeArray = {.MipLevels = 1, .First2DArrayFace = 6, .NumCubes = 1}};
    device->CreateShaderResourceView(sky_cube, &whole, place(12));
    device->CreateShaderResourceView(sky_cube, &sides, place(13));
    device->CreateShaderResourceView((faces == 12) ? sky_cube : nullptr, &fog_sky, place(14));
    start(root.Get(), state, &constants, groups);
  };
  // Threads of 8 x 8 for a square of `side` on the six faces.
  const auto squares = [](uint32_t side) { return std::array<UINT, 3>{(side + 7) / 8, (side + 7) / 8, 6}; };

  // Every MIP of the readable RGBA16F cube into the BC6U one.
  const auto pack = [&](const Shaders& with) {
    for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC source = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .Texture2DArray = {.MostDetailedMip = mip, .MipLevels = 1, .ArraySize = 6}};
      device->CreateShaderResourceView(cube_map.Get(), &source, place(0));
      six_faces(blocks.Get(), mip, 1);
      start(encoder_root.Get(), with.encoder.Get(), nullptr, squares(CUBE >> (mip + 2)));
    }
    transition(blocks.Get(), WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(packed_map.Get(), READ, D3D12_RESOURCE_STATE_COPY_DEST);
    for (uint32_t subresource = 0; subresource < 6 * CUBE_MIPS; ++subresource) {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = packed_map.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = subresource};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = blocks.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = subresource};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    transition(blocks.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, WRITE);
    transition(packed_map.Get(), D3D12_RESOURCE_STATE_COPY_DEST, READ);
  };

  // The cube and the fog into the sun's texels. The upload must live until the list has run.
  const auto set_sun = [&](const Cube& cube, const Fog& fog) {
    std::array<std::array<float, 4>, 14> texels = {};
    for (size_t side = 0; side < 6; ++side) {
      texels[3 + side] = {cube.sides[side][0], cube.sides[side][1], cube.sides[side][2], 1.f};
    }
    texels[4][3] = SCALE;
    texels[6][3] = cube.stretched ? 1.f : 0.f;
    texels[9][3] = fog.leg;
    texels[10] = fog.a;
    texels[11] = fog.b;
    texels[12] = fog.c;
    const ComPtr<ID3D12Resource> upload = buffer(sizeof(texels), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    upload->Map(0, nullptr, &mapped);
    std::memcpy(mapped, texels.data(), sizeof(texels));
    upload->Unmap(0, nullptr);
    transition(sun.Get(), READ, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = sun.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                              .PlacedFootprint = {.Footprint = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Width = 14, .Height = 1, .Depth = 1, .RowPitch = 256}}};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(sun.Get(), D3D12_RESOURCE_STATE_COPY_DEST, READ);
    return upload;
  };
  const auto fit_cube = [&](const Shaders& with, const Cube& cube) {
    const ComPtr<ID3D12Resource> upload = set_sun(cube, {});
    dispatch(with.bake[FIT].Get(), 0, 0, {.count = 1}, {1, 1, 1});  // bake_form: Game's Look
    return upload;
  };
  // The host's order: the fit, then the rest under its predicate, `first` MIP 0's pass. Leaves the maps readable.
  const auto finish = [&](const Shaders& with, Pass first, bool fog = false) {
    transition(fit.Get(), WRITE, FIT_READ);
    list->SetPredication(fit.Get(), 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    dispatch(with.bake[first].Get(), 0, 0, {.across = (fog ? 1u : 0u)}, squares(CUBE / 2));  // bake_fog
    for (uint32_t mip = 1; mip + 1 < CUBE_MIPS; ++mip) dispatch(with.bake[MIP].Get(), mip, 0, {}, squares(CUBE >> (mip + 1)));
    transition(cube_map.Get(), WRITE, READ);
    pack(with);
    dispatch(with.bake[IMPORTANCE_BASE].Get(), 0, 0, {}, {IMPORTANCE / 16, IMPORTANCE / 16, 1}, true);
    for (uint32_t mip = 0; mip + 1 < IMPORTANCE_MIPS; ++mip) {
      const UINT groups = ((IMPORTANCE >> (mip + 1)) + 7) / 8;
      dispatch(with.bake[IMPORTANCE_MIP].Get(), 0, mip, {}, {groups, groups, 1});
    }
    list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    transition(importance.Get(), WRITE, READ);
    if (first == PICTURE) {
      transition(fit.Get(), FIT_READ, WRITE);
      dispatch(with.bake[PICTURE_FIT].Get(), 0, 0, {}, {1, 1, 1}, true);
      transition(fit.Get(), WRITE, FIT_READ);
    }
    return execute();
  };
  const auto bake = [&](const Shaders& with, const Cube& cube) {
    const ComPtr<ID3D12Resource> upload = fit_cube(with, cube);
    return finish(with, BASE);
  };
  // NVIDIA's: the picture's sum, then the fit with its form.
  const auto fit_picture = [&](const Shaders& with, const Picture& picture, bool fog = false) {
    sky_cube = picture.texture.Get();
    const uint32_t bake_fog = (fog ? 1u : 0u);
    std::array<UINT, 3> hashed = squares(picture.side);
    if (fog) {
      hashed[2] = sky_cube->GetDesc().DepthOrArraySize;
    }
    dispatch(with.bake[PICTURE_HASH].Get(), 0, 0, {.across = bake_fog}, hashed);
    dispatch(with.bake[FIT].Get(), 0, 0, {.count = 2, .across = bake_fog}, {1, 1, 1});  // bake_form
  };
  // Back to the bake's states.
  const auto reopen = [&]() {
    transition(fit.Get(), FIT_READ, WRITE);
    transition(cube_map.Get(), READ, WRITE);
    transition(importance.Get(), READ, WRITE);
  };
  const auto read_buffer = [&](ID3D12Resource* source, D3D12_RESOURCE_STATES state, uint64_t size) {
    const ComPtr<ID3D12Resource> readback = buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    transition(source, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback.Get(), 0, source, 0, size);
    transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    std::vector<uint8_t> bytes(size);
    if (!execute()) return bytes;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    std::memcpy(bytes.data(), mapped, size);
    readback->Unmap(0, nullptr);
    return bytes;
  };
  const auto read_lights = [&](uint32_t count) {
    const std::vector<uint8_t> bytes = read_buffer(lights.Get(), WRITE, uint64_t{count} * 16);
    std::vector<std::array<float, 4>> read(count);
    std::memcpy(read.data(), bytes.data(), bytes.size());
    return read;
  };
  // A readable map's subresource, its rows packed.
  const auto read_texture = [&](ID3D12Resource* source, uint32_t subresource) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    UINT rows = 0;
    UINT64 row_bytes = 0;
    UINT64 total = 0;
    device->GetCopyableFootprints(&desc, subresource, 1, 0, &footprint, &rows, &row_bytes, &total);
    const ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    transition(source, READ, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = subresource};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, READ);
    std::vector<uint8_t> texels(size_t{rows} * row_bytes);
    if (!execute()) return texels;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (UINT row = 0; row < rows; ++row) {
      std::memcpy(texels.data() + size_t{row} * row_bytes, static_cast<const uint8_t*>(mapped) + size_t{row} * footprint.Footprint.RowPitch, row_bytes);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };
  // A face of the RGBA16F cube's MIP and of the BC6U one's as a shader reads it, both as the halves' bits.
  const auto read_faces = [&](uint32_t mip, uint32_t face, std::vector<Bits>* before, std::vector<Bits>* after) {
    const uint32_t side = CUBE >> mip;
    const std::vector<uint8_t> bytes = read_texture(cube_map.Get(), mip + face * CUBE_MIPS);
    before->resize(size_t{side} * side);
    for (size_t texel = 0; texel < before->size(); ++texel) std::memcpy((*before)[texel].data(), bytes.data() + texel * 8, sizeof(Bits));
    dispatch(probes.unpack.Get(), 0, 0, {.mip = mip, .face = face}, {side / 8, side / 8, 1});
    const std::vector<std::array<float, 4>> unpacked = read_lights(side * side);
    after->resize(unpacked.size());
    for (size_t texel = 0; texel < unpacked.size(); ++texel) (*after)[texel] = HalfBits({unpacked[texel][0], unpacked[texel][1], unpacked[texel][2]});
  };
  // The largest share of `allowed` (the block's least and largest bits) by which a texel of a face's 4 x 4 blocks is off.
  const auto packed_off = [](const std::vector<Bits>& before, const std::vector<Bits>& after, uint32_t side, double (*allowed)(double least, double largest)) {
    double off = 0.0;
    for (uint32_t block = 0; block < side * side / 16; ++block) {
      const size_t corner = size_t{block / (side / 4)} * 4 * side + size_t{block % (side / 4)} * 4;
      for (int channel = 0; channel < 3; ++channel) {
        double least = 1e9;
        double largest = 0.0;
        double worst = 0.0;
        for (uint32_t texel = 0; texel < 16; ++texel) {
          const size_t at = corner + size_t{texel / 4} * side + texel % 4;
          least = std::min<double>(least, before[at][channel]);
          largest = std::max<double>(largest, before[at][channel]);
          worst = std::max(worst, std::abs(double(before[at][channel]) - after[at][channel]));
        }
        off = std::max(off, worst / allowed(least, largest));
      }
    }
    return off;
  };
  const auto read_draws = [&](const Shaders& with, uint32_t count, uint32_t seed, uint32_t across, bool uniform_draws) {
    dispatch(with.draw.Get(), 0, 0, {.count = count, .seed = seed, .across = across, .uniform_draws = uniform_draws ? 1u : 0u},
             {std::min(count / 64, 1024u), std::max(count / 65536, 1u), 1});
    const std::vector<uint8_t> bytes = read_buffer(draws.Get(), WRITE, uint64_t{count} * sizeof(Drawn));
    std::vector<Drawn> read(count);
    std::memcpy(read.data(), bytes.data(), bytes.size());
    return read;
  };

  // A sky cube of `side` x `side` texels by `light_at` a face and a place on it, readable; `seen_at` its alpha (null: 0). Of twelve faces the last six are
  // the fog's cube.
  const auto make_picture = [&](uint32_t side, const auto& light_at, uint16_t faces = 6, float (*seen_at)(uint32_t face, uint32_t x, uint32_t y) = nullptr) {
    Picture picture = {.side = side, .texture = texture(side, side, faces, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE)};
    const UINT pitch = side * 8;  // of 256 bytes already
    const ComPtr<ID3D12Resource> upload = buffer(uint64_t{pitch} * side * faces, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    uint16_t* mapped = nullptr;
    upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t face = 0; face < faces; ++face) {
      for (uint32_t texel = 0; texel < side * side; ++texel) {
        const Bits bits = HalfBits(light_at(face, texel % side, texel / side));
        const uint16_t seen = DirectX::PackedVector::XMConvertFloatToHalf((seen_at != nullptr) ? seen_at(face, texel % side, texel / side) : 0.f);
        const float seen_there = DirectX::PackedVector::XMConvertHalfToFloat(seen);
        picture.seen.push_back({seen_there, seen_there, seen_there});
        const std::array<uint16_t, 4> stored = {bits[0], bits[1], bits[2], seen};
        std::memcpy(mapped + (size_t{face} * side * side + texel) * 4, stored.data(), sizeof(stored));
        picture.texels.push_back({DirectX::PackedVector::XMConvertHalfToFloat(bits[0]), DirectX::PackedVector::XMConvertHalfToFloat(bits[1]), DirectX::PackedVector::XMConvertHalfToFloat(bits[2])});
      }
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = picture.texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = {.Offset = uint64_t{pitch} * side * face,
                                                                    .Footprint = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Width = side, .Height = side, .Depth = 1, .RowPitch = pitch}}};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    upload->Unmap(0, nullptr);
    transition(picture.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, READ);
    execute();
    return picture;
  };
  const auto smooth = [](uint32_t side) {
    return [side](uint32_t face, uint32_t x, uint32_t y) -> Colour {
      Vector along = FaceDirection(face, (x + 0.5) * 2.0 / side - 1.0, (y + 0.5) * 2.0 / side - 1.0);
      const double length = std::sqrt(Dot(along, along));
      for (double& part : along) part /= length;
      const double xy = along[0] * along[1];
      const double yz = along[1] * along[2];
      const double zx = along[2] * along[0];
      return {static_cast<float>(2.0 * (1.0 + 0.3 * along[0] + 0.4 * along[1] + 0.5 * xy + 0.3 * yz - 0.2 * zx)),
              static_cast<float>(3.0 * (1.0 - 0.2 * along[0] + 0.5 * along[1] + 0.4 * along[2] - 0.5 * xy + 0.2 * zx)),
              static_cast<float>(5.0 * (1.0 + 0.6 * along[1] + 0.3 * yz + 0.4 * zx))};
    };
  };
  const auto diagonal = smooth(PICTURE_SIDE);
  // The two judged, then the ones that must bake again: a texel's step, two texels' places, another side.
  const std::array<Picture, 5> pictures = {
      make_picture(PICTURE_SIDE, diagonal),
      make_picture(PICTURE_SIDE, [&](uint32_t face, uint32_t x, uint32_t y) { return (face == 3) ? Colour{30.f, 40.f, 60.f} : diagonal(face, x, y); }),
      make_picture(PICTURE_SIDE, [&](uint32_t face, uint32_t x, uint32_t y) {
        Colour light = diagonal(face, x, y);
        if (face == 4 && x == 17 && y == 5) light[1] = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(HalfBits(light)[1] + 1));
        return light;
      }),
      make_picture(PICTURE_SIDE, [&](uint32_t face, uint32_t x, uint32_t y) { return (face == 0 && y == 9 && (x == 3 || x == 40)) ? diagonal(face, 43 - x, y) : diagonal(face, x, y); }),
      make_picture(PICTURE_SIDE / 2, smooth(PICTURE_SIDE / 2)),
  };
  // The fog's: F-1's three of one colour (its bare sky 2), a weather's smooth sky, cover and bare sky, the same with no bare sky seen, with one
  // texel's cover a half's step up, with one texel of the fog's cube so.
  enum FogPicture : size_t { WEATHER = FLATS, NO_COVER, SEEN_STEP, BARE_STEP };
  const auto flat = [](float light) {
    return [light](uint32_t face, uint32_t /*x*/, uint32_t /*y*/) { return (face < 6) ? Colour{light, light, light} : Colour{2.f, 2.f, 2.f}; };
  };
  const auto weather_light = [&](uint32_t face, uint32_t x, uint32_t y) {
    const Colour light = diagonal(face % 6, x, y);
    return (face < 6) ? light : Colour{0.3f * light[2], 1.2f * light[0], 1.1f * light[1]};
  };
  const std::array<Picture, 7> fog_pictures = {
      make_picture(PICTURE_SIDE, flat(2.f), 12, [](uint32_t, uint32_t, uint32_t) { return 1.f; }),
      make_picture(PICTURE_SIDE, flat(5.f), 12, [](uint32_t, uint32_t, uint32_t) { return 0.25f; }),
      make_picture(PICTURE_SIDE, flat(0.1f), 12),
      make_picture(PICTURE_SIDE, weather_light, 12, WeatherSeen),
      make_picture(PICTURE_SIDE, weather_light, 12),
      make_picture(PICTURE_SIDE, weather_light, 12, [](uint32_t face, uint32_t x, uint32_t y) {
        const float seen = WeatherSeen(face, x, y);
        return (face == 2 && x == 11 && y == 50)
                   ? DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(DirectX::PackedVector::XMConvertFloatToHalf(seen) + 1))
                   : seen;
      }),
      make_picture(PICTURE_SIDE, [&](uint32_t face, uint32_t x, uint32_t y) {
        Colour light = weather_light(face, x, y);
        if (face == 10 && x == 17 && y == 5) {
          light[1] = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(HalfBits(light)[1] + 1));
        }
        return light;
      }, 12, WeatherSeen),
  };
  for (const std::span<const Picture> made : {std::span<const Picture>(pictures), std::span<const Picture>(fog_pictures)}) {
    CHECK(std::ranges::all_of(made, [](const Picture& picture) { return picture.texture != nullptr; }));
  }

  // The exact solid angles of a face's texels, a MIP each.
  std::vector<std::vector<double>> angles(CUBE_MIPS);
  for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
    const uint32_t side = CUBE >> mip;
    std::vector<double> corners(size_t{side + 1} * (side + 1));
    for (uint32_t y = 0; y <= side; ++y) {
      for (uint32_t x = 0; x <= side; ++x) {
        const double u = 2.0 * x / side - 1.0;
        const double v = 2.0 * y / side - 1.0;
        corners[size_t{y} * (side + 1) + x] = std::atan2(u * v, std::sqrt(u * u + v * v + 1.0));
      }
    }
    angles[mip].resize(size_t{side} * side);
    for (uint32_t y = 0; y < side; ++y) {
      for (uint32_t x = 0; x < side; ++x) {
        const size_t corner = size_t{y} * (side + 1) + x;
        angles[mip][size_t{y} * side + x] = corners[corner + side + 2] - corners[corner + side + 1] - corners[corner + 1] + corners[corner];
      }
    }
  }
  std::vector<Vector> plane_directions(PLANE_DIRECTIONS);
  for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) plane_directions[index] = EvenDirection(index, PLANE_DIRECTIONS);
  // probe.hlsl's Direction for a count of NORMALS.
  std::vector<Vector> normals;
  for (uint32_t index = 0; index < NORMALS; ++index) normals.push_back(EvenDirection(index, NORMALS));
  for (int axis = 0; axis < 3; ++axis) {
    for (const double sign : {1.0, -1.0}) {
      Vector normal = {};
      normal[axis] = sign;
      normals.push_back(normal);
    }
  }
  // The importance texels' 16 directions, each as the mean of what a formula up to degree 2 takes of them.
  std::vector<Terms> importance_terms(size_t{IMPORTANCE} * IMPORTANCE);
  for (size_t texel = 0; texel < importance_terms.size(); ++texel) {
    Terms mean = {};
    for (uint32_t sample = 0; sample < 16; ++sample) {
      const Terms one = TermsOf(SquareDirection((texel % IMPORTANCE * 4 + sample % 4 + 0.5) / (IMPORTANCE * 4), (texel / IMPORTANCE * 4 + sample / 4 + 0.5) / (IMPORTANCE * 4)));
      for (size_t term = 0; term < mean.size(); ++term) mean[term] += one[term] / 16.0;
    }
    importance_terms[texel] = mean;
  }

  const auto judge = [&](const Shaders& with, const Cube& cube, Result* result) {
    if (!bake(with, cube)) return false;
    Fit made = {};
    std::memcpy(&made, read_buffer(fit.Get(), FIT_READ, sizeof(Fit)).data(), sizeof(Fit));
    result->share = made.base[3];

    // OpenSky's part up to degree 2 by the test's own quadrature (Terms), then the map's formula and the plane's light under it:
    // the degrees over what a cosine lobe leaves of them, windowed by the shader's share.
    const double bend_share = result->share / (9.0 - 8.0 * result->share);
    std::array<Terms, 3> game = {};
    for (int channel = 0; channel < 3; ++channel) {
      for (const Vector& direction : plane_directions) {
        const double open = OpenSky(cube, direction, channel);
        const Terms terms = TermsOf(direction);
        for (size_t term = 0; term < terms.size(); ++term) game[channel][term] += open * terms[term] * std::array<double, 6>{1.0, 3.0, 3.0, 3.0, 5.0, 3.75}[term] / PLANE_DIRECTIONS;
      }
    }
    const auto formula = [&](const Terms& along, int channel, double first, double second) {
      const Terms& of = game[channel];
      return of[0] + first * (of[1] * along[1] + of[2] * along[2] + of[3] * along[3]) + second * (of[4] * along[4] + of[5] * along[5]);
    };

    // E-1, E-1b, E-1d, the window.
    dispatch(with.receiver.Get(), 0, 0, {.count = NORMALS}, {(NORMALS + 6 + 63) / 64, 1, 1});
    const std::vector<std::array<float, 4>> receivers = read_lights(NORMALS + 6);
    std::vector<std::array<float, 4>> sky;
    result->lowest = 1e30;
    result->unwindowed = 1e30;
    for (uint32_t bounces = 0; bounces < 4; ++bounces) {
      dispatch(with.read.Get(), 0, 0, {.count = PLANE_DIRECTIONS, .bounces = bounces}, {PLANE_DIRECTIONS / 64, 1, 1});
      const std::vector<std::array<float, 4>> seen = read_lights(PLANE_DIRECTIONS);
      for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) {
        const Terms terms = TermsOf(plane_directions[index]);
        for (int channel = 0; channel < 3; ++channel) {
          const double light = formula(terms, channel, 1.5 * result->share, 4.0 * bend_share);
          const double mean = std::max(game[channel][0], 1e-30);
          result->direction_off = std::max(result->direction_off, std::abs(seen[index][channel] / SCALE - light) / (0.0147 * std::abs(light) + 0.01 * mean));
          result->lowest = std::min(result->lowest, light / mean);
          result->unwindowed = std::min(result->unwindowed, formula(terms, channel, 1.5, 4.0) / mean);
        }
      }
      if (bounces == 0) sky = seen;
    }
    for (size_t index = 0; index < normals.size(); ++index) {
      const Vector& normal = normals[index];
      std::array<double, 3> arriving = {};
      for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
        const double weight = std::max(Dot(normal, plane_directions[direction]), 0.0) * 4.0 / PLANE_DIRECTIONS;
        for (int channel = 0; channel < 3; ++channel) arriving[channel] += weight * sky[direction][channel];
      }
      for (int channel = 0; channel < 3; ++channel) {
        const double ambient = OpenSky(cube, normal, channel) * SCALE;
        const auto apart = [&](double light) { return (ambient > 0.0) ? std::abs(light / ambient - 1.0) : ((light != 0.0) ? 1e9 : 0.0); };
        result->look = std::max(result->look, apart(arriving[channel] * receivers[index][channel]));
        result->alone = std::max(result->alone, apart(arriving[channel]));
        result->alone_mean += std::min(apart(arriving[channel]), 1e3) / (3.0 * normals.size());
        result->closed = std::max(result->closed, std::abs(arriving[channel] / SCALE - formula(TermsOf(normal), channel, result->share, bend_share)) / game[channel][0]);
      }
    }

    // E-3: the density over the sphere, by bin.
    dispatch(with.read.Get(), 0, 0, {.count = PDF_DIRECTIONS}, {1024, PDF_DIRECTIONS / 65536, 1});
    const std::vector<uint8_t> density_bytes = read_buffer(lights.Get(), WRITE, uint64_t{PDF_DIRECTIONS} * 16);
    std::vector<double> expected(BINS, 0.0);
    for (uint32_t index = 0; index < PDF_DIRECTIONS; ++index) {
      std::array<float, 4> texel;
      std::memcpy(texel.data(), density_bytes.data() + size_t{index} * 16, 16);
      const double share = texel[3] * 4.0 * std::numbers::pi / PDF_DIRECTIONS;
      result->density += share;
      expected[Bin(EvenDirection(index, PDF_DIRECTIONS))] += share;
    }
    for (uint32_t seed = 0; seed < 3; ++seed) {
      // Every cube its own numbers: the cubes' chi-squares are added as independent ones.
      const std::vector<Drawn> drawn = read_draws(with, DRAWS, 1 + seed + 3 * static_cast<uint32_t>(&cube - CUBES.data()), 0, false);
      std::vector<double> found(BINS, 0.0);
      for (const Drawn& draw : drawn) found[Bin({draw.direction[0], draw.direction[1], draw.direction[2]})] += 1.0;
      // Bins with fewer than 5 expected draws as one.
      double rest_found = 0.0;
      double rest_expected = 0.0;
      result->freedom[seed] = -1;
      const auto add = [&](double hits, double of) {
        result->chi_squared[seed] += (hits - of) * (hits - of) / of;
        ++result->freedom[seed];
      };
      for (uint32_t bin = 0; bin < BINS; ++bin) {
        const double of = expected[bin] * DRAWS;
        if (of >= 5.0) {
          add(found[bin], of);
        } else {
          rest_found += found[bin];
          rest_expected += of;
        }
      }
      if (rest_expected > 0.5 || rest_found > 0.0) add(rest_found, std::max(rest_expected, 0.5));
    }

    // E-2, E-2b.
    const std::vector<Drawn> by_importance = read_draws(with, MEAN_DRAWS, 7, 64, false);
    const std::vector<Drawn> even = read_draws(with, MEAN_DRAWS, 7, 64, true);
    const auto spread = [](const std::vector<Drawn>& drawn, std::array<double, 3>* mean) {
      double sum = 0.0;
      double squares = 0.0;
      for (const Drawn& draw : drawn) {
        const double weight = (draw.pdf > 0.f) ? 1.0 / (4.0 * std::numbers::pi * draw.pdf) : 0.0;
        for (int channel = 0; channel < 3; ++channel) (*mean)[channel] += draw.light[channel] * weight / drawn.size();
        const double light = Luminance(draw.light) * weight;
        sum += light / drawn.size();
        squares += light * light / drawn.size();
      }
      return squares - sum * sum;
    };
    std::array<double, 3> importance_mean = {};
    std::array<double, 3> even_mean = {};
    const double importance_variance = spread(by_importance, &importance_mean);
    const double even_variance = spread(even, &even_mean);
    for (int channel = 0; channel < 3; ++channel) result->mean_apart = std::max(result->mean_apart, std::abs(importance_mean[channel] / even_mean[channel] - 1.0));
    // One colour: BC6U's steps alone are left of the even draws' variance.
    const bool one_colour = std::ranges::all_of(cube.sides, [&](const Colour& side) { return side == cube.sides[0]; });
    result->variance_ratio = one_colour ? -1.0 : importance_variance / even_variance;
    const std::vector<uint8_t> importance_bytes = read_texture(importance.Get(), 0);
    const std::span<const float> importances(reinterpret_cast<const float*>(importance_bytes.data()), importance_terms.size());
    const auto importance_of = [&](const Terms& along) {
      double sum = 0.0;
      for (int channel = 0; channel < 3; ++channel) {
        sum += 0.5 * (std::array<double, 3>{0.2126, 0.7152, 0.0722}[channel] + 1.0 / 3.0) * formula(along, channel, 1.5 * result->share, 4.0 * bend_share);
      }
      return sum;
    };
    const double mean_importance = importance_of({1.0});
    for (size_t texel = 0; texel < importances.size(); ++texel) {
      const double own = importance_of(importance_terms[texel]);
      result->importance_off = std::max(result->importance_off, std::abs(importances[texel] - own) / (0.001 * std::abs(own) + 0.0001 * mean_importance));
    }

    // E-4's own chain, its energy: the map's formula at MIP 0's texels, each MIP in fp32 in the shader's order, MIP 1 from the
    // texels before their store, the others from the stored ones.
    const auto toward_zero = [](float light) {
      uint16_t bits = DirectX::PackedVector::XMConvertFloatToHalf(light);
      if (DirectX::PackedVector::XMConvertHalfToFloat(bits) > light) --bits;
      return DirectX::PackedVector::XMConvertHalfToFloat(bits);
    };
    std::array<std::array<double, 3>, CUBE_MIPS> chain = {};
    for (uint32_t face = 0; face < 6; ++face) {
      std::vector<Colour> finer;
      for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
        const uint32_t side = CUBE >> mip;
        std::vector<Colour> level(size_t{side} * side);
        for (size_t texel = 0; texel < level.size(); ++texel) {
          const size_t x = texel % side;
          const size_t y = texel / side;
          Colour& light = level[texel];
          if (mip == 0) {
            const double u = (x + 0.5) * 2.0 / side - 1.0;
            const double v = (y + 0.5) * 2.0 / side - 1.0;
            const Vector along = std::array<Vector, 6>{{{1.0, -v, -u}, {-1.0, -v, u}, {u, 1.0, v}, {u, -1.0, -v}, {u, -v, 1.0}, {-u, -v, -1.0}}}[face];
            const double length = std::sqrt(Dot(along, along));
            for (int channel = 0; channel < 3; ++channel) {
              double sum = made.base[channel];
              for (int axis = 0; axis < 3; ++axis) sum += (made.linear[axis][channel] + made.quadratic[axis][channel] * along[axis] / length) * along[axis] / length;
              light[channel] = static_cast<float>(std::clamp(sum, 0.0, 65504.0));
            }
          } else {
            const size_t corner = y * 2 * (side * 2) + x * 2;
            float whole = 0.f;
            for (const size_t child : {corner, corner + 1, corner + side * 2, corner + side * 2 + 1}) {
              const float angle = static_cast<float>(angles[mip - 1][child]);
              whole += angle;
              for (int channel = 0; channel < 3; ++channel) light[channel] += finer[child][channel] * angle;
            }
            for (float& part : light) part = toward_zero(part / whole);
          }
          for (int channel = 0; channel < 3; ++channel) chain[mip][channel] += angles[mip][texel] * toward_zero(light[channel]);
        }
        finer = std::move(level);
      }
    }

    // E-4, E-4b, E-5, E-5b.
    std::array<double, 3> full = {};
    const Bits nearest = HalfBits(cube.sides[0]);
    Bits truncated = nearest;
    for (int channel = 0; channel < 3; ++channel) {
      if (DirectX::PackedVector::XMConvertHalfToFloat(nearest[channel]) > cube.sides[0][channel]) --truncated[channel];
    }
    for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
      std::array<double, 3> energy = {};
      std::array<double, 3> packed_energy = {};
      for (uint32_t face = 0; face < 6; ++face) {
        std::vector<Bits> before;
        std::vector<Bits> after;
        read_faces(mip, face, &before, &after);
        for (size_t texel = 0; texel < before.size(); ++texel) {
          for (int channel = 0; channel < 3; ++channel) {
            energy[channel] += angles[mip][texel] * DirectX::PackedVector::XMConvertHalfToFloat(before[texel][channel]);
            packed_energy[channel] += angles[mip][texel] * DirectX::PackedVector::XMConvertHalfToFloat(after[texel][channel]);
            if (!one_colour) continue;
            if (before[texel][channel] != nearest[channel]) ++result->off_colour;
            if (before[texel][channel] > nearest[channel] || before[texel][channel] + mip < truncated[channel]) ++result->off_colour_second;
            if (after[texel][channel] != 31 * (nearest[channel] / 31) + 15) ++result->packed_off_colour;
          }
        }
        result->packed_off = std::max(result->packed_off, packed_off(before, after, CUBE >> mip, PackedFirst));
        result->packed_off_second = std::max(result->packed_off_second, packed_off(before, after, CUBE >> mip, PackedSecond));
      }
      if (mip == 0) full = energy;
      for (int channel = 0; channel < 3; ++channel) {
        result->energy = std::max(result->energy, std::abs(energy[channel] / full[channel] - 1.0));
        result->chain_off = std::max(result->chain_off, std::abs(energy[channel] / full[channel] - chain[mip][channel] / chain[0][channel]));
        result->packed_energy = std::max(result->packed_energy, std::abs(packed_energy[channel] / energy[channel] - 1.0));
      }
    }
    if (one_colour) {
      result->off_importance += static_cast<uint64_t>(std::ranges::count_if(importances, [&](float value) { return value != importances[0]; }));
    }
    reopen();
    return true;
  };

  // The maps the test makes itself (probe.hlsl's PatternMain), and the trigger.
  const auto judge_made = [&](const Shaders& with, Result* result) {
    const auto fill = [&](uint32_t pattern, uint32_t mip) { dispatch(probes.pattern.Get(), mip, 0, {.pattern = pattern, .mip = mip}, squares(CUBE >> mip)); };

    // E-1e: the colour of a face and MIP along the six axes.
    for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) fill(0, mip);
    transition(cube_map.Get(), WRITE, READ);
    pack(with);
    transition(cube_map.Get(), READ, WRITE);
    for (uint32_t bounces = 0; bounces < 4; ++bounces) {
      dispatch(with.read.Get(), 0, 0, {.count = 0, .bounces = bounces}, {1, 1, 1});
      const std::vector<std::array<float, 4>> read = read_lights(6);
      for (uint32_t face = 0; face < 6; ++face) {
        const uint32_t stored = 31 * (496 + ((bounces < 2) ? 0 : 12) + face) + 15;
        for (int channel = 0; channel < 3; ++channel) {
          if (HalfBits({read[face][channel] / SCALE, 0.f, 0.f})[0] != stored) ++result->wrong_mip;
        }
      }
    }

    // E-5c: the ramps.
    fill(1, 2);
    transition(cube_map.Get(), WRITE, READ);
    pack(with);
    for (uint32_t face = 0; face < 6; ++face) {
      std::vector<Bits> before;
      std::vector<Bits> after;
      read_faces(2, face, &before, &after);
      result->ramp_off = std::max(result->ramp_off, packed_off(before, after, CUBE >> 2, Ramp));
      result->ramp_off_second = std::max(result->ramp_off_second, packed_off(before, after, CUBE >> 2, [](double least, double largest) {
                                           return (least < ONE) ? 1e30 : Ramp(least, largest);
                                         }));
      result->ramp_off_drawn = std::max(result->ramp_off_drawn, packed_off(before, after, CUBE >> 2, [](double least, double largest) { return Ramp(least, largest) + (largest - least) / 15.0; }));
    }
    transition(cube_map.Get(), READ, WRITE);

    // E-4c: a bright corner texel of MIP 5, one and two MIPs on.
    fill(2, 5);
    for (uint32_t mip = 5; mip < 7; ++mip) dispatch(with.bake[MIP].Get(), mip, 0, {}, squares(CUBE >> (mip + 1)));
    transition(cube_map.Get(), WRITE, READ);
    double corner = 100.0;
    for (uint32_t mip = 6; mip < 8; ++mip) {
      const uint32_t finer = CUBE >> (mip - 1);
      const std::vector<double>& weights = angles[mip - 1];
      corner = 1.0 + (corner - 1.0) * weights[0] / (weights[0] + weights[1] + weights[finer] + weights[finer + 1]);
      for (uint32_t face = 0; face < 6; ++face) {
        uint16_t first = 0;
        std::memcpy(&first, read_texture(cube_map.Get(), mip + face * CUBE_MIPS).data(), sizeof(first));
        result->corner_off = std::max(result->corner_off, std::abs(DirectX::PackedVector::XMConvertHalfToFloat(first) / corner - 1.0));
      }
    }
    transition(cube_map.Get(), READ, WRITE);

    // E-6: a baked cube again, its importance map's 1 x 1 marked before: kept; -z's blue one step of an fp32 up, or another
    // cube: written.
    const uint32_t last = IMPORTANCE_MIPS - 1;
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = last}};
    const auto kept = [&](const Cube& cube) {
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &view, plain->GetCPUDescriptorHandleForHeapStart());
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &view, heap->GetCPUDescriptorHandleForHeapStart());
      next_table = 1;
      ID3D12DescriptorHeap* heaps[] = {heap.Get()};
      list->SetDescriptorHeaps(1, heaps);
      const std::array<float, 4> mark = {-7.f, 0.f, 0.f, 0.f};
      list->ClearUnorderedAccessViewFloat(heap->GetGPUDescriptorHandleForHeapStart(), plain->GetCPUDescriptorHandleForHeapStart(), importance.Get(), mark.data(), 0, nullptr);
      written();
      if (!bake(with, cube)) return false;
      float value = 0.f;
      std::memcpy(&value, read_texture(importance.Get(), last).data(), sizeof(value));
      reopen();
      return value == -7.f;
    };
    kept(CUBES.front());
    result->skipped_other = kept(CUBES.back());
    result->skipped_same = kept(CUBES.back());
    Cube stepped = CUBES.back();
    stepped.sides[5][2] = std::nextafter(stepped.sides[5][2], 1e9f);
    result->skipped_stepped = kept(stepped);
    for (int change = 0; change < 19; ++change) {
      Cube changed = CUBES.back();
      if (change < 18) {
        float& light = changed.sides[change / 3][change % 3];
        light = std::nextafter(light, 1e9f);
      } else {
        changed.stretched = !changed.stretched;
      }
      Fit made = {};
      for (const Cube& cube : {CUBES.back(), changed}) {
        const ComPtr<ID3D12Resource> upload = fit_cube(with, cube);
        std::memcpy(&made, read_buffer(fit.Get(), WRITE, sizeof(Fit)).data(), sizeof(Fit));
      }
      if (made.changed[0] == 0) ++result->missed_changes;
    }

    // E-7.
    if (!bake(with, {.name = "black"})) return false;
    for (const Drawn& draw : read_draws(with, MEAN_DRAWS, 7, 64, false)) {
      const bool held = draw.pdf == 0.f && draw.light == Colour{} && std::ranges::all_of(draw.direction, [](float part) { return std::isfinite(part); });
      if (!held) ++result->wrong_black;
    }
    reopen();
    return device->GetDeviceRemovedReason() == S_OK;
  };

  // The baked map of NVIDIA's Sky Light against `truth`, the light along `plane_directions`; those within `horizon` degrees of the horizon are
  // not judged one by one.
  const auto judge_sky = [&](const Shaders& with, const std::vector<Colour>& truth, double horizon, Result* result) {
    dispatch(with.receiver.Get(), 0, 0, {.count = NORMALS}, {(NORMALS + 6 + 63) / 64, 1, 1});
    const std::vector<std::array<float, 4>> receivers = read_lights(NORMALS + 6);
    dispatch(with.plane.Get(), 0, 0, {.count = NORMALS}, {(NORMALS + 6 + 63) / 64, 1, 1});
    const std::vector<std::array<float, 4>> planes = read_lights(NORMALS + 6);
    dispatch(with.read.Get(), 0, 0, {.count = PLANE_DIRECTIONS}, {PLANE_DIRECTIONS / 64, 1, 1});
    const std::vector<std::array<float, 4>> sky = read_lights(PLANE_DIRECTIONS);
    // MIP 0 before the packing, and the range of the block a texel lies in.
    Picture unpacked = {.side = CUBE};
    Picture ranges = {.side = CUBE};
    for (uint32_t face = 0; face < 6; ++face) {
      std::vector<Bits> before;
      std::vector<Bits> after;
      read_faces(0, face, &before, &after);
      const size_t first = unpacked.texels.size();
      for (const Bits& bits : before) {
        unpacked.texels.push_back({DirectX::PackedVector::XMConvertHalfToFloat(bits[0]), DirectX::PackedVector::XMConvertHalfToFloat(bits[1]), DirectX::PackedVector::XMConvertHalfToFloat(bits[2])});
      }
      ranges.texels.resize(unpacked.texels.size());
      for (size_t block = 0; block < before.size() / 16; ++block) {
        const size_t corner = first + block / (CUBE / 4) * 4 * CUBE + block % (CUBE / 4) * 4;
        for (int channel = 0; channel < 3; ++channel) {
          float least = 1e9f;
          float largest = 0.f;
          for (size_t texel = 0; texel < 16; ++texel) {
            const float light = unpacked.texels[corner + texel / 4 * CUBE + texel % 4][channel];
            least = std::min(least, light);
            largest = std::max(largest, light);
          }
          for (size_t texel = 0; texel < 16; ++texel) ranges.texels[corner + texel / 4 * CUBE + texel % 4][channel] = largest - least;
        }
      }
    }
    // The nine numbers a channel: 1, x, y, z, x^2 - 1/3, y^2 - 1/3, z^2 - 1/3, x y, y z, z x (their light on a plane: 1, 2/3, 1/4).
    std::array<std::array<double, 10>, 3> numbers = {};
    const auto terms = [](const Vector& along) {
      return std::array<double, 10>{1.0, along[0], along[1], along[2], along[0] * along[0] - 1.0 / 3.0, along[1] * along[1] - 1.0 / 3.0, along[2] * along[2] - 1.0 / 3.0,
                                    along[0] * along[1], along[1] * along[2], along[2] * along[0]};
    };
    constexpr std::array<double, 10> ON_A_PLANE = {1.0, 2.0, 2.0, 2.0, 1.875, 1.875, 1.875, 3.75, 3.75, 3.75};  // 3, 7.5 and 15 of a mean x 2/3, 1/4, 1/4
    for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
      const Vector& along = plane_directions[direction];
      const auto of = terms(along);
      for (int channel = 0; channel < 3; ++channel) {
        for (size_t term = 0; term < of.size(); ++term) numbers[channel][term] += truth[direction][channel] * of[term] / PLANE_DIRECTIONS;
      }
    }
    for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
      const Colour before = ReadPicture(unpacked, plane_directions[direction]);
      const Colour range = ReadPicture(ranges, plane_directions[direction]);
      const double from_below = std::acos(std::clamp(-plane_directions[direction][1], -1.0, 1.0)) * 180.0 / std::numbers::pi;
      if (std::abs(from_below - 90.0) < horizon) {
        ++result->picture_left_out;
        continue;
      }
      for (int channel = 0; channel < 3; ++channel) {
        const double allowed = 0.0147 * truth[direction][channel] + 0.01 * numbers[channel][0];
        const double off = std::abs(sky[direction][channel] - truth[direction][channel]);
        if (off / allowed > result->picture_off) {
          result->picture_off = off / allowed;
          result->picture_worst = from_below;
        }
        if (off > allowed) result->picture_farthest = std::max(result->picture_farthest, from_below);
        result->picture_unpacked = std::max(result->picture_unpacked, std::abs(before[channel] - truth[direction][channel]) / allowed);
        result->picture_off_second = std::max(result->picture_off_second, off / (allowed + range[channel]));
      }
    }
    for (size_t normal = 0; normal < normals.size(); ++normal) {
      std::array<double, 3> arriving = {};
      std::array<double, 3> want = {};
      for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
        const double weight = std::max(Dot(normals[normal], plane_directions[direction]), 0.0) * 4.0 / PLANE_DIRECTIONS;
        for (int channel = 0; channel < 3; ++channel) {
          arriving[channel] += weight * sky[direction][channel];
          want[channel] += weight * truth[direction][channel];
        }
      }
      const auto of = terms(normals[normal]);
      for (int channel = 0; channel < 3; ++channel) {
        result->picture_plane = std::max(result->picture_plane, std::abs(arriving[channel] * receivers[normal][channel] / want[channel] - 1.0));
        double light = 0.0;
        for (size_t term = 0; term < of.size(); ++term) light += numbers[channel][term] * of[term] * ON_A_PLANE[term];
        result->picture_numbers = std::max(result->picture_numbers, std::abs(planes[normal][channel] - light) / numbers[channel][0]);
        result->picture_factor = std::max({result->picture_factor, std::abs(receivers[normal][channel] - 1.0), std::abs(planes[normal][3] - 1.0)});
      }
    }
  };

  // NVIDIA's Sky Light: the two judged cubes, each from a map of Game's Look (whose scale the sun's texel holds), then the trigger.
  const auto judge_pictures = [&](const Shaders& with, Result* result) {
    const auto fitted = [&]() {
      Fit made = {};
      std::memcpy(&made, read_buffer(fit.Get(), WRITE, sizeof(Fit)).data(), sizeof(Fit));
      return made;
    };
    for (size_t index = 0; index < 2; ++index) {
      const Picture& picture = pictures[index];
      if (!bake(with, CUBES[7])) return false;
      reopen();
      fit_picture(with, picture);
      if (!finish(with, PICTURE)) return false;
      std::vector<Colour> truth(PLANE_DIRECTIONS);
      for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
        const Vector& along = plane_directions[direction];
        truth[direction] = ReadPicture(picture, {along[0], std::max(along[1], 0.0), along[2]});
      }
      judge_sky(with, truth, 0.0, result);
      reopen();
    }

    const auto bakes = [&](const Picture& picture) {
      fit_picture(with, picture);
      return fitted().changed[0] != 0;
    };
    bakes(pictures[0]);
    for (int frame = 0; frame < 60; ++frame) result->picture_idle += (bakes(pictures[0]) ? 1 : 0);
    for (size_t index = 2; index < pictures.size(); ++index) {
      bakes(pictures[0]);
      if (!bakes(pictures[index]) || bakes(pictures[index])) ++result->picture_missed;
    }
    bakes(pictures[0]);
    const ComPtr<ID3D12Resource> upload = fit_cube(with, CUBES[7]);
    const bool left = fitted().changed[0] != 0;
    if (!left || !bakes(pictures[0]) || bakes(pictures[0])) ++result->picture_missed;
    return device->GetDeviceRemovedReason() == S_OK;
  };

  // The game's fog in that map: F-1 to F-6, on pictures of twelve faces (the sky, then the cube the fog reads).
  const auto judge_fogs = [&](const Shaders& with, Result* result) {
    // Each from a map of Game's Look, so that the bake runs whatever stood there.
    const auto bake_fogged = [&](const Picture& picture, const Fog& fog, bool asked) {
      if (!bake(with, CUBES[7])) return false;
      reopen();
      const ComPtr<ID3D12Resource> upload = set_sun(CUBES[7], fog);
      fit_picture(with, picture, asked);
      return finish(with, PICTURE, asked);
    };
    constexpr std::array<float, FLATS> WANT = {2.5f, 5.125f, 0.1f};
    for (size_t flat = 0; flat < FLATS; ++flat) {
      if (!bake_fogged(fog_pictures[flat], HALF_FOG, true)) return false;
      dispatch(with.read.Get(), 0, 0, {.count = 4096}, {64, 1, 1});
      for (const std::array<float, 4>& light : read_lights(4096)) {
        for (int channel = 0; channel < 3; ++channel) result->fog_flat[flat] = std::max(result->fog_flat[flat], std::abs(light[channel] / double{WANT[flat]} - 1.0));
      }
      reopen();
    }

    const Picture& weather = fog_pictures[WEATHER];
    const size_t faces = size_t{6} * weather.side * weather.side;
    const Picture bare = {.side = weather.side, .texels = {weather.texels.begin() + faces, weather.texels.end()}};
    const Picture seen = {.side = weather.side, .texels = weather.seen};
    for (const Fog& fog : {NIGHT, SEA}) {
      if (!bake_fogged(weather, fog, true)) return false;
      std::vector<Colour> truth(PLANE_DIRECTIONS);
      for (uint32_t direction = 0; direction < PLANE_DIRECTIONS; ++direction) {
        const Vector& along = plane_directions[direction];
        const Vector upward = {along[0], std::max(along[1], 0.0), along[2]};
        truth[direction] = ThroughFog(fog, along, ReadPicture(weather, upward), ReadPicture(seen, upward)[0], ReadPicture(bare, upward));
      }
      judge_sky(with, truth, 0.3, result);
      reopen();
    }

    // F-4: the map's bits, before the packing and after it, against those of a bake that was not asked for the fog.
    const auto map_bits = [&] {
      std::vector<Bits> all;
      for (uint32_t face = 0; face < 6; ++face) {
        std::vector<Bits> before;
        std::vector<Bits> after;
        read_faces(0, face, &before, &after);
        all.insert(all.end(), before.begin(), before.end());
        all.insert(all.end(), after.begin(), after.end());
      }
      return all;
    };
    if (!bake_fogged(weather, NIGHT, false)) return false;
    const std::vector<Bits> without = map_bits();
    reopen();
    Fog unmarked = NIGHT;
    unmarked.c[3] = 0.f;
    Fog another_form = NIGHT;
    another_form.leg = 1.f;
    for (size_t index = 0; const auto& [picture, fog] : {std::pair{&weather, unmarked}, std::pair{&weather, another_form}, std::pair{&fog_pictures[NO_COVER], NIGHT}}) {
      if (!bake_fogged(*picture, fog, true)) return false;
      if (map_bits() != without) result->fog_changed |= 1u << index;
      reopen();
      ++index;
    }

    // F-5, F-6: the trigger.
    const auto bakes = [&](const Picture& picture, const Fog& fog, bool asked = true) {
      const ComPtr<ID3D12Resource> upload = set_sun(CUBES[7], fog);
      fit_picture(with, picture, asked);
      Fit made = {};
      std::memcpy(&made, read_buffer(fit.Get(), WRITE, sizeof(Fit)).data(), sizeof(Fit));
      return made.changed[0] != 0;
    };
    bakes(weather, NIGHT);
    for (int frame = 0; frame < 60; ++frame) result->fog_idle += (bakes(weather, NIGHT) ? 1 : 0);
    const auto once = [&](const Picture& picture, const Fog& fog, bool asked = true) {
      const bool held = bakes(picture, fog, asked) && !bakes(picture, fog, asked) && bakes(weather, NIGHT) && !bakes(weather, NIGHT);
      if (!held) ++result->fog_missed;
    };
    for (size_t number = 0; number < 12; ++number) {
      Fog stepped = NIGHT;
      float& changed = std::array{&stepped.a, &stepped.b, &stepped.c}[number / 4]->at(number % 4);  // c's z the add-on's Fog Strength, its w the mark
      changed = std::nextafter(changed, 1e9f);
      once(weather, stepped);
    }
    once(weather, another_form);
    once(fog_pictures[SEEN_STEP], NIGHT);
    once(fog_pictures[BARE_STEP], NIGHT);
    once(weather, NIGHT, false);
    return device->GetDeviceRemovedReason() == S_OK;
  };

  int failures = 0;
  const auto bar = [&](bool held, const std::string& what) {
    if (!held) {
      ++failures;
      std::printf("  FAIL %s\n", what.c_str());
    }
  };
  // A bar as first written, which RTXPT's own form may be over; its second one is judged.
  int first_failures = 0;
  const auto first_bar = [&](bool held, const std::string& what, const char* why) {
    if (!held) {
      ++first_failures;
      std::printf("  FAIL first bar, %s: %s\n", what.c_str(), why);
    }
  };
  constexpr const char* PLAIN_STORE = "RTXPT's plain store rounds a half toward zero, on each MIP again";
  constexpr const char* DRAWN_IN = "RTXPT's encoder takes one colour's ends from exp2(log2()), a half's step low at times, and so one of the format's 31";

  Shaders shipped;
  CHECK(shaders(texts, &shipped));
  std::array<double, 3> chi_squared = {};
  std::array<int, 3> freedom = {};
  for (const Cube& cube : CUBES) {
    Result result;
    CHECK(judge(shipped, cube, &result));
    std::printf("%-24s E-1 Game's Look off OpenSky %.4f %% (the map alone: max %.2f %% mean %.2f %%); E-1b off the closed form %.4f %%; E-1d %.3f of its bar; window share %.4f, lowest light / mean %.4f (without it %.4f)\n",
                cube.name, 100.0 * std::min(result.look, 1e4), 100.0 * std::min(result.alone, 1e4), 100.0 * result.alone_mean, 100.0 * result.closed, result.direction_off, result.share, result.lowest,
                result.unwindowed);
    std::printf("%-24s E-2 means apart %.4f %%, variance x%.5f; E-2b %.3f of its bar; E-3 integral %.6f, chi2 %.0f %.0f %.0f of %d; E-4 %.4f %% (off the own chain %.4f %%), E-4b %.4f %%; E-5 %llu (second %llu) / %llu, importance %llu; E-5b %.3f of its bar (second %.3f)\n",
                "", 100.0 * result.mean_apart, result.variance_ratio, result.importance_off, result.density, result.chi_squared[0], result.chi_squared[1], result.chi_squared[2], result.freedom[0],
                100.0 * result.energy, 100.0 * result.chain_off, 100.0 * result.packed_energy, static_cast<unsigned long long>(result.off_colour), static_cast<unsigned long long>(result.off_colour_second),
                static_cast<unsigned long long>(result.packed_off_colour), static_cast<unsigned long long>(result.off_importance), result.packed_off, result.packed_off_second);
    const std::string name = cube.name;
    bar(result.look <= 0.01, name + " E-1 Game's Look");
    bar(result.closed <= 0.01, name + " E-1b the map's own plane light");
    bar(result.direction_off <= 1.0, name + " E-1d");
    bar(Window(result), name + " the window");
    bar(result.mean_apart <= 0.005, name + " E-2 means");
    bar(result.variance_ratio <= 0.05, name + " E-2 variance");
    bar(result.importance_off <= 1.0, name + " E-2b");
    bar(std::abs(result.density - 1.0) <= 0.001, name + " E-3 integral");
    first_bar(result.energy <= 0.001, name + " E-4", PLAIN_STORE);
    bar(result.chain_off <= 0.001, name + " E-4, second");
    bar(result.packed_energy <= 0.0147, name + " E-4b");
    first_bar(result.off_colour == 0, name + " E-5 before the packing", PLAIN_STORE);
    bar(result.off_colour_second == 0, name + " E-5 before the packing, second");
    first_bar(result.packed_off_colour == 0, name + " E-5 after it", "a colour at the edge of one of the format's steps of 31, a half's step low by the store or the encoder, falls into the one below");
    bar(&cube != &CUBES[0] || result.off_importance == 0, name + " E-5 the importance");
    first_bar(result.packed_off <= 1.0, name + " E-5b", DRAWN_IN);
    bar(result.packed_off_second <= 1.0, name + " E-5b, second");
    for (size_t seed = 0; seed < 3; ++seed) {
      chi_squared[seed] += result.chi_squared[seed];
      freedom[seed] += result.freedom[seed];
    }
  }
  for (size_t seed = 0; seed < 3; ++seed) {
    const double chance = ChiSquaredTail(chi_squared[seed], freedom[seed]);
    std::printf("E-3 seed %zu: chi-square %.1f of %d, p %.4f\n", seed + 1, chi_squared[seed], freedom[seed], chance);
    bar(chance > 0.01, "E-3 chi-square, seed " + std::to_string(seed + 1));
  }
  {
    Result result;
    CHECK(judge_made(shipped, &result));
    std::printf("E-1e %llu of 72 reads wrong; E-4c the corner texel %.4f %% off; E-5c %.3f of its bar (second, light from 1 up: %.3f, every ramp: %.3f); E-6 the same cube again: %s, one step off: %s, another: %s, changes missed: %u of 19; "
                "E-7 %llu draws of a black sky wrong\n",
                static_cast<unsigned long long>(result.wrong_mip), 100.0 * result.corner_off, result.ramp_off, result.ramp_off_second, result.ramp_off_drawn, result.skipped_same ? "skipped" : "baked", result.skipped_stepped ? "skipped" : "baked",
                result.skipped_other ? "skipped" : "baked", result.missed_changes, static_cast<unsigned long long>(result.wrong_black));
    bar(result.wrong_mip == 0, "E-1e");
    bar(result.corner_off <= 0.002, "E-4c");
    first_bar(result.ramp_off <= 1.0, "E-5c",
              "RTXPT's encoder draws the ends in by 1/32 of log2(light + 1), below 1 up to a whole step of a wide ramp, and its fit starts from there");
    bar(result.ramp_off_second <= 1.0, "E-5c, second, light from 1 up");
    bar(result.ramp_off_drawn <= 1.0, "E-5c, second, every ramp");
    bar(result.skipped_same && !result.skipped_stepped && !result.skipped_other && result.missed_changes == 0, "E-6");
    bar(result.wrong_black == 0, "E-7");
  }
  const auto print_pictures = [](const Result& result) {
    std::printf("E-8 the sky cube %.3f of its bar (the worst %.2f degrees from straight down, the farthest over it %.2f; before the packing %.3f; second %.3f), E-8b an open plane %.4f %%, E-8c without a ray %.4f %%, E-8d factor and scale off 1 by %.4f; E-9 %u bakes of 60 under one cube, E-9b/c %u of 4 changes missed\n",
                result.picture_off, result.picture_worst, result.picture_farthest, result.picture_unpacked, result.picture_off_second, 100.0 * result.picture_plane, 100.0 * result.picture_numbers, result.picture_factor, result.picture_idle, result.picture_missed);
  };
  {
    Result result;
    CHECK(judge_pictures(shipped, &result));
    print_pictures(result);
    first_bar(result.picture_off <= 1.0, "E-8", "straight down the horizon's colours meet in one block, which the format draws on one line");
    bar(result.picture_unpacked <= 1.0, "E-8 before the packing");
    bar(result.picture_off_second <= 1.0, "E-8, second");
    bar(result.picture_plane <= 0.01, "E-8b");
    bar(result.picture_numbers <= 0.01, "E-8c");
    bar(result.picture_factor == 0.0, "E-8d");
    bar(result.picture_idle == 0, "E-9");
    bar(result.picture_missed == 0, "E-9b, E-9c");
  }
  const auto print_fogs = [](const Result& result) {
    std::printf("F-1 off by %.3f %.3f %.3f %%; F-2 %.3f of its bar (before the packing %.3f; second %.3f; %u directions at the horizon left out), F-3 an open plane %.4f %%, without a ray %.4f %%, factor and scale off 1 by %.4f; F-4 cases with other bits: %X; F-5 %u bakes of 60 under one weather, F-6 %u of 16 changes missed\n",
                100.0 * result.fog_flat[0], 100.0 * result.fog_flat[1], 100.0 * result.fog_flat[2], result.picture_off, result.picture_unpacked, result.picture_off_second, result.picture_left_out, 100.0 * result.picture_plane,
                100.0 * result.picture_numbers, result.picture_factor, result.fog_changed, result.fog_idle, result.fog_missed);
  };
  {
    Result result;
    CHECK(judge_fogs(shipped, &result));
    print_fogs(result);
    bar(std::ranges::all_of(result.fog_flat, [](double off) { return off <= 0.015; }), "F-1");
    first_bar(result.picture_off <= 1.0, "F-2", "straight down the horizon's colours meet in one block, which the format draws on one line");
    bar(result.picture_unpacked <= 1.0, "F-2 before the packing");
    bar(result.picture_off_second <= 1.0, "F-2, second");
    bar(result.picture_plane <= 0.01 && result.picture_numbers <= 0.01 && result.picture_factor == 0.0, "F-3");
    bar(result.fog_changed == 0, "F-4");
    bar(result.fog_idle == 0, "F-5");
    bar(result.fog_missed == 0, "F-6");
  }

  // The mutants: a text that must stand once in its file, the cube they run on (MADE: the made maps, PICTURES: the sky cubes, FOGS: those with the
  // fog), what must break.
  constexpr size_t MADE = CUBES.size();
  constexpr size_t PICTURES = MADE + 1;
  constexpr size_t FOGS = PICTURES + 1;
  struct Mutant {
    const char* name;
    Source file;
    const char* text;
    const char* instead;
    size_t cube;
    bool (*caught)(const Result& result);
  };
  const std::array<Mutant, 50> mutants = {{
      {.name = "M1 degree 2 not divided by 1/4", .file = BAKE, .text = "4.f * up_bend * 0.5f", .instead = "up_bend * 0.5f", .cube = 7,
       .caught = [](const Result& result) { return result.closed > 0.01; }},
      {.name = "M2 the column drawn evenly", .file = ENVIRONMENT, .text = "(sum > 0.f) ? left_sum / sum : 0.5f", .instead = "0.5f", .cube = 3,
       .caught = [](const Result& result) { return result.mean_apart > 0.005 && ChiSquaredTail(result.chi_squared[0], result.freedom[0]) <= 0.01; }},
      {.name = "M3 the density without its mean", .file = ENVIRONMENT, .text = "return (mean > 0.f) ? env_importance.Load(uint3(texel, 0u)) / (mean * 12.5663706f) : 0.f;",
       .instead = "return env_importance.Load(uint3(texel, 0u)) / 12.5663706f;", .cube = 7,
       .caught = [](const Result& result) { return std::abs(result.density - 1.0) > 0.001; }},
      {.name = "M4 a MIP from one of its four", .file = BAKE, .text = "sum += cube_finer[uint3(id.xy * 2u + uint2(child & 1u, child >> 1), id.z)].rgb * angles[child];",
       .instead = "sum += cube_finer[uint3(id.xy * 2u, id.z)].rgb * angles[child];", .cube = 3,
       .caught = [](const Result& result) { return result.chain_off > 0.001; }},
      {.name = "M5 a black sky's 0 / 0", .file = ENVIRONMENT, .text = "(mean > 0.f) ? env_importance.Load(uint3(texel, 0u)) / (mean * 12.5663706f) : 0.f",
       .instead = "env_importance.Load(uint3(texel, 0u)) / (mean * 12.5663706f)", .cube = MADE,
       .caught = [](const Result& result) { return result.wrong_black != 0; }},
      {.name = "M6 the window off", .file = BAKE, .text = "if (any(LowestLight(base, linear_part, quadratic) < 0.f)) {", .instead = "if (false) {", .cube = 8,
       .caught = [](const Result& result) { return result.closed > 0.01 && !Window(result); }},
      {.name = "M7 -y's colour for +y", .file = BAKE, .text = "half_difference[axis] = 0.5f * (positive - negative);", .instead = "half_difference[axis] = 0.5f * (negative - positive);", .cube = 9,
       .caught = [](const Result& result) { return result.closed > 0.01; }},
      {.name = "M8 the lower half not folded", .file = ENVIRONMENT, .text = "if (direction.z < 0.f) q = 1.f - q.yx;", .instead = "", .cube = 7,
       .caught = [](const Result& result) { return std::abs(result.density - 1.0) > 0.001; }},
      {.name = "M9 the MIPs' faces turned", .file = BAKE, .text = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id] =", .instead = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id.yxz] =", .cube = 7,
       .caught = [](const Result& result) { return result.direction_off > 1.0; }},
      {.name = "M10 MIP 1 on the opposite faces", .file = BAKE, .text = "sum += light * angles[child];\n  }\n  cube_coarser[id] =",
       .instead = "sum += light * angles[child];\n  }\n  cube_coarser[id ^ uint3(0u, 0u, 1u)] =", .cube = 7,
       .caught = [](const Result& result) { return result.direction_off > 1.0; }},
      {.name = "M11 the last MIP for every path", .file = ENVIRONMENT, .text = "return (diffuse_bounces > 1u) ? 2.f : 0.f;", .instead = "return 7.f;", .cube = MADE,
       .caught = [](const Result& result) { return result.wrong_mip != 0; }},
      {.name = "M12 MIP 2 from the first bounce", .file = ENVIRONMENT, .text = "(diffuse_bounces > 1u)", .instead = "(diffuse_bounces > 0u)", .cube = MADE,
       .caught = [](const Result& result) { return result.wrong_mip != 0; }},
      {.name = "M13 the trigger sees +x alone", .file = BAKE, .text = "changed = changed || any(", .instead = "if (side == 0u) changed = any(", .cube = MADE,
       .caught = [](const Result& result) { return result.skipped_stepped; }},
      {.name = "M14 the importance mirrored in z", .file = BAKE, .text = "EnvDirection(place / (ENV_IMPORTANCE_SIZE * 4u))", .instead = "EnvDirection(place / (ENV_IMPORTANCE_SIZE * 4u)) * float3(1.f, 1.f, -1.f)",
       .cube = 7, .caught = [](const Result& result) { return result.importance_off > 1.0 && result.variance_ratio > 0.05; }},
      {.name = "M15 the luminance's weights moved", .file = BAKE, .text = "dot(light, float3(0.2126f, 0.7152f, 0.0722f) + 0.333333333f) * 0.5f", .instead = "dot(light, float3(0.0722f, 0.2126f, 0.7152f))", .cube = 7,
       .caught = [](const Result& result) { return result.importance_off > 1.0; }},
      {.name = "M16 a blunt importance", .file = BAKE, .text = "sum += dot(light, float3(0.2126f, 0.7152f, 0.0722f) + 0.333333333f) * 0.5f;", .instead = "sum += 1.f + 0.1f * dot(light, 0.333333333f);", .cube = 7,
       .caught = [](const Result& result) { return result.importance_off > 1.0 && result.variance_ratio > 0.05; }},
      {.name = "M17 the MIPs' plain mean", .file = BAKE, .text = "return max(abs(float4(upper, lower)), 1e-6f);", .instead = "return 1.f;", .cube = MADE,
       .caught = [](const Result& result) { return result.corner_off > 0.002; }},
      {.name = "M18 the window's gap rounded to 0", .file = BAKE, .text = "max(quadratic[axis] - below, 0.5f * abs(linear_part[axis]))", .instead = "(quadratic[axis] - below)", .cube = CUBES.size() - 1,
       .caught = [](const Result& result) { return !Window(result); }},
      {.name = "M19 the game's scale twice", .file = ENVIRONMENT, .text = "plane *= env_fit[0].scale;", .instead = "", .cube = 7,
       .caught = [](const Result& result) { return result.look > 0.01; }},
      {.name = "M20 the factor's degree 1 whole", .file = ENVIRONMENT, .text = "env_fit[0].linear_part[axis].rgb / 1.5f", .instead = "env_fit[0].linear_part[axis].rgb", .cube = 7,
       .caught = [](const Result& result) { return result.look > 0.01; }},
      {.name = "M21 a turned block's old places", .file = ENCODER, .text = "\t\tSwap(endPoint0Pos, endPoint1Pos);\n", .instead = "", .cube = MADE,
       .caught = [](const Result& result) { return result.ramp_off_second > 1.0; }},
      {.name = "M22 the blocks on the opposite face", .file = ENCODER, .text = "OutputTexture[uint3(blockCoord, faceIndex)] = block;", .instead = "OutputTexture[uint3(blockCoord, faceIndex ^ 1)] = block;", .cube = 7,
       .caught = [](const Result& result) { return result.packed_off_second > 1.0 && result.direction_off > 1.0; }},
      {.name = "M23 a block's first end a step up", .file = ENCODER, .text = "float3 endpoint0 = Quantize10(blockMin);", .instead = "float3 endpoint0 = Quantize10(blockMin) + 1.0f;", .cube = 0,
       .caught = [](const Result& result) { return result.packed_off_second > 1.0 && result.packed_energy > 0.0147; }},
      {.name = "M24 two texels of a block swapped", .file = ENCODER, .text = "texels[1] = float3(block0X.z, block0Y.z, block0Z.z);", .instead = "texels[1] = float3(block0X.x, block0Y.x, block0Z.x);", .cube = MADE,
       .caught = [](const Result& result) { return result.ramp_off_second > 1.0; }},
      {.name = "M25 the trigger without the 4x flag", .file = BAKE, .text = "asuint(cube[side]) != asuint(fit_out[0].cube[side])", .instead = "asuint(cube[side].rgb) != asuint(fit_out[0].cube[side].rgb)", .cube = MADE,
       .caught = [](const Result& result) { return result.missed_changes != 0; }},
      {.name = "M26 each MIP 0.06 % darker", .file = BAKE, .text = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id] = float4(sum", .instead = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id] = float4(0.9994f * sum", .cube = 7,
       .caught = [](const Result& result) { return result.chain_off > 0.001; }},
      {.name = "M27 each MIP 0.06 % brighter", .file = BAKE, .text = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id] = float4(sum", .instead = "id.z)].rgb * angles[child];\n  }\n  cube_coarser[id] = float4(1.0006f * sum", .cube = 7,
       .caught = [](const Result& result) { return result.chain_off > 0.001; }},
      {.name = "M28 dark blocks written backwards", .file = ENCODER, .text = "EncodeP1(block, blockMSLE, texels);",
       .instead = "if (texels[0].x < 1.0f) { [unroll] for (uint dark = 0; dark < 8; ++dark) { const float3 held = texels[dark]; texels[dark] = texels[15 - dark]; texels[15 - dark] = held; } }\n\t\tEncodeP1(block, blockMSLE, texels);",
       .cube = MADE, .caught = [](const Result& result) { return result.ramp_off_drawn > 1.0; }},
      {.name = "M29 the sky under the horizon read", .file = BAKE, .text = "max(direction.y, 0.f)", .instead = "direction.y", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_unpacked > 1.0 && result.picture_off_second > 1.0 && result.picture_plane > 0.01; }},
      {.name = "M30 the sky cube turned", .file = BAKE, .text = "max(direction.y, 0.f), direction.z)", .instead = "max(direction.y, 0.f), -direction.z)", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_unpacked > 1.0 && result.picture_off_second > 1.0 && result.picture_plane > 0.01; }},
      {.name = "M31 the game's scale on NVIDIA's", .file = BAKE, .text = "(form == ENV_FORM_GAME_LOOK) ? sun[uint2(4u, 0u)].w : 1.f", .instead = "sun[uint2(4u, 0u)].w", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_factor > 0.0 && result.picture_plane > 0.01; }},
      {.name = "M32 the game's look on NVIDIA's", .file = ENVIRONMENT, .text = "if (env_fit[0].form == ENV_FORM_NVIDIA) return 1.f;", .instead = "", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_factor > 0.0 && result.picture_plane > 0.01; }},
      {.name = "M33 no diagonal light without a ray", .file = ENVIRONMENT, .text = "plane += env_fit[0].crossed[axis].rgb * (0.25f * normal[axis] * normal[(axis + 1u) % 3u]);", .instead = "",
       .cube = PICTURES, .caught = [](const Result& result) { return result.picture_numbers > 0.01; }},
      {.name = "M34 the squares with their mean", .file = BAKE, .text = "(way[axis] * way[axis] - 0.333333333f)", .instead = "(way[axis] * way[axis])", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_numbers > 0.01; }},
      {.name = "M35 the sum without the places", .file = BAKE, .text = "id.x + side * (id.y + side * id.z)", .instead = "0u", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_missed != 0; }},
      {.name = "M36 a bake every frame", .file = BAKE, .text = "if (any(seen != fit_out[0].picture.zw)) changed = true;", .instead = "changed = true;", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_idle != 0; }},
      {.name = "M37 the sum not asked", .file = BAKE, .text = "if (any(seen != fit_out[0].picture.zw)) changed = true;", .instead = "", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_missed != 0; }},
      {.name = "M38 the sky's blocks on another face", .file = ENCODER, .text = "OutputTexture[uint3(blockCoord, faceIndex)] = block;", .instead = "OutputTexture[uint3(blockCoord, faceIndex ^ 1)] = block;", .cube = PICTURES,
       .caught = [](const Result& result) { return result.picture_unpacked <= 1.0 && result.picture_off_second > 1.0; }},
      {.name = "M39 the fog's own light left out", .file = BAKE, .text = "BATTLE_SKY_OF(sky, way.rgb, way.www,", .instead = "BATTLE_SKY_OF(sky, 0.f, way.www,", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_flat[0] > 0.015 && result.fog_flat[1] > 0.015; }},
      {.name = "M40 the clouds' cover not asked", .file = FOG, .text = "sky.rgb + sky.a * (light", .instead = "sky.rgb + 1.f * (light", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_flat[0] <= 0.015 && result.fog_flat[1] > 0.015; }},
      {.name = "M41 the fog left out of the bake", .file = BAKE, .text = "if (fogged && sky.a > 0.f) {", .instead = "if (false) {", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_flat[0] > 0.015 && result.picture_off_second > 1.0 && result.fog_missed == 0; }},
      {.name = "M42 a tenth of the way", .file = FOG, .text = "SKY_FOG_DISTANCE = 13000.f;", .instead = "SKY_FOG_DISTANCE = 1300.f;", .cube = FOGS,
       .caught = [](const Result& result) { return result.picture_unpacked > 1.0 && result.picture_off_second > 1.0; }},
      {.name = "M43 from the eye, 600 m up", .file = BAKE, .text = "0.f, 0.f,\n                                          direction * SKY_FOG_DISTANCE,",
       .instead = "float3(0.f, 600.f, 0.f), float3(0.f, 600.f, 0.f), float3(0.f, 600.f, 0.f) + direction * SKY_FOG_DISTANCE,", .cube = FOGS,
       .caught = [](const Result& result) { return result.picture_unpacked > 1.0; }},
      {.name = "M44 the cover not in the sum", .file = BAKE, .text = "if (bake_fog != 0u) value.w += asuint(light.a) * 2654435769u;", .instead = "", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_missed == 1; }},
      {.name = "M45 the numbers not in the sum", .file = BAKE, .text = "seen = PictureMix(asuint(sun[uint2(BATTLE_FOG_TEXEL + texel, 0u)]) ^ uint4(seen, 0u, 0u));", .instead = "", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_missed == 12; }},
      {.name = "M46 the fog's cube not in the sum", .file = BAKE, .text = "if (all(id.xy < side)) {", .instead = "if (all(id.xy < side) && id.z < 6u) {", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_missed == 1; }},
      {.name = "M47 a moving number in the sum", .file = BAKE, .text = "asuint(sun[uint2(LEG_FOG_TEXEL, 0u)].w), 1u))", .instead = "asuint(sun[uint2(LEG_FOG_TEXEL, 0u)].w), fit_out[0].picture.z))", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_idle != 0; }},
      {.name = "M48 the other form's mark not asked", .file = BAKE, .text = "bake_fog != 0u && sun[uint2(LEG_FOG_TEXEL, 0u)].w == 0.f && ", .instead = "bake_fog != 0u && ", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_changed == 2; }},
      {.name = "M49 the mark not asked", .file = BAKE, .text = " && sun[uint2(BATTLE_FOG_TEXEL + 2u, 0u)].w == BATTLE_FOG_MARK;", .instead = ";", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_changed == 1; }},
      {.name = "M50 the fog unasked", .file = BAKE, .text = "const bool fogged = bake_fog != 0u && ", .instead = "const bool fogged = ", .cube = FOGS,
       .caught = [](const Result& result) { return result.fog_changed != 0; }},
  }};
  for (const Mutant& mutant : mutants) {
    std::array<std::string, SOURCES> mutated = texts;
    std::string& text = mutated[mutant.file];
    const size_t at = text.find(mutant.text);
    CHECK(at != std::string::npos && text.find(mutant.text, at + 1) == std::string::npos);
    text.replace(at, std::strlen(mutant.text), mutant.instead);
    Shaders changed;
    CHECK(shaders(mutated, &changed));
    Result result;
    if (mutant.cube == MADE) {
      CHECK(judge_made(changed, &result));
    } else if (mutant.cube == PICTURES) {
      CHECK(judge_pictures(changed, &result));
    } else if (mutant.cube == FOGS) {
      CHECK(judge_fogs(changed, &result));
    } else {
      // Another cube first: the mutant before may have left this one's maps, which the trigger would keep.
      CHECK(bake(shipped, CUBES[(mutant.cube + 1) % CUBES.size()]));
      reopen();
      CHECK(judge(changed, CUBES[mutant.cube], &result));
    }
    const bool caught = mutant.caught(result);
    std::printf("%-36s %s ", mutant.name, caught ? "caught" : "NOT CAUGHT");
    if (mutant.cube == MADE) {
      std::printf("on the made maps (E-1e %llu, E-4c %.3f %%, E-5c second %.2f, every ramp %.2f, one step off: %s, changes missed %u, black wrong %llu)\n", static_cast<unsigned long long>(result.wrong_mip), 100.0 * result.corner_off,
                  result.ramp_off_second, result.ramp_off_drawn, result.skipped_stepped ? "skipped" : "baked", result.missed_changes, static_cast<unsigned long long>(result.wrong_black));
    } else if (mutant.cube == PICTURES) {
      print_pictures(result);
    } else if (mutant.cube == FOGS) {
      print_fogs(result);
    } else {
      std::printf("on %s (E-1 %.3f %%, E-1b %.3f %%, E-1d %.2f, means %.3f %%, variance x%.3f, E-2b %.1f, integral %.4f, E-4 off the own chain %.3f %%, E-4b %.3f %%, E-5b second %.2f, share %.4f)\n",
                  CUBES[mutant.cube].name, 100.0 * std::min(result.look, 1e4), 100.0 * result.closed, result.direction_off, 100.0 * result.mean_apart, result.variance_ratio, result.importance_off, result.density,
                  100.0 * result.chain_off, 100.0 * result.packed_energy, result.packed_off_second, result.share);
    }
    bar(caught, mutant.name);
  }

  std::printf("%s: %d failures of the bars with RTXPT's own steps in them; %d first bars FAIL where RTXPT's form is over them (their lines above). Private bytes at most %.2f GB\n",
              (failures == 0) ? "PASS WITH RTXPT'S STEPS" : "FAIL", failures, first_failures, tw_test::PrivateGb(true));
  return (failures == 0) ? 0 : 1;
}
