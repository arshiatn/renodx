/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A torch as a real light (src/games/twattila/torch_falloff.hlsli), RTX Remix's sphere light fitted to the game's curve:
// 1. its two fits worked out from Remix's five samples; the kind byte's bit the same in C++ and HLSL;
// 2. the kinds 0 to 15 as the shaders read them, in this trace's half of the whole list and in the last one's;
// 3. one torch over a surface, the mean over its sphere (LightPoint) against the closed form, on the graphics card: a sphere
//    whole above the horizon gives exactly I cos / d^2, one partly below it the part above; a surface in the sphere sees one
//    shrunk to 0.99 of the distance (squared) that gives the same light in all (Falcor 2);
// 4. a wall of 5 cm that stands 0.3 m from the torch: a surface behind it gets no ray through, one on the torch's side all; so
//    does the wall's own face from a torch 2 cm before it (its rays start 5 mm off the face, its points lie nearer to it).
// 5. what the game's fog leaves of a torch's light on its way (rt_camera.hlsli TorchFogLeft) against battlefog00's curve worked out
//    here, at two Fog Strengths; all of it without the fog's mark and for the game's own light.
// 6. the shine (R-2787): 1,024 random surfaces, cameras' ways and lamps, both light models, through DiLight in world space, against
//    RTXPT's specular reflection worked out here in doubles from BxDF.hlsli:245-309 and Microfacet.hlsli:33-38, :232-238: x pi (the
//    falloff holds a matte surface's 1 / pi), roughness 1 - the gloss as its texture stores it, alpha at least 0.0016 (:744), F0
//    the reflectance x its colour (skin: the reflectance), the far end of the Fresnel saturate(50 F0.g) (DLSS-RR guide), the normal
//    pulled back to the view (ShadingData.hlsli:225-229). Bars, written before the first run: each channel within 0.1 % (+ 1e-6 of
//    the light); F0 0 gives 0; the matte part n.l alone (skin: the game's own, bit for bit); the whole is matte x its colour +
//    shine; a lamp that is not real, and a real one without DI_NVIDIA_SHINE, shines as the game's does.
//    The gloss from 0 to 0.5 and the bytes 3, 13, 32, 51, 115: 99.8 % of what the G-buffer holds; above it 0.1 % is past a float's last bits.
//    Every 16th lamp stands 0.002 to 0.004 rad beside the mirror's direction of a surface of gloss byte 233 and up, where alpha is
//    the least one, 0.0016: 25 % there, also written before the first run (the lobe's base is about 1e-5, a float's rounding of it
//    gives up to 17 %; without the least alpha four of five are off by more).
//    Half of these are the game's slm model at a grazing angle with little reflectance, where the game's own shine is over the
//    reflectance, so that its matte part would show.
//    The same surfaces once more with LOBE_SHARES (a mix of metal and 0.04 alone; where a colour's F0 fits no such mix, between one bounce and all of them): the many bounces by ../tw_lobe_shares.hpp's sums over the lobe, each part of the material by its own F0
//    (bar, written before the first run: 0.5 %, the table being at most 0.0008 off the integral; 1 % at the least alpha is the lobe's, as above 25 %).
// 7. the highlight of a lamp of 4 cm that a light draw aims at by its middle ("Decima Engine: Advances in Lighting and AA", SIGGRAPH 2017,
//    pages 11 to 15 and 68: the lobe's density at the rim's point with the largest n.h, one Newton step, its lowering, its smaller lamp for
//    rough things), against the mean over 65,536 points of its sphere, at alpha 0.0016, 0.02 and 0.07 and 1, 3 and 10 m, seen straight on and
//    at 60 and 80 degrees. Bars, written before the first run: the peak between 0.45 and 1.2 of the mean's, the light in all at most 1.12 of
//    it and at least 0.88 straight on and at 60 degrees, 0.75 at 80. On paper the light is 0.997 to 1.02, 0.90 to 1.00, 0.81 to 0.99, the peak
//    0.61 to 1.08; without the step 0.86 at 60 degrees and 0.63 at 80, lowered by the whole lamp 0.71 and 0.48; from the middle alone the peak
//    is up to 157, 314 and 902 times too bright, and Donut's lowering gives up to 1.9 times the light at 60 degrees, 5 times at 80.
// 8. what a surface's shine leaves of a torch's and of the sky's matte light beside unified paths (rt_di_shade.hlsl DiMatteLeft, LOBE_SHARES):
//    8,192 random surfaces, half of them leaning up to 50 degrees off their triangle, both light models, lights before and behind, against
//    ../tw_lobe_shares.hpp's sums over the lobe, with NVIDIA's bend (the mirror kept above the triangle) found here by halving. Bars, written before
//    the code: 0.3 % from a cosine of 0.05 on, the view's and the light's (the table is at most 0.0008 off the integral); under it, the
//    light's, 0.0015 of the whole light. NVIDIA room: none has a lamp whose matte light stands alone; a polished floor with one far lamp is R-2386's row 8.
// Each planted fault must fail part 3, the three of the rays' end part 4, those named fog_ part 5, the shine's part 6, the lamp's part 7, those named
// share_ part 8.
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../tw_lobe_shares.hpp"
#include "../tw_rt_neeat/gpu.hpp"

namespace lobe_weight = twattila::dlaa_helper::lobe_weight;

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double BAR = 1e-3;
constexpr double PARTLY_BELOW_BAR = 1e-4;  // a sphere partly below the horizon
constexpr double DIFFUSE_SCALE = 0.004;
constexpr double COLOUR = 800.;

// [NV: dxvk-remix rtx_light_utils.cpp:29-78]: five samples up to where the light has fallen to 10 % (or `last`), the
// n of n / x^2 with the least squares; then :80-83, :162-181's 255 and 0.01 (rtx_lights.h:41, :46) and a matte surface's 1 / pi.
constexpr double SQRT_TENTH = 0.31622776601683793320;
static_assert(SQRT_TENTH * SQRT_TENTH > 0.1 - 1e-15 && SQRT_TENTH * SQRT_TENTH < 0.1 + 1e-15);
constexpr double Fit(bool linear, double last) {
  double numerator = 0.;
  double denominator = 0.;
  for (int sample = 1; sample <= 5; ++sample) {
    const double x = sample / 5. * last;
    const double left = 1. - x;
    numerator += (linear ? left : left * left) / (x * x);
    denominator += 1. / (x * x * x * x);
  }
  return numerator / denominator * 0.01 * 255. / PI;
}
constexpr double Fit(bool linear) { return Fit(linear, linear ? 0.9 : 1. - SQRT_TENTH); }

int failures = 0;
void Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
}

std::string Text(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  std::erase(text, '\r');
  if (text.empty()) gpu::Fail("no " + path);
  return text;
}

double Constant(const std::string& text, const std::string& name) {
  const size_t at = text.find(" " + name + " = ");
  if (at == std::string::npos) gpu::Fail("no " + name);
  return std::strtod(text.c_str() + at + name.size() + 4, nullptr);
}

struct Paths {
  std::string repository;
  std::string scratch;
  std::string Source(const std::string& file) const { return repository + "\\src\\games\\twattila\\" + file; }
};

using Vector = std::array<double, 3>;
double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Unit(Vector* way) {
  const double size = std::sqrt(Dot(*way, *way));
  for (double& axis : *way) axis /= size;
}

// The normal a shine stands about [NV: dxvk-remix math.slangh:528-599 getBentNormal]: the drawn one, or, where the eye's mirror about it would lie
// less than `clearance` above the triangle, the one between it and the triangle's normal whose mirror lies just that high.
Vector Bent(const Vector& plane, const Vector& normal, const Vector& view) {
  const double clearance = std::min(0.98 * Dot(plane, view), 0.01);
  const auto height = [&](const Vector& about) { return (2. * Dot(about, view) * Dot(about, plane)) - Dot(plane, view); };
  if (height(normal) >= clearance) return normal;
  double low = 0.;   // the triangle's
  double high = 1.;  // the drawn one's
  Vector between = plane;
  for (int halving = 0; halving < 60; ++halving) {
    const double share = (low + high) / 2.;
    for (int axis = 0; axis < 3; ++axis) between[axis] = std::lerp(plane[axis], normal[axis], share);
    Unit(&between);
    ((height(between) >= clearance) ? low : high) = share;
  }
  return between;
}

// A surface of part 8 and what its shine leaves.
struct ShareCase {
  std::array<std::array<float, 4>, 3> input = {};
  std::array<uint32_t, 4> texel = {};
  double light_cosine = 0.;
  double expected = 0.;
};

