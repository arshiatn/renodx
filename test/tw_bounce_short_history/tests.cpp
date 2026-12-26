/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The Light Bounce's short and long history (twattila/light_bounce_fast.hlsli, light_bounce_resolve.hlsli with LIGHT_BOUNCE_SHORT_HISTORY,
 * R-3637), the two passes on the graphics card against a model of NVIDIA's RELAX in doubles, written from her lines: NRD 8f54396
 * RELAX_TemporalAccumulation.cs.hlsl:77-219, :560-638, Common.hlsli:614-658 (the light by Catmull-Rom of twelve texels where all held the surface)
 * and RELAX_HistoryClamping.cs.hlsl:31-53, :103-353 with RTXPT's settings (NrdConfig.cpp:35-44)
 * and what is ours: a texel the Checkerboard left out keeps its history and brings nothing (OP-532), the open share's own window.
 * The passes run under stub_light_bounce.hlsli: the picture slides by .37 and .21 texel a frame, a band of rows moves 1.3 texels on its own, with
 * edges of three distances, three materials and opposed normals, holes of one texel, sky, light of rare bright texels, of steady noise and of
 * steps by 8. The view is a part of the textures, whose rest is poison. In every 16th frame the last camera stood elsewhere (the count of a
 * surface that was flatter there; where a texel was it does not change).
 *
 * Bars (bshm brief, section 7, R; before any number): every frame both passes take the card's own last frame, and of all values (the light,
 * the short light, the directions' four and one, the open share) 99.9 % lie within 1e-3 of the model's value (of at least .01), none further than
 * 1e-2; every count as the model's within 1e-3. Each planted fault breaks that.
 * How far the box moved the long light toward the short one hangs on the last bits of a float where the two lie close together: every value there
 * has to lie within what the shares that rounding leaves open give. No texel is left out; at most .1 % may have more than .01 of that share open.
 *
 * tests.exe compile <src\games\twattila> <this folder>: every shader and every planted fault's into the working folder. tests.exe run: the bars.
 * Exit 0; 1: a bar failed or a fault was not caught; 2: a setup failure.
 */

#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d11.h>
#include <d3dcompiler.h>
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
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../src/games/twattila/light_bounce.h"
#include "../tw_device.hpp"
// minwindef.h defines both as nothing.
#undef near
#undef far

