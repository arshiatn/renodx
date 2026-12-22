/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * NVIDIA's NRD runs on this game's camera: the real helper (renodx-tw-dlaa64.exe beside this exe) gets the game's bridge
 * requests at 3840 x 2160, a ground and a plate 3 m over it seen by a camera as Unreal gives it, its matrix from
 * ray_tracing.hpp ViewCamera and the pixels' places from that camera's own inverse (as rt_positions.cs_5_0.hlsl makes them).
 *  runs    The sun's shadow, the ambient and the light bounce with NRD asked: the helper's status line names ", NRD SIGMA",
 *          and its answer says NRD took the ambient and the bounce (rt_nrd_off without their bits).
 *  shadow  The shadow it made is the plate's: 99 % of the ground's pixels farther than 0.3 m from its edge are right.
 *  range   With NVIDIA's ambient range (RT_SCENE_AO_NRD_RANGE: 3 m + 0.1 x the view depth) the ambient under the plate is
 *          the mean normalized hit distance over that range within 0.03, by the processor's own rays.
 *  CONTROLS (each also fails `range`) The bridge's metres_per_unit at 0.01 as it was before 2026-12-22: the range is 300 m
 *          longer. The matrix as it was then (columns 0 to 2 x 100, w in centimetres): NRD refuses all three, the status
 *          line does not name it.
 * Run by hand, not by test/tw_tales_unit (it has no helper): in the helper's folder, under a shared ticket of the GPU lock.
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_4.h>
#include <wrl/client.h>

#include "../ray_tracing.hpp"
#include "./warp.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Tales nrd_runs test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::cout << "  log: " << message << "\n"; }

