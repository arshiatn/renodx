/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Softer Away from the Caster in Fernando 2005's whole form (twattila/sss_soft_pcss.cs_5_0.hlsl: sss_soft.hlsli under
// SSS_SOFT_PCSS) on WARP at 3840 x 2160, with the build's bytes (run.ps1's fxc csos), against the paper's three steps written
// here on the CPU (in the light's space on the receiver's plane, as the shader) and against a supersampled truth: 256 rays
// over the sun's disk a pixel. The camera (b0, Attila's camera_VS_PS) and the sun (b1, lighting_VS_PS) as the game's.
// tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <sss_soft.hlsli> <out folder>
// The scenes, ray-traced on the CPU: a ground plane, a camera 2 m above it looking 25 degrees down (60 degrees high), boxes;
// the pass's inputs as an ideal march gives them (sss_bend.cs_5_0.hlsl:163-175): the occlusion 0 / 1 (the ray to the sun's
// centre blocked), the penumbra radius = the first blocker's distance x tan(half the disk) x 0.5 H P11 / z, the cap 32 px.
// P a plank 1 m above the ground (one gap), L a 2.5 m pole (contact hardening), B a box, a pole and a step (surfaces apart),
// E a wall cut by the screen's left edge. Each at a 2.0 and a 0.5 degree sun, Softness 0 and 2 px.
// Bars (written before any data: S\coord_1218\next_wave_1220\L8\bars.md):
// B1 the disks: 36 and 64 points in the unit disk, the first (0, 0), min distance >= 0.25 and >= 0.18.
// B2 the GPU's output = the CPU's three steps within 1 code on >= 99.9 % of the pixels and <= 16 codes everywhere;
//    B2c CONTROL (must fail B2): sss_soft.cs_5_0.hlsl (the form before) against the same steps.
// B3 Softness 0, no same-surface tap with a caster: the march's own code, bit for bit.
// B4 2.0 degrees, Softness 0: penumbra pixels (0.05 < v < 0.95) of the pass / of the truth in [0.6, 1.6] each scene.
// B5 Softness 0: the mean |v - truth| over the pixels where the truth, the pass or the form before is in (0.02, 0.98):
//    below the march's own (hard) and at most 1.10 x the form before's, each scene and disk.
// B6 the same bytes from two dispatches.
// B8 scene L, 2.0 degrees, Softness 0: more penumbra pixels in the shadow's far half (from the pole's foot) than in its near
//    half, in the pass and in the truth.
// (B7, the other add-ons' bytes, is run.ps1's byte gate.)
// --time (run.ps1 -Step time, the quiet window's job): both passes' GPU time on the hardware GPU at 4K, reported, no bar;
// --time-dry: its dry run on WARP.
#include <windows.h>
#include <d3d11.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <regex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

#pragma comment(lib, "d3d11.lib")