namespace {

using Microsoft::WRL::ComPtr;
using Colour = std::array<double, 3>;
using Float4 = std::array<float, 4>;

constexpr int WIDTH = 64;  // the textures, in texels
constexpr int HEIGHT = 48;
constexpr int ACROSS = 60;  // the view's part of them
constexpr int DOWN = 44;
constexpr int SCALE = 2;
constexpr double FOCAL = 1000.;
constexpr std::array<double, 2> SLIDE = {.37 * SCALE, .21 * SCALE};
constexpr double WALK = -1.3 * SCALE;
constexpr int FRAMES = 64;

void Must(bool good, const std::string& what) {
  if (!good) throw std::runtime_error(what);
}

struct Form {
  const char* name;
  const char* defines;
  bool motion;
  bool directional;
  bool open;
};
constexpr std::array FORMS = {
    Form{"plain", "", false, false, false},
    Form{"plain_sh", "#define LIGHT_BOUNCE_DIRECTIONAL\n", false, true, false},
    Form{"motion", "#define BOUNCE_OWN_MOTION\n", true, false, false},
    Form{"motion_sh", "#define BOUNCE_OWN_MOTION\n#define LIGHT_BOUNCE_DIRECTIONAL\n", true, true, false},
    Form{"open", "#define BOUNCE_OWN_MOTION\n#define LIGHT_BOUNCE_OPEN\n", true, false, true},
    Form{"open_sh", "#define BOUNCE_OWN_MOTION\n#define LIGHT_BOUNCE_OPEN\n#define LIGHT_BOUNCE_DIRECTIONAL\n", true, true, true},
};

// One text of one shader file changed; the form that must break the bars with it, its N, whether with the Checkerboard.
struct Fault {
  const char* name;
  const char* file;
  const char* from;
  const char* to;
  const char* form;
  int frames;
  bool checkerboard = true;
};
constexpr std::array FAULTS = {
    Fault{"box_not_widened", "light_bounce_resolve.hlsli", "clamp(free, min(mean - BOX_SPREADS * spread, centre), max(mean + BOX_SPREADS * spread, centre))",
          "clamp(free, mean - BOX_SPREADS * spread, mean + BOX_SPREADS * spread)", "motion", 25},
    Fault{"box_of_one_raw_frame", "light_bounce_resolve.hlsli", "const float4 near_fast = t_fast.Load(near);", "const float4 near_fast = float4(t_traced.Load(near).rgb, t_fast.Load(near).a);",
          "motion", 25},
    Fault{"box_3_x_3", "light_bounce_resolve.hlsli", "for (int y = -2; y <= 2; ++y) {", "for (int y = -1; y <= 1; ++y) {", "plain", 25},
    Fault{"past_the_view", "light_bounce_resolve.hlsli", "clamp(texel + int2(x, y), 0, last_texel)", "texel + int2(x, y)", "plain", 25},
    Fault{"noise_of_kept_texels", "light_bounce_resolve.hlsli", "(near_traced.a > 0.f) ? 1.f : 0.f", "(near_traced.a != 0.f) ? 1.f : 0.f", "motion", 25},
    Fault{"anti_lag_of_kept_texels", "light_bounce_resolve.hlsli", "if (is_new) {\n    const float3 noisy_mean", "if (noisy_count > 0.f) {\n    const float3 noisy_mean", "motion", 25},
    Fault{"young_at_3", "light_bounce_resolve.hlsli", "YOUNG_FRAMES = 4.f", "YOUNG_FRAMES = 3.f", "plain", 25},
    Fault{"push_without_limit", "light_bounce_resolve.hlsli", "min(push / far, 1.f)", "(push / far)", "plain", 25, false},
    Fault{"push_of_young", "light_bounce_resolve.hlsli", "young ? 0.f : (10.f * ACCELERATION", "(10.f * ACCELERATION", "plain", 25},
    Fault{"kept_before_the_push", "light_bounce_resolve.hlsli", "    fast_kept += step;\n", "", "plain", 25},
    Fault{"kept_without_the_reset", "light_bounce_resolve.hlsli", "    fast_kept = lerp(fast_kept, traced.rgb, given_up);\n", "", "plain", 25},
    Fault{"reset_half", "light_bounce_resolve.hlsli", "static const float RESET = 0.5f;", "static const float RESET = 0.25f;", "plain", 25},
    Fault{"count_kept_unrounded", "light_bounce_resolve.hlsli", "NearestHalf(float4(fast_kept, frames))", "NearestHalf(float4(fast_kept, now.a))", "motion", 25},
    Fault{"below_0", "light_bounce_resolve.hlsli", "NearestHalf(float4(max(light, 0.f), 0.f))", "NearestHalf(float4(light, 0.f))", "plain", 19, false},
    Fault{"long_as_the_short", "light_bounce_resolve.hlsli", "const float share = max(1.f - LB.history, 1.f / now.a);", "const float share = max(5.f * (1.f - LB.history), 1.f / now.a);", "plain", 50},
    Fault{"direction_not_moved", "light_bounce_resolve.hlsli", "lerp(slow_sh, fast_sh, moved)", "slow_sh", "motion_sh", 25},
    Fault{"open_by_the_limit_alone", "light_bounce_resolve.hlsli", "open_mean + open_width), o5, share)", "open_mean + open_width), o5, 1.f - LB.history)", "open", 25},
    Fault{"light_not_made_whole", "light_bounce_short_history.hlsli", "whole = taps.sum;", "whole = 1.f;", "motion", 25},
    Fault{"short_of_the_long", "light_bounce_fast.hlsli", "ShortHistoryLight(t_fast, taps)", "ShortHistoryLight(t_history, taps)", "plain", 25},
    Fault{"count_of_one_texel", "light_bounce_fast.hlsli", "last_frames += t_fast.Load(tap).a * weight;", "last_frames += (index == 0u) ? t_fast.Load(tap).a : 0.f;", "motion", 25},
    Fault{"count_of_a_part", "light_bounce_fast.hlsli", "float quality = min(taps.sum, 1.f);", "float quality = 1.f;", "motion", 25},
    Fault{"kept_counts_on", "light_bounce_fast.hlsli", "last_frames + (is_new ? 1.f : 0.f)", "last_frames + 1.f", "motion", 25},
    Fault{"short_of_3", "light_bounce_fast.hlsli", "+ 0.01f), 4.f) + 1.f;", "+ 0.01f), 3.f) + 1.f;", "plain", 19},
    Fault{"short_direction_whole", "light_bounce_fast.hlsli", "last_sh += t_history_sh.Load(tap) * weight;", "last_sh += t_history_sh.Load(tap) * taps.weights[index];", "motion_sh", 25},
    Fault{"nothing_of_a_new_one", "light_bounce_fast.hlsli", "const bool found = last_frames > 0.f;", "const bool found = placed;", "plain", 25},
    Fault{"stretch_left_out", "light_bounce_fast.hlsli", "  quality *= lerp(0.1f, 1.f, saturate(stretched * stretched * stretched * stretched));\n",
          "", "motion", 25},
    Fault{"stretch_upside_down", "light_bounce_fast.hlsli", "(last_facing + 1e-3f) / (facing + 1e-3f)",
          "(facing + 1e-3f) / (last_facing + 1e-3f)", "motion", 25},
    Fault{"stretch_by_the_square", "light_bounce_fast.hlsli", "saturate(stretched * stretched * stretched * stretched)",
          "saturate(stretched * stretched)", "motion_sh", 25},
    Fault{"stretch_from_where_it_is", "light_bounce_fast.hlsli", "BounceLastDirection(taps.place)",
          "BounceLastDirection(float2(texel) * LB.scale + 0.5f)", "motion", 25},
    Fault{"four_of_a_whole_surface", "light_bounce_short_history.hlsli", "if (taps.whole) {",
          "if (taps.whole && taps.sum < 0.f) {", "plain", 25},
    Fault{"long_one_by_four", "light_bounce_resolve.hlsli", "ShortHistoryLight(t_history, taps)",
          "BounceHistory(taps, directional, history_sh, history_zonal).rgb", "motion", 25},
    Fault{"kept_as_the_trace_read_it", "light_bounce_resolve.hlsli", "lerp(history, traced.rgb, share) : history;",
          "lerp(history, traced.rgb, share) : traced.rgb;", "motion", 25},
    Fault{"eight_not_asked", "light_bounce_history.hlsli", "taps.whole = held == 4u && around;",
          "taps.whole = held == 4u;", "motion", 25},
    Fault{"eight_of_any_material", "light_bounce_history.hlsli", "\n             && uint(t_history_surface.Load(texel).w * 3.f + 0.5f) == material",
          "", "motion", 25},
    Fault{"eight_not_at_the_edge", "light_bounce_history.hlsli", "clamp(base + ((ring < 4u) ? across : across.yx), 0, taps.last_texel)",
          "base + ((ring < 4u) ? across : across.yx)", "motion", 25},
    Fault{"eight_not_asked_plain", "light_bounce_history.hlsli", "taps.whole = taps.whole && same;",
          "taps.whole = taps.whole && (same || !inner);", "plain", 25},
    Fault{"twelve_past_the_edge", "light_bounce_short_history.hlsli", "clamp(taps.base + int2(at) - 1, 0, taps.last_texel)",
          "taps.base + int2(at) - 1", "plain", 25},
    Fault{"sixteen", "light_bounce_short_history.hlsli", "if (all(at % 3u == 0u)) continue;",
          "", "plain", 25},
    Fault{"across_for_down", "light_bounce_short_history.hlsli", "shares[at.x].x * shares[at.y].y",
          "shares[at.x].y * shares[at.y].x", "plain", 25},
    Fault{"waves_below_0", "light_bounce_short_history.hlsli", "max(sum / whole, 0.f)",
          "(sum / whole)", "plain", 25},
};

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  Must(static_cast<bool>(file), "no " + path);
  return {(std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()};
}

// ---- compile ----
struct Files : ID3DInclude {
  std::string shaders;
  std::string here;
  const Fault* fault = nullptr;
  bool planted = false;
  std::vector<std::unique_ptr<std::string>> opened;

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override {
    const std::string file = (std::strncmp(name, "./", 2) == 0) ? name + 2 : name;
    const auto read = ReadFile((file == "stub_light_bounce.hlsli" ? here : shaders) + "/" + file);
    auto text = std::make_unique<std::string>(read.begin(), read.end());
    std::erase(*text, '\r');
    if (fault != nullptr && file == fault->file) {
      const size_t at = text->find(fault->from);
      Must(at != std::string::npos && text->find(fault->from, at + 1) == std::string::npos, std::string(fault->name) + ": its place changed");
      text->replace(at, std::strlen(fault->from), fault->to);
      planted = true;
    }
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened.push_back(std::move(text));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

void Compile(const Form& form, const Fault* fault, const std::string& shaders, const std::string& here) {
  bool planted = false;
  for (const char* const pass : {"fast", "resolve"}) {
    Files files;
    files.shaders = shaders;
    files.here = here;
    files.fault = fault;
    const bool is_fast = std::strcmp(pass, "fast") == 0;
    std::string defines = form.defines;
    if (is_fast && form.open) defines.erase(defines.find("#define LIGHT_BOUNCE_OPEN\n"), std::strlen("#define LIGHT_BOUNCE_OPEN\n"));
    const std::string source = defines + "#define LIGHT_BOUNCE_SHORT_HISTORY\n#include \"stub_light_bounce.hlsli\"\n#include \"./light_bounce_" + pass + ".hlsli\"\n";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> said;
    const HRESULT result = D3DCompile(source.data(), source.size(), pass, nullptr, &files, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &said);
    Must(SUCCEEDED(result), std::string(form.name) + " " + pass + ": " + (said ? static_cast<const char*>(said->GetBufferPointer()) : "did not compile"));
    planted = planted || files.planted;
    std::ofstream out(std::string(fault != nullptr ? fault->name : form.name) + "." + pass + ".cso", std::ios::binary);
    out.write(static_cast<const char*>(code->GetBufferPointer()), static_cast<std::streamsize>(code->GetBufferSize()));
  }
  Must(fault == nullptr || planted, std::string(fault != nullptr ? fault->name : "") + ": in no shader of its form");
}

// ---- the picture ----
struct Texel {
  bool sky = true;
  double depth = 0.;
  double distance = 0.;  // from the camera
  float stored = 0.f;    // the same, as a half
  uint32_t material = 0;
  int normal = 0;
  bool own = false;  // walks
  int light = 0;     // 0 rare and bright, 1 steady noise, 2 the same x 8 in every other 16 frames, 3 nothing
};
using Picture = std::array<Texel, size_t(WIDTH) * HEIGHT>;
size_t At(int x, int y) { return (static_cast<size_t>(y) * WIDTH) + x; }
uint32_t Hash(int x, int y, uint32_t salt) {
  uint32_t h = (static_cast<uint32_t>(x) * 0x9E3779B1u) ^ (static_cast<uint32_t>(y) * 0x85EBCA77u) ^ (salt * 0xC2B2AE3Du);
  h = (h ^ (h >> 16)) * 0x7FEB352Du;
  h = (h ^ (h >> 15)) * 0x846CA68Bu;
  return h ^ (h >> 16);
}
float Halved(double value) { return DirectX::PackedVector::XMConvertHalfToFloat(DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(value))); }
Colour PositionOf(int x, int y, double depth) {
  return {((x * SCALE + .5) - ACROSS) / FOCAL * depth, ((y * SCALE + .5) - DOWN) / FOCAL * depth, depth};
}
Picture PictureAt(int frame) {
  Picture picture;
  for (int y = 0; y < DOWN; ++y) {
    for (int x = 0; x < ACROSS; ++x) {
      Texel& texel = picture[At(x, y)];
      texel.own = y >= 18 && y < 27;
      // Its place on its thing, which stays while the picture slides.
      const int across = static_cast<int>(std::floor(x + (texel.own ? WALK : SLIDE[0]) / SCALE * frame + .5)) + 4096;
      const int down = texel.own ? y : static_cast<int>(std::floor(y + SLIDE[1] / SCALE * frame + .5)) + 4096;
      uint32_t cell = Hash(across / 11, down / 9, texel.own ? 1u : 2u);
      if (Hash(across, down, 3u) % 25u == 0u) cell = Hash(across, down, 4u);  // a hole of one texel
      texel.sky = cell % 12u == 0u;
      if (texel.sky) continue;
      constexpr std::array<double, 3> DEPTHS = {4., 6., 9.};
      constexpr std::array<uint32_t, 4> MATERIALS = {0u, 0u, 2u, 3u};
      texel.depth = DEPTHS[(cell >> 8) % 3u];
      texel.material = MATERIALS[(cell >> 12) % 4u];
      texel.normal = static_cast<int>((cell >> 16) % 5u) / 2;  // 0 toward the camera, 1 leaning, 2 (rarer) away
      texel.light = static_cast<int>((cell >> 20) % 4u);
      const Colour position = PositionOf(x, y, texel.depth);
      texel.distance = std::sqrt(position[0] * position[0] + position[1] * position[1] + position[2] * position[2]);
      texel.stored = Halved(texel.distance);
    }
  }
  return picture;
}
constexpr std::array<Colour, 3> NORMALS = {Colour{0., 0., -1.}, Colour{.5, 0., -.8660254037844386}, Colour{0., 0., 1.}};
uint32_t PackedNormal(const Colour& normal) {
  const double length = std::abs(normal[0]) + std::abs(normal[1]) + std::abs(normal[2]);
  std::array<double, 2> octahedron = {normal[0] / length, normal[1] / length};
  if (normal[2] < 0.) {
    const std::array<double, 2> flat = octahedron;
    for (size_t axis = 0; axis < 2; ++axis) octahedron[axis] = (1. - std::abs(flat[1 - axis])) * (flat[axis] >= 0. ? 1. : -1.);
  }
  const auto bits = [](double value) { return static_cast<uint32_t>(std::lround((value * .5 + .5) * 65535.)); };
  return bits(octahedron[0]) | (bits(octahedron[1]) << 16);
}
Colour Unpacked(uint32_t word) {
  Colour normal = {(word & 0xFFFFu) / 65535. * 2. - 1., (word >> 16) / 65535. * 2. - 1., 0.};
  normal[2] = 1. - std::abs(normal[0]) - std::abs(normal[1]);
  const double under = std::clamp(-normal[2], 0., 1.);
  for (size_t axis = 0; axis < 2; ++axis) normal[axis] += normal[axis] >= 0. ? -under : under;
  const double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
  for (double& part : normal) part /= length;
  return normal;
}
double Dot(const Colour& a, const Colour& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// What the trace hands over, as the shaders load it.
struct Trace {
  std::array<Float4, size_t(WIDTH) * HEIGHT> light = {};  // alpha: the distance; below 0: the Checkerboard kept it; 0: the sky
  std::array<Float4, size_t(WIDTH) * HEIGHT> direction = {};
  std::array<float, size_t(WIDTH) * HEIGHT> zonal = {};
  std::array<float, size_t(WIDTH) * HEIGHT> open = {};
};

// ---- the model ----
// The last frame's camera as the count of a flatter surface asks it: its focal length, how far it looked aside.
struct LastCamera {
  double focal = FOCAL;
  std::array<double, 2> lean = {};
};
LastCamera LastCameraOf(int frame) { return (frame % 16 == 9) ? LastCamera{.focal = 400., .lean = {.6, .2}} : LastCamera{}; }

struct Taps {
  std::array<std::array<int, 2>, 4> texels = {};
  std::array<double, 4> weights = {};
  double sum = 0.;
  std::array<double, 2> blend = {};  // from the first of them
  bool whole = false;                // the eight around them held it too
  double unstretched = 1.;
};
// The last frame's four texels of this surface: by its distance (plain), or by NRD's test (BounceTapsAt's own rows: tw_bounce_composite W2 to W15).
Taps TapsOf(const Picture& now, const Picture& last, int x, int y, bool motion, const LastCamera& camera) {
  const Texel& texel = now[At(x, y)];
  const bool own = motion && texel.own;
  const std::array<double, 2> place = {x + (own ? WALK : SLIDE[0]) / SCALE, y + (own ? 0. : SLIDE[1]) / SCALE};
  const std::array<int, 2> base = {static_cast<int>(std::floor(place[0])), static_cast<int>(std::floor(place[1]))};
  const std::array<double, 2> blend = {place[0] - base[0], place[1] - base[1]};
  Colour mean = {};
  for (int tap = 0; tap < 4; ++tap) {
    const Texel& near = now[At(std::max(x - (tap & 1), 0), std::max(y - (tap >> 1), 0))];
    const Colour normal = Unpacked(PackedNormal(NORMALS[near.normal]));
    for (size_t axis = 0; axis < 3; ++axis) mean[axis] += .25 * normal[axis];
  }
  const double parallax = own ? std::hypot(WALK - SLIDE[0], SLIDE[1]) / SCALE : 0.;
  const double slack = double(SCALE) / (DOWN * SCALE);
  double share = .01 + slack;
  if (texel.material == 2u) {
    const double moved = std::min(parallax, 1.);
    share = std::lerp(.25, .1 + slack, moved * moved * (3. - 2. * moved));
  }
  const Colour normal = Unpacked(PackedNormal(NORMALS[texel.normal]));
  const double seen = std::abs(Dot(normal, PositionOf(x, y, texel.depth))) / texel.distance;
  const double facing = std::lerp(seen, 1., std::min(parallax / 30., 1.));
  const double tolerance = motion ? DOWN * SCALE / (FOCAL / texel.distance) * std::min(share / std::max(.05, facing), 1.) : (.03 + .02 * SCALE) * texel.distance;
  const double least_cosine = .01745 - .25 * std::clamp(1. - parallax / .25, 0., 1.);
  Taps taps = {.blend = blend, .whole = true};
  const auto same = [&](const Texel& old) { return !old.sky && std::abs(old.stored - texel.distance) <= tolerance && (!motion || old.material == texel.material); };
  for (int tap = 0; tap < 4; ++tap) {
    const std::array<int, 2> at = {base[0] + (tap & 1), base[1] + (tap >> 1)};
    taps.texels[tap] = at;
    const bool held = at[0] >= 0 && at[1] >= 0 && at[0] < ACROSS && at[1] < DOWN && same(last[At(at[0], at[1])])
                      && (!motion || Dot(Unpacked(PackedNormal(NORMALS[last[At(at[0], at[1])].normal])), mean) > least_cosine);
    taps.whole = taps.whole && held;
    if (!held) continue;
    taps.weights[tap] = ((tap & 1) != 0 ? blend[0] : 1. - blend[0]) * ((tap >> 1) != 0 ? blend[1] : 1. - blend[1]);
    taps.sum += taps.weights[tap];
  }
  // [NV: :88-139] the eight beside them ask no normal, and beyond the view its last texels stand again.
  for (const auto& [dx, dy] : std::array<std::array<int, 2>, 8>{{{0, -1}, {1, -1}, {-1, 0}, {2, 0}, {-1, 1}, {2, 1}, {0, 2}, {1, 2}}}) {
    taps.whole = taps.whole && same(last[At(std::clamp(base[0] + dx, 0, ACROSS - 1), std::clamp(base[1] + dy, 0, DOWN - 1))]);
  }
  // [NV: :566-572] seen from the last camera there where it was.
  const Colour back = {(place[0] * SCALE + .5 - ACROSS) / camera.focal + camera.lean[0], (place[1] * SCALE + .5 - DOWN) / camera.focal + camera.lean[1], 1.};
  const double was_seen = std::abs(Dot(normal, back)) / std::sqrt(Dot(back, back));
  taps.unstretched = std::lerp(.1, 1., std::clamp(std::pow((was_seen + 1e-3) / (seen + 1e-3), 4.), 0., 1.));
  return taps;
}
// `channel` of a kept texture there.
double Held(const Taps& taps, const std::vector<Float4>& texture, size_t channel) {
  double sum = 0.;
  for (size_t tap = 0; tap < 4; ++tap) {
    if (taps.weights[tap] > 0.) sum += texture[At(taps.texels[tap][0], taps.texels[tap][1])][channel] * taps.weights[tap];
  }
  return sum / taps.sum;
}
// A history's light there [NV: RELAX_TemporalAccumulation.cs.hlsl:157-192, Common.hlsli:614-658].
double HeldLight(const Taps& taps, const std::vector<Float4>& texture, size_t channel) {
  if (!taps.whole) return std::max(Held(taps, texture, channel), 0.);
  const auto curve = [](double t) -> std::array<double, 4> {
    return {(-t + 2. * t * t - t * t * t) / 2., (2. - 5. * t * t + 3. * t * t * t) / 2., (t + 4. * t * t - 3. * t * t * t) / 2., (t * t * t - t * t) / 2.};
  };
  const std::array<double, 4> across = curve(taps.blend[0]);
  const std::array<double, 4> down = curve(taps.blend[1]);
  double sum = 0.;
  double whole = 0.;
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      if ((row == 0 || row == 3) && (column == 0 || column == 3)) continue;
      const double weight = across[column] * down[row];
      sum += weight * texture[At(std::clamp(taps.texels[0][0] + column - 1, 0, ACROSS - 1), std::clamp(taps.texels[0][1] + row - 1, 0, DOWN - 1))][channel];
      whole += weight;
    }
  }
  return std::max(sum / whole, 0.);
}
constexpr double FOUND = .01;

struct Settings {
  int frames = 25;  // N
  bool checkerboard = false;
};

double Luminance(const Colour& rgb) { return .2126 * rgb[0] + .7152 * rgb[1] + .0722 * rgb[2]; }
Colour ToYCoCg(const Colour& rgb) {
  return {.25 * rgb[0] + .5 * rgb[1] + .25 * rgb[2], .5 * rgb[0] - .5 * rgb[2], -.25 * rgb[0] + .5 * rgb[1] - .25 * rgb[2]};
}
Colour ToRgb(const Colour& ycocg) { return {ycocg[0] - ycocg[2] + ycocg[1], ycocg[0] + ycocg[2], ycocg[0] - ycocg[2] - ycocg[1]}; }
Colour Rgb(const Float4& texel) { return {texel[0], texel[1], texel[2]}; }

// Frames both histories hold here, and this frame's shares of the short and of the long one [NV: RELAX_TemporalAccumulation.cs.hlsl:212-219, :563-614].
struct Shares {
  double length = 1.;
  double short_one = 1.;
  double long_one = 1.;
};
Shares SharesOf(const Taps& taps, const std::vector<Float4>& last_fast, bool is_new, const Settings& settings) {
  if (taps.sum <= FOUND || !(Held(taps, last_fast, 3) > 0.)) return {};
  Shares shares;
  shares.length = Held(taps, last_fast, 3) + (is_new ? 1. : 0.);
  shares.length *= std::sqrt(std::min(taps.sum, 1.) * taps.unstretched);
  shares.length = std::clamp(shares.length, 1., settings.frames + 1.);
  const double short_frames = std::max(settings.frames / 5, 4);
  shares.short_one = is_new ? std::max(1. / (short_frames + 1.), 1. / shares.length) : 0.;
  shares.long_one = is_new ? std::max(1. / (settings.frames + 1.), 1. / shares.length) : 0.;
  return shares;
}

struct Resolved {
  std::array<double, 2> moved = {};  // the least and the most the box moved the long light toward the short one, by a float's last bits
  Colour light = {};
  Colour fast = {};
  double length = 0.;
  Colour g = {};
  double w = 0.;
  double zonal = 0.;
  double open = 0.;
};
// RELAX_HistoryClamping.cs.hlsl for one texel; `fast`: this frame's short history, as the card made it.
Resolved ResolveOf(int x, int y, const Picture& now, const Taps& taps, const Trace& trace, const std::vector<Float4>& fast, const std::vector<Float4>& fast_sh,
                   const std::vector<Float4>& fast_zonal, const std::vector<Float4>& last_light, const std::vector<Float4>& last_sh, const std::vector<Float4>& last_zonal,
                   const std::vector<Float4>& last_open, const Settings& settings, const double* moved_as_told = nullptr) {
  const size_t here = At(x, y);
  const Colour traced = Rgb(trace.light[here]);
  const bool is_new = trace.light[here][3] > 0.f;
  const double length = fast[here][3];
  const bool found = taps.sum > FOUND;
  const double share = std::max(1. / (settings.frames + 1.), 1. / length);  // 1 where nothing was found: its length is 1
  Colour slow = traced;
  for (size_t channel = 0; found && channel < 3; ++channel) slow[channel] = std::lerp(HeldLight(taps, last_light, channel), traced[channel], is_new ? share : 0.);

  // :103-147
  Colour first = {};
  Colour second = {};
  Colour noisy = {};
  double noisy_second = 0.;
  double count = 0.;
  double noisy_count = 0.;
  for (int dx = -2; dx <= 2; ++dx) {
    for (int dy = -2; dy <= 2; ++dy) {
      const size_t near = At(std::clamp(x + dx, 0, ACROSS - 1), std::clamp(y + dy, 0, DOWN - 1));
      if (now[near].sky) continue;
      const Colour sample = ToYCoCg(Rgb(fast[near]));
      for (size_t channel = 0; channel < 3; ++channel) {
        first[channel] += sample[channel];
        second[channel] += sample[channel] * sample[channel];
      }
      count += 1.;
      if (trace.light[near][3] < 0.f) continue;  // OP-532
      const Colour raw = Rgb(trace.light[near]);
      for (size_t channel = 0; channel < 3; ++channel) noisy[channel] += raw[channel];
      noisy_second += Luminance(raw) * Luminance(raw);
      noisy_count += 1.;
    }
  }
  // :253-289
  const Colour centre = ToYCoCg(Rgb(fast[here]));
  const Colour free = ToYCoCg(slow);
  Colour clamped = free;
  double sigma_y = 0.;
  const double whole = std::nearbyint(length);  // her 8 bits
  const bool young = whole <= 4.;
  Resolved out;
  for (size_t channel = 0; channel < 3; ++channel) {
    const double mean = first[channel] / count;
    const double sigma = std::sqrt(std::max(0., second[channel] / count - mean * mean));
    if (channel == 0) sigma_y = sigma;
    const double low = std::min(mean - 2. * sigma, centre[channel]);
    const double high = std::max(mean + 2. * sigma, centre[channel]);
    clamped[channel] = std::clamp(free[channel], low, high);
    if (channel != 0 || young || free[0] == centre[0] || moved_as_told != nullptr) continue;
    // With the long light and the squares a few of a float's last bits further either way.
    double least = 1.;
    double most = 0.;
    for (const double light_bits : {-1e-5, 1e-5}) {
      for (const double square_bits : {-1e-6, 1e-6}) {
        const double value = free[0] * (1. + light_bits);
        const double around = 2. * std::sqrt(std::max(0., second[0] / count - mean * mean + square_bits * mean * mean));
        const double held = std::clamp(value, std::min(mean - around, centre[0]), std::max(mean + around, centre[0]));
        const double moved = held == value ? 0. : std::clamp((held - value) / (centre[0] - value), 0., 1.);
        least = std::min(least, moved);
        most = std::max(most, moved);
      }
    }
    out.moved = {least, most};
  }
  const Colour responsive = Rgb(fast[here]);
  out.light = young ? responsive : ToRgb(clamped);
  out.fast = responsive;
  out.length = whole;
  double factor = (clamped[0] - free[0]) == 0. ? 0. : std::clamp((clamped[0] - free[0]) / (centre[0] - free[0]), 0., 1.);
  if (young) factor = 1.;
  if (moved_as_told != nullptr) factor = *moved_as_told;
  if (is_new) {
    for (double& channel : noisy) channel /= noisy_count;
    noisy_second /= noisy_count;
    // :291-318
    Colour apart = {};
    Colour way = {};
    Colour way_length = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      apart[channel] = std::abs(responsive[channel] - slow[channel]);
      way[channel] = noisy[channel] - responsive[channel];
      way_length[channel] = std::abs(way[channel]);
    }
    const double difference = young ? 0. : 10. * .55 * Luminance(apart) * factor;
    const double far = Luminance(way_length);
    for (size_t channel = 0; far > 0. && channel < 3; ++channel) {
      const double step = way[channel] * difference / far * (difference > far ? far / difference : 1.);
      out.light[channel] += step;
      out.fast[channel] += step;
    }
    // :320-330
    const double slow_l = Luminance(slow);
    const double noisy_l = Luminance(noisy);
    const double temporal = .3 * std::sqrt(std::max(0., noisy_second - noisy_l * noisy_l));
    const double spatial = 2.5 * sigma_y;
    const double reset = std::clamp(.5 * std::max(0., std::abs(slow_l - noisy_l) - spatial - temporal) / (1e-6 + std::max(slow_l, noisy_l) + spatial + temporal), 0., 1.);
    for (size_t channel = 0; channel < 3; ++channel) {
      out.light[channel] = std::lerp(out.light[channel], traced[channel], reset);
      out.fast[channel] = std::lerp(out.fast[channel], traced[channel], reset);
    }
  }
  for (double& channel : out.light) channel = std::max(channel, 0.);  // hers where the next frame reads it, RELAX_TemporalAccumulation.cs.hlsl:191

