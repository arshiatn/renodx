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
// Each planted fault must fail part 3, the three of the rays' end part 4, those named fog_ part 5.
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../tw_rt_neeat/gpu.hpp"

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
    results_ = gpu_->Buffer(128 * 3 * 16);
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

  // A copy of a source file with a planted fault, to be included in its place.
  std::string Faulty(const std::string& file, const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) const {
    std::string text = Text(paths_.Source(file));
    for (const auto& [from, to] : changes) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not once in {}", name, file));
      text.replace(at, from.size(), to);
    }
    std::string folder = paths_.Source("dlaa_helper\\");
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

  std::printf("%s\n", (failures == 0) ? "ALL OK" : std::format("FAILED: {}", failures).c_str());
  return (failures == 0) ? 0 : 1;
}