namespace {

using warp::Check;
using warp::ComPtr;
namespace bridge = twattila::dlaa_bridge;
using Point = std::array<double, 3>;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT BOUNCE_SCALE = 2;
constexpr uint32_t FRAMES = 40;
constexpr Point EYE = {12.0, -8.0, 1.7};     // metres
constexpr Point PLATE = {21.0, -4.5, 3.0};   // its centre
constexpr double PLATE_HALF = 2.0;
constexpr double EDGE = 0.3;                 // the shadow's edge left out (metres)
constexpr double UNDER_PLATE = 0.5;          // the ambient's pixels: this near (metres) the ground's point below its centre
constexpr float NEAR_PLANE = 10.f;           // UE's (centimetres)

double Dot(const Point& a, const Point& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

}  // namespace

int main() {
  int failures = 0;
  const auto expect = [&](bool passed, const std::string& what) {
    std::cout << (passed ? "ok   " : "FAIL ") << what << "\n";
    failures += passed ? 0 : 1;
  };
  try {
    ComPtr<ID3D11DeviceContext> context;
    const auto device = warp::Device(&context);
    if (!bridge::HelperInstalled()) throw std::runtime_error("no renodx-tw-dlaa64.exe beside this exe");
    // UE's camera: TranslatedWorldToClip (row vectors, reversed infinite depth, a jitter) and PreViewTranslation.
    const double yaw = 0.4;
    const double pitch = -0.12;
    const Point right = {-std::sin(yaw), std::cos(yaw), 0.0};
    const Point up = {-std::cos(yaw) * std::sin(pitch), -std::sin(yaw) * std::sin(pitch), std::cos(pitch)};
    const Point forward = {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
    const std::array<double, 2> scales = {1.2, 1.2 * WIDTH / HEIGHT};
    const std::array<double, 2> jitter = {0.5 / WIDTH, -0.7 / HEIGHT};
    std::vector<std::array<float, 4>> view(talesofarise::dlss::ray_tracing::internal::VIEW_ROWS);
    for (size_t row = 0; row < 3; ++row) {
      view[row] = {static_cast<float>((right[row] * scales[0]) + (forward[row] * jitter[0])),
                   static_cast<float>((up[row] * scales[1]) + (forward[row] * jitter[1])), 0.f, static_cast<float>(forward[row])};
    }
    view[3] = {0.f, 0.f, NEAR_PLANE, 0.f};
    view[talesofarise::dlss::ray_tracing::internal::VIEW_PRE_VIEW_TRANSLATION] = {
        static_cast<float>(-EYE[0] * 100.0), static_cast<float>(-EYE[1] * 100.0), static_cast<float>(-EYE[2] * 100.0), 0.f};
    const auto camera = talesofarise::dlss::ray_tracing::internal::ViewCamera(view);

    const double sun_length = std::sqrt((0.3 * 0.3) + (0.2 * 0.2) + (0.9 * 0.9));
    const Point toward_sun = {0.3 / sun_length, 0.2 / sun_length, 0.9 / sun_length};
    // Each pixel's place (metres, its distance from the camera; 0 the sky) and the shadow it should show: 1 lit, 0 the
    // plate's, -1 not counted (the sky, the plate itself, the shadow's edge).
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
    std::vector<int8_t> expected(positions.size(), -1);
    std::array<size_t, 2> counted = {};
    std::vector<size_t> under_plate;
    double place_error = 0.0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const std::array<double, 2> ndc = {((x + 0.5) / WIDTH * 2.0) - 1.0, 1.0 - ((y + 0.5) / HEIGHT * 2.0)};
        Point ray = {};
        for (size_t axis = 0; axis < 3; ++axis) {
          ray[axis] = forward[axis] + (right[axis] * (ndc[0] - jitter[0]) / scales[0]) + (up[axis] * (ndc[1] - jitter[1]) / scales[1]);
        }
        const auto at = [&](double height) { return (height - EYE[2]) / ray[2]; };  // the view depth (the ray's step along forward is 1)
        double depth = 0.0;
        bool plate = false;
        if (ray[2] < 0.0) {
          depth = at(0.0);
        } else if (ray[2] > 0.0) {
          const double step = at(PLATE[2]);
          plate = std::abs(EYE[0] + (ray[0] * step) - PLATE[0]) < PLATE_HALF && std::abs(EYE[1] + (ray[1] * step) - PLATE[1]) < PLATE_HALF;
          depth = plate ? step : 0.0;
        }
        if (depth <= 0.0 || depth > 150.0) continue;
        const std::array<double, 4> clip = {ndc[0], ndc[1], NEAR_PLANE / (depth * 100.0), 1.0};
        std::array<double, 4> world = {};
        for (size_t row = 0; row < 4; ++row) {
          for (size_t column = 0; column < 4; ++column) world[row] += camera.inverse_view_projection[(row * 4) + column] * clip[column];
        }
        const Point place = {world[0] / world[3], world[1] / world[3], world[2] / world[3]};
        const Point offset = {place[0] - EYE[0], place[1] - EYE[1], place[2] - EYE[2]};
        const size_t index = (size_t{y} * WIDTH) + x;
        positions[index] = {static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]),
                            static_cast<float>(std::sqrt(Dot(offset, offset)))};
        for (size_t axis = 0; axis < 3; ++axis) place_error = std::max(place_error, std::abs(offset[axis] - (ray[axis] * depth)) / depth);
        if (plate) continue;
        if (std::hypot(place[0] - PLATE[0], place[1] - PLATE[1]) < UNDER_PLATE) under_plate.push_back(index);
        const double rise = PLATE[2] / toward_sun[2];
        const double inside = PLATE_HALF - std::max(std::abs(place[0] + (toward_sun[0] * rise) - PLATE[0]), std::abs(place[1] + (toward_sun[1] * rise) - PLATE[1]));
        if (std::abs(inside) < EDGE) continue;
        expected[index] = inside > 0.0 ? 0 : 1;
        ++counted[inside > 0.0 ? 0 : 1];
      }
    }
    std::cout << "The scene: " << counted[1] << " lit and " << counted[0] << " shadowed ground pixels; the places from the camera's inverse "
              << place_error << " of their depth off at most\n";
    expect(place_error < 1e-4 && counted[0] > 20000 && counted[1] > 1000000 && under_plate.size() > 1000, "the scene is as meant");
    // The ambient there: the mean over cosine-weighted rays of min(t, f) / f (a miss 1), f NVIDIA's range at the pixel.
    double open_wanted = 0.0;
    constexpr size_t PLACES = 200;
    constexpr int RAYS = 128;
    for (size_t sample = 0; sample < PLACES; ++sample) {
      const auto& place = positions[under_plate[sample * under_plate.size() / PLACES]];
      const double depth = Dot({place[0] - EYE[0], place[1] - EYE[1], place[2] - EYE[2]}, forward);
      const double range = 3.0 + (0.1 * depth);
      for (int i = 0; i < RAYS; ++i) {
        for (int j = 0; j < RAYS; ++j) {
          const double radius = std::sqrt((i + 0.5) / RAYS);
          const double turn = 6.283185307 * (j + 0.5) / RAYS;
          const double rise = std::sqrt(1.0 - (radius * radius));
          const double t = PLATE[2] / rise;
          const bool met = std::abs(place[0] + (radius * std::cos(turn) * t) - PLATE[0]) < PLATE_HALF
                           && std::abs(place[1] + (radius * std::sin(turn) * t) - PLATE[1]) < PLATE_HALF;
          open_wanted += (met ? std::min(t, range) / range : 1.0) / (static_cast<double>(PLACES) * RAYS * RAYS);
        }
      }
    }

    bridge::first_answer_ms = 180000;  // a cold driver cache: the helper compiles its pipelines first
    const ULONGLONG started = GetTickCount64();
    while (!bridge::Prepare(device.Get(), WIDTH, HEIGHT, true, true)) {
      if (GetTickCount64() - started > 120000) throw std::runtime_error("the helper did not start: " + bridge::bridge.status);
      Sleep(20);
    }
    auto& shared_set = bridge::bridge;
    while (std::atomic_ref(shared_set.shared->ready).load(std::memory_order_acquire) < bridge::READY_WARMING) {
      if (GetTickCount64() - started > 120000) throw std::runtime_error("the helper's device did not start");
      Sleep(20);
    }
    context->UpdateSubresource(shared_set.rt_positions.texture.Get(), 0, nullptr, positions.data(), WIDTH * 16, 0);
    const std::array<std::array<float, 4>, 2> sun = {{{static_cast<float>(toward_sun[0]), static_cast<float>(toward_sun[1]), static_cast<float>(toward_sun[2]), 1.f},
                                                      {camera.position[0], camera.position[1], camera.position[2], 1.f}}};
    const D3D11_BOX sun_texels = {.left = 0, .top = 0, .front = 0, .right = 2, .bottom = 1, .back = 1};
    context->UpdateSubresource(shared_set.rt_sun.texture.Get(), 0, &sun_texels, sun.data(), sizeof(sun), 0);
    std::vector<std::array<float, 4>> vertices;
    const auto quad = [&vertices](const Point& centre, double half) {
      constexpr std::array<std::array<double, 2>, 6> CORNERS = {{{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}}};
      for (const auto& corner : CORNERS) {
        vertices.push_back({static_cast<float>(centre[0] + (corner[0] * half)), static_cast<float>(centre[1] + (corner[1] * half)), static_cast<float>(centre[2]), 0.f});
      }
    };
    quad({EYE[0], EYE[1], 0.0}, 300.0);
    quad(PLATE, PLATE_HALF);
    const D3D11_BOX vertex_texels = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(vertices.size()), .bottom = 1, .back = 1};
    context->UpdateSubresource(shared_set.rt_vertices.texture.Get(), 0, &vertex_texels, vertices.data(), static_cast<UINT>(vertices.size() * 16), 0);
    const std::array<bridge::RtCapture, 1> captures = {{{.key = 1, .first_vertex = 0, .vertex_count = static_cast<uint32_t>(vertices.size()), .flags = bridge::RT_DYNAMIC}}};

    auto planted = camera.view_projection;
    for (float& value : planted) value *= 100.f;
    uint32_t frame = 100;
    struct Arm {
      std::string name;
      bool metres;
      float metres_per_unit;
    };
    for (const Arm& arm : {Arm{"runs: ", true, 1.f}, Arm{"control, metres_per_unit 0.01: ", true, 0.01f}, Arm{"control, w in centimetres: ", false, 1.f}}) {
      const std::string& name = arm.name;
      const bool metres = arm.metres;
      const auto& matrix = metres ? camera.view_projection : planted;
      shared_set.metres_per_unit = arm.metres_per_unit;
      for (uint32_t step = 0; step < FRAMES; ++step, ++frame) {
        const bool traced = bridge::TraceScene(context.Get(), {.flags = bridge::RT_SUN_SHADOWS | bridge::RT_AMBIENT_OCCLUSION | bridge::RT_NRD | bridge::RT_DETAILS,
                                                              .ambient_rays = 1,
                                                              .sun_softness = 0.25f,
                                                              .frame = frame,
                                                              .width = WIDTH,
                                                              .height = HEIGHT,
                                                              .captures = captures,
                                                              .view_projection = matrix,
                                                              .scene_flags = bridge::RT_SCENE_AO_HIT_DISTANCE | bridge::RT_SCENE_AO_NRD_RANGE});
        if (!traced) throw std::runtime_error("frame " + std::to_string(frame) + " was not traced: " + bridge::TraceStatus());
        if (!bridge::TraceBounce(context.Get(), {.frame = frame,
                                                 .width = WIDTH,
                                                 .height = HEIGHT,
                                                 .bounce_width = WIDTH / BOUNCE_SCALE,
                                                 .bounce_height = HEIGHT / BOUNCE_SCALE,
                                                 .scale = BOUNCE_SCALE,
                                                 .rays = 1,
                                                 .view_projection = matrix,
                                                 .path_flags = bridge::RT_PATH_NRD})) {
          throw std::runtime_error("frame " + std::to_string(frame) + "'s bounce was not traced: " + bridge::TraceStatus());
        }
        context->Flush();
      }
      // An R8 texture read back (the helper is past the last request then).
      const auto read = [&](ID3D11Texture2D* texture) {
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
        context->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::vector<uint8_t> bytes(size_t{WIDTH} * HEIGHT);
        for (UINT y = 0; y < HEIGHT; ++y) {
          std::memcpy(&bytes[size_t{y} * WIDTH], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH);
        }
        context->Unmap(staging.Get(), 0);
        return bytes;
      };
      const auto visibility = read(shared_set.rt_visibility.texture.Get());
      const auto ambient = read(shared_set.rt_ambient.texture.Get());
      std::array<size_t, 2> right_pixels = {};
      for (size_t index = 0; index < expected.size(); ++index) {
        if (expected[index] >= 0 && ((visibility[index] > 127) == (expected[index] == 1))) ++right_pixels[expected[index]];
      }
      double open = 0.0;
      for (const size_t index : under_plate) open += ambient[index] / 255.0 / static_cast<double>(under_plate.size());
      Sleep(200);
      const std::string status = bridge::TraceStatus();
      const uint32_t off = shared_set.shared->rt_nrd_off;
      const double lit_share = static_cast<double>(right_pixels[1]) / static_cast<double>(counted[1]);
      const double shadow_share = static_cast<double>(right_pixels[0]) / static_cast<double>(counted[0]);
      std::cout << name << status << "\n  rt_nrd_off " << off << "; right pixels: lit " << lit_share << ", shadowed " << shadow_share << "; the ambient under the plate "
                << open << " (wanted " << open_wanted << ")\n";
      const bool in_range = std::abs(open - open_wanted) <= 0.03;
      expect(in_range == (metres && arm.metres_per_unit == 1.f), name + (in_range ? "the ambient has NVIDIA's range" : "the ambient's range is not NVIDIA's"));
      const bool named = status.find(", NRD SIGMA") != std::string::npos;
      constexpr uint32_t ASKED = bridge::RT_NRD_OFF_AMBIENT | bridge::RT_NRD_OFF_BOUNCE;
      if (metres) {
        expect(named, name + "the status line names \", NRD SIGMA\"");
        expect((off & ASKED) == 0, name + "NRD took the ambient and the bounce");
        expect(lit_share >= 0.99 && shadow_share >= 0.99, "shadow: the plate's, right in 99 % of the pixels");
      } else {
        expect(!named, name + "the status line does not name it");
        expect((off & ASKED) == ASKED, name + "NRD refused the ambient and the bounce");
      }
    }
    bridge::Shutdown();
  } catch (const std::exception& error) {
    std::cout << "FAIL nrd_runs: " << error.what() << "\n";
    ++failures;
  }
  std::cout << (failures == 0 ? "nrd_runs: all passed\n" : "nrd_runs: FAILED\n");
  return failures == 0 ? 0 : 1;
}