  // :343-349, then w for the light to be exact at the texel's normal (bitmask_sh.hlsli BitmaskShPinned)
  const auto direction = [&](size_t channel) {
    const double raw = trace.direction[here][channel];
    return std::lerp((is_new && found) ? std::lerp(Held(taps, last_sh, channel), raw, share) : raw, double(fast_sh[here][channel]), factor);
  };
  if (!last_sh.empty()) {
    out.g = {direction(0), direction(1), direction(2)};
    out.zonal = std::lerp((is_new && found) ? std::lerp(Held(taps, last_zonal, 0), double(trace.zonal[here]), share) : trace.zonal[here], double(fast_zonal[here][0]), factor);
    const Colour normal = Unpacked(PackedNormal(NORMALS[now[here].normal]));
    const double along = Dot(normal, out.g);
    const double squared = Dot(out.g, out.g);
    out.w = along + out.zonal * (squared > 0. ? 3. * along * along / squared - 1. : -1.);
  }

  // The open share: today's own window (ao_denoise.hlsli), its share the long history's.
  out.open = trace.open[here];
  if (!last_open.empty() && is_new && found) {
    const double distance = trace.light[here][3];
    const auto same = [&](int column, int row) {
      return column >= 0 && row >= 0 && column < WIDTH && row < HEIGHT && std::abs(std::abs(trace.light[At(column, row)][3]) - distance) < .05 * distance;
    };
    double open_first = 0.;
    double open_second = 0.;
    double nine = 0.;
    for (int place = 0; place < 9; ++place) {
      const std::array<int, 2> at = {x + (place % 3) - 1, y + (place / 3) - 1};
      if (!same(at[0], at[1])) continue;
      double sum = 0.;
      double texels = 0.;
      for (int tap = 0; tap < 16; ++tap) {
        const std::array<int, 2> near = {at[0] + (tap % 4) - 1, at[1] + (tap / 4) - 1};
        if (!same(near[0], near[1])) continue;
        sum += trace.open[At(near[0], near[1])];
        texels += 1.;
      }
      const double filtered = sum / std::max(texels, 1.);
      open_first += filtered;
      open_second += filtered * filtered;
      nine += 1.;
    }
    const double mean = open_first / nine;
    const double width = nine >= 5. ? std::max(1.1 * std::sqrt(std::max(open_second / nine - mean * mean, 0.)), .05) : 1.;
    out.open = std::lerp(std::clamp(Held(taps, last_open, 0), mean - width, mean + width), double(trace.open[here]), share);
  }
  return out;
}