namespace {

using Microsoft::WRL::ComPtr;
using Vector = std::array<float, 3>;
using Point = std::array<float, 2>;

constexpr int WIDTH = 3840;
constexpr int HEIGHT = 2160;
constexpr float NEAR_PLANE = 0.1f;
constexpr float FAR_PLANE = 1000.f;
// The depth at infinity (X30's A): depth = A - NEAR x FAR / ((FAR - NEAR) z).
constexpr float DEPTH_AT_INFINITY = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float PI = 3.14159265f;
// screen_space_shadows.hpp's SOFT_RADIUS_2160 at 2160 render lines.
constexpr float SOFT_RADIUS = 32.f;
constexpr int TRUTH_SIDE = 16;  // 16 x 16 rays over the sun's disk
constexpr float INF = std::numeric_limits<float>::infinity();

int failures = 0;

void Check(bool passed, const char* bar, const std::string& detail) {
  std::printf("  %s %s: %s\n", passed ? "PASS" : "FAIL", bar, detail.c_str());
  if (!passed) ++failures;
}

Vector Add(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vector Scale(const Vector& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector Normalize(const Vector& a) { return Scale(a, 1.f / std::sqrt(Dot(a, a))); }
Vector Cross(const Vector& a, const Vector& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

struct Box {
  Vector low;
  Vector high;
};

struct Scene {
  const char* name;
  std::vector<Box> boxes;
};

// The camera: 2 m above the ground, 25 degrees down; view space x right, y up, z forward (the depth).
const Vector EYE = {0.f, 2.f, 0.f};
const Vector FORWARD = {0.f, -std::sin(25.f * PI / 180.f), std::cos(25.f * PI / 180.f)};
const Vector UP = {0.f, std::cos(25.f * PI / 180.f), std::sin(25.f * PI / 180.f)};
const Vector RIGHT = {1.f, 0.f, 0.f};
const float P11 = 1.f / std::tan(30.f * PI / 180.f);
const float P00 = P11 * float(HEIGHT) / float(WIDTH);
// Toward the sun: 40 degrees up, the shadows to the right and a little away.
const Vector SUN = Normalize({-0.766f, 0.643f, -0.15f});
// The pole of scene L: its foot's centre and its height (B8).
constexpr float POLE_X = 0.f;
constexpr float POLE_Z = 7.f;
constexpr float POLE_HEIGHT = 2.5f;

// The entry distance of a ray (origin, 1 / direction) into a box past `t_min`; INF when it misses.
float HitBox(const Box& box, const Vector& origin, const Vector& inverse, float t_min, int* face) {
  float t_near = -INF;
  float t_far = INF;
  int near_axis = 0;
  for (int axis = 0; axis < 3; ++axis) {
    const float t0 = (box.low[axis] - origin[axis]) * inverse[axis];
    const float t1 = (box.high[axis] - origin[axis]) * inverse[axis];
    const float entry = std::min(t0, t1);
    if (entry > t_near) {
      t_near = entry;
      near_axis = (t0 < t1) ? -(axis + 1) : (axis + 1);  // the side entered: low (-) or high (+)
    }
    t_far = std::min(t_far, std::max(t0, t1));
  }
  if (t_near > t_far || t_far <= t_min) return INF;
  if (face != nullptr) *face = near_axis;
  return std::max(t_near, t_min);
}

float FirstBlocker(const Scene& scene, const Vector& origin, const Vector& direction) {
  const Vector inverse = {1.f / direction[0], 1.f / direction[1], 1.f / direction[2]};
  float nearest = INF;
  for (const Box& box : scene.boxes) nearest = std::min(nearest, HitBox(box, origin, inverse, 0.f, nullptr));
  return nearest;
}

// What the CPU traces for a frame: the pass's inputs (depth, occlusion, penumbra as the half the GPU reads), the truth
// (the share of the sun's disk blocked), which pixels hold a surface, their world position.
struct Frame {
  std::vector<float> depth;
  std::vector<uint8_t> occlusion;
  std::vector<uint16_t> penumbra;
  std::vector<float> truth;
  std::vector<uint8_t> surface;
  std::vector<Point> ground;  // world x, z
};

// Shirley-Chiu's concentric map of the unit square to the unit disk.
Point Concentric(float u, float v) {
  const float a = 2.f * u - 1.f;
  const float b = 2.f * v - 1.f;
  if (a == 0.f && b == 0.f) return {0.f, 0.f};
  if (std::fabs(a) > std::fabs(b)) {
    const float angle = (PI / 4.f) * (b / a);
    return {a * std::cos(angle), a * std::sin(angle)};
  }
  const float angle = (PI / 2.f) - (PI / 4.f) * (a / b);
  return {b * std::cos(angle), b * std::sin(angle)};
}

template <typename Work>
void ParallelRows(const Work& work) {
  const unsigned count = std::max(1u, std::min(16u, std::thread::hardware_concurrency() / 2));
  std::atomic<int> next = 0;
  std::vector<std::thread> threads;
  for (unsigned thread = 0; thread < count; ++thread) {
    threads.emplace_back([&] {
      for (int row = next++; row < HEIGHT; row = next++) work(row);
    });
  }
  for (std::thread& thread : threads) thread.join();
}

// `truth`: the supersampled truth too (the timing needs only the pass's inputs).
Frame Trace(const Scene& scene, float disk_degrees, bool truth) {
  const size_t pixels = size_t(WIDTH) * HEIGHT;
  Frame frame = {.depth = std::vector<float>(pixels, 1.f), .occlusion = std::vector<uint8_t>(pixels, 0),
                 .penumbra = std::vector<uint16_t>(pixels, 0), .truth = std::vector<float>(pixels, 0.f),
                 .surface = std::vector<uint8_t>(pixels, 0), .ground = std::vector<Point>(pixels, Point{0.f, 0.f})};
  const float tan_half = std::tan(0.5f * disk_degrees * PI / 180.f);
  const Vector across = Normalize(Cross(SUN, {0.f, 0.f, 1.f}));
  const Vector along = Cross(SUN, across);
  std::vector<Vector> rays;
  for (int j = 0; j < TRUTH_SIDE; ++j) {
    for (int i = 0; i < TRUTH_SIDE; ++i) {
      const Point disk = Concentric((i + 0.5f) / TRUTH_SIDE, (j + 0.5f) / TRUTH_SIDE);
      rays.push_back(Normalize(Add(SUN, Add(Scale(across, tan_half * disk[0]), Scale(along, tan_half * disk[1])))));
    }
  }
  ParallelRows([&](int y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t index = size_t(y) * WIDTH + x;
      const float ndc_x = (x + 0.5f) / WIDTH * 2.f - 1.f;
      const float ndc_y = 1.f - (y + 0.5f) / HEIGHT * 2.f;
      // Its view depth is the ray's parameter (FORWARD's part 1).
      const Vector direction = Add(Add(Scale(RIGHT, ndc_x / P00), Scale(UP, ndc_y / P11)), FORWARD);
      const Vector inverse = {1.f / direction[0], 1.f / direction[1], 1.f / direction[2]};
      float view_z = (direction[1] < 0.f) ? (-EYE[1] / direction[1]) : INF;
      Vector normal = {0.f, 1.f, 0.f};
      for (const Box& box : scene.boxes) {
        int face = 0;
        const float t = HitBox(box, EYE, inverse, 0.f, &face);
        if (t < view_z) {
          view_z = t;
          normal = {0.f, 0.f, 0.f};
          normal[std::abs(face) - 1] = (face > 0) ? 1.f : -1.f;
        }
      }
      if (view_z == INF || view_z > 0.9f * FAR_PLANE) continue;
      const Vector position = Add(EYE, Scale(direction, view_z));
      const Vector origin = Add(position, Scale(normal, 1e-3f));
      frame.depth[index] = DEPTH_AT_INFINITY - NEAR_PLANE * FAR_PLANE / ((FAR_PLANE - NEAR_PLANE) * view_z);
      frame.surface[index] = 1;
      frame.ground[index] = {position[0], position[2]};
      const float blocker = FirstBlocker(scene, origin, SUN);
      if (blocker != INF) {
        frame.occlusion[index] = 255;
        const float radius = blocker * tan_half * 0.5f * HEIGHT * P11 / view_z;
        frame.penumbra[index] = DirectX::PackedVector::XMConvertFloatToHalf(std::min(radius, SOFT_RADIUS));
      }
      if (truth) {
        int blocked = 0;
        for (const Vector& ray : rays) blocked += (FirstBlocker(scene, origin, ray) != INF) ? 1 : 0;
        frame.truth[index] = float(blocked) / float(rays.size());
      }
    }
  });
  return frame;
}

// The disks of sss_soft.hlsli's PCSS form, read from the file.
std::vector<Point> ReadDisk(const std::string& text, const char* name) {
  const size_t start = text.find(std::string(name) + "[");
  const size_t end = text.find("};", start);
  std::vector<Point> points;
  if (start == std::string::npos || end == std::string::npos) return points;
  const std::string body = text.substr(start, end - start);
  const std::regex pair(R"(float2\(([-0-9.]+)f, ([-0-9.]+)f\))");
  for (auto match = std::sregex_iterator(body.begin(), body.end(), pair); match != std::sregex_iterator(); ++match) {
    points.push_back({std::stof((*match)[1].str()), std::stof((*match)[2].str())});
  }
  return points;
}

float SurfaceDistance(float depth) { return 1.f / std::max(std::fabs(DEPTH_AT_INFINITY - std::fabs(depth)), 9.999091e-8f); }

uint8_t Unorm8(float value) { return uint8_t(std::nearbyint(std::clamp(value, 0.f, 1.f) * 255.f)); }

// HLSL's mul(row vector, matrix); a matrix [row][column].
using Matrix = std::array<std::array<float, 4>, 4>;

std::array<float, 4> Mul(const std::array<float, 4>& vector, const Matrix& matrix) {
  std::array<float, 4> out = {};
  for (int column = 0; column < 4; ++column) {
    out[column] = vector[0] * matrix[0][column] + vector[1] * matrix[1][column] + vector[2] * matrix[2][column] + vector[3] * matrix[3][column];
  }
  return out;
}

// The camera in Attila's camera_VS_PS (projection c5, view_projection c9, inv_projection c17): left-handed, the depth
// A + DEPTH_SLOPE / z = A - NEAR x FAR / ((FAR - NEAR) z) as Trace writes it.
constexpr float DEPTH_SLOPE = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
const Matrix PROJECTION = {{{P00, 0.f, 0.f, 0.f}, {0.f, P11, 0.f, 0.f}, {0.f, 0.f, DEPTH_AT_INFINITY, 1.f}, {0.f, 0.f, DEPTH_SLOPE, 0.f}}};
const Matrix INVERSE_PROJECTION = {
    {{1.f / P00, 0.f, 0.f, 0.f}, {0.f, 1.f / P11, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f / DEPTH_SLOPE}, {0.f, 0.f, 1.f, -DEPTH_AT_INFINITY / DEPTH_SLOPE}}};
const Matrix VIEW_PROJECTION = [] {
  const Matrix view = {{{RIGHT[0], UP[0], FORWARD[0], 0.f},
                        {RIGHT[1], UP[1], FORWARD[1], 0.f},
                        {RIGHT[2], UP[2], FORWARD[2], 0.f},
                        {-Dot(EYE, RIGHT), -Dot(EYE, UP), -Dot(EYE, FORWARD), 1.f}}};
  Matrix product = {};
  for (int row = 0; row < 4; ++row) product[row] = Mul(view[row], PROJECTION);
  return product;
}();

Vector Sub(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

// sss_view.hlsli's ViewPosition and ViewNormal, sss_soft.hlsli's SssSoftScreen.
Vector ViewPosition(const Frame& frame, int x, int y) {
  const float u = (float(x) + 0.5f) / float(WIDTH);
  const float v = (float(y) + 0.5f) / float(HEIGHT);
  const std::array<float, 4> view = Mul({u * 2.f - 1.f, v * -2.f + 1.f, std::fabs(frame.depth[size_t(y) * WIDTH + x]), 1.f}, INVERSE_PROJECTION);
  return {view[0] / view[3], view[1] / view[3], view[2] / view[3]};
}

Vector ViewNormal(const Frame& frame, int x, int y, const Vector& position) {
  const Vector left = ViewPosition(frame, std::max(x - 1, 0), y);
  const Vector right = ViewPosition(frame, std::min(x + 1, WIDTH - 1), y);
  const Vector up = ViewPosition(frame, x, std::max(y - 1, 0));
  const Vector down = ViewPosition(frame, x, std::min(y + 1, HEIGHT - 1));
  const Vector across = (x == WIDTH - 1 || (x > 0 && std::fabs(position[2] - left[2]) < std::fabs(right[2] - position[2]))) ? Sub(position, left) : Sub(right, position);
  const Vector along = (y == HEIGHT - 1 || (y > 0 && std::fabs(position[2] - up[2]) < std::fabs(down[2] - position[2]))) ? Sub(position, up) : Sub(down, position);
  const Vector normal = Cross(across, along);
  const float length_squared = Dot(normal, normal);
  if (!(length_squared > 0.f)) return {0.f, 0.f, 0.f};
  return Scale(normal, (1.f / std::sqrt(length_squared)) * ((Dot(normal, position) > 0.f) ? -1.f : 1.f));
}

Point Screen(const Vector& position) {
  const std::array<float, 4> clip = Mul({position[0], position[1], position[2], 1.f}, PROJECTION);
  return {clip[0] / clip[3] * 0.5f * float(WIDTH), clip[1] / clip[3] * -0.5f * float(HEIGHT)};
}

// Fernando 2005 section 3 as the paper's shader and NVIDIA's whitepaper write it, in the light's space on the receiver's
// plane (sss_soft.hlsli's steps, in its order): step 1 the blockers (disk points across the light, moved along it onto the
// receiver's plane; a tap on that plane with a caster) within the search disk and their average (the receiver's depth less
// the blocker's), step 2 the penumbra it gives at the receiver (at least Softness), step 3 the PCF over the filter disk
// the same way, taps weighed the same; no blocker: no filter. `no_blocker` marks the pixels with none.
std::vector<uint8_t> Model(const Frame& frame, const std::vector<Point>& search, const std::vector<Point>& filter,
                           float softness, float disk_degrees, std::vector<uint8_t>* no_blocker) {
  std::vector<uint8_t> out(frame.depth.size());
  no_blocker->assign(frame.depth.size(), 0);
  const float tangent = std::tan(0.5f * disk_degrees * PI / 180.f);
  const std::array<float, 4> light_clip = Mul({SUN[0], SUN[1], SUN[2], 0.f}, VIEW_PROJECTION);
  const std::array<float, 4> light_view = Mul(light_clip, INVERSE_PROJECTION);
  const Vector light = Normalize({light_view[0], light_view[1], light_view[2]});
  const Vector across = Normalize(Cross(light, (std::fabs(light[1]) < 0.9f) ? Vector{0.f, 1.f, 0.f} : Vector{1.f, 0.f, 0.f}));
  const Vector along = Cross(light, across);
  ParallelRows([&](int y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t index = size_t(y) * WIDTH + x;
      const Vector position = ViewPosition(frame, x, y);
      const float distance = SurfaceDistance(frame.depth[index]);
      const Vector normal = ViewNormal(frame, x, y, position);
      const float facing = Dot(normal, light);
      const float unit = std::fabs(position[2]) / (0.5f * float(HEIGHT) * P11);
      const Point screen = Screen(position);
      // A disk point of `radius` view units: its pixel's index, the plane's distance there and how much farther from the
      // light the plane lies there.
      const auto plane_tap = [&](const Point& disk, float radius, float* plane_distance, float* farther) {
        const Vector offset = Scale(Add(Scale(across, disk[0]), Scale(along, disk[1])), radius);
        *farther = Dot(normal, offset) / facing;
        const Vector on_plane = Sub(Add(position, offset), Scale(light, *farther));
        *plane_distance = distance * std::fabs(on_plane[2]) / std::fabs(position[2]);
        const Point at = Screen(on_plane);
        const int tap_x = std::clamp(x + int(std::nearbyint(at[0] - screen[0])), 0, WIDTH - 1);
        const int tap_y = std::clamp(y + int(std::nearbyint(at[1] - screen[1])), 0, HEIGHT - 1);
        return size_t(tap_y) * WIDTH + tap_x;
      };
      float sum = 0.f;
      float blockers = 0.f;
      if (facing > 1e-3f) {
        for (const Point& disk : search) {
          float plane_distance = 0.f;
          float farther = 0.f;
          const size_t tap = plane_tap(disk, SOFT_RADIUS * unit, &plane_distance, &farther);
          const float tap_radius = DirectX::PackedVector::XMConvertHalfToFloat(frame.penumbra[tap]);
          const float tap_distance = SurfaceDistance(frame.depth[tap]);
          if (tap_radius > 0.f && std::fabs(tap_distance - plane_distance) <= 0.02f * plane_distance) {
            sum += tap_radius * unit * tap_distance / distance - farther * tangent;
            blockers += 1.f;
          }
        }
      }
      (*no_blocker)[index] = (blockers == 0.f) ? 1 : 0;
      const float radius = std::max((blockers > 0.f) ? std::max(sum / blockers, 0.f) / unit : 0.f, softness);
      if (!(radius > 0.f && facing > 1e-3f)) {
        out[index] = frame.occlusion[index];
        continue;
      }
      float occlusion = 0.f;
      float taps = 0.f;
      for (const Point& disk : filter) {
        float plane_distance = 0.f;
        float farther = 0.f;
        const size_t tap = plane_tap(disk, radius * unit, &plane_distance, &farther);
        if (std::fabs(SurfaceDistance(frame.depth[tap]) - plane_distance) <= 0.02f * plane_distance) {
          occlusion += frame.occlusion[tap] / 255.f;
          taps += 1.f;
        }
      }
      out[index] = Unorm8(occlusion / taps);
    }
  });
  return out;
}

struct Gpu {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
};

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return std::vector<char>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

ComPtr<ID3D11ShaderResourceView> Texture(const Gpu& gpu, DXGI_FORMAT format, const void* data, UINT pitch) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(gpu.device->CreateTexture2D(&desc, &initial, texture.GetAddressOf()))
      || FAILED(gpu.device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) {
    std::printf("  setup FAIL: a %d texture\n", int(format));
    ++failures;
  }
  return view;
}

ComPtr<ID3D11Buffer> Constants(const Gpu& gpu, const void* data, UINT size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(gpu.device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) {
    std::printf("  setup FAIL: a constant buffer\n");
    ++failures;
  }
  return buffer;
}

// A frame's inputs on the GPU with sss_soft.cs_5_0.hlsl's bindings (t0 depth, t1 occlusion, t2 penumbra, t3 sss_setup's
// parameters, u0 the output, b0 camera_VS_PS, b1 lighting_VS_PS, b2 sss_settings, b4 sss_extended) and the output's
// read-back copy.
struct Inputs {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> extended;
  ComPtr<ID3D11Texture2D> out;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11UnorderedAccessView> out_view;
};

Inputs Upload(const Gpu& gpu, const Frame& frame, float disk_degrees, float softness) {
  Inputs inputs;
  inputs.views[0] = Texture(gpu, DXGI_FORMAT_R32_FLOAT, frame.depth.data(), WIDTH * 4);
  inputs.views[1] = Texture(gpu, DXGI_FORMAT_R8_UNORM, frame.occlusion.data(), WIDTH);
  inputs.views[2] = Texture(gpu, DXGI_FORMAT_R16_FLOAT, frame.penumbra.data(), WIDTH * 2);
  const std::array<int32_t, 4> parameters = {0, 0, std::bit_cast<int32_t>(DEPTH_AT_INFINITY), 0};
  const D3D11_BUFFER_DESC parameters_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                             .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  const D3D11_SUBRESOURCE_DATA parameters_data = {.pSysMem = parameters.data()};
  ComPtr<ID3D11Buffer> parameters_buffer;
  // camera_VS_PS (HLSL's column-major matrices: register c + k holds column k): projection c5, view_projection c9,
  // inv_projection c17.
  std::array<float, 21 * 4> camera = {};
  for (const auto& [first, matrix] : {std::pair{5, &PROJECTION}, std::pair{9, &VIEW_PROJECTION}, std::pair{17, &INVERSE_PROJECTION}}) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) camera[size_t(first + column) * 4 + row] = (*matrix)[row][column];
    }
  }
  // lighting_VS_PS: the sun's travel direction at its float 1 (Attila's c0.y; sss_settings' sun_direction 1).
  std::array<float, 16> lighting = {};
  lighting[1] = -SUN[0];
  lighting[2] = -SUN[1];
  lighting[3] = -SUN[2];
  inputs.camera = Constants(gpu, camera.data(), sizeof(camera));
  inputs.lighting = Constants(gpu, lighting.data(), sizeof(lighting));
  // sss.hlsli's sss_settings (screen_space_shadows.hpp ShaderSettings): the size, Softness (13), the sun's float in
  // lighting_VS_PS (16), the render size (17, 18).
  std::array<float, 24> settings = {};
  settings[0] = float(WIDTH);
  settings[1] = float(HEIGHT);
  settings[2] = 1.f / WIDTH;
  settings[3] = 1.f / HEIGHT;
  settings[13] = softness;
  settings[16] = 1.f;
  settings[17] = float(WIDTH);
  settings[18] = float(HEIGHT);
  // sss_extended (ExtendedSettings): the sun's tangent (1), the albedo power (4), the penumbra's most (5).
  std::array<float, 12> extended = {};
  extended[1] = std::tan(0.5f * disk_degrees * PI / 180.f);
  extended[4] = 1.f;
  extended[5] = SOFT_RADIUS;
  inputs.settings = Constants(gpu, settings.data(), sizeof(settings));
  inputs.extended = Constants(gpu, extended.data(), sizeof(extended));
  const D3D11_TEXTURE2D_DESC out_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  D3D11_TEXTURE2D_DESC staging_desc = out_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(gpu.device->CreateBuffer(&parameters_desc, &parameters_data, parameters_buffer.GetAddressOf()))
      || FAILED(gpu.device->CreateShaderResourceView(parameters_buffer.Get(), nullptr, inputs.views[3].GetAddressOf()))
      || FAILED(gpu.device->CreateTexture2D(&out_desc, nullptr, inputs.out.GetAddressOf()))
      || FAILED(gpu.device->CreateTexture2D(&staging_desc, nullptr, inputs.staging.GetAddressOf()))
      || FAILED(gpu.device->CreateUnorderedAccessView(inputs.out.Get(), nullptr, inputs.out_view.GetAddressOf()))) {
    std::printf("  setup FAIL: the parameters or the output\n");
    ++failures;
  }
  return inputs;
}