// One torch, its size, the surface at the origin.
struct Case {
  std::string name;
  double radius;
  double reach;
  double light_distance;
  bool linear;
  double colour = COLOUR;
  bool tilted = true;  // the torch 35 degrees off the normal, else on it
  double degrees = 35.;  // `tilted`: how far off the normal
  Vector toward = {};
  // The distance over the radius of the sphere the surface sees.
  double Held() const { return std::max(light_distance / radius, 1. / std::sqrt(0.99)); }
  bool PartlyBelow(const Vector& normal) const { return Dot(normal, toward) * Held() < 1.; }
  // The closed form, over the colour that arrives. A sphere partly below the horizon: the part above it (Lagarde and de Rousiers,
  // "Moving Frostbite to PBR", the sphere light's form factor).
  double Expected(const Vector& normal) const {
    if (light_distance <= 1e-3 || colour * DIFFUSE_SCALE < 1. / 255.) return 0.;
    const double cosine = Dot(normal, toward);
    const double held = Held();
    double seen = cosine / (held * held);
    if (PartlyBelow(normal)) {
      const double sine = std::sqrt(1. - cosine * cosine);
      const double x = std::sqrt(held * held - 1.);
      const double y = -x * cosine / sine;
      const double across = sine * std::sqrt(1. - y * y);
      seen = ((cosine * std::acos(y) - x * across) / (held * held) + std::atan2(across, x)) / PI;
    }
    return Fit(linear) * reach * reach * held * held / (light_distance * light_distance) * colour * DIFFUSE_SCALE * seen;
  }
};

class Test {
 public:
  Test(gpu::Device* gpu, const Paths& paths, std::string rtxdi) : gpu_(gpu), paths_(paths), rtxdi_(std::move(rtxdi)) {
    // The normal as the light surface's bytes hold it, decoded as the shader does.
    for (int axis = 0; axis < 3; ++axis) normal_[axis] = NORMAL[axis] / 255. * 2. - 1.;
    const double length = std::sqrt(Dot(normal_, normal_));
    for (double& axis : normal_) axis /= length;
    Vector aside = {normal_[1], -normal_[0], 0.};
    const double aside_length = std::sqrt(Dot(aside, aside));
    for (int axis = 0; axis < 3; ++axis) aside_[axis] = aside[axis] / aside_length;

    for (const auto& [radius, reach] : {std::pair{0.04, 80.}, {0.04, 16.}, {0.25, 4.09}, {1., 10.8}}) {
      for (const bool linear : {false, true}) {
        const auto add = [&](const std::string& name, double light_distance, bool tilted = true) {
          cases_.push_back({std::format("{} m torch of reach {} m, {}, {}", radius, reach, linear ? "linear" : "smooth", name), radius, reach, light_distance, linear, COLOUR, tilted});
        };
        add("2 radii", 2. * radius);
        add("0.1 m", 0.1, 0.1 >= 2. * radius);
        add("1 m", 1. + 1e-4, 1. >= 2. * radius);
        add("half the reach", 0.5 * reach);
        add("the reach", reach);
        add("2 reaches", 2. * reach);
        add("0.999 radii", 0.999 * radius, false);
        add("1.001 radii", 1.001 * radius, false);
        add("0.9999 radii", 0.9999 * radius, false);
        add("1.0001 radii", 1.0001 * radius, false);
        add("0.5 radii", 0.5 * radius);
        // The sphere starts to shrink at 1.00504 radii.
        for (const auto& [share, degrees] : {std::pair{0.3, 60.}, {0.999, 60.}, {1.001, 60.}, {1.005, 60.}, {1.0051, 60.}, {0.999, 100.}, {1.001, 100.}, {1.005, 100.}, {1.0051, 100.}, {2., 75.}}) {
          add(std::format("{} radii, {:.0f} degrees off", share, degrees), share * radius);
          cases_.back().degrees = degrees;
        }
        cases_.push_back({std::format("a lamp darker than 1 / 255, {}", linear ? "linear" : "smooth"), radius, reach, 1.5, linear, 0.97});
        cases_.push_back({std::format("a lamp just brighter, {}", linear ? "linear" : "smooth"), radius, reach, 2.5, linear, 0.99});
        cases_.push_back({std::format("0.9 mm away, {}", linear ? "linear" : "smooth"), radius, reach, 0.0009, linear});
      }
    }
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    sun[1] = {3.f, 8.f, -2.f, 1.f};
    sun[2] = {1.f, 1.f, 1.f, static_cast<float>(DIFFUSE_SCALE)};
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Execute();
    results_ = gpu_->Buffer(128 * 6 * 16);
  }

  gpu::Pass Compile(const std::string& entry, const std::vector<std::string>& more = {}) {
    std::vector<std::string> flags = {"-D", "PATH_DI", "-D", "PATH_REGIR", "-I", rtxdi_};
    flags.insert(flags.end(), more.begin(), more.end());
    return gpu_->Compile(paths_.repository + "\\test\\tw_torch_real\\probe.hlsl", entry, flags);
  }