// ---- the card ----
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Texture {
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};
Texture Make(DXGI_FORMAT format, bool target) {
  Texture made = {.format = format};
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | (target ? D3D11_BIND_RENDER_TARGET : 0u)};
  Must(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture)) && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv)), "a texture");
  if (target) {
    Must(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv)), "a target");
    constexpr Float4 NOTHING = {};
    context->ClearRenderTargetView(made.rtv.Get(), NOTHING.data());
  }
  return made;
}
std::vector<Float4> Read(const Texture& texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a staging texture");
  context->CopyResource(staging.Get(), texture.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a texture read back");
  std::vector<Float4> values(size_t(WIDTH) * HEIGHT);
  for (size_t index = 0; index < values.size(); ++index) {
    const auto* const row = static_cast<const uint8_t*>(mapped.pData) + ((index / WIDTH) * mapped.RowPitch);
    std::array<uint16_t, 4> words = {};
    const size_t channels = texture.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 4 : 1;
    std::memcpy(words.data(), row + ((index % WIDTH) * channels * 2), channels * 2);
    for (size_t channel = 0; channel < channels; ++channel) {
      values[index][channel] = texture.format == DXGI_FORMAT_R16_UNORM ? static_cast<float>(words[channel] / 65535.) : DirectX::PackedVector::XMConvertHalfToFloat(words[channel]);
    }
  }
  context->Unmap(staging.Get(), 0);
  return values;
}
template <typename T>
void Fill(const Texture& texture, const std::array<T, size_t(WIDTH) * HEIGHT>& values) {
  context->UpdateSubresource(texture.texture.Get(), 0, nullptr, values.data(), WIDTH * sizeof(T), 0);
}
ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA values = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Must(SUCCEEDED(device->CreateBuffer(&desc, &values, &buffer)), "constants");
  return buffer;
}