void Dispatch(const Gpu& gpu, ID3D11ComputeShader* shader, const Inputs& inputs) {
  ID3D11ShaderResourceView* views[] = {inputs.views[0].Get(), inputs.views[1].Get(), inputs.views[2].Get(), inputs.views[3].Get()};
  ID3D11Buffer* constants[] = {inputs.camera.Get(), inputs.lighting.Get(), inputs.settings.Get(), nullptr, inputs.extended.Get()};
  gpu.context->CSSetShader(shader, nullptr, 0);
  gpu.context->CSSetShaderResources(0, 4, views);
  gpu.context->CSSetUnorderedAccessViews(0, 1, inputs.out_view.GetAddressOf(), nullptr);
  gpu.context->CSSetConstantBuffers(0, 5, constants);
  gpu.context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
}

std::vector<uint8_t> ReadBack(const Gpu& gpu, const Inputs& inputs) {
  gpu.context->CopyResource(inputs.staging.Get(), inputs.out.Get());
  std::vector<uint8_t> result(size_t(WIDTH) * HEIGHT);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(gpu.context->Map(inputs.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("  setup FAIL: the read back\n");
    ++failures;
    return result;
  }
  for (int y = 0; y < HEIGHT; ++y) {
    std::memcpy(result.data() + size_t(y) * WIDTH, static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, WIDTH);
  }
  gpu.context->Unmap(inputs.staging.Get(), 0);
  return result;
}

struct Agreement {
  double within_one = 0.0;  // share of the pixels within 1 code
  int largest = 0;
  size_t exact = 0;
};

Agreement Compare(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  Agreement agreement;
  size_t within = 0;
  for (size_t index = 0; index < a.size(); ++index) {
    const int difference = std::abs(int(a[index]) - int(b[index]));
    agreement.largest = std::max(agreement.largest, difference);
    within += (difference <= 1) ? 1 : 0;
    agreement.exact += (difference == 0) ? 1 : 0;
  }
  agreement.within_one = double(within) / double(a.size());
  return agreement;
}

bool InPenumbra(float value) { return value > 0.05f && value < 0.95f; }
bool Between(float value) { return value > 0.02f && value < 0.98f; }

// A grey crop (PGM) of a value image for the eye: 1280 x 720 around the screen's centre.
void WriteCrop(const std::filesystem::path& path, const std::vector<float>& values) {
  constexpr int CROP_W = 1280;
  constexpr int CROP_H = 720;
  std::ofstream file(path, std::ios::binary);
  file << "P5\n" << CROP_W << " " << CROP_H << "\n255\n";
  for (int y = (HEIGHT - CROP_H) / 2; y < (HEIGHT + CROP_H) / 2; ++y) {
    for (int x = (WIDTH - CROP_W) / 2; x < (WIDTH + CROP_W) / 2; ++x) {
      file.put(char(255 - Unorm8(values[size_t(y) * WIDTH + x])));
    }
  }
}

std::vector<float> Values(const std::vector<uint8_t>& codes) {
  std::vector<float> values(codes.size());
  std::transform(codes.begin(), codes.end(), values.begin(), [](uint8_t code) { return code / 255.f; });
  return values;
}

// --time: each scene at 2.0 degrees, Softness 0: the pass and the form before in turns (the order swapped every round),
// `warm` rounds unmeasured, then `rounds` measured, each dispatch between two timestamps in a disjoint query; the median ms
// of each, the ratio, and each form's two halves' medians (A / A). No bar: the cost is reported.
void Time(const Gpu& gpu, ID3D11ComputeShader* pcss, ID3D11ComputeShader* before, const std::vector<Scene>& scenes, int warm, int rounds) {
  const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
  ComPtr<ID3D11Query> disjoint;
  ComPtr<ID3D11Query> start;
  ComPtr<ID3D11Query> end;
  if (FAILED(gpu.device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf())) || FAILED(gpu.device->CreateQuery(&stamp_desc, start.GetAddressOf()))
      || FAILED(gpu.device->CreateQuery(&stamp_desc, end.GetAddressOf()))) {
    std::printf("setup FAIL: the timestamp queries\n");
    ++failures;
    return;
  }
  const auto measure = [&](ID3D11ComputeShader* shader, const Inputs& inputs) {
    gpu.context->Begin(disjoint.Get());
    gpu.context->End(start.Get());
    Dispatch(gpu, shader, inputs);
    gpu.context->End(end.Get());
    gpu.context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    uint64_t first = 0;
    uint64_t last = 0;
    while (gpu.context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK) std::this_thread::yield();
    while (gpu.context->GetData(start.Get(), &first, sizeof(first), 0) != S_OK) std::this_thread::yield();
    while (gpu.context->GetData(end.Get(), &last, sizeof(last), 0) != S_OK) std::this_thread::yield();
    return clock.Disjoint ? std::numeric_limits<double>::quiet_NaN() : double(last - first) * 1000.0 / double(clock.Frequency);
  };
  const auto median = [](std::vector<double> values) {
    std::erase_if(values, [](double value) { return std::isnan(value); });
    if (values.empty()) return std::numeric_limits<double>::quiet_NaN();
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values[values.size() / 2];
  };
  for (const Scene& scene : scenes) {
    const Frame frame = Trace(scene, 2.f, false);
    const Inputs inputs = Upload(gpu, frame, 2.f, 0.f);
    for (int round = 0; round < warm; ++round) {
      measure(pcss, inputs);
      measure(before, inputs);
    }
    std::vector<double> pcss_ms;
    std::vector<double> before_ms;
    for (int round = 0; round < rounds; ++round) {
      if (round % 2 == 0) {
        pcss_ms.push_back(measure(pcss, inputs));
        before_ms.push_back(measure(before, inputs));
      } else {
        before_ms.push_back(measure(before, inputs));
        pcss_ms.push_back(measure(pcss, inputs));
      }
    }
    const auto half = [&](const std::vector<double>& values, bool second) {
      const auto middle = values.begin() + values.size() / 2;
      return median(second ? std::vector<double>(middle, values.end()) : std::vector<double>(values.begin(), middle));
    };
    std::printf("TIME %s (2.0 degrees, Softness 0, 3840 x 2160): sss_soft_pcss %.4f ms (halves %.4f / %.4f), sss_soft %.4f ms (halves %.4f / %.4f), ratio %.3f\n",
                scene.name, median(pcss_ms), half(pcss_ms, false), half(pcss_ms, true), median(before_ms), half(before_ms, false),
                half(before_ms, true), median(pcss_ms) / median(before_ms));
  }
}

}  // namespace

// tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <sss_soft.hlsli> <out folder> [--time | --time-dry]
// --time: Time on the hardware GPU (run.ps1 -Step time, under an exclusive GPU lock ticket); --time-dry: its dry run on
// WARP (scene B, 1 + 2 rounds, no lock, the numbers meaningless).
int main(int argc, char** argv) {
  const std::string mode = (argc == 6) ? argv[5] : "";
  if ((argc != 5 && argc != 6) || (argc == 6 && mode != "--time" && mode != "--time-dry")) {
    std::printf("tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <sss_soft.hlsli> <out folder> [--time | --time-dry]\n");
    return 2;
  }
  const std::filesystem::path out_folder = argv[4];
  std::filesystem::create_directories(out_folder);

  std::printf("B1 the disks (sss_soft.hlsli)\n");
  std::ifstream header(argv[3]);
  const std::string text((std::istreambuf_iterator<char>(header)), std::istreambuf_iterator<char>());
  const std::vector<Point> search = ReadDisk(text, "SSS_SOFT_SEARCH_DISK");
  const std::vector<Point> filter = ReadDisk(text, "SSS_SOFT_FILTER_DISK");
  for (const auto& [points, count, least] : {std::tuple{&search, size_t(36), 0.25f}, std::tuple{&filter, size_t(64), 0.18f}}) {
    float nearest = INF;
    float farthest = 0.f;
    for (size_t i = 0; i < points->size(); ++i) {
      farthest = std::max(farthest, std::hypot((*points)[i][0], (*points)[i][1]));
      for (size_t j = i + 1; j < points->size(); ++j) {
        nearest = std::min(nearest, std::hypot((*points)[i][0] - (*points)[j][0], (*points)[i][1] - (*points)[j][1]));
      }
    }
    const bool origin_first = !points->empty() && (*points)[0][0] == 0.f && (*points)[0][1] == 0.f;
    char detail[160];
    std::snprintf(detail, sizeof(detail), "%zu points (%zu wanted), first (0, 0) %s, farthest %.4f, min distance %.4f (>= %.2f)",
                  points->size(), count, origin_first ? "yes" : "NO", farthest, nearest, least);
    Check(points->size() == count && origin_first && farthest <= 1.f && nearest >= least, "B1", detail);
  }
  if (search.size() != 36 || filter.size() != 64) return 1;

  // WARP but for --time (the hardware GPU).
  const auto adapter = tw_test::Adapter(mode != "--time");
  Gpu gpu;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                           gpu.device.GetAddressOf(), nullptr, gpu.context.GetAddressOf()))) {
    std::printf("setup FAIL: no device\n");
    return 1;
  }
  ComPtr<ID3D11ComputeShader> pcss;
  ComPtr<ID3D11ComputeShader> before;
  const std::vector<char> pcss_bytes = ReadFile(argv[1]);
  const std::vector<char> before_bytes = ReadFile(argv[2]);
  if (FAILED(gpu.device->CreateComputeShader(pcss_bytes.data(), pcss_bytes.size(), nullptr, pcss.GetAddressOf()))
      || FAILED(gpu.device->CreateComputeShader(before_bytes.data(), before_bytes.size(), nullptr, before.GetAddressOf()))) {
    std::printf("setup FAIL: the csos\n");
    return 1;
  }

  const std::vector<Scene> scenes = {
      {.name = "P plank", .boxes = {{{-1.f, 1.f, 6.f}, {0.f, 1.05f, 9.f}}}},
      {.name = "L pole", .boxes = {{{POLE_X - 0.1f, 0.f, POLE_Z - 0.1f}, {POLE_X + 0.1f, POLE_HEIGHT, POLE_Z + 0.1f}}}},
      {.name = "B box, pole, step",
       .boxes = {{{-1.5f, 0.f, 5.f}, {-0.5f, 0.6f, 6.f}}, {{-0.2f, 0.f, 8.4f}, {0.f, 3.f, 8.6f}}, {{0.3f, 0.f, 8.f}, {2.5f, 0.3f, 10.f}}}},
      {.name = "E wall at the left edge", .boxes = {{{-7.f, 0.f, 5.f}, {-4.6f, 1.8f, 5.4f}}}},
  };
  if (mode == "--time") {
    Time(gpu, pcss.Get(), before.Get(), scenes, 10, 30);
    return (failures == 0) ? 0 : 1;
  }
  if (mode == "--time-dry") {
    Time(gpu, pcss.Get(), before.Get(), {scenes[2]}, 1, 2);
    std::printf("TIME DRY RUN done (WARP: the numbers mean nothing)\n");
    return (failures == 0) ? 0 : 1;
  }
  bool control_failed_everywhere = true;
  for (const Scene& scene : scenes) {
    for (const float disk : {2.f, 0.5f}) {
      const auto traced_at = std::chrono::steady_clock::now();
      const Frame frame = Trace(scene, disk, true);
      const double trace_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - traced_at).count();
      const std::vector<float> hard = Values(frame.occlusion);
      for (const float softness : {0.f, 2.f}) {
        std::printf("%s, %.1f degrees, Softness %.0f (traced in %.1f s)\n", scene.name, disk, softness, trace_seconds);
        std::vector<uint8_t> no_blocker;
        const std::vector<uint8_t> model = Model(frame, search, filter, softness, disk, &no_blocker);
        const Inputs inputs = Upload(gpu, frame, disk, softness);
        const auto ran_at = std::chrono::steady_clock::now();
        Dispatch(gpu, pcss.Get(), inputs);
        const std::vector<uint8_t> ours = ReadBack(gpu, inputs);
        const double run_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - ran_at).count();
        Dispatch(gpu, before.Get(), inputs);
        const std::vector<uint8_t> old = ReadBack(gpu, inputs);

        const Agreement agreement = Compare(ours, model);
        char detail[200];
        std::snprintf(detail, sizeof(detail), "the pass against the CPU's steps: %.5f %% within 1 code, %.5f %% exact, largest %d codes (WARP %.1f s)",
                      100.0 * agreement.within_one, 100.0 * double(agreement.exact) / double(ours.size()), agreement.largest, run_seconds);
        Check(agreement.within_one >= 0.999 && agreement.largest <= 16, "B2", detail);
        const Agreement control = Compare(old, model);
        const bool control_fails = !(control.within_one >= 0.999 && control.largest <= 16);
        control_failed_everywhere = control_failed_everywhere && control_fails;
        std::snprintf(detail, sizeof(detail), "CONTROL the form before against them: %.5f %% within 1 code, largest %d codes (must fail B2)",
                      100.0 * control.within_one, control.largest);
        Check(control_fails, "B2c", detail);

        if (softness == 0.f) {
          size_t lone = 0;
          size_t changed = 0;
          for (size_t index = 0; index < ours.size(); ++index) {
            if (no_blocker[index] == 0) continue;
            ++lone;
            changed += (ours[index] != frame.occlusion[index]) ? 1 : 0;
          }
          std::snprintf(detail, sizeof(detail), "%zu pixels without a blocker, %zu not the march's own code", lone, changed);
          Check(changed == 0, "B3", detail);

          const std::vector<float> pass = Values(ours);
          const std::vector<float> before_values = Values(old);
          size_t pass_penumbra = 0;
          size_t truth_penumbra = 0;
          double pass_error = 0.0;
          double before_error = 0.0;
          double hard_error = 0.0;
          size_t counted = 0;
          for (size_t index = 0; index < pass.size(); ++index) {
            if (frame.surface[index] == 0) continue;
            pass_penumbra += InPenumbra(pass[index]) ? 1 : 0;
            truth_penumbra += InPenumbra(frame.truth[index]) ? 1 : 0;
            if (!Between(frame.truth[index]) && !Between(pass[index]) && !Between(before_values[index]) && !Between(hard[index])) continue;
            ++counted;
            pass_error += std::fabs(pass[index] - frame.truth[index]);
            before_error += std::fabs(before_values[index] - frame.truth[index]);
            hard_error += std::fabs(hard[index] - frame.truth[index]);
          }
          const double ratio = double(pass_penumbra) / double(std::max<size_t>(truth_penumbra, 1));
          if (disk == 2.f) {
            std::snprintf(detail, sizeof(detail), "penumbra pixels %zu, the truth's %zu: ratio %.3f (0.6-1.6)", pass_penumbra, truth_penumbra, ratio);
            Check(ratio >= 0.6 && ratio <= 1.6, "B4", detail);
          }
          const double mean = 1.0 / double(std::max<size_t>(counted, 1));
          std::snprintf(detail, sizeof(detail), "mean |v - truth| over %zu pixels: the pass %.4f, the form before %.4f, the march's own %.4f",
                        counted, pass_error * mean, before_error * mean, hard_error * mean);
          Check(pass_error < hard_error && pass_error <= 1.10 * before_error, "B5", detail);

          if (scene.name[0] == 'L' && disk == 2.f) {
            // Along the shadow from the pole's foot (the sun's direction on the ground) and across it.
            const float along_x = -SUN[0];
            const float along_z = -SUN[2];
            const float length = std::hypot(along_x, along_z);
            const float shadow = POLE_HEIGHT * length / SUN[1];
            std::array<size_t, 2> pass_halves = {};
            std::array<size_t, 2> truth_halves = {};
            for (size_t index = 0; index < pass.size(); ++index) {
              if (frame.surface[index] == 0) continue;
              const float dx = frame.ground[index][0] - POLE_X;
              const float dz = frame.ground[index][1] - POLE_Z;
              const float along = (dx * along_x + dz * along_z) / length;
              const float across = (-dx * along_z + dz * along_x) / length;
              if (along < 0.f || along > shadow + 0.5f || std::fabs(across) > 0.6f) continue;
              const size_t half = (along < 0.5f * shadow) ? 0 : 1;
              pass_halves[half] += InPenumbra(pass[index]) ? 1 : 0;
              truth_halves[half] += InPenumbra(frame.truth[index]) ? 1 : 0;
            }
            std::snprintf(detail, sizeof(detail), "penumbra pixels near / far half: the pass %zu / %zu, the truth %zu / %zu",
                          pass_halves[0], pass_halves[1], truth_halves[0], truth_halves[1]);
            Check(pass_halves[1] > pass_halves[0] && truth_halves[1] > truth_halves[0], "B8", detail);
          }
          if (disk == 2.f) {
            const std::string stem = std::string(1, scene.name[0]);
            WriteCrop(out_folder / (stem + "_pcss.pgm"), pass);
            WriteCrop(out_folder / (stem + "_before.pgm"), before_values);
            WriteCrop(out_folder / (stem + "_truth.pgm"), frame.truth);
            WriteCrop(out_folder / (stem + "_hard.pgm"), hard);
          }
        }
        if (scene.name[0] == 'L' && disk == 2.f && softness == 0.f) {
          Dispatch(gpu, pcss.Get(), inputs);
          const std::vector<uint8_t> again = ReadBack(gpu, inputs);
          Check(again == ours, "B6", "a second dispatch's bytes the first's");
        }
      }
    }
  }
  std::printf("%s: %d bars failed%s\n", (failures == 0) ? "ALL PASS" : "FAILED", failures,
              control_failed_everywhere ? "" : " (a CONTROL passed somewhere)");
  return (failures == 0) ? 0 : 1;
}