  // Part 3; how many rows are outside the bar. `fault`: only that number is said.
  int Light(const std::vector<std::string>& flags = {}, const std::string& fault = "") {
    gpu::Pass pass = Compile("Light", flags);
    int wrong = 0;
    double worst = 0.;
    const auto check = [&](bool right, const std::string& what) {
      if (!right) ++wrong;
      if (fault.empty()) Report(right, what);
    };
    for (const double radius : {0.04, 0.25, 1.}) {
      std::vector<Case> some;
      std::ranges::copy_if(cases_, std::back_inserter(some), [radius](const Case& one) { return one.radius == radius; });
      std::vector<std::array<float, 4>> inputs;
      std::vector<std::array<uint32_t, 4>> texels;
      std::array<std::array<float, 4>, 128> lights = {};
      std::array<std::array<float, 4>, 128> colours = {};
      std::array<uint8_t, 128> kinds = {};
      for (size_t index = 0; index < some.size(); ++index) {
        Case& one = some[index];
        const double angle = (one.tilted ? one.degrees : 0.) / 180. * PI;
        for (int axis = 0; axis < 3; ++axis) one.toward[axis] = normal_[axis] * std::cos(angle) + aside_[axis] * std::sin(angle);
        for (int axis = 0; axis < 3; ++axis) lights[index][axis] = static_cast<float>(one.toward[axis] * one.light_distance);
        lights[index][3] = static_cast<float>(one.reach);
        colours[index] = {static_cast<float>(one.colour), static_cast<float>(one.colour * 0.5), static_cast<float>(one.colour * 0.1), 0.f};
        kinds[index] = static_cast<uint8_t>(twattila::dlaa_bridge::RT_LIGHT_REAL | (one.linear ? twattila::dlaa_bridge::RT_LIGHT_LINEAR : twattila::dlaa_bridge::RT_LIGHT_SMOOTH));
        inputs.push_back({0.f, 0.f, 0.f, static_cast<float>(index)});
        inputs.push_back({static_cast<float>(normal_[0]), static_cast<float>(normal_[1]), static_cast<float>(normal_[2]), 0.f});
        const uint32_t normal = NORMAL[0] | (NORMAL[1] << 8) | (NORMAL[2] << 16);
        texels.push_back({normal, 0x00FFFFFFu, 0x00FFFFFFu, 1u});                                          // white, no shine
        texels.push_back({normal | (128u << 24), 180u | (150u << 8) | (90u << 16) | (40u << 24), 0x0080C0FFu, 1u});  // half glossy
        texels.push_back({normal | (90u << 24), 200u | (150u << 8) | (120u << 16) | (60u << 24), 0x00008000u, 3u});  // skin
      }
      const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), inputs.size() * 16);
      const gpu::ComPtr<ID3D12Resource> texel_buffer = gpu_->Upload(texels.data(), texels.size() * 16);
      const gpu::ComPtr<ID3D12Resource> list = List(lights, colours, kinds);
      gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), 16}},
                         {"texels", {texel_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(texels.size()), 16}},
                         {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                         {"lights_all", {list.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(twattila::dlaa_bridge::RtLight)}},
                         {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 3, 16}}});
      SetLights(&pass, lights, colours, kinds, static_cast<float>(radius));
      gpu_->Dispatch(&pass, static_cast<uint32_t>(some.size()), 1, 1);
      gpu_->Execute();
      const auto got = gpu_->Read<std::array<float, 4>>(results_.Get(), some.size() * 3);
      for (size_t index = 0; index < some.size(); ++index) {
        const Case& one = some[index];
        const double expected = one.Expected(normal_);
        const std::array<float, 4>& light = got[index * 3];
        if (expected == 0.) {
          check(light == std::array<float, 4>{}, std::format("3 {}: no light ({} {} {} {})", one.name, light[0], light[1], light[2], light[3]));
          continue;
        }
        double off = 0.;
        // (Its centre's light alone does not know the horizon.)
        const bool partly_below = one.PartlyBelow(normal_);
        for (size_t form = 0; form < (partly_below ? 2u : 4u); ++form) off = std::isfinite(light[form]) ? std::max(off, std::abs(light[form] / expected - 1.)) : 1e9;
        worst = std::max(worst, off);
        const std::array<float, 4>& more = got[index * 3 + 1];
        check(off <= (partly_below ? PARTLY_BELOW_BAR : BAR), std::format("3 {}: {:.6g} at a hit, {:.6g} at the first surface, to its centre {:.6g} and {:.6g}; the closed form {:.6g}, at most {:.4f} % off", one.name, light[0], light[1], light[2], light[3], expected, off * 100.));
        // LightPoint's chance gives that light too; the material's light is the game's, but for the falloff.
        if (one.colour == COLOUR) check(more[0] <= BAR, std::format("3 {}: the sphere's radiance over its point's chance, {:.4f} % off the falloff", one.name, more[0] * 100.));
        if (one.colour == COLOUR && one.degrees == 35. && one.light_distance <= 0.5 * one.reach) {
          check(more[1] >= 1.f && more[1] <= 1.f + 1e-4f && more[2] >= 1.f && more[2] <= 1.f + 1e-4f,
                std::format("3 {}: a glossy surface and skin, the game's light x the two falloffs' ratio to {:.1e} and {:.1e}", one.name, more[1] - 1.f, more[2] - 1.f));
        }
      }
      // Across the sphere's edge and where it starts to shrink: what the light does there beyond the closed form's own step.
      for (size_t index = 0; index + 1 < some.size(); ++index) {
        const Case& inside = some[index];
        const Case& outside = some[index + 1];
        const auto stands_at = [&inside](const std::string& place) { return inside.name.find(" " + place + " radii") != std::string::npos; };
        if (!stands_at("0.999") && !stands_at("0.9999") && !stands_at("1.005")) continue;
        for (int form = 0; form < 2; ++form) {
          const double step = got[index * 3][form] / got[(index + 1) * 3][form] - 1.;
          const double curve = inside.Expected(normal_) / outside.Expected(normal_) - 1.;
          check(std::abs(step - curve) <= BAR && (!stands_at("0.9999") || std::abs(step) <= BAR),
                std::format("3 {} against {:.4f} radii, {}: a step of {:.4f} %, of it the curve's own {:.4f} %", inside.name, outside.light_distance / radius, (form == 0) ? "at a hit" : "at the first surface", step * 100., curve * 100.));
        }
      }
    }
    if (!fault.empty()) Report(wrong != 0, std::format("fault {}: {} rows outside the bar, {:.2f} % off at most", fault, wrong, worst * 100.));
    return wrong;
  }

  // Part 6; how many of its bars fail. `fault`: only that number is said.
  int Shine(const std::vector<std::string>& flags = {}, const std::string& fault = "", bool split = false) {
    const double shine_bar = (split ? 5e-3 : BAR);
    constexpr uint32_t DI_NVIDIA_SHINE = 8192;  // rt_di_surface.hlsli
    constexpr size_t LAMPS = 128;
    gpu::Pass pass = Compile("Shine", flags);
    const gpu::ComPtr<ID3D12Resource> table = gpu_->Texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
    gpu_->WriteTexture(table.Get(), lobe_weight::TEXELS.data(), 4);
    gpu_->Execute();
    std::mt19937 random(2787);
    const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
    const auto direction = [&] {
      for (;;) {
        const Vector way = {between(-1., 1.), between(-1., 1.), between(-1., 1.)};
        const double size = std::sqrt(Dot(way, way));
        if (size > 0.1 && size < 1.) return Vector{way[0] / size, way[1] / size, way[2] / size};
      }
    };
    const Vector camera = {3., 8., -2.};  // sun_'s texel 1
    size_t shines = 0, turned = 0, not_real = 0, no_f0 = 0, no_mix = 0;
    std::array<size_t, 5> wrong = {};  // the shine, F0 0, the matte part, the whole, the game's lobe
    size_t smooth = 0;
    double worst = 0., worst_smooth = 0.;
    for (int round = 0; round < 8; ++round) {
      std::array<std::array<float, 4>, 128> lights = {};
      std::array<std::array<float, 4>, 128> colours = {};
      std::array<uint8_t, 128> kinds = {};
      std::vector<std::array<float, 4>> inputs;
      std::vector<std::array<uint32_t, 4>> texels;
      for (size_t index = 0; index < LAMPS; ++index) {
        Vector normal = direction();
        const Vector place = {between(-20., 20.), between(-2., 6.), between(-20., 20.)};
        Vector way = direction();
        const bool least_alpha = index % 16 == 9;
        const bool grazing = least_alpha && round % 2 == 0;
        std::array<uint32_t, 3> bytes = {};
        const auto store = [&] {
          for (int axis = 0; axis < 3; ++axis) bytes[axis] = static_cast<uint32_t>(std::lround((normal[axis] * 0.5 + 0.5) * 255.));
        };
        store();
        if (least_alpha) {
          Vector view = {camera[0] - place[0], camera[1] - place[1], camera[2] - place[2]};
          const double view_size = std::sqrt(Dot(view, view));
          for (double& axis : view) axis /= view_size;
          Vector stored;
          double cosine;
          for (;; normal = direction()) {  // the normal as its bytes say it, turned to the camera
            store();
            for (int axis = 0; axis < 3; ++axis) stored[axis] = (bytes[axis] / 255. * 2.) - 1.;
            const double size = std::sqrt(Dot(stored, stored));
            for (double& axis : stored) axis /= size;
            cosine = Dot(stored, view);
            if (cosine > 0.2 && (!grazing || cosine < 0.35)) break;
          }
          const Vector mirror = {(2. * cosine * stored[0]) - view[0], (2. * cosine * stored[1]) - view[1], (2. * cosine * stored[2]) - view[2]};
          const double along = Dot(way, mirror);
          Vector aside = {way[0] - (along * mirror[0]), way[1] - (along * mirror[1]), way[2] - (along * mirror[2])};
          const double tilt = between(0.002, 0.004) / std::sqrt(Dot(aside, aside));
          for (int axis = 0; axis < 3; ++axis) way[axis] = mirror[axis] + (tilt * aside[axis]);
        } else if (Dot(way, normal) < 0. && index % 8 != 0) {
          way = {-way[0], -way[1], -way[2]};
        }
        const double away = between(0.3, 12.);
        for (int axis = 0; axis < 3; ++axis) lights[index][axis] = static_cast<float>(place[axis] + (way[axis] * away));
        lights[index][3] = static_cast<float>(between(4., 80.));
        colours[index] = {static_cast<float>(COLOUR), static_cast<float>(COLOUR * 0.5), static_cast<float>(COLOUR * 0.25), 0.f};
        const bool real = index % 7 != 3;
        kinds[index] = static_cast<uint8_t>((real ? twattila::dlaa_bridge::RT_LIGHT_REAL : 0) | ((index % 3 == 0) ? twattila::dlaa_bridge::RT_LIGHT_LINEAR : twattila::dlaa_bridge::RT_LIGHT_SMOOTH));
        constexpr std::array<uint32_t, 5> HELD = {3, 13, 32, 51, 115};
        uint32_t gloss = ((index % 4 == 1) ? HELD[index % 5] : static_cast<uint32_t>(random() % 128));
        if (least_alpha) {
          gloss = 233u + static_cast<uint32_t>(random() % 23);
        }
        const auto byte = [&] { return static_cast<uint32_t>(random() % 256); };
        uint32_t reflectance = ((index % 11 == 5) ? 0u : byte());
        if (grazing) {
          reflectance = 1u + (reflectance % 32u);
        }
        inputs.push_back({static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), static_cast<float>(index)});
        inputs.push_back({});
        texels.push_back({bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (gloss << 24), byte() | (byte() << 8) | (byte() << 16) | (reflectance << 24),
                          byte() | (byte() << 8) | (byte() << 16), (index % 2 == 0 || grazing) ? 1u : 3u});
      }
      const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), inputs.size() * 16);
      const gpu::ComPtr<ID3D12Resource> texel_buffer = gpu_->Upload(texels.data(), texels.size() * 16);
      const gpu::ComPtr<ID3D12Resource> list = List(lights, colours, kinds);
      const auto run = [&](uint32_t di_flags) {
        gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), 16}},
                           {"texels", {texel_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(texels.size()), 16}},
                           {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                           {"reflect_lobe_weight", {table.Get(), DXGI_FORMAT_R16G16_UNORM}},
                           {"lights_all", {list.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(twattila::dlaa_bridge::RtLight)}},
                           {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 3, 16}}});
        SetLights(&pass, lights, colours, kinds, 0.04f);
        gpu::Device::Set(&pass, "DiPass", "di_flags", di_flags);
        gpu_->Dispatch(&pass, static_cast<uint32_t>(LAMPS), 1, 1);
        gpu_->Execute();
        return gpu_->Read<std::array<float, 4>>(results_.Get(), LAMPS * 3);
      };
      const auto got = run(DI_NVIDIA_SHINE);
      const auto today = run(0);
      for (size_t index = 0; index < LAMPS; ++index) {
        const size_t at = index * 3;
        if ((kinds[index] & twattila::dlaa_bridge::RT_LIGHT_REAL) == 0) {
          ++not_real;
          wrong[4] += (got[at] == today[at] && got[at + 1] == today[at + 1] && got[at + 2] == today[at + 2]) ? 0 : 1;
          continue;
        }
        const auto channel = [&](int texture, int axis) { return ((texels[index][texture] >> (8 * axis)) & 0xFFu) / 255.; };
        const bool skin = texels[index][3] == 3u;
        Vector normal, view, light;
        for (int axis = 0; axis < 3; ++axis) {
          normal[axis] = (channel(0, axis) * 2.) - 1.;
          view[axis] = camera[axis] - inputs[index * 2][axis];
          light[axis] = double{lights[index][axis]} - inputs[index * 2][axis];
        }
        const auto unit = [](Vector* way) {
          const double size = std::sqrt(Dot(*way, *way));
          for (double& axis : *way) axis /= size;
        };
        for (Vector* way : {&normal, &view, &light}) unit(way);
        const double matte_angle = std::max(Dot(normal, light), 0.);
        const double behind = -Dot(view, normal);
        turned += (behind > 0.) ? 1 : 0;
        const double pull = (std::max(-0.05, behind + 1e-4) + 0.05) / 1.05;
        for (int axis = 0; axis < 3; ++axis) normal[axis] += pull * view[axis];
        unit(&normal);
        Vector half = {view[0] + light[0], view[1] + light[1], view[2] + light[2]};
        unit(&half);
        const double n_v = Dot(normal, view), n_l = Dot(normal, light), n_h = Dot(normal, half), v_h = Dot(view, half);
        const double gloss = channel(0, 3);
        const double roughness = 1. - ((gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1. / 2.4)) - 0.055));
        const double alpha = std::max(roughness * roughness, 0.0016);
        const double square = alpha * alpha;
        const double base = (n_h * n_h * (square - 1.)) + 1.;
        const auto masking = [&](double cosine) { return 0.5 * (std::sqrt(1. + (square * std::max(1. - (cosine * cosine), 0.) / (cosine * cosine))) - 1.); };
        const double lobe = ((std::min(n_v, n_l) < 1e-6) ? 0. : square / (base * base * PI) / (1. + masking(n_v) + masking(n_l)) * 0.25 / n_v);
        const double far_end = std::min(50. * channel(1, 3) * (skin ? 1. : channel(2, 1)), 1.);
        const double falloff = got[at][3];
        const bool least_alpha = index % 16 == 9;
        const auto f0_of = [&](int axis) { return channel(1, 3) * (skin ? 1. : channel(2, axis)); };
        std::array<double, 3> own = {};  // Fresnel x the many bounces of `split`
        double metal = 0.;
        double lost = 0.;  // the light that one bounce loses, over what it keeps
        if (split && n_v > 1e-6 && channel(1, 3) > 0.) {
          const auto bright = [](const auto& colour) { return std::sqrt((0.299 * colour(0) * colour(0)) + (0.587 * colour(1) * colour(1)) + (0.114 * colour(2) * colour(2))); };
          const double matte_bright = bright([&](int axis) { return skin ? channel(1, axis) : (channel(1, axis) * channel(1, axis) * (1. - channel(1, 3))); });
          const double single = tw_lobe::SharesAt(std::max(roughness, 0.04), n_v).whole;
          metal = tw_lobe::MetalOf(matte_bright, bright(f0_of));
          lost = (1. / single) - 1.;
          own = tw_lobe::Fresnel<3>({f0_of(0), f0_of(1), f0_of(2)}, f0_of(1), metal, single, v_h);
        }
        for (int axis = 0; axis < 3; ++axis) {
          const double arriving = double{colours[index][axis]} * DIFFUSE_SCALE * falloff;
          const double f0 = channel(1, 3) * (skin ? 1. : channel(2, axis));
          const double fresnel = f0 + ((far_end - f0) * std::pow(std::max(1. - v_h, 0.), 5.));
          const double bounces = 1. + (f0 * std::lerp(0.2 * alpha, (0.32 * alpha) + (1.94 * square), n_v));
          const double shine = PI * (split ? own[axis] : (bounces * fresnel)) * lobe * arriving;
          const double found = got[at + 1][axis];
          const double off = std::isfinite(found) ? std::abs(found - shine) : 1e30;
          if (channel(1, 3) == 0.) {
            no_f0 += (axis == 0) ? 1 : 0;
            wrong[1] += (found == 0.) ? 0 : 1;
          } else if (split && metal > 0. && (f0 < 0.04 * (1. - metal) || f0 > (0.04 * (1. - metal)) + metal)) {
            // Random bytes hold colours of F0 that no mix of a metal (at most 1) and 0.04 has: no right number there, only its bounds.
            const double least = PI * fresnel * lobe * arriving;
            const double bar = ((least_alpha ? 0.25 : shine_bar) * least) + (1e-6 * arriving);
            ++no_mix;
            wrong[0] += (std::isfinite(found) && found >= least - bar && found <= least + (PI * lost * std::max(f0, 0.04) * lobe * arriving) + bar) ? 0 : 1;
          } else {
            wrong[0] += (off <= ((least_alpha ? 0.25 : shine_bar) * shine) + (1e-6 * arriving)) ? 0 : 1;
            if (shine > 1e-4 * arriving) {
              ++(least_alpha ? smooth : shines);
              double* most = (least_alpha ? &worst_smooth : &worst);
              *most = std::max(*most, off / shine);
            }
          }
          const double matte = got[at][axis];
          wrong[2] += (skin ? (got[at][axis] == today[at][axis]) : (std::abs(matte - (matte_angle * arriving)) <= 1e-5 * arriving)) ? 0 : 1;
          const double colour = (skin ? channel(1, axis) : (channel(1, axis) * channel(1, axis) * (1. - channel(1, 3))));
          wrong[3] += (std::abs(got[at + 2][axis] - ((matte * colour) + found)) <= (1e-5 * std::abs(got[at + 2][axis])) + (1e-6 * arriving)) ? 0 : 1;
        }
      }
    }
    const size_t all_wrong = wrong[0] + wrong[1] + wrong[2] + wrong[3] + wrong[4];
    if (!fault.empty()) {
      Report(all_wrong != 0, std::format("fault {}: {} values outside the bars, {:.2f} % off at most", fault, all_wrong, std::max(worst, worst_smooth) * 100.));
      return static_cast<int>(all_wrong);
    }
    Report(wrong[0] == 0 && shines > 1000 && smooth > 100,
           std::format("6 the shine is {} in {} lit values, at most {:.4f} % off (bar {:.1f} %), and in {} at the least alpha, at most {:.2f} % off (bar 25 %); {} more of no mix within their bounds: {} outside",
                       split ? "the unified paths'" : "RTXPT's", shines, worst * 100., shine_bar * 100., smooth, worst_smooth * 100., no_mix, wrong[0]));
    Report(turned > 100, std::format("6 {} of the surfaces turn away from the view", turned));
    Report(wrong[1] == 0 && no_f0 > 50, std::format("6 {} surfaces without F0 do not shine ({} values wrong)", no_f0, wrong[1]));
    Report(wrong[2] == 0, std::format("6 the matte part beside it: {} values wrong", wrong[2]));
    Report(wrong[3] == 0, std::format("6 the whole is matte x its colour + shine: {} values wrong", wrong[3]));
    Report(wrong[4] == 0 && not_real > 100, std::format("6 {} lamps that are not real shine as the game's ({} wrong)", not_real, wrong[4]));
    return static_cast<int>(all_wrong);
  }

  // Part 7; how many of the 27 views of a lamp are outside the bars. `fault`: only that number is said.
  int Lamp(const std::vector<std::string>& flags = {}, const std::string& fault = "") {
    constexpr size_t ANGLES = 128;
    gpu::Pass pass = Compile("Lamp", flags);
    int wrong = 0;
    double brightest = 0., most_light = 0.;
    // The view's angle off the normal, how many ways off the mirror's direction (half of them: the other half is the mirror image), the least light.
    for (const auto& [degrees, ways, least_light] : {std::tuple{0, 1, 0.88}, std::tuple{60, 6, 0.88}, std::tuple{80, 6, 0.75}}) {
      const double cosine = std::cos(degrees * PI / 180.), sine = std::sin(degrees * PI / 180.);
      for (const double alpha : {0.0016, 0.02, 0.07}) {
        const double encoded = 1. - std::sqrt(alpha);  // GlossRoughness: 1 - the gloss as sRGB stores it
        for (const double light_distance : {1., 3., 10.}) {
          std::vector<std::array<float, 4>> inputs;
          std::vector<double> shares;
          for (int way = 0; way < ways; ++way) {
            for (size_t index = 0; index < ANGLES; ++index) {
              const double radius = 1e-5 * std::pow(0.8 / 1e-5, index / (ANGLES - 1.));
              // Off the mirror's direction, in the view's plane and beside it: there nearer, as the lobe is narrower, so that few ways do.
              const double in_plane = radius * std::cos((way + 0.5) / ways * PI);
              const double beside = radius * std::sin((way + 0.5) / ways * PI) * std::sqrt(cosine);
              const double angle = std::hypot(in_plane, beside);
              const double stretch = std::sin(angle) / angle;
              inputs.push_back({static_cast<float>(std::cos(angle) * sine + stretch * in_plane * cosine), static_cast<float>(stretch * beside),
                                static_cast<float>(std::cos(angle) * cosine - stretch * in_plane * sine), static_cast<float>(light_distance)});
              inputs.push_back({static_cast<float>(-5. * sine), 0.f, static_cast<float>(5. * cosine), static_cast<float>(std::pow((encoded + 0.055) / 1.055, 2.4))});
              shares.push_back(radius * radius * stretch);  // the angles stand at even steps of their logarithm
            }
          }
          const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), inputs.size() * 16);
          gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), 16}},
                             {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 6, 16}}});
          SetLights(&pass, {}, {}, {}, 0.04f);
          gpu_->Dispatch(&pass, static_cast<uint32_t>(shares.size()), 1, 1);
          gpu_->Execute();
          const auto got = gpu_->Read<std::array<float, 4>>(results_.Get(), shares.size());
          double drawn = 0., mean = 0.;
          for (size_t index = 0; index < shares.size(); ++index) {
            drawn += got[index][0] * shares[index];
            mean += got[index][1] * shares[index];
          }
          const double peak = double{got[0][0]} / got[0][1];
          const double light = drawn / mean;
          const bool right = peak >= 0.45 && peak <= 1.2 && light >= least_light && light <= 1.12;  // not a number: wrong
          wrong += right ? 0 : 1;
          brightest = std::max(brightest, peak);
          most_light = std::max(most_light, light);
          if (fault.empty()) {
            Report(right, std::format("7 seen at {} degrees, alpha {} at {} m: the highlight's peak is {:.3f} of the lamp's mean (bar 0.45 to 1.2), its light in all {:.3f} (bar {} to 1.12)",
                                      degrees, alpha, light_distance, peak, light, least_light));
          }
        }
      }
    }
    if (!fault.empty()) Report(wrong != 0, std::format("fault {}: {} of 27 views of a lamp outside the bars, a peak of {:.2f} and a light of {:.2f} at most", fault, wrong, brightest, most_light));
    return wrong;
  }

  void Kinds() {
    gpu::Pass pass = Compile("Kinds");
    std::array<uint8_t, 128> kinds = {};
    for (uint8_t kind = 0; kind < 16; ++kind) kinds[kind] = kind;
    const gpu::ComPtr<ID3D12Resource> list = List({}, {}, kinds);
    gpu_->Bind(&pass, {{"lights_all", {list.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(twattila::dlaa_bridge::RtLight)}},
                       {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 3, 16}}});
    SetLights(&pass, {}, {}, kinds, 0.f);
    gpu_->Dispatch(&pass, 16, 1, 1);
    gpu_->Execute();
    std::string wrong;
    const auto got = gpu_->Read<std::array<float, 4>>(results_.Get(), 16);
    for (uint32_t kind = 0; kind < 16; ++kind) {
      const float linear = (kind & 1u) ? 1.f : 0.f;
      const float real = (kind & 8u) ? 1.f : 0.f;
      if (got[kind] != std::array<float, 4>{linear, real, linear, real}) wrong += std::format(" {}", kind);
    }
    Report(wrong.empty(), "2 the kinds 0 to 15, bit 0 linear and bit 3 real, in both lists" + (wrong.empty() ? std::string() : "; read wrong:" + wrong));
  }

  // Part 4: the torch at (0, 2, 0), the wall's two faces at x = 0.3 and 0.35 m, surfaces behind it and on the torch's own side
  // that face the torch, and the wall's face with a torch at (0.28, 2, 0); how many are wrong. `fault`: only that number is said.
  int Wall(const std::vector<std::string>& flags = {}, const std::string& fault = "") {
    std::vector<std::array<float, 3>> vertices;
    for (const float x : {0.3f, 0.35f}) {
      vertices.insert(vertices.end(), {{x, -50.f, -50.f}, {x, 50.f, -50.f}, {x, 50.f, 50.f}, {x, -50.f, -50.f}, {x, 50.f, 50.f}, {x, -50.f, 50.f}});
    }
    const gpu::ComPtr<ID3D12Resource> vertex_buffer = gpu_->Upload(vertices.data(), vertices.size() * 12);
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE, .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(vertices.size()), .VertexBuffer = {.StartAddress = vertex_buffer->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    std::vector<gpu::ComPtr<ID3D12Resource>> kept;
    const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      gpu_->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      gpu::ComPtr<ID3D12Resource> structure;
      gpu_->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&structure));
      const gpu::ComPtr<ID3D12Resource> scratch = gpu_->Buffer(sizes.ScratchDataSizeInBytes);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build_desc = {.DestAccelerationStructureData = structure->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
      gpu_->list->BuildRaytracingAccelerationStructure(&build_desc, 0, nullptr);
      gpu_->Finish();
      kept.push_back(structure);
      return structure->GetGPUVirtualAddress();
    };
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    instance.AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
    const gpu::ComPtr<ID3D12Resource> instances = gpu_->Upload(&instance, sizeof(instance));
    const D3D12_GPU_VIRTUAL_ADDRESS scene = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()});

    gpu::Pass pass = Compile("Wall", flags);
    std::vector<std::array<float, 4>> inputs;
    for (const float x : {0.4f, 0.55f, 0.7f, 0.9f, 1.f, 2.f, 4.f, 30.f, -0.1f, -1.f, -4.f, -30.f}) inputs.insert(inputs.end(), {{x, 2.f, 0.f, 0.f}, {(x > 0.f) ? -1.f : 1.f, 0.f, 0.f, 0.f}});
    inputs.insert(inputs.end(), {{0.3f, 2.f, 0.f, 1.f}, {-1.f, 0.f, 0.f, 0.005f}});
    const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), inputs.size() * 16);
    gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), 16}},
                       {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 3, 16}}}, scene);
    SetLights(&pass, {{{0.f, 2.f, 0.f, 80.f}, {0.28f, 2.f, 0.f, 80.f}}}, {{{static_cast<float>(COLOUR), 0.f, 0.f, 0.f}, {static_cast<float>(COLOUR), 0.f, 0.f, 0.f}}},
              {twattila::dlaa_bridge::RT_LIGHT_REAL, twattila::dlaa_bridge::RT_LIGHT_REAL}, 0.04f);
    gpu_->Dispatch(&pass, static_cast<uint32_t>(inputs.size() / 2), 1, 1);
    gpu_->Execute();
    const auto got = gpu_->Read<std::array<float, 4>>(results_.Get(), inputs.size() / 2);
    int wrong = 0;
    for (size_t index = 0; index < got.size(); ++index) {
      const bool behind = inputs[index * 2][0] > 0.35f;
      const bool right = got[index][0] == (behind ? 0.f : 1.f);
      if (!right) ++wrong;
      if (fault.empty()) {
        Report(right, std::format("4{} {} a 5 cm wall, {:.2f} m from an 80 m torch: {:.1f} % of the rays reach it, the light there {:.4g}",
                                  flags.empty() ? "" : " (the reuse's ray)", behind ? "behind" : "before", got[index][2], got[index][0] * 100., got[index][0] * got[index][1]));
      }
    }
    if (!fault.empty()) Report(wrong != 0, std::format("fault {}: {} of {} surfaces wrong", fault, wrong, got.size()));
    return wrong;
  }

  // Part 5; how many rows are wrong. `fault`: only that number is said.
  int Fog(const std::vector<std::string>& flags = {}, const std::string& fault = "") {
    // From the eye; the height fog asks the wall's height in the world.
    constexpr std::array<double, 3> EYE = {1000., 40., 2000.};
    constexpr std::array<double, 3> LAMP = {-60., 5., 80.};
    constexpr std::array<double, 3> PLACE = {0., -20., 0.};
    constexpr double SPAN = 100.;
    constexpr double HEIGHT_STRENGTH = 0.3;
    constexpr double PER_METRE = 0.002;
    constexpr double START = 0.;
    constexpr double SHARE = 0.9;
    constexpr double PER_CLEAR = 0.005;
    const double across = std::hypot(PLACE[0] - LAMP[0], PLACE[2] - LAMP[2]);
    const double way = std::hypot(across, PLACE[1] - LAMP[1]);
    const double low = std::clamp((SPAN - (EYE[1] + PLACE[1])) / SPAN, 0., 1.);
    const double amount = HEIGHT_STRENGTH * low * low * (3. - 2. * low) + std::clamp(SHARE - SHARE / std::exp2(1.44269502 * (way * PER_METRE + START)), 0., 1.);
    const double clear = std::min(across * PER_CLEAR, 1.);
    const double left = 1. - std::clamp(clear * clear * (3. - 2. * clear) * amount, 0., 1.);

    gpu::Pass pass = Compile("Fog", flags);
    const std::array<std::array<float, 4>, 2> inputs = {{{static_cast<float>(LAMP[0]), static_cast<float>(LAMP[1]), static_cast<float>(LAMP[2]), 0.f}, {static_cast<float>(PLACE[0]), static_cast<float>(PLACE[1]), static_cast<float>(PLACE[2]), 0.f}}};
    const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), sizeof(inputs));
    int wrong = 0;
    // Fog Strength is the fog's density: what is left takes it as its power.
    for (const auto& [strength, mark, expected] : {std::tuple{1., 2., left}, {0.5, 2., std::sqrt(left)}, {1., 0., 1.}}) {
      std::vector<std::array<float, 4>> texels(16);
      texels[10] = {0.f, 0.f, 0.f, static_cast<float>(SPAN)};
      texels[11] = {static_cast<float>(HEIGHT_STRENGTH), static_cast<float>(PER_METRE), static_cast<float>(START), static_cast<float>(SHARE)};
      texels[12] = {static_cast<float>(PER_CLEAR), 0.5f, static_cast<float>(strength), static_cast<float>(mark)};
      const gpu::ComPtr<ID3D12Resource> sun = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      gpu_->WriteTexture(sun.Get(), texels.data(), 16);
      gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, 2, 16}},
                         {"sun", {sun.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                         {"results", {results_.Get(), DXGI_FORMAT_UNKNOWN, 128 * 3, 16}}});
      gpu::Device::Set(&pass, "Paths", "eye", std::array<float, 4>{static_cast<float>(EYE[0]), static_cast<float>(EYE[1]), static_cast<float>(EYE[2]), 1.f});
      gpu_->Dispatch(&pass, 1, 1, 1);
      gpu_->Execute();
      const auto got = gpu_->Read<std::array<float, 4>>(results_.Get(), 1);
      const bool right = std::abs(got[0][0] - expected) <= 2e-4 && got[0][1] == 1.f;
      if (!right) ++wrong;
      if (fault.empty()) Report(right, std::format("5 the fog, strength {}, mark {}: {:.4f} of a real torch's light is left, by hand {:.4f}; of the game's {:.4f}", strength, mark, got[0][0], expected, got[0][1]));
    }
    if (!fault.empty()) Report(wrong != 0, std::format("fault {}: {} of 3 rows wrong", fault, wrong));
    return wrong;
  }

  // Part 8; how many of its cases are outside the bar. `fault`: only that number is said.
  int Share(const std::vector<std::string>& flags = {}, const std::string& fault = "") {
    constexpr size_t CASES = 8192;
    constexpr double LEAST_COSINE = 0.05;
    constexpr double SHARE_BAR = 3e-3;
    constexpr double RIM_BAR = 1.5e-3;  // of the whole light, where the light comes flatter than that
    if (cases_of_shares_.empty()) {
      std::mt19937 random(202);
      const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
      const auto direction = [&] {
        for (;;) {
          const Vector way = {between(-1., 1.), between(-1., 1.), between(-1., 1.)};
          const double size = std::sqrt(Dot(way, way));
          if (size > 0.1 && size < 1.) return Vector{way[0] / size, way[1] / size, way[2] / size};
        }
      };
      while (cases_of_shares_.size() < CASES) {
        const size_t index = cases_of_shares_.size();
        ShareCase one;
        const Vector place = {between(-20., 20.), between(-2., 6.), between(-20., 20.)};
        Vector normal = direction();
        std::array<uint32_t, 3> bytes = {};
        for (int axis = 0; axis < 3; ++axis) bytes[axis] = static_cast<uint32_t>(std::lround((normal[axis] * 0.5 + 0.5) * 255.));
        for (int axis = 0; axis < 3; ++axis) normal[axis] = (bytes[axis] / 255. * 2.) - 1.;
        Vector view = {3. - place[0], 8. - place[1], -2. - place[2]};  // sun_'s texel 1
        Unit(&normal);
        Unit(&view);
        // Its triangle: the normal's own plane, or, on every second one, one that leans off it by up to 50 degrees.
        Vector plane = normal;
        if (index % 2 != 0) {
          const Vector aside = direction();
          const double lean = std::tan(between(0., 50.) / 180. * PI);
          const double along = Dot(aside, normal);
          for (int axis = 0; axis < 3; ++axis) plane[axis] += lean * (aside[axis] - (along * normal[axis]));
          Unit(&plane);
        }
        if (Dot(normal, view) < LEAST_COSINE || Dot(plane, view) < LEAST_COSINE) continue;
        const Vector shine_normal = Bent(plane, normal, view);
        const double view_cosine = Dot(shine_normal, view);
        if (view_cosine < LEAST_COSINE) continue;
        const Vector way = direction();
        constexpr std::array<uint32_t, 12> GLOSS = {0, 3, 13, 32, 51, 80, 115, 150, 180, 210, 235, 255};
        const uint32_t gloss = GLOSS[index % GLOSS.size()];
        const bool skin = index % 5 == 0;
        const bool torch = index % 3 != 0;
        const auto byte = [&] { return static_cast<uint32_t>(random() % 256); };
        const uint32_t reflectance = ((index % 17 == 5) ? 0u : ((index % 4 == 1) ? byte() % 16 : byte()));
        const std::array<uint32_t, 3> tint = {byte(), byte(), byte()};
        one.texel = {bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (gloss << 24), byte() | (byte() << 8) | (byte() << 16) | (reflectance << 24), tint[0] | (tint[1] << 8) | (tint[2] << 16), skin ? 3u : 1u};
        const auto stored = [](const Vector& vector, float last) { return std::array<float, 4>{static_cast<float>(vector[0]), static_cast<float>(vector[1]), static_cast<float>(vector[2]), last}; };
        one.input = {stored(place, 0.f), stored(plane, 0.f), stored(way, torch ? 1.f : 0.f)};
        one.light_cosine = Dot(normal, way);
        const double held = gloss / 255.;
        const double roughness = 1. - ((held <= 0.0031308) ? (12.92 * held) : ((1.055 * std::pow(held, 1. / 2.4)) - 0.055));
        const auto f0 = [&](size_t axis) { return reflectance / 255. * (skin ? 1. : tint[axis] / 255.); };
        const double largest = std::max({f0(0), f0(1), f0(2)});
        const tw_lobe::Split split(std::max(roughness, 0.04), largest, f0(1));
        if (largest == 0.) {
          one.expected = 1.;
        } else if (skin && torch) {
          one.expected = split.FrontWhole(view_cosine);
        } else {
          one.expected = ((one.light_cosine >= 0.) ? split.Front(view_cosine, one.light_cosine) : split.Behind(view_cosine)) * (skin ? 1. : split.GameColour());
        }
        cases_of_shares_.push_back(one);
      }
    }
    std::vector<std::string> all = {"-D", "PATH_DI", "-D", "PATH_REGIR", "-I", rtxdi_};
    all.insert(all.end(), flags.begin(), flags.end());
    gpu::Pass pass = gpu_->Compile(paths_.repository + "\\test\\tw_torch_real\\share_probe.hlsl", "Share", all);
    std::vector<std::array<float, 4>> inputs;
    std::vector<std::array<uint32_t, 4>> texels;
    for (const ShareCase& one : cases_of_shares_) {
      inputs.insert(inputs.end(), one.input.begin(), one.input.end());
      texels.push_back(one.texel);
    }
    const gpu::ComPtr<ID3D12Resource> input_buffer = gpu_->Upload(inputs.data(), inputs.size() * 16);
    const gpu::ComPtr<ID3D12Resource> texel_buffer = gpu_->Upload(texels.data(), texels.size() * 16);
    const gpu::ComPtr<ID3D12Resource> found = gpu_->Buffer(CASES * 16);
    const gpu::ComPtr<ID3D12Resource> table = gpu_->Texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
    gpu_->WriteTexture(table.Get(), lobe_weight::TEXELS.data(), 4);
    gpu_->Execute();
    gpu_->Bind(&pass, {{"cases", {input_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), 16}},
                       {"texels", {texel_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(texels.size()), 16}},
                       {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"reflect_lobe_weight", {table.Get(), DXGI_FORMAT_R16G16_UNORM}},
                       {"results", {found.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(CASES), 16}}});
    gpu_->Dispatch(&pass, CASES / 64, 1, 1);
    gpu_->Execute();
    const auto got = gpu_->Read<std::array<float, 4>>(found.Get(), CASES);
    std::array<int, 2> wrong = {};
    std::array<double, 2> worst = {};
    std::array<int, 2> count = {};
    for (size_t index = 0; index < CASES; ++index) {
      const ShareCase& one = cases_of_shares_[index];
      const size_t rim = (one.light_cosine >= 0. && one.light_cosine < LEAST_COSINE) ? 1 : 0;
      double off = 0.;
      for (int axis = 0; axis < 3; ++axis) off = std::isfinite(got[index][axis]) ? std::max(off, std::abs(got[index][axis] - one.expected)) : 1e9;
      if (rim == 0) off /= one.expected;
      ++count[rim];
      wrong[rim] += (off <= ((rim == 0) ? SHARE_BAR : RIM_BAR)) ? 0 : 1;
      worst[rim] = std::max(worst[rim], off);
    }
    const int all_wrong = wrong[0] + wrong[1];
    const std::string line = std::format("{} of {} surfaces over {:.1f} % off, {:.3f} % at most; {} of {} with the light at the rim over {} of the whole light, {:.5f} at most", wrong[0], count[0], SHARE_BAR * 100.,
                                         worst[0] * 100., wrong[1], count[1], RIM_BAR, worst[1]);
    Report((all_wrong != 0) == !fault.empty(), std::format("{}: {}", fault.empty() ? "8 what the shine leaves of a torch's and of the sky's matte light" : ("fault " + fault), line));
    return all_wrong;
  }

  // A copy of a source file with a planted fault, to be included in its place.
  std::string Faulty(const std::string& file, const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) const {
    std::string text = Text(paths_.Source(file));
    for (const auto& [from, to] : changes) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not once in {}", name, file));
      text.replace(at, from.size(), to);
    }
    std::string folder = paths_.Source(file.substr(0, file.rfind('\\') + 1));  // npos + 1: 0
    std::ranges::replace(folder, '\\', '/');
    for (const std::string mark : {"#include \"./", "#include \"../"}) {
      for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + folder.size())) text.insert(at + 10, folder);
    }
    std::string path = paths_.scratch + "\\" + name + ".hlsli";
    std::ofstream(path, std::ios::binary) << text;
    std::ranges::replace(path, '\\', '/');
    return "\"" + path + "\"";
  }

 private:
  static constexpr std::array<uint32_t, 3> NORMAL = {170, 235, 100};

  static constexpr UINT LISTED_ROOM = 32768;  // rt_scene.hlsli's

  // The whole list with b4's lights, the same in this trace's half (from 0) and in the last one's.
  gpu::ComPtr<ID3D12Resource> List(const std::array<std::array<float, 4>, 128>& lights, const std::array<std::array<float, 4>, 128>& colours, const std::array<uint8_t, 128>& kinds) {
    std::vector<twattila::dlaa_bridge::RtLight> list(LISTED_ROOM * 2);
    for (size_t index = 0; index < lights.size(); ++index) {
      const auto& [x, y, z, reach] = lights[index];
      const auto& [red, green, blue, unused] = colours[index];
      list[index] = list[LISTED_ROOM + index] = {.place = {x, y, z}, .reach = reach, .colour = {red, green, blue}, .kind = kinds[index]};
    }
    return gpu_->Upload(list.data(), list.size() * sizeof(list[0]));
  }

  static void SetLights(gpu::Pass* pass, const std::array<std::array<float, 4>, 128>& lights, const std::array<std::array<float, 4>, 128>& colours, const std::array<uint8_t, 128>& kinds, float radius) {
    gpu::Device::Set(pass, "Lights", "lights", lights);
    gpu::Device::Set(pass, "Lights", "light_colours", colours);
    gpu::Device::Set(pass, "Lights", "light_kinds", kinds);
    gpu::Device::Set(pass, "Lights", "light_count", 128u);
    gpu::Device::Set(pass, "Settings", "light_size", radius);
  }

  gpu::Device* gpu_;
  Paths paths_;
  std::string rtxdi_;
  std::vector<Case> cases_;
  std::vector<ShareCase> cases_of_shares_;
  Vector normal_ = {};
  Vector aside_ = {};  // across the normal
  gpu::ComPtr<ID3D12Resource> sun_;
  gpu::ComPtr<ID3D12Resource> results_;
};

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 5) {
    std::printf("usage: torch_real.exe <repository> <dxc folder> <RTXDI Include> <scratch folder>\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[4]};
  const std::string falloff = Text(paths.Source("torch_falloff.hlsli"));
  for (const bool linear : {false, true}) {
    const double number = Constant(falloff, linear ? "TORCH_FIT_LINEAR" : "TORCH_FIT_SMOOTH");
    const double full_reach = Fit(linear, 1.);
    Report(std::abs(number / Fit(linear) - 1.) < 1e-6 && std::abs(number / full_reach - 1.) > 1e-3,
           std::format("1 the {} fit: {:.10f}, from Remix's samples {:.10f} (fault P2, samples up to the reach: {:.10f})", linear ? "linear" : "smooth", number, Fit(linear), full_reach));
  }
  Report(Constant(falloff, "TORCH_REAL") == twattila::dlaa_bridge::RT_LIGHT_REAL, "1 the kind byte's bit in C++ and HLSL");

  gpu::Device gpu(argv[2]);
  Test test(&gpu, paths, argv[3]);
  test.Kinds();
  test.Light();
  test.Wall();
  test.Wall({"-D", "DI_CONSERVATIVE"});
  test.Shine();
  test.Shine({"-D", "LOBE_SHARES"}, "", true);
  test.Lamp();
  test.Share();

  const std::string smooth_line = "static const float TORCH_FIT_SMOOTH = 0.0131040977f;";
  const std::string linear_line = "static const float TORCH_FIT_LINEAR = 0.0256234743f;";
  const auto fits = [&](double smooth, double linear) {
    return std::vector<std::pair<std::string, std::string>>{{smooth_line, std::format("static const float TORCH_FIT_SMOOTH = {:.10f}f;", smooth)}, {linear_line, std::format("static const float TORCH_FIT_LINEAR = {:.10f}f;", linear)}};
  };
  const double surface_share = 2.55 / PI;
  const auto fault = [&](const std::string& name, const std::string& file, const std::string& macro, const std::vector<std::pair<std::string, std::string>>& changes) {
    test.Light({"-D", macro + "=" + test.Faulty(file, name, changes)}, name);
  };
  fault("P1_no_2.55_over_pi", "torch_falloff.hlsli", "FALLOFF_FILE", fits(Fit(false) / surface_share, Fit(true) / surface_share));
  fault("P2_samples_up_to_the_reach", "torch_falloff.hlsli", "FALLOFF_FILE", fits(Fit(false, 1.), Fit(true, 1.)));
  fault("P3_smooth_and_linear_swapped", "torch_falloff.hlsli", "FALLOFF_FILE", {{"linear_falloff ? TORCH_FIT_LINEAR : TORCH_FIT_SMOOTH", "linear_falloff ? TORCH_FIT_SMOOTH : TORCH_FIT_LINEAR"}});
  fault("P6_the_centres_angle_at_a_hit", "dlaa_helper\\rt_scene.hlsli", "SCENE_FILE", {{"const float3 to_light = light_point - surface;", "const float3 to_light = place.xyz - surface;"}});
  fault("P6_the_centres_angle_at_the_first_surface", "dlaa_helper\\rt_di_surface.hlsli", "SURFACE_FILE", {{"normalize(position - light_point)", "normalize(position - light.place.xyz)"}});
  fault("P11_no_diffuse_scale", "dlaa_helper\\rt_scene.hlsli", "SCENE_FILE", {{"const float3 colour = max(light_colour, 0.f) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);", "const float3 colour = max(light_colour, 0.f);"}});
  const std::string at_point = "return TorchFalloff(linear_falloff, center_distance, reach) * 2.f";
  fault("P15_no_light_inside", "torch_falloff.hlsli", "FALLOFF_FILE", {{at_point, "return ((center_distance > radius) ? TorchFalloff(linear_falloff, center_distance, reach) : 0.f) * 2.f"}});
  fault("light_held_at_the_radius", "torch_falloff.hlsli", "FALLOFF_FILE", {{at_point, "return TorchFalloff(linear_falloff, max(center_distance, radius), reach) * 2.f"}});
  fault("the_centre_from_inside", "dlaa_helper\\rt_light_point.hlsli", "POINT_FILE", {{"(real ? TorchSeenRadiusSquared(distance_squared, radius) : (radius * radius))", "radius * radius"}});
  const auto wall_fault = [&](const std::string& name, const std::string& end) {
    test.Wall({"-D", "SCENE_FILE=" + test.Faulty("dlaa_helper\\rt_scene.hlsli", name, {{"max(0.f, reach - 2.f * offset)", end}})}, name);
  };
  wall_fault("rays_end_half_a_metre_short", "reach - min(0.5f, 0.5f * reach)");
  wall_fault("rays_go_past_the_lamp", "reach + 0.5f");
  wall_fault("rays_never_shorter_than_their_offset", "max(offset, reach - 2.f * offset)");

  test.Fog();
  const auto fog_fault = [&](const std::string& name, const std::string& from, const std::string& to) {
    test.Fog({"-D", "CAMERA_FILE=" + test.Faulty("dlaa_helper\\rt_camera.hlsli", name, {{from, to}})}, name);
  };
  fog_fault("fog_eye_left_out", "GlobalPlace(place).y).x;", "place.y).x;");
  fog_fault("fog_the_lamps_height", "GlobalPlace(place).y).x;", "GlobalPlace(lamp).y).x;");
  fog_fault("fog_whole_way_for_the_level_one", "length(way), length(way.xz), ", "length(way), length(way), ");
  fog_fault("fog_opacity_for_what_is_left", "return 1.f - BattleFogOf(", "return BattleFogOf(");
  fog_fault("fog_strength_left_out", " 0)], c, length(way), ", " 0)], float4(c.xy, 1.f, c.w), length(way), ");
  fog_fault("fog_mark_not_asked", "if (!real || c.w != BATTLE_FOG_MARK) return 1.f;", "if (!real) return 1.f;");
  fog_fault("fog_on_the_games_light", "if (!real || c.w != BATTLE_FOG_MARK) return 1.f;", "if (c.w != BATTLE_FOG_MARK) return 1.f;");

  const auto shine_fault = [&](const std::string& name, const std::string& file, const std::string& macro, const std::string& from, const std::string& to) {
    test.Shine({"-D", macro + "=" + test.Faulty(file, name, {{from, to}})}, name);
  };
  const auto lobe_fault = [&](const std::string& name, const std::string& from, const std::string& to) { shine_fault(name, "tw_point_light.hlsli", "LIGHT_FILE", from, to); };
  lobe_fault("shine_without_pi", "return 3.14159265f * lowered * MaterialShine(view, light, alpha, f0);", "return lowered * MaterialShine(view, light, alpha, f0);");
  lobe_fault("shine_from_the_wrong_side", "mul(basis, -light_to_pixel)", "mul(basis, light_to_pixel)");
  lobe_fault("shine_with_the_decoded_gloss", "GlossRoughness(surface.channel_1.w)", "(1.f - surface.channel_1.w)");
  lobe_fault("skin_with_the_specular_colour", "(float3)1.f : surface.channel_3.rgb", "surface.channel_3.rgb : surface.channel_3.rgb");
  lobe_fault("a_mirror_without_the_least_alpha", "max(roughness * roughness, 0.0016f)", "(roughness * roughness)");
  lobe_fault("the_normal_not_pulled_back", "+ EARLIER) / (1.f + EARLIER)", "+ EARLIER) * 0.f");
  lobe_fault("the_games_shine_still_taken_from_the_matte_part", "if (slm) matte_light = matte_n_dot_l * whole;", "");
  shine_fault("the_games_lamps_too", "dlaa_helper\\rt_di_surface.hlsli", "SURFACE_FILE", "light.real && (di_flags & DI_NVIDIA_SHINE) != 0u", "(di_flags & DI_NVIDIA_SHINE) != 0u");
  shine_fault("the_shine_not_asked_for", "dlaa_helper\\rt_di_surface.hlsli", "SURFACE_FILE", "light.real && (di_flags & DI_NVIDIA_SHINE) != 0u", "false");

  const auto split_fault = [&](const std::string& name, const std::string& from, const std::string& to) {
    test.Shine({"-D", "LOBE_SHARES", "-D", "LIGHT_FILE=" + test.Faulty("tw_point_light.hlsli", name, {{from, to}})}, name, true);
  };
  split_fault("split_shine_with_rtxpts_fit", "MaterialShineSplit(view, light, alpha, f0, split)", "MaterialShine(view, light, alpha, f0)");
  split_fault("split_shine_by_the_mixed_f0", "return 3.14159265f * lowered * MaterialShineSplit(view, light, alpha, f0, split);",
              "MaterialSplit mixed = split; mixed.f0_square = f0 * f0; return 3.14159265f * lowered * MaterialShineSplit(view, light, alpha, f0, mixed);");

  // The wiring: a point of the sphere has no size of its own.
  shine_fault("the_helpers_samples_as_wide_as_the_lamp", "dlaa_helper\\rt_di_surface.hlsli", "SURFACE_FILE", "DI_NVIDIA_SHINE) != 0u, 0.f", "DI_NVIDIA_SHINE) != 0u, light_size / distance(position, light.place.xyz)");

  const auto lamp_fault = [&](const std::string& name, const std::string& from, const std::string& to) {
    test.Lamp({"-D", "LIGHT_FILE=" + test.Faulty("tw_point_light.hlsli", name, {{from, to}})}, name);
  };
  lamp_fault("the_lamp_a_point", "if (lamp_tangent > 0.f && light.z >= MATERIAL_SHINE_LEAST_COSINE) {", "if (false) {");
  lamp_fault("the_direction_not_turned", "MaterialFacets(alpha, n_dot_h)", "MaterialFacets(alpha, normalize(view + light).z)");
  lamp_fault("the_lobe_not_lowered", "lowered = spread / (spread + (0.25f * lamp_tangent * (3.f * alpha + lamp_tangent)));", "lowered = 1.f;");
  lamp_fault("the_lowering_blind_to_the_angle", "sqrt(saturate(0.5f + 0.5f * dot(view, light)))", "1.f");
  lamp_fault("the_lowering_with_a_2", "(3.f * alpha + lamp_tangent)", "(2.f * alpha + lamp_tangent)");
  lamp_fault("the_lowering_by_the_whole_lamp", "0.25f * lamp_tangent * (3.f * alpha + lamp_tangent)", "0.25f * (lamp_tangent + 0.25f * alpha) * (3.25f * alpha + lamp_tangent)");
  lamp_fault("the_step_left_out", "2.f * slope / max(slope * slope + bend * bend, 1e-36f)", "0.f");
  lamp_fault("the_step_the_other_way_round", "(bend * beside - slope * toward)", "(-bend * beside - slope * toward)");

  const auto share_fault = [&](const std::string& name, const std::string& from, const std::string& to) {
    test.Share({"-D", "SHADE_FILE=" + test.Faulty("dlaa_helper\\rt_di_shade.hlsl", name, {{from, to}})}, name);
  };
  share_fault("share_without_the_division_by_1_minus_f0", "return left * (skin ? 1.f : MaterialMatteWhole(split));", "return left;");
  share_fault("share_skin_divided", "return left * (skin ? 1.f : MaterialMatteWhole(split));", "return left * MaterialMatteWhole(split);");
  share_fault("share_the_lights_half_about_the_shines_normal", "const float cosine = dot(surface.normal, toward);", "const float cosine = dot(LobeNormal(surface.normal, plane, eye), toward);");
  share_fault("share_by_a_half_metals_mixed_f0", "const MaterialSplit split = MaterialSplitOf(MaterialBrightness(colour), f0, roughness, shares);",
              "MaterialSplit split = MaterialSplitOf(MaterialBrightness(colour), f0, roughness, shares); split.f0 = min(max(f0.r, max(f0.g, f0.b)), 0.9f); "
              "split.left = MaterialLeftView(split.f0, split.f90, roughness, shares);");
  share_fault("share_skins_torch_with_the_lights_half", "if (skin && wrapped) {", "if (false) {");
  share_fault("share_from_behind_as_from_the_front", "if (cosine >= 0.f) {", "if (true) {");
  share_fault("share_the_specular_colour_left_out", "(skin ? (float3)1.f : lit.channel_3.rgb)", "(float3)1.f");
  share_fault("share_the_roughness_not_squared", "const float alpha = roughness * roughness;", "const float alpha = roughness;");

  std::printf("%s\n", (failures == 0) ? "ALL OK" : std::format("FAILED: {}", failures).c_str());
  return (failures == 0) ? 0 : 1;
}