struct Tally {
  size_t values = 0;
  size_t over = 0;      // 1e-3
  size_t far_over = 0;  // 1e-2
  size_t counts_off = 0;
  size_t wide_open = 0;  // texels whose share the box moved is open by more than .01
  size_t texels = 0;
  double furthest = 0.;
  std::string where;

  void Take(const char* what, double got, double wanted, double least, int x, int y, int frame) {
    ++values;
    const double apart = std::isfinite(got) ? std::abs(got - wanted) / std::max(std::abs(wanted), least) : 1e9;
    over += apart > 1e-3 ? 1 : 0;
    far_over += apart > 1e-2 ? 1 : 0;
    if (!(apart > furthest)) return;
    furthest = apart;
    std::array<char, 160> line = {};
    std::snprintf(line.data(), line.size(), "%s %.6g for %.6g at %d, %d in frame %d", what, got, wanted, x, y, frame);
    where = line.data();
  }
  bool Good() const { return over * 1000 <= values && far_over == 0 && counts_off == 0 && wide_open * 1000 <= texels && values > 100000; }
};

Tally Play(const Form& form, const std::string& code, const Settings& settings) {
  std::array<ComPtr<ID3D11PixelShader>, 2> passes;
  for (size_t pass = 0; pass < 2; ++pass) {
    const auto bytes = ReadFile(code + (pass == 0 ? ".fast.cso" : ".resolve.cso"));
    Must(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &passes[pass])), code);
  }
  constexpr const char* TRIANGLE = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2(id & 1u, id >> 1) * float2(4.f, -4.f) + float2(-1.f, 1.f), 0.f, 1.f); }";
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3D11VertexShader> vertex;
  Must(SUCCEEDED(D3DCompile(TRIANGLE, std::strlen(TRIANGLE), "triangle", nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, nullptr))
           && SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex)), "the triangle");

  constexpr DXGI_FORMAT LIGHT = DXGI_FORMAT_R16G16B16A16_FLOAT;
  const Texture traced = Make(DXGI_FORMAT_R32G32B32A32_FLOAT, false);
  const Texture traced_direction = Make(DXGI_FORMAT_R32G32B32A32_FLOAT, false);
  const Texture traced_zonal = Make(DXGI_FORMAT_R32_FLOAT, false);
  const Texture traced_open = Make(DXGI_FORMAT_R32_FLOAT, false);
  const Texture geometry = Make(DXGI_FORMAT_R32G32_UINT, false);
  const Texture own_motion = Make(DXGI_FORMAT_R32G32B32A32_FLOAT, false);
  const Texture materials = Make(DXGI_FORMAT_R32_UINT, false);
  const std::array<Texture, 2> light = {Make(LIGHT, true), Make(LIGHT, true)};
  const std::array<Texture, 2> direction = {Make(LIGHT, true), Make(LIGHT, true)};
  const std::array<Texture, 2> zonal = {Make(DXGI_FORMAT_R16_FLOAT, true), Make(DXGI_FORMAT_R16_FLOAT, true)};
  const std::array<Texture, 2> surface = {Make(DXGI_FORMAT_R10G10B10A2_UNORM, true), Make(DXGI_FORMAT_R10G10B10A2_UNORM, true)};
  const std::array<Texture, 2> open = {Make(DXGI_FORMAT_R16_UNORM, true), Make(DXGI_FORMAT_R16_UNORM, true)};
  const Texture fast_now = Make(LIGHT, true);
  const Texture fast_now_direction = Make(LIGHT, true);
  const Texture fast_now_zonal = Make(DXGI_FORMAT_R16_FLOAT, true);
  const Texture fast_kept = Make(LIGHT, true);
  const Texture fast_kept_direction = Make(LIGHT, true);
  const Texture fast_kept_zonal = Make(DXGI_FORMAT_R16_FLOAT, true);

  LightBounceConstants constants = {};
  constants.scale = SCALE;
  constants.history = static_cast<float>(settings.frames) / static_cast<float>(settings.frames + 1);
  constants.region_width = ACROSS;
  constants.region_height = DOWN;
  constants.level0_width = WIDTH;
  constants.directional = form.directional ? 1.f : 0.f;
  constants.light_known = 1.f;
  const auto bounce_constants = Constants(&constants, sizeof(constants));

  Tally tally;
  std::mt19937 random(static_cast<uint32_t>(settings.frames));
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  auto last_picture = std::make_unique<Picture>();
  auto picture = std::make_unique<Picture>();
  auto trace = std::make_unique<Trace>();
  for (int frame = 0; frame < FRAMES; ++frame) {
    std::swap(picture, last_picture);
    *picture = PictureAt(frame);
    const LastCamera camera = LastCameraOf(frame);
    const std::array<float, 8> host = {ACROSS, DOWN, SLIDE[0], SLIDE[1], FOCAL, static_cast<float>(camera.focal), static_cast<float>(camera.lean[0]), static_cast<float>(camera.lean[1])};
    const auto host_constants = Constants(host.data(), sizeof(host));
    std::array<std::array<uint32_t, 2>, size_t(WIDTH) * HEIGHT> shapes = {};
    std::array<Float4, size_t(WIDTH) * HEIGHT> ways = {};
    std::array<uint32_t, size_t(WIDTH) * HEIGHT> things = {};
    *trace = {};
    std::vector<Taps> taps(size_t(WIDTH) * HEIGHT);
    for (int y = 0; y < HEIGHT; ++y) {
      for (int x = 0; x < WIDTH; ++x) {
        const size_t here = At(x, y);
        const Texel& texel = (*picture)[here];
        shapes[here] = {std::bit_cast<uint32_t>(static_cast<float>(texel.depth)), PackedNormal(NORMALS[texel.normal])};
        if (texel.own) ways[here] = {static_cast<float>(WALK), 0.f, 1.f, 0.f};
        things[here] = texel.material;
        if (x >= ACROSS || y >= DOWN) {
          trace->light[here] = {3000.f, 2000.f, 1000.f, 777.f};  // nobody reads it
          continue;
        }
        if (texel.sky) continue;
        taps[here] = TapsOf(*picture, *last_picture, x, y, form.motion, camera);
        const double level = ((texel.light == 2 && (frame / 16) % 2 == 1) ? 8. : 1.) * (texel.light == 3 ? 0. : 1.);
        for (size_t channel = 0; channel < 3; ++channel) {
          const float steady = 0.4f + 0.3f * static_cast<float>(channel) + 0.5f * uniform(random);
          trace->light[here][channel] = Halved(level * steady);
        }
        if (texel.light == 0) {
          const float bright = uniform(random) < 0.08f ? -4.f * std::log(1.f - 0.99f * uniform(random)) : 0.f;
          for (size_t channel = 0; channel < 3; ++channel) trace->light[here][channel] = Halved(bright * (0.2f + 0.8f * uniform(random)));
        }
        for (size_t channel = 0; channel < 4; ++channel) trace->direction[here][channel] = Halved((uniform(random) - 0.4f) * (trace->light[here][1] + 0.1f));
        trace->zonal[here] = Halved((uniform(random) - 0.3f) * 0.3f * (trace->light[here][1] + 0.1f));
        trace->open[here] = static_cast<float>(std::lround(uniform(random) * 65535.f)) / 65535.f;
        const bool kept = settings.checkerboard && ((x / 16) + (y / 16) + frame) % 2 == 1 && taps[here].sum > FOUND;
        trace->light[here][3] = kept ? -texel.stored : texel.stored;
      }
    }
    Fill(traced, trace->light);
    Fill(traced_direction, trace->direction);
    Fill(traced_zonal, trace->zonal);
    Fill(traced_open, trace->open);
    Fill(geometry, shapes);
    Fill(own_motion, ways);
    Fill(materials, things);

    const size_t now = frame & 1;
    const size_t last = now ^ 1;
    if (frame == 40) {
      // The short history made only now: the long one's light and distances stand (light_bounce.hpp HasShortHistory).
      constexpr Float4 NOTHING = {};
      for (const Texture* const texture : {&fast_kept, &fast_kept_direction, &fast_kept_zonal}) context->ClearRenderTargetView(texture->rtv.Get(), NOTHING.data());
    }
    const auto last_fast = Read(fast_kept);
    const auto last_light = Read(light[last]);
    const auto last_fast_direction = Read(fast_kept_direction);
    const auto last_fast_zonal = Read(fast_kept_zonal);
    const std::vector<Float4> none;
    const auto last_direction = form.directional ? Read(direction[last]) : none;
    const auto last_zonal = form.directional ? Read(zonal[last]) : none;
    const auto last_open = form.open ? Read(open[last]) : none;

    context->ClearState();
    const D3D11_VIEWPORT view = {.Width = ACROSS, .Height = DOWN, .MaxDepth = 1.f};
    context->RSSetViewports(1, &view);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex.Get(), nullptr, 0);
    context->PSSetConstantBuffers(11, 1, host_constants.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, bounce_constants.GetAddressOf());
    constexpr UINT FIRST = 40;
    std::array<ID3D11ShaderResourceView*, 29> inputs = {};
    const auto bind = [&](UINT slot, const Texture& texture) { inputs[slot - FIRST] = texture.srv.Get(); };
    const auto draw = [&](size_t pass, std::span<ID3D11RenderTargetView* const> targets) {
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context->PSSetShaderResources(FIRST, static_cast<UINT>(inputs.size()), inputs.data());
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
      context->PSSetShader(passes[pass].Get(), nullptr, 0);
      context->Draw(3, 0);
    };
    // What stands beyond the view must not be read.
    constexpr Float4 POISON = {900.f, 800.f, 700.f, 5.f};
    for (const Texture* const texture : {&fast_now, &fast_now_direction, &fast_now_zonal}) context->ClearRenderTargetView(texture->rtv.Get(), POISON.data());
    bind(40, traced);
    bind(41, light[last]);
    bind(47, geometry);
    bind(48, fast_kept);
    bind(56, traced_direction);
    bind(57, traced_zonal);
    bind(58, fast_kept_direction);
    bind(59, fast_kept_zonal);
    bind(60, surface[last]);
    bind(62, own_motion);
    bind(64, materials);
    const std::array first_targets = {fast_now.rtv.Get(), fast_now_direction.rtv.Get(), fast_now_zonal.rtv.Get()};
    draw(0, std::span(first_targets).first(form.directional ? 3 : 1));
    bind(48, fast_now);
    bind(58, direction[last]);
    bind(59, zonal[last]);
    bind(65, open[last]);
    bind(66, traced_open);
    bind(67, fast_now_direction);
    bind(68, fast_now_zonal);
    const std::array second_targets = {light[now].rtv.Get(), fast_kept.rtv.Get(), form.directional ? direction[now].rtv.Get() : nullptr, form.directional ? zonal[now].rtv.Get() : nullptr,
                                       form.motion ? surface[now].rtv.Get() : nullptr, form.open ? open[now].rtv.Get() : nullptr,
                                       form.directional ? fast_kept_direction.rtv.Get() : nullptr, form.directional ? fast_kept_zonal.rtv.Get() : nullptr};
    draw(1, second_targets);
    context->ClearState();

    const auto fast = Read(fast_now);
    const auto fast_direction = Read(fast_now_direction);
    const auto fast_zonal = Read(fast_now_zonal);
    const auto shown = Read(light[now]);
    const auto kept = Read(fast_kept);
    const auto shown_direction = Read(direction[now]);
    const auto shown_zonal = Read(zonal[now]);
    const auto kept_direction = Read(fast_kept_direction);
    const auto kept_zonal = Read(fast_kept_zonal);
    const auto shown_open = Read(open[now]);
    for (int y = 0; y < DOWN; ++y) {
      for (int x = 0; x < ACROSS; ++x) {
        const size_t here = At(x, y);
        ++tally.texels;
        if ((*picture)[here].sky) {
          tally.counts_off += (fast[here] == Float4{} && shown[here] == Float4{} && kept[here] == Float4{}) ? 0 : 1;
          continue;
        }
        const Taps& there = taps[here];
        const bool is_new = trace->light[here][3] > 0.f;
        const Shares shares = SharesOf(there, last_fast, is_new, settings);
        const bool found = there.sum > FOUND && Held(there, last_fast, 3) > 0.;
        const auto averaged = [&](const std::vector<Float4>& old, double raw, size_t channel) { return found ? std::lerp(Held(there, old, channel), raw, shares.short_one) : raw; };
        for (size_t channel = 0; channel < 3; ++channel) {
          const double raw = trace->light[here][channel];
          tally.Take("the short light", fast[here][channel], found ? std::lerp(HeldLight(there, last_fast, channel), raw, shares.short_one) : raw, .01, x, y, frame);
        }
        tally.counts_off += std::abs(fast[here][3] - shares.length) > 1e-3 * shares.length ? 1 : 0;
        const auto resolve = [&](const double* moved) {
          return ResolveOf(x, y, *picture, there, *trace, fast, fast_direction, fast_zonal, last_light, last_direction, last_zonal, last_open, settings, moved);
        };
        const Resolved wanted = resolve(nullptr);
        tally.counts_off += kept[here][3] == static_cast<float>(wanted.length) ? 0 : 1;
        std::vector<Resolved> allowed = {wanted};
        const double open_part = wanted.moved[1] - wanted.moved[0];
        tally.wide_open += open_part > 1e-2 ? 1 : 0;
        constexpr int PARTS = 16;
        for (int part = 0; open_part > 1e-3 && part <= PARTS; ++part) {
          const double moved = wanted.moved[0] + open_part * part / PARTS;
          allowed.push_back(resolve(&moved));
        }
        // Against the nearest of what is allowed there.
        const auto take = [&](const char* what, double got, double least, const auto& value_of) {
          const auto [low, high] = std::ranges::minmax(allowed, {}, value_of);
          tally.Take(what, got, std::clamp(got, value_of(low), value_of(high)), least, x, y, frame);
        };
        for (size_t channel = 0; channel < 3; ++channel) {
          take("the light", shown[here][channel], .01, [&](const Resolved& one) { return one.light[channel]; });
          take("the short light kept", kept[here][channel], .01, [&](const Resolved& one) { return one.fast[channel]; });
        }
        tally.Take("the distance", shown[here][3], (*picture)[here].stored, .01, x, y, frame);
        if (form.open) tally.Take("the open share", shown_open[here][0], wanted.open, .05, x, y, frame);
        if (!form.directional) continue;
        // Directions of either sign, by their own length.
        const double least = std::max(std::sqrt(Dot(wanted.g, wanted.g)) + std::abs(wanted.w) + std::abs(wanted.zonal), .01);
        for (size_t channel = 0; channel < 3; ++channel) take("the direction", shown_direction[here][channel], least, [&](const Resolved& one) { return one.g[channel]; });
        take("the direction's w", shown_direction[here][3], least, [](const Resolved& one) { return one.w; });
        take("the zonal amplitude", shown_zonal[here][0], least, [](const Resolved& one) { return one.zonal; });
        double fast_least = .01;
        for (size_t channel = 0; channel < 4; ++channel) fast_least = std::max(fast_least, std::abs(averaged(last_fast_direction, trace->direction[here][channel], channel)));
        for (size_t channel = 0; channel < 4; ++channel) {
          tally.Take("the short direction", fast_direction[here][channel], averaged(last_fast_direction, trace->direction[here][channel], channel), fast_least, x, y, frame);
        }
        tally.Take("the short zonal amplitude", fast_zonal[here][0], averaged(last_fast_zonal, trace->zonal[here], 0), .01, x, y, frame);
        tally.counts_off += (kept_direction[here] == fast_direction[here] && kept_zonal[here] == fast_zonal[here]) ? 0 : 1;
      }
    }
  }
  return tally;
}

int Run() {
  const auto adapter = tw_test::Adapter();
  Must(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "a D3D11 device");
  int failed = 0;
  const auto say = [](const char* word, const std::string& name, const Settings& settings, const Tally& tally) {
    std::printf("%s %s, N %d%s: %zu of %zu values over 1e-3, %zu over 1e-2, %zu counts off, %zu of %zu texels open by more than .01 to the last bits; furthest %.3g: %s\n", word, name.c_str(), settings.frames,
                settings.checkerboard ? ", Checkerboard" : "", tally.over, tally.values, tally.far_over, tally.counts_off, tally.wide_open, tally.texels, tally.furthest, tally.where.c_str());
  };
  for (const Form& form : FORMS) {
    for (const Settings& settings : {Settings{25, true}, Settings{50, false}, Settings{19, true}, Settings{5, false}}) {
      const Tally tally = Play(form, form.name, settings);
      failed += tally.Good() ? 0 : 1;
      say(tally.Good() ? "PASS  " : "FAIL  ", form.name, settings, tally);
    }
  }
  for (const Fault& fault : FAULTS) {
    const Form& form = *std::ranges::find_if(FORMS, [&](const Form& one) { return std::strcmp(one.name, fault.form) == 0; });
    const Settings settings = {fault.frames, fault.checkerboard};
    const Tally tally = Play(form, fault.name, settings);
    failed += tally.Good() ? 1 : 0;
    say(tally.Good() ? "MISSED" : "CAUGHT", fault.name, settings, tally);
  }
  std::printf("SHORT HISTORY %s (%zu faults planted)\n", failed == 0 ? "PASS" : "FAIL", FAULTS.size());
  return failed == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc == 4 && std::strcmp(argv[1], "compile") == 0) {
      for (const Form& form : FORMS) Compile(form, nullptr, argv[2], argv[3]);
      for (const Fault& fault : FAULTS) Compile(*std::ranges::find_if(FORMS, [&](const Form& one) { return std::strcmp(one.name, fault.form) == 0; }), &fault, argv[2], argv[3]);
      std::printf("%zu forms and %zu planted faults compiled\n", FORMS.size(), FAULTS.size());
      return 0;
    }
    Must(argc == 2 && std::strcmp(argv[1], "run") == 0, "usage: tests.exe compile <src\\games\\twattila> <this folder> | run");
    return Run();
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
}
