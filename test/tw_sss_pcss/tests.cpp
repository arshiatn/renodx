/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Softer Away from the Caster in Fernando 2005's whole form (twattila/sss_soft_pcss.cs_5_0.hlsl: sss_soft.hlsli under
// SSS_SOFT_PCSS) on the graphics card at 3840 x 2160, with the build's bytes (run.ps1's fxc csos), against the paper's three steps written
// here on the CPU (in the light's view on the receiver's plane, as the shader) and against a supersampled truth: 256 rays
// over the sun's disk a pixel. The camera (b0, Attila's camera_VS_PS) and the sun (b1, lighting_VS_PS) as the game's.
// tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <basis.cso> <basis_control.cso> <sss_soft.hlsli> <out folder>
// The scenes, ray-traced on the CPU: a ground plane, a camera 2 m above it (60 degrees high), boxes; the pass's inputs as
// an ideal march gives them (sss_bend.cs_5_0.hlsl:163-175): the occlusion 0 / 1 (the ray to the sun's centre blocked), the
// penumbra radius = the first blocker's distance x tan(half the disk) x 0.5 H P11 / z, the cap 32 px.
// P a plank 1 m above the ground (one gap), L a 2.5 m pole (contact hardening), B a box, a pole and a step (surfaces apart),
// E a wall cut by the screen's left edge. Each at a 2.0 and a 0.5 degree sun, Softness 0 and 2 px, under three suns (S40
// the first round's, 39.5 degrees up from the left; S88 a high sun, the light view's second up axis; S5 a back-lit grazing
// sun ahead of the camera) and three cameras (C0 yaw 0 pitch 25, the first round's; C1 yaw -15 pitch 25; C2 yaw -10
// pitch 40); S5's P also from C3 yaw -126 pitch 20 (K10: its plank's shadow lies ~11 m toward the camera, behind C0-C2).
// Bars (written before any data: S\coord_1218\next_wave_1220\L8\bars.md and fix_round.md):
// B1 the disks: 36 and 64 points in the unit disk, the first (0, 0), min distance >= 0.25 and >= 0.18.
// R1 the light view's axes (basis.cso: the shipped pass with an entry that writes them) mapped back to world with each
//    pose's view = the CPU's lookAt axes within 1e-5, suns 40 / 60 / 70 / 88 degrees x 8 yaws x pitch 25 / 45;
//    R1c CONTROL (must fail R1): basis_control.cso, the same entry on 50a59ee90's files.
// The CPU's steps run on the judged pixels (JudgedPixels: every 7th row's and column's crossing and every depth or
// occlusion step, ~180 k of 8.3 M), the GPU draws whole pictures. B2 and B3 since 12-22, on the card (bars.md's own, "within
// 1 code on >= 99.9 % of the pixels, <= 16 codes everywhere" and "bit for bit", held on a software device, which rounds as
// the CPU does; the steps leave themselves by up to 203 codes, and by up to 5 pixels in B3, when only their reciprocals move
// by the 1 ULP D3D11 allows: a tap's place or a blocker's sign on the edge falls the other way):
// B2 the GPU's output leaves the CPU's three steps by more than 1 code on no more pixels than the steps leave themselves
//    with reciprocals 1 ULP off (the most of OWN_SEEDS such runs, and 3 standard deviations of a count: Reference::OffBar).
// B2p each of those pixels: the steps give the GPU's code within 1 under one of SEARCH_SEEDS arithmetics the spec permits
//    (Arithmetic; one or two pixels left over: of LONG_SEARCH_SEEDS more, each product and sum on its own). None is left. The steps under one more such arithmetic, judged alike (--model), leave 1 or 2 in
//    24 of 592 cells: a driver of another arithmetic may as well, the planted faults leave 6 and more.
//    B2c CONTROL (must fail both): sss_soft.cs_5_0.hlsl (the form before) against the same steps; judged where the truth
//    holds >= 500 penumbra pixels in view, else printed NOT PROVEN (K10, the coordinator's ruling 12-21 05:3x).
// B3 Softness 0, a judged pixel without a blocker: the march's own code, bit for bit, but where a permitted arithmetic
//    finds a blocker and gives the GPU's code.
// FAULT the planted faults (FAULTS, run.ps1 builds them): each fails the bar it is planted for. --faults-full: the bars
//    of before on every pixel beside them (two of the four passed those).
// B4 2.0 degrees, Softness 0: penumbra pixels (0.05 < v < 0.95) of the pass / of the truth in [0.6, 1.6] each scene.
// B5 Softness 0: the mean |v - truth| over the pixels where the truth, the pass or the form before is in (0.02, 0.98):
//    below the march's own (hard), each scene and disk (the coordinator's ruling 12-23: no bar against our own form before,
//    its error printed).
//    Both count the pixels PenumbraPixels finds (the same counts as every pixel, checked 12-22); nine cells of B4 / B5 are
//    known to fail, each at its own number (KNOWN_FAILS). They are judged where the truth holds >= 1000 penumbra pixels (a shadow in view), else
//    printed "not judged".
//    After data (K9, the coordinator's ruling 12-21 05:3x): both skip the receivers with |n.L| under sin(half the disk),
//    the count printed (the truth there holds the attached shadow, the game's n.L, which no shadow-map form computes; the
//    same rule at every sun), and the mean |pass - march's own| on them (no bar).
// K11 / K13 (no bar): Fernando 2005 on a real shadow map (PaperModel) on the same frames, against the same truth, without
//    and with NVIDIA PCSS+'s clamp (fMaxClamp) in its place (the penumbra at the receiver after the blockers' average) at
//    the march's 32 render px (fMaxClamp's own unit is a world-space blocker depth).
// B6 the same bytes from two dispatches.
// B8 S40, scene L, 2.0 degrees, Softness 0: more penumbra pixels in the shadow's far half (from the pole's foot) than in
//    its near half, in the pass and in the truth.
// (B7, the other add-ons' bytes, is run.ps1's byte gate.)
// --march (run.ps1 -Step march; R-2391): the pass behind the add-on's own march, its blocker the first or the last shadowing sample.
// --model: no GPU: B2, B2p and B3 of the steps against themselves under other permitted arithmetics (the bars' proof).
// --time (run.ps1 -Step time, the quiet window's job): both passes' GPU time on the hardware GPU at 4K, reported, no bar;
// --time-dry: its dry run.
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
#include <functional>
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
constexpr std::array<float, 2> SOFTNESS = {0.f, 2.f};
constexpr int TRUTH_SIDE = 16;  // 16 x 16 rays over the sun's disk
constexpr float INF = std::numeric_limits<float>::infinity();

int failures = 0;
int known_failures = 0;

// `known`: a FAIL the maintainer has on his list (KNOWN_FAILS), counted apart.
void Check(bool passed, const char* bar, const std::string& detail, bool known = false) {
  std::printf("  %s %s: %s\n", passed ? "PASS" : (known ? "FAIL (known)" : "FAIL"), bar, detail.c_str());
  if (!passed) ++(known ? known_failures : failures);
}

// The cells whose B4 or B5 fails since 12-21, on the software device and on the card alike, the bars unchanged. The
// maintainer's answers 12-21: Q2 the 32 px cap stays, Q3 the box under a high sun waits for the march's own lane, Q4 B5
// under a wall is a known limit (the paper on a real map fails harder). Each: sun, camera, scene, bar (all at 2.0 degrees,
// Softness 0) and its number: B4's ratio (12-22), KNOWN_DRIFT off it is a new FAIL; B5's error (12-23, S88 C2 12-22), more than
// it is a new FAIL.
struct KnownFail {
  const char* cell;
  double number;
};
constexpr std::array<KnownFail, 9> KNOWN_FAILS = {{{"S88 C0 B B4", 0.590},
                                                   {"S88 C2 B B4", 0.594},
                                                   {"S5 C0 L B4", 0.594},
                                                   {"S5 C1 L B4", 0.546},
                                                   {"S5 C2 L B4", 0.527},
                                                   {"S5 C3 P B4", 0.518},
                                                   {"S88 C0 E B5", 0.1187},
                                                   {"S88 C1 E B5", 0.1032},
                                                   {"S88 C2 E B5", 0.0924}}};
constexpr double KNOWN_DRIFT = 0.02;
constexpr double KNOWN_ERROR_DIGIT = 0.00005;  // half the last digit B5's numbers have

Vector Add(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vector Sub(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector Scale(const Vector& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector Normalize(const Vector& a) { return Scale(a, 1.f / std::sqrt(Dot(a, a))); }
Vector Cross(const Vector& a, const Vector& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// HLSL's mul(row vector, matrix); a matrix [row][column].
using Matrix = std::array<std::array<float, 4>, 4>;

// The arithmetic of the CPU's steps. Seed 0: every operation rounded to the nearest, a mad and a dot product as a
// multiply and an add each. Any other seed: one a D3D11 GPU may have by the functional spec:
// - 3.1.3.2: a divide may be x * (1 / y) with the reciprocal 1 ULP off, counted from the exact result (3.1.2): one of the
//   two floats beside it;
// - 22.10.19: rsq (normalize, rsqrt) may be 2^-21 of itself off (4 ULP or more);
//   both moved by a hash of the operand and the seed (the same operand always gives the same result, as in hardware);
// - 3.1.3: mad and dp2 / dp3 / dp4 are fused: any order, the steps between not rounded (bits 0 and 1 of the seed);
// - 22.3.2, REFACTORING_ALLOWED (the pass's bytes have the flag, and no `precise`): a subtraction may be merged with the
//   multiply its divide ends with (bit 4: x / w - c as fma(x, 1 / w, -c), which the RTX 5090 does: a level plane's normal
//   leans by the unrounded rest). Proof 12-22: the pass built with /Gis, whose bytes allow no merge, judged without this
//   entry leaves no pixel in 148 cells; the shipped bytes judged without it leave 1 to 16 in 48.
// Bits 2 and 3: how many of the reciprocals are moved, all, half, an eighth or none.
struct Arithmetic {
  uint32_t seed = 0;

  float Moved(float value, float operand, uint32_t most) const {
    uint32_t hash = (std::bit_cast<uint32_t>(operand) ^ (seed * 2654435761u)) * 2246822519u;
    hash = (hash ^ (hash >> 15)) * 3266489917u;
    if ((hash & 7u) < std::array<uint32_t, 4>{0, 4, 7, 8}[(seed >> 2) & 3u]) return value;
    return std::bit_cast<float>(std::bit_cast<int32_t>(value) + int32_t((hash >> 16) % (2u * most + 1u)) - int32_t(most));
  }
  // The float nearest 1 / value, or the one on the true value's other side.
  float Reciprocal(float value) const {
    const float nearest = 1.f / value;
    if (Moved(nearest, value, 1) == nearest) return nearest;
    const double exact = 1.0 / double(value);
    if (double(nearest) == exact) return nearest;
    return std::nextafter(nearest, (double(nearest) > exact) ? -INF : INF);
  }
  float Divide(float a, float b) const { return (seed == 0) ? a / b : a * Reciprocal(b); }
  float InverseRoot(float value) const { return (seed == 0) ? 1.f / std::sqrt(value) : Moved(1.f / std::sqrt(value), value, 4); }
  // From MIXED on (the long search's seeds) each product is fused or not and each sum ordered on its own, by its operand: the compiler
  // decides instruction by instruction.
  static constexpr uint32_t MIXED = 2048;
  bool Mixed(float operand, uint32_t salt) const { return (((std::bit_cast<uint32_t>(operand) ^ ((seed + salt) * 2654435761u)) * 2246822519u) >> 31) != 0; }
  bool Fused(float operand) const { return (seed < MIXED) ? (seed & 1u) != 0 : Mixed(operand, 1u << 20); }
  bool Reversed(float operand) const { return (seed < MIXED) ? (seed & 2u) != 0 : Mixed(operand, 1u << 21); }
  bool Contracted() const { return (seed & 17u) == 17u; }
  // a x b + c.
  float MultiplyAdd(float a, float b, float c) const { return Fused(a) ? std::fma(a, b, c) : a * b + c; }
  Vector MultiplyAdd(const Vector& a, float b, const Vector& c) const {
    return {MultiplyAdd(a[0], b, c[0]), MultiplyAdd(a[1], b, c[1]), MultiplyAdd(a[2], b, c[2])};
  }
  float Dot(const Vector& a, const Vector& b) const {
    if (Reversed(a[0])) return MultiplyAdd(a[0], b[0], MultiplyAdd(a[1], b[1], a[2] * b[2]));
    return MultiplyAdd(a[2], b[2], MultiplyAdd(a[1], b[1], a[0] * b[0]));
  }
  std::array<float, 4> Transform(const std::array<float, 4>& vector, const Matrix& matrix) const {
    std::array<float, 4> out = {};
    for (int column = 0; column < 4; ++column) {
      const bool reversed = Reversed(vector[0]);
      float sum = vector[reversed ? 3 : 0] * matrix[reversed ? 3 : 0][column];
      for (int step = 1; step < 4; ++step) {
        const int row = reversed ? 3 - step : step;
        sum = MultiplyAdd(vector[row], matrix[row][column], sum);
      }
      out[column] = sum;
    }
    return out;
  }
  // The second product rounded, the first fused into it (fxc's mul, mad).
  Vector Cross(const Vector& a, const Vector& b) const {
    return {MultiplyAdd(a[1], b[2], -(a[2] * b[1])), MultiplyAdd(a[2], b[0], -(a[0] * b[2])), MultiplyAdd(a[0], b[1], -(a[1] * b[0]))};
  }
};

struct Box {
  Vector low;
  Vector high;
};

struct Scene {
  const char* name;
  std::vector<Box> boxes;
};

std::array<float, 4> Mul(const std::array<float, 4>& vector, const Matrix& matrix) {
  std::array<float, 4> out = {};
  for (int column = 0; column < 4; ++column) {
    out[column] = vector[0] * matrix[0][column] + vector[1] * matrix[1][column] + vector[2] * matrix[2][column] + vector[3] * matrix[3][column];
  }
  return out;
}

const float P11 = 1.f / std::tan(30.f * PI / 180.f);
const float P00 = P11 * float(HEIGHT) / float(WIDTH);
// The camera in Attila's camera_VS_PS (projection c5, view_projection c9, inv_projection c17): left-handed, the depth
// A + DEPTH_SLOPE / z = A - NEAR x FAR / ((FAR - NEAR) z) as Trace writes it.
constexpr float DEPTH_SLOPE = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
const Matrix PROJECTION = {{{P00, 0.f, 0.f, 0.f}, {0.f, P11, 0.f, 0.f}, {0.f, 0.f, DEPTH_AT_INFINITY, 1.f}, {0.f, 0.f, DEPTH_SLOPE, 0.f}}};
const Matrix INVERSE_PROJECTION = {
    {{1.f / P00, 0.f, 0.f, 0.f}, {0.f, 1.f / P11, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f / DEPTH_SLOPE}, {0.f, 0.f, 1.f, -DEPTH_AT_INFINITY / DEPTH_SLOPE}}};

// A camera 2 m above the ground, turned `yaw` degrees right and `pitch` down; view space x right, y up, z forward (the
// depth); its view x projection.
struct Pose {
  const char* name;
  Vector eye;
  Vector right;
  Vector up;
  Vector forward;
  Matrix view_projection;
};

Pose MakePose(const char* name, float yaw, float pitch) {
  Pose pose = {.name = name, .eye = {0.f, 2.f, 0.f}};
  const float yaw_radians = yaw * PI / 180.f;
  const float pitch_radians = pitch * PI / 180.f;
  pose.forward = {std::sin(yaw_radians) * std::cos(pitch_radians), -std::sin(pitch_radians), std::cos(yaw_radians) * std::cos(pitch_radians)};
  pose.right = {std::cos(yaw_radians), 0.f, -std::sin(yaw_radians)};
  pose.up = Cross(pose.forward, pose.right);
  const Matrix view = {{{pose.right[0], pose.up[0], pose.forward[0], 0.f},
                        {pose.right[1], pose.up[1], pose.forward[1], 0.f},
                        {pose.right[2], pose.up[2], pose.forward[2], 0.f},
                        {-Dot(pose.eye, pose.right), -Dot(pose.eye, pose.up), -Dot(pose.eye, pose.forward), 1.f}}};
  for (int row = 0; row < 4; ++row) pose.view_projection[row] = Mul(view[row], PROJECTION);
  return pose;
}

// Toward the sun. S40: 39.5 degrees up, the shadows to the right and a little away (the first round's).
const Vector SUN = Normalize({-0.766f, 0.643f, -0.15f});

// A sun `elevation` degrees up at S40's azimuth.
Vector SunAt(float elevation) {
  const float length = std::hypot(SUN[0], SUN[2]);
  const float radians = elevation * PI / 180.f;
  return {std::cos(radians) * SUN[0] / length, std::sin(radians), std::cos(radians) * SUN[2] / length};
}

// The light's view as the shader builds it (sss_soft.hlsli SssSoftReceiverAt): a left-handed lookAt of the travel (-sun),
// up = world y, world z within 2.6 degrees of the zenith; world space.
std::array<Vector, 2> LightAxes(const Vector& sun, const Arithmetic& arithmetic = {}) {
  const Vector travel = {-sun[0], -sun[1], -sun[2]};
  const Vector up = arithmetic.Cross((std::fabs(travel[1]) < 0.999f) ? Vector{0.f, 1.f, 0.f} : Vector{0.f, 0.f, 1.f}, travel);
  const Vector across = Scale(up, arithmetic.InverseRoot(arithmetic.Dot(up, up)));
  return {across, arithmetic.Cross(travel, across)};
}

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

// The camera ray of pixel (x, y): its view depth (the ray's parameter; INF: no surface) and the surface's world position
// and normal.
float PrimaryHit(const Scene& scene, const Pose& pose, int x, int y, Vector* position, Vector* normal) {
  const float ndc_x = (x + 0.5f) / WIDTH * 2.f - 1.f;
  const float ndc_y = 1.f - (y + 0.5f) / HEIGHT * 2.f;
  // Its view depth is the ray's parameter (the forward axis' part 1).
  const Vector direction = Add(Add(Scale(pose.right, ndc_x / P00), Scale(pose.up, ndc_y / P11)), pose.forward);
  const Vector inverse = {1.f / direction[0], 1.f / direction[1], 1.f / direction[2]};
  float view_z = (direction[1] < 0.f) ? (-pose.eye[1] / direction[1]) : INF;
  *normal = {0.f, 1.f, 0.f};
  for (const Box& box : scene.boxes) {
    int face = 0;
    const float t = HitBox(box, pose.eye, inverse, 0.f, &face);
    if (t < view_z) {
      view_z = t;
      *normal = {0.f, 0.f, 0.f};
      (*normal)[std::abs(face) - 1] = (face > 0) ? 1.f : -1.f;
    }
  }
  if (view_z == INF || view_z > 0.9f * FAR_PLANE) return INF;
  *position = Add(pose.eye, Scale(direction, view_z));
  return view_z;
}

// What the CPU traces for a frame: the pass's inputs (depth, occlusion, penumbra as the half the GPU reads), the truth
// (the share of the sun's disk blocked), which pixels hold a surface, their world position, and which receivers B4 / B5
// skip (K9: |n.L| under sin(half the disk), the exact normal: part of the disk lies below the receiver's own plane, an
// attached shadow, the game's n.L, which no shadow-map form computes).
struct Frame {
  std::vector<float> depth;
  std::vector<uint8_t> occlusion;
  std::vector<uint16_t> penumbra;
  std::vector<float> truth;
  std::vector<uint8_t> surface;
  std::vector<Point> ground;  // world x, z
  std::vector<uint8_t> grazed;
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
void ParallelRows(const Work& work, int rows = HEIGHT) {
  const unsigned count = std::max(1u, std::min(16u, std::thread::hardware_concurrency() / 2));
  std::atomic<int> next = 0;
  std::vector<std::thread> threads;
  for (unsigned thread = 0; thread < count; ++thread) {
    threads.emplace_back([&] {
      for (int row = next++; row < rows; row = next++) work(row);
    });
  }
  for (std::thread& thread : threads) thread.join();
}

// `work` for every index of `pixels`' (its position there and the pixel), in blocks.
using Pixels = std::vector<uint32_t>;
template <typename Work>
void ParallelPixels(const Pixels& pixels, const Work& work) {
  constexpr size_t BLOCK = 512;
  ParallelRows(
      [&](int block) {
        for (size_t place = size_t(block) * BLOCK; place < std::min(pixels.size(), size_t(block + 1) * BLOCK); ++place) work(place, pixels[place]);
      },
      int((pixels.size() + BLOCK - 1) / BLOCK));
}

// The pass's inputs; the truth there is the ray to the sun's centre alone until TraceTruth.
Frame Trace(const Scene& scene, const Pose& pose, const Vector& sun, float disk_degrees) {
  const size_t pixels = size_t(WIDTH) * HEIGHT;
  Frame frame = {.depth = std::vector<float>(pixels, 1.f), .occlusion = std::vector<uint8_t>(pixels, 0),
                 .penumbra = std::vector<uint16_t>(pixels, 0), .truth = std::vector<float>(pixels, 0.f),
                 .surface = std::vector<uint8_t>(pixels, 0), .ground = std::vector<Point>(pixels, Point{0.f, 0.f}),
                 .grazed = std::vector<uint8_t>(pixels, 0)};
  const float tan_half = std::tan(0.5f * disk_degrees * PI / 180.f);
  const float sin_half = std::sin(0.5f * disk_degrees * PI / 180.f);
  ParallelRows([&](int y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t index = size_t(y) * WIDTH + x;
      Vector position = {};
      Vector normal = {};
      const float view_z = PrimaryHit(scene, pose, x, y, &position, &normal);
      if (view_z == INF) continue;
      const Vector origin = Add(position, Scale(normal, 1e-3f));
      frame.depth[index] = DEPTH_AT_INFINITY - NEAR_PLANE * FAR_PLANE / ((FAR_PLANE - NEAR_PLANE) * view_z);
      frame.surface[index] = 1;
      frame.ground[index] = {position[0], position[2]};
      frame.grazed[index] = (std::fabs(Dot(normal, sun)) < sin_half) ? 1 : 0;
      const float blocker = FirstBlocker(scene, origin, sun);
      if (blocker != INF) {
        frame.occlusion[index] = 255;
        const float radius = blocker * tan_half * 0.5f * HEIGHT * P11 / view_z;
        frame.penumbra[index] = DirectX::PackedVector::XMConvertFloatToHalf(std::min(radius, SOFT_RADIUS));
        frame.truth[index] = 1.f;
      }
    }
  });
  return frame;
}

// The supersampled truth on `pixels`.
void TraceTruth(const Scene& scene, const Pose& pose, const Vector& sun, float disk_degrees, const Pixels& pixels, Frame* frame) {
  const float tan_half = std::tan(0.5f * disk_degrees * PI / 180.f);
  const Vector across = Normalize(Cross(sun, (std::fabs(sun[2]) < 0.9f) ? Vector{0.f, 0.f, 1.f} : Vector{1.f, 0.f, 0.f}));
  const Vector along = Cross(sun, across);
  std::vector<Vector> rays;
  for (int j = 0; j < TRUTH_SIDE; ++j) {
    for (int i = 0; i < TRUTH_SIDE; ++i) {
      const Point disk = Concentric((i + 0.5f) / TRUTH_SIDE, (j + 0.5f) / TRUTH_SIDE);
      rays.push_back(Normalize(Add(sun, Add(Scale(across, tan_half * disk[0]), Scale(along, tan_half * disk[1])))));
    }
  }
  ParallelPixels(pixels, [&](size_t, uint32_t index) {
    Vector position = {};
    Vector normal = {};
    if (PrimaryHit(scene, pose, int(index % WIDTH), int(index / WIDTH), &position, &normal) == INF) return;
    const Vector origin = Add(position, Scale(normal, 1e-3f));
    int blocked = 0;
    for (const Vector& ray : rays) blocked += (FirstBlocker(scene, origin, ray) != INF) ? 1 : 0;
    frame->truth[index] = float(blocked) / float(rays.size());
  });
}

// The pixels the CPU's steps are compared on: every 7th row's and column's crossing (every thread of the pass's 8 x 8
// groups comes up), and every pixel at a step of the
// march's occlusion to a neighbour or of the depth (1 / z, a line over any plane on the screen, bends by over 2 % of itself
// between the two neighbours; 2 % is NRD's plane weight's size). `all`: every pixel.
constexpr int LATTICE = 7;
Pixels JudgedPixels(const Frame& frame, bool all) {
  Pixels pixels;
  const auto step = [&](size_t index, size_t offset) {
    const float before = DEPTH_AT_INFINITY - frame.depth[index - offset];
    const float here = DEPTH_AT_INFINITY - frame.depth[index];
    const float after = DEPTH_AT_INFINITY - frame.depth[index + offset];
    return frame.occlusion[index] != frame.occlusion[index - offset] || frame.occlusion[index] != frame.occlusion[index + offset]
           || (frame.surface[index] != 0 && std::fabs(before + after - 2.f * here) > 0.02f * here);
  };
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t index = size_t(y) * WIDTH + x;
      if (all || (x % LATTICE == 0 && y % LATTICE == 0) || (x > 0 && x < WIDTH - 1 && step(index, 1))
          || (y > 0 && y < HEIGHT - 1 && step(index, WIDTH))) {
        pixels.push_back(uint32_t(index));
      }
    }
  }
  return pixels;
}

// The pixels that may hold a penumbra (B4, B5, B8, K11): those of every 8 x 8 tile, and of the tiles around it, where the
// march's occlusion steps, one of `outputs` lies between 0 and 1, or the truth at the tile's middle does or is not its
// neighbour's; elsewhere the truth is the ray to the sun's centre.
Pixels PenumbraPixels(const Scene& scene, const Pose& pose, const Vector& sun, float disk_degrees, const std::vector<const std::vector<uint8_t>*>& outputs, Frame* frame) {
  constexpr int TILE = 8;
  constexpr int ACROSS = WIDTH / TILE;
  constexpr int DOWN = HEIGHT / TILE;
  const auto middle = [](int tile_x, int tile_y) { return (size_t(tile_y) * TILE + TILE / 2) * WIDTH + size_t(tile_x) * TILE + TILE / 2; };
  Pixels middles;
  for (int tile = 0; tile < ACROSS * DOWN; ++tile) middles.push_back(uint32_t(middle(tile % ACROSS, tile / ACROSS)));
  TraceTruth(scene, pose, sun, disk_degrees, middles, frame);
  std::vector<uint8_t> active(size_t(ACROSS) * DOWN, 0);
  ParallelRows(
      [&](int tile_y) {
        for (int tile_x = 0; tile_x < ACROSS; ++tile_x) {
          const float value = frame->truth[middle(tile_x, tile_y)];
          bool penumbra = (value > 0.f && value < 1.f) || (tile_x > 0 && frame->truth[middle(tile_x - 1, tile_y)] != value)
                          || (tile_y > 0 && frame->truth[middle(tile_x, tile_y - 1)] != value);
          const uint8_t first = frame->occlusion[size_t(tile_y) * TILE * WIDTH + size_t(tile_x) * TILE];
          for (int pixel = 0; pixel < TILE * TILE && !penumbra; ++pixel) {
            const size_t index = size_t(tile_y * TILE + pixel / TILE) * WIDTH + size_t(tile_x * TILE + pixel % TILE);
            penumbra = frame->occlusion[index] != first
                       || std::ranges::any_of(outputs, [&](const std::vector<uint8_t>* output) { return (*output)[index] != 0 && (*output)[index] != 255; });
          }
          active[size_t(tile_y) * ACROSS + tile_x] = penumbra ? 1 : 0;
        }
      },
      DOWN);
  Pixels pixels;
  for (int tile_y = 0; tile_y < DOWN; ++tile_y) {
    for (int tile_x = 0; tile_x < ACROSS; ++tile_x) {
      bool beside = false;
      for (int y = std::max(tile_y - 1, 0); y <= std::min(tile_y + 1, DOWN - 1); ++y) {
        for (int x = std::max(tile_x - 1, 0); x <= std::min(tile_x + 1, ACROSS - 1); ++x) beside = beside || active[size_t(y) * ACROSS + x] != 0;
      }
      for (int pixel = 0; pixel < TILE * TILE && beside; ++pixel) {
        pixels.push_back(uint32_t((tile_y * TILE + pixel / TILE) * WIDTH + tile_x * TILE + pixel % TILE));
      }
    }
  }
  TraceTruth(scene, pose, sun, disk_degrees, pixels, frame);
  return pixels;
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

uint8_t Unorm8(float value) { return uint8_t(std::nearbyint(std::clamp(value, 0.f, 1.f) * 255.f)); }

// A world direction in view space as the shader maps it (w 0 through view_projection, then inv_projection), normalized.
Vector ToView(const Vector& direction, const Pose& pose, const Arithmetic& arithmetic) {
  const std::array<float, 4> view = arithmetic.Transform(arithmetic.Transform({direction[0], direction[1], direction[2], 0.f}, pose.view_projection), INVERSE_PROJECTION);
  const Vector axis = {view[0], view[1], view[2]};
  return Scale(axis, arithmetic.InverseRoot(arithmetic.Dot(axis, axis)));
}

// sss_view.hlsli's ViewPosition and ViewNormal, sss_soft.hlsli's SssSoftScreen and SssSoftUnit.
struct Viewed {
  Vector position;
  std::array<float, 4> view;  // before the divide

  // position - other's, and the other's - position.
  Vector Less(const Vector& other, const Arithmetic& arithmetic) const {
    if (!arithmetic.Contracted()) return Sub(position, other);
    const float inverse = arithmetic.Reciprocal(view[3]);
    return {std::fma(view[0], inverse, -other[0]), std::fma(view[1], inverse, -other[1]), std::fma(view[2], inverse, -other[2])};
  }
  Vector From(const Vector& other, const Arithmetic& arithmetic) const { return Scale(Less(other, arithmetic), -1.f); }
};

Viewed ViewPosition(const Frame& frame, int x, int y, const Arithmetic& arithmetic) {
  const float u = arithmetic.Divide(float(x) + 0.5f, float(WIDTH));
  const float v = arithmetic.Divide(float(y) + 0.5f, float(HEIGHT));
  const std::array<float, 4> view = arithmetic.Transform({arithmetic.MultiplyAdd(u, 2.f, -1.f), arithmetic.MultiplyAdd(v, -2.f, 1.f), std::fabs(frame.depth[size_t(y) * WIDTH + x]), 1.f}, INVERSE_PROJECTION);
  return {.position = {arithmetic.Divide(view[0], view[3]), arithmetic.Divide(view[1], view[3]), arithmetic.Divide(view[2], view[3])}, .view = view};
}

// Along each screen axis the side whose two pixels go on to this pixel's depth (depth_normal.hlsli).
Vector ViewNormal(const Frame& frame, int x, int y, const Vector& position, const Arithmetic& arithmetic) {
  const auto along = [&](int step_x, int step_y) -> Vector {
    const auto depth = [&](int steps) { return std::fabs(frame.depth[size_t(y + (steps * step_y)) * WIDTH + x + (steps * step_x)]); };
    const auto there = [&](int steps) {
      const int at_x = x + (steps * step_x);
      const int at_y = y + (steps * step_y);
      return at_x >= 0 && at_y >= 0 && at_x < WIDTH && at_y < HEIGHT && depth(steps) != 1.f;
    };
    // As written it rounds nothing; another order of the sum (REFACTORING_ALLOWED) may take the other of two sides that miss alike.
    const auto miss = [&](int side) {
      if (!there(side) || !there(2 * side)) return 1.0e30f;
      if (arithmetic.Reversed(depth(side))) return std::fabs(((2.f * depth(side)) - depth(2 * side)) - depth(0));
      return std::fabs((depth(side) - depth(2 * side)) + (depth(side) - depth(0)));
    };
    const float minus = miss(-1);
    const float plus = miss(1);
    const bool no_side = plus >= 1.0e30f && minus >= 1.0e30f;
    if (no_side ? there(1) : (plus <= minus)) return ViewPosition(frame, x + step_x, y + step_y, arithmetic).Less(position, arithmetic);
    if (!no_side || there(-1)) return ViewPosition(frame, x - step_x, y - step_y, arithmetic).From(position, arithmetic);
    return {float(step_x), float(step_y), 0.f};
  };
  const Vector normal = arithmetic.Cross(along(1, 0), along(0, 1));
  const Vector unit = Scale(normal, arithmetic.InverseRoot(arithmetic.Dot(normal, normal)));
  return (arithmetic.Dot(unit, position) > 0.f) ? Scale(unit, -1.f) : unit;
}

// `from`: less that point.
Point Screen(const Vector& position, const Arithmetic& arithmetic, const Point& from = {}) {
  const std::array<float, 4> clip = arithmetic.Transform({position[0], position[1], position[2], 1.f}, PROJECTION);
  const Point ndc = {arithmetic.Divide(clip[0], clip[3]), arithmetic.Divide(clip[1], clip[3])};
  if (arithmetic.Contracted()) return {std::fma(ndc[0], 0.5f * float(WIDTH), -from[0]), std::fma(ndc[1], -0.5f * float(HEIGHT), -from[1])};
  return {ndc[0] * float(WIDTH) * 0.5f - from[0], ndc[1] * float(HEIGHT) * -0.5f - from[1]};
}

float Unit(const Vector& position, const Arithmetic& arithmetic) { return arithmetic.Divide(std::fabs(position[2]), 0.5f * float(HEIGHT) * P11); }

// NRD's ComputeNonExponentialWeight: SmoothStep(1, 0, x).
float SmoothStepDown(float x) {
  const float t = std::clamp(1.f - x, 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}

// Fernando 2005 section 3 as the paper's shader and NVIDIA's whitepaper write it, in the light's view on the receiver's
// plane (sss_soft.hlsli's steps, in its order): step 1 the blockers (disk points across the light, moved along it onto
// the receiver's plane; a tap whose caster lies nearer the light than the receiver) within the search disk and their
// average (the receiver's depth less the blocker's), step 2 the penumbra it gives at the receiver (at least Softness),
// step 3 the PCF over the filter disk the same way; each tap weighted by NRD's geometry weight against the receiver's
// plane (0 off the screen or behind the camera); no blocker: no filter.
struct Model {
  // A pixel's code at each of SOFTNESS, and whether its search found a blocker.
  struct Result {
    std::array<uint8_t, SOFTNESS.size()> codes = {};
    bool blocker = false;
  };

  const Frame* frame;
  const std::vector<Point>* search;
  const std::vector<Point>* filter;
  float tangent;
  Arithmetic arithmetic;
  Vector light;
  Vector across;
  Vector along;

  Model(const Frame& frame, const Pose& pose, const Vector& sun, const std::vector<Point>& search, const std::vector<Point>& filter,
        float disk_degrees, uint32_t seed)
      : frame(&frame), search(&search), filter(&filter), tangent(std::tan(0.5f * disk_degrees * PI / 180.f)), arithmetic{seed} {
    const std::array<Vector, 2> axes = LightAxes(sun, arithmetic);
    light = ToView(sun, pose, arithmetic);
    across = ToView(axes[0], pose, arithmetic);
    along = ToView(axes[1], pose, arithmetic);
  }

  Result At(uint32_t index) const {
    const int x = int(index % WIDTH);
    const int y = int(index / WIDTH);
    Result result;
    const Vector position = ViewPosition(*frame, x, y, arithmetic).position;
    const Vector normal = ViewNormal(*frame, x, y, position, arithmetic);
    const float facing = arithmetic.Dot(normal, light);
    const float unit = Unit(position, arithmetic);
    const float plane_scale = arithmetic.Divide(1.f, unit * float(std::min(WIDTH, HEIGHT)) * 0.02f);
    const float plane_offset = -(arithmetic.Dot(normal, position) * plane_scale);
    const Point screen = Screen(position, arithmetic);
    // A disk point of `radius` view units: its pixel's index, the view position of the surface there and its weight.
    const auto plane_tap = [&](const Point& disk, float radius, Viewed* surface, float* weight) {
      const Vector direction = arithmetic.MultiplyAdd(across, disk[0], Scale(along, disk[1]));
      const float back = arithmetic.Divide(arithmetic.Dot(normal, Scale(direction, radius)), facing);
      const Vector on_plane = arithmetic.MultiplyAdd(light, -back, arithmetic.MultiplyAdd(direction, radius, position));
      int tap_x = x;
      int tap_y = y;
      bool seen = false;
      if (on_plane[2] * position[2] > 0.f) {
        const Point moved = Screen(on_plane, arithmetic, screen);
        const int landed_x = x + int(std::nearbyint(std::clamp(moved[0], -float(WIDTH), float(WIDTH))));
        const int landed_y = y + int(std::nearbyint(std::clamp(moved[1], -float(HEIGHT), float(HEIGHT))));
        seen = landed_x >= 0 && landed_x < WIDTH && landed_y >= 0 && landed_y < HEIGHT;
        if (seen) {
          tap_x = landed_x;
          tap_y = landed_y;
        }
      }
      *surface = ViewPosition(*frame, tap_x, tap_y, arithmetic);
      *weight = seen ? SmoothStepDown(std::fabs(arithmetic.MultiplyAdd(arithmetic.Dot(normal, surface->position), plane_scale, plane_offset))) : 0.f;
      return size_t(tap_y) * WIDTH + tap_x;
    };
    float sum = 0.f;
    float weights = 0.f;
    if (std::fabs(facing) > 1e-3f) {
      for (const Point& disk : *search) {
        Viewed surface = {};
        float weight = 0.f;
        const size_t tap = plane_tap(disk, SOFT_RADIUS * unit, &surface, &weight);
        const float tap_radius = DirectX::PackedVector::XMConvertHalfToFloat(frame->penumbra[tap]);
        const float blocker = arithmetic.MultiplyAdd(tap_radius, Unit(surface.position, arithmetic), -(arithmetic.Dot(surface.From(position, arithmetic), light) * tangent));
        if (tap_radius > 0.f && blocker > 0.f) {
          sum = arithmetic.MultiplyAdd(weight, blocker, sum);
          weights += weight;
        }
      }
    }
    result.blocker = weights > 0.f;
    const float penumbra = result.blocker ? arithmetic.Divide(arithmetic.Divide(sum, weights), unit) : 0.f;
    for (size_t soft = 0; soft < SOFTNESS.size(); ++soft) {
      const float radius = std::max(penumbra, SOFTNESS[soft]);
      if (soft != 0 && radius == std::max(penumbra, SOFTNESS[soft - 1])) {
        result.codes[soft] = result.codes[soft - 1];
        continue;
      }
      if (!(radius > 0.f && std::fabs(facing) > 1e-3f)) {
        result.codes[soft] = frame->occlusion[index];
        continue;
      }
      float occlusion = 0.f;
      float filter_weights = 0.f;
      for (const Point& disk : *filter) {
        Viewed surface = {};
        float weight = 0.f;
        const size_t tap = plane_tap(disk, radius * unit, &surface, &weight);
        occlusion = arithmetic.MultiplyAdd(weight, frame->occlusion[tap] / 255.f, occlusion);
        filter_weights += weight;
      }
      result.codes[soft] = Unorm8(arithmetic.Divide(occlusion, filter_weights));
    }
    return result;
  }
};

std::vector<Model::Result> ModelAt(const Model& model, const Pixels& pixels) {
  std::vector<Model::Result> results(pixels.size());
  ParallelPixels(pixels, [&](size_t place, uint32_t index) { results[place] = model.At(index); });
  return results;
}

// The paper's shadow map at `point`'s place in the light's view: a sun map with no texels (a ray along the light from
// SHADOW_MAP_REACH toward it, the boxes and the ground), how far nearer the light than `point` its surface (the one
// nearest the light) lies; -INF: none.
constexpr float SHADOW_MAP_REACH = 60.f;
float ShadowMapAbove(const Scene& scene, const Vector& point, const Vector& sun) {
  const Vector origin = Add(point, Scale(sun, SHADOW_MAP_REACH));
  const Vector inverse = {-1.f / sun[0], -1.f / sun[1], -1.f / sun[2]};
  float nearest = (sun[1] > 0.f) ? (origin[1] / sun[1]) : INF;
  for (const Box& box : scene.boxes) nearest = std::min(nearest, HitBox(box, origin, inverse, 0.f, nullptr));
  return SHADOW_MAP_REACH - nearest;
}

// K11: Fernando 2005 on a real shadow map (ShadowMapAbove) at Softness 0, the paper's shader (shadow_PCSS.fx) and NVIDIA's
// whitepaper: the shader's disks in the light's view (LightAxes, K1) on the receiver's plane (the exact surface and normal
// of the camera ray), the search over the shader's reach (32 px at the receiver); a blocker a sample whose map surface
// lies nearer the light than the receiver (findBlocker :379, K2) and than the receiver's plane there (the whitepaper's
// "Ideas for Improvement" p.8-9: the per-sample plane depth "to avoid false occluders ... during the blocker search as well
// as the PCF filtering"; a tilted receiver blocks itself without it); the penumbra (the receiver's depth less the blockers'
// average) x tan(half the disk), at most `most` render pixels at the receiver (K13: NVIDIA PCSS+'s fMaxClamp's place,
// GFSDK_ShadowLib.h PCSSPenumbraParams, "the blocker depth value at which penumbra size will no longer grow": the
// penumbra clamped at the receiver after the blockers' average; its unit there a world-space depth, here the march's
// render px; INF: none); no blocker = lit, no filter (:389-393); the
// PCF with equal weights against the plane. Edge-on receivers (|n.L| at most 1e-3) the map's own compare. What the screen
// pass approximates with the march's inputs.
std::vector<uint8_t> PaperModel(const Scene& scene, const Pose& pose, const Vector& sun, const std::vector<Point>& search,
                                const std::vector<Point>& filter, float disk_degrees, float most, const Pixels& pixels, const Frame& frame) {
  constexpr float BIAS = 2e-3f;  // metres along the light (the trace's start lies 1e-3 off its surface)
  std::vector<uint8_t> out = frame.occlusion;  // elsewhere than `pixels` the march's own
  const float tangent = std::tan(0.5f * disk_degrees * PI / 180.f);
  const std::array<Vector, 2> axes = LightAxes(sun);
  ParallelPixels(pixels, [&](size_t, uint32_t index) {
    out[index] = 0;
    Vector position = {};
    Vector normal = {};
    const float view_z = PrimaryHit(scene, pose, int(index % WIDTH), int(index / WIDTH), &position, &normal);
    if (view_z == INF) return;
    const float facing = Dot(normal, sun);
    if (std::fabs(facing) <= 1e-3f) {
      out[index] = (ShadowMapAbove(scene, position, sun) > BIAS) ? 255 : 0;
      return;
    }
    // A disk point `radius` metres across the light moved along it onto the receiver's plane: the map's surface over
    // that plane point and the plane point over the receiver, both toward the light.
    const auto sample = [&](const Point& disk, float radius, float* lift) {
      const Vector offset = Scale(Add(Scale(axes[0], disk[0]), Scale(axes[1], disk[1])), radius);
      const Vector on_plane = Sub(Add(position, offset), Scale(sun, Dot(normal, offset) / facing));
      *lift = Dot(Sub(on_plane, position), sun);
      return ShadowMapAbove(scene, on_plane, sun);
    };
    float sum = 0.f;
    int blockers = 0;
    for (const Point& disk : search) {
      float lift = 0.f;
      const float above = sample(disk, SOFT_RADIUS * view_z / (0.5f * float(HEIGHT) * P11), &lift);
      if (above > BIAS && lift + above > 0.f) {
        sum += lift + above;
        ++blockers;
      }
    }
    if (blockers == 0) return;
    const float radius = std::min(sum / float(blockers) * tangent, most * view_z / (0.5f * float(HEIGHT) * P11));
    int occluded = 0;
    for (const Point& disk : filter) {
      float lift = 0.f;
      occluded += (sample(disk, radius, &lift) > BIAS) ? 1 : 0;
    }
    out[index] = Unorm8(float(occluded) / float(filter.size()));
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

// camera_VS_PS (HLSL's column-major matrices: register c + k holds column k): projection c5, view_projection c9,
// inv_projection c17.
ComPtr<ID3D11Buffer> CameraConstants(const Gpu& gpu, const Pose& pose) {
  std::array<float, 21 * 4> camera = {};
  for (const auto& [first, matrix] : {std::pair{5, &PROJECTION}, std::pair{9, &pose.view_projection}, std::pair{17, &INVERSE_PROJECTION}}) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) camera[size_t(first + column) * 4 + row] = (*matrix)[row][column];
    }
  }
  return Constants(gpu, camera.data(), sizeof(camera));
}

// lighting_VS_PS: the sun's travel direction at its float 1 (Attila's c0.y; sss_settings' sun_direction 1).
ComPtr<ID3D11Buffer> LightingConstants(const Gpu& gpu, const Vector& sun) {
  std::array<float, 16> lighting = {};
  lighting[1] = -sun[0];
  lighting[2] = -sun[1];
  lighting[3] = -sun[2];
  return Constants(gpu, lighting.data(), sizeof(lighting));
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

Inputs Upload(const Gpu& gpu, const Frame& frame, const Pose& pose, const Vector& sun, float disk_degrees, float softness, float samples = 240.f) {
  Inputs inputs;
  inputs.views[0] = Texture(gpu, DXGI_FORMAT_R32_FLOAT, frame.depth.data(), WIDTH * 4);
  inputs.views[1] = Texture(gpu, DXGI_FORMAT_R8_UNORM, frame.occlusion.data(), WIDTH);
  inputs.views[2] = Texture(gpu, DXGI_FORMAT_R16_FLOAT, frame.penumbra.data(), WIDTH * 2);
  const std::array<int32_t, 4> parameters = {0, 0, std::bit_cast<int32_t>(DEPTH_AT_INFINITY), 0};
  const D3D11_BUFFER_DESC parameters_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                             .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  const D3D11_SUBRESOURCE_DATA parameters_data = {.pSysMem = parameters.data()};
  ComPtr<ID3D11Buffer> parameters_buffer;
  inputs.camera = CameraConstants(gpu, pose);
  inputs.lighting = LightingConstants(gpu, sun);
  // sss.hlsli's sss_settings (screen_space_shadows.hpp ShaderSettings): the size, the march's thickness, samples, contrast, edge
  // threshold, hard and fade-out samples (4-9: --march; the defaults of its Settings), Softness (13), the sun's float in lighting_VS_PS
  // (16), the render size (17, 18).
  std::array<float, 24> settings = {};
  settings[0] = float(WIDTH);
  settings[1] = float(HEIGHT);
  settings[2] = 1.f / WIDTH;
  settings[3] = 1.f / HEIGHT;
  settings[4] = 0.005f;
  settings[5] = samples;
  settings[6] = 4.f;
  settings[7] = 0.02f;
  settings[8] = 4.f;
  settings[9] = 8.f;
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

// The pass over the frame; `basis` (R1's probe at u1): one thread instead, at pixel (0, 0).
void Dispatch(const Gpu& gpu, ID3D11ComputeShader* shader, const Inputs& inputs, ID3D11UnorderedAccessView* basis = nullptr) {
  ID3D11ShaderResourceView* views[] = {inputs.views[0].Get(), inputs.views[1].Get(), inputs.views[2].Get(), inputs.views[3].Get()};
  ID3D11Buffer* constants[] = {inputs.camera.Get(), inputs.lighting.Get(), inputs.settings.Get(), nullptr, inputs.extended.Get()};
  ID3D11UnorderedAccessView* outputs[] = {inputs.out_view.Get(), basis};
  gpu.context->CSSetShader(shader, nullptr, 0);
  gpu.context->CSSetShaderResources(0, 4, views);
  gpu.context->CSSetUnorderedAccessViews(0, 2, outputs, nullptr);
  gpu.context->CSSetConstantBuffers(0, 5, constants);
  if (basis != nullptr) {
    gpu.context->Dispatch(1, 1, 1);
  } else {
    gpu.context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  }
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

// R1: the probe's two axes (view space) of every pose under every sun, mapped back to world with the pose's view; the
// largest component apart from the CPU's lookAt axes.
float BasisApart(const Gpu& gpu, ID3D11ComputeShader* probe, Inputs* inputs, const std::vector<Pose>& poses, const Vector& sun) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 2, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  D3D11_TEXTURE2D_DESC staging_desc = desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11UnorderedAccessView> view;
  if (FAILED(gpu.device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) || FAILED(gpu.device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))
      || FAILED(gpu.device->CreateUnorderedAccessView(texture.Get(), nullptr, view.GetAddressOf()))) {
    std::printf("  setup FAIL: R1's texture\n");
    ++failures;
    return INF;
  }
  const std::array<Vector, 2> want = LightAxes(sun);
  inputs->lighting = LightingConstants(gpu, sun);
  float apart = 0.f;
  for (const Pose& pose : poses) {
    inputs->camera = CameraConstants(gpu, pose);
    Dispatch(gpu, probe, *inputs, view.Get());
    gpu.context->CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(gpu.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::printf("  setup FAIL: R1's read back\n");
      ++failures;
      return INF;
    }
    std::array<float, 8> texels = {};
    std::memcpy(texels.data(), mapped.pData, sizeof(texels));
    gpu.context->Unmap(staging.Get(), 0);
    for (int axis = 0; axis < 2; ++axis) {
      const float* v = texels.data() + axis * 4;
      const Vector world = Add(Add(Scale(pose.right, v[0]), Scale(pose.up, v[1])), Scale(pose.forward, v[2]));
      for (int component = 0; component < 3; ++component) apart = std::max(apart, std::fabs(world[component] - want[axis][component]));
    }
  }
  return apart;
}

// B2 and B3's comparison on the judged pixels: the CPU's steps, how many pixels one permitted arithmetic (Arithmetic)
// moves by more than 1 code (the most of OWN_SEEDS), and the models of SEARCH_SEEDS more.
constexpr uint32_t OWN_SEEDS = 4;
constexpr uint32_t SEARCH_SEEDS = 1024;
constexpr uint32_t LONG_SEARCH_SEEDS = 1u << 19;  // for a pass of which SEARCH_SEEDS leave no more than LONG_SEARCH_MOST (the faults leave 6 and more)
constexpr size_t LONG_SEARCH_MOST = 2;
constexpr size_t SEARCH_MOST = 200;  // of a pass over B2's count bar
struct Reference {
  Pixels pixels;
  std::vector<Model::Result> nominal;
  std::array<size_t, SOFTNESS.size()> own_off = {};  // at each Softness
  std::vector<Model> search;
  std::function<Model(uint32_t)> model;

  template <typename MakeModel>
  Reference(Pixels judged, const MakeModel& make_model) : pixels(std::move(judged)), nominal(ModelAt(make_model(0), pixels)), model(make_model) {
    for (uint32_t seed = 1; seed <= OWN_SEEDS; ++seed) {
      const std::vector<Model::Result> own = ModelAt(make_model(seed * 32), pixels);
      for (size_t soft = 0; soft < SOFTNESS.size(); ++soft) {
        size_t off = 0;
        for (size_t place = 0; place < pixels.size(); ++place) off += (std::abs(int(own[place].codes[soft]) - int(nominal[place].codes[soft])) > 1) ? 1 : 0;
        own_off[soft] = std::max(own_off[soft], off);
      }
    }
    for (uint32_t seed = 0; seed < SEARCH_SEEDS; ++seed) search.push_back(make_model(1024 + seed));  // under Arithmetic::MIXED
  }

  // B2's bar for the count: the most of the model's own, with three standard deviations of a count beside it.
  double OffBar(int soft) const { return double(own_off[soft]) + 3.0 * std::sqrt(double(own_off[soft])) + 3.0; }
};

struct Agreement {
  size_t off = 0;          // pixels more than 1 code from the CPU's steps
  size_t impossible = 0;   // of them: within 1 code of the steps under none of the permitted arithmetics searched
  size_t moved = 0;        // B3: no blocker in the steps, Softness 0, and not the march's own code
  size_t moved_impossible = 0;  // of them: no permitted arithmetic finds a blocker and that code
  int largest = 0;
  bool searched_all = true;  // else: SEARCH_MOST of them, spread (a wrong pass)
};

// `code_at(pixel)`: the code judged.
template <typename CodeAt>
Agreement Compare(const Reference& reference, const Frame& frame, int soft, const CodeAt& code_at) {
  Agreement agreement;
  Pixels apart;  // places
  for (size_t place = 0; place < reference.pixels.size(); ++place) {
    const uint32_t index = reference.pixels[place];
    const int difference = std::abs(int(code_at(index)) - int(reference.nominal[place].codes[soft]));
    const bool moved = SOFTNESS[soft] == 0.f && !reference.nominal[place].blocker && code_at(index) != frame.occlusion[index];
    agreement.largest = std::max(agreement.largest, difference);
    agreement.off += (difference > 1) ? 1 : 0;
    agreement.moved += moved ? 1 : 0;
    if (difference > 1 || moved) apart.push_back(uint32_t(place));
  }
  if (double(agreement.off) > reference.OffBar(soft) && apart.size() > SEARCH_MOST) {
    agreement.searched_all = false;
    for (size_t place = 0; place < SEARCH_MOST; ++place) apart[place] = apart[place * apart.size() / SEARCH_MOST];
    apart.resize(SEARCH_MOST);
  }
  const auto is_moved = [&](uint32_t place) {
    const uint32_t index = reference.pixels[place];
    return SOFTNESS[soft] == 0.f && !reference.nominal[place].blocker && code_at(index) != frame.occlusion[index];
  };
  const auto gives = [&](const Model& model, uint32_t place) {
    const Model::Result result = model.At(reference.pixels[place]);
    return std::abs(int(result.codes[soft]) - int(code_at(reference.pixels[place]))) <= 1 && (result.blocker || !is_moved(place));
  };
  std::vector<std::atomic<bool>> possible(apart.size());
  ParallelRows([&](int at) { possible[size_t(at)] = std::ranges::any_of(reference.search, [&](const Model& model) { return gives(model, apart[size_t(at)]); }); },
               int(apart.size()));
  if (size_t(std::ranges::count_if(possible, [](const std::atomic<bool>& found) { return !found; })) <= LONG_SEARCH_MOST) {
    for (size_t at = 0; at < apart.size(); ++at) {
      if (possible[at]) continue;
      ParallelRows(
          [&](int block) {
            for (uint32_t seed = SEARCH_SEEDS + (uint32_t(block) * 256u); seed < SEARCH_SEEDS + ((uint32_t(block) + 1u) * 256u) && !possible[at]; ++seed) {
              if (gives(reference.model(1024 + seed), apart[at])) possible[at] = true;
            }
          },
          int((LONG_SEARCH_SEEDS - SEARCH_SEEDS) / 256u));
    }
  }
  for (size_t at = 0; at < apart.size(); ++at) {
    if (possible[at]) continue;
    agreement.impossible += (std::abs(int(code_at(reference.pixels[apart[at]])) - int(reference.nominal[apart[at]].codes[soft])) > 1) ? 1 : 0;
    agreement.moved_impossible += is_moved(apart[at]) ? 1 : 0;
  }
  return agreement;
}

// The planted faults (run.ps1's fault_<index>.cso: sss_soft.hlsli with one line changed), C0, 2.0 degrees, Softness 0. A tap off the
// screen needs the low sun: under S40 no blocker of these scenes lies so near an edge.
struct Fault {
  const char* what;
  const char* sun;
  char scene;
  const char* bar;
};
constexpr std::array<Fault, 4> FAULTS = {{{"the search without its first tap", "S40", 'L', "B2"},
                                          {"the filter 2 % wider", "S40", 'B', "B2"},
                                          {"a tap off the screen counts as the pixel's own", "S5", 'L', "B2p"},
                                          {"no blocker: a filter of 1 pixel", "S40", 'L', "B3"}}};

std::string Describe(const Reference& reference, int soft, const Agreement& agreement) {
  char text[300];
  std::snprintf(text, sizeof(text), "%zu of %zu judged pixels over 1 code off (at most %.1f; the steps' own under a permitted arithmetic %zu), largest %d codes, %zu of them no permitted arithmetic gives%s",
                agreement.off, reference.pixels.size(), reference.OffBar(soft), reference.own_off[soft], agreement.largest, agreement.impossible,
                agreement.searched_all ? "" : " (200 searched)");
  return text;
}

bool InPenumbra(float value) { return value > 0.05f && value < 0.95f; }
bool Between(float value) { return value > 0.02f && value < 0.98f; }

// A grey crop (PGM) of a value image for the eye: 1280 x 720 around the screen's centre, or from the column `left`.
constexpr int CROP_W = 1280;
constexpr int CROP_H = 720;
void WriteCrop(const std::filesystem::path& path, const std::vector<float>& values, int left = (WIDTH - CROP_W) / 2) {
  std::ofstream file(path, std::ios::binary);
  file << "P5\n" << CROP_W << " " << CROP_H << "\n255\n";
  for (int y = (HEIGHT - CROP_H) / 2; y < (HEIGHT + CROP_H) / 2; ++y) {
    for (int x = left; x < left + CROP_W; ++x) {
      file.put(char(255 - Unorm8(values[size_t(y) * WIDTH + x])));
    }
  }
}

std::vector<float> Values(const std::vector<uint8_t>& codes) {
  std::vector<float> values(codes.size());
  std::transform(codes.begin(), codes.end(), values.begin(), [](uint8_t code) { return code / 255.f; });
  return values;
}

// --time: each scene at 2.0 degrees, Softness 0 (S40, C0): the pass and the form before in turns (the order swapped every
// round), `warm` rounds unmeasured, then `rounds` measured, each a block of 16 back-to-back dispatches between two
// timestamps in a disjoint query (the GPU never idles inside it); the median ms a dispatch of each, the ratio, and each
// form's two halves' medians (A / A). No bar: the cost is reported.
void Time(const Gpu& gpu, ID3D11ComputeShader* pcss, ID3D11ComputeShader* before, const std::vector<Scene>& scenes, const Pose& pose, int warm,
          int rounds) {
  constexpr int BLOCK = 16;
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
    for (int dispatch = 0; dispatch < BLOCK; ++dispatch) Dispatch(gpu, shader, inputs);
    gpu.context->End(end.Get());
    gpu.context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    uint64_t first = 0;
    uint64_t last = 0;
    while (gpu.context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK) std::this_thread::yield();
    while (gpu.context->GetData(start.Get(), &first, sizeof(first), 0) != S_OK) std::this_thread::yield();
    while (gpu.context->GetData(end.Get(), &last, sizeof(last), 0) != S_OK) std::this_thread::yield();
    return clock.Disjoint ? std::numeric_limits<double>::quiet_NaN() : double(last - first) * 1000.0 / double(clock.Frequency) / BLOCK;
  };
  const auto median = [](std::vector<double> values) {
    std::erase_if(values, [](double value) { return std::isnan(value); });
    if (values.empty()) return std::numeric_limits<double>::quiet_NaN();
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values[values.size() / 2];
  };
  for (const Scene& scene : scenes) {
    const Frame frame = Trace(scene, pose, SUN, 2.f);
    const Inputs inputs = Upload(gpu, frame, pose, SUN, 2.f, 0.f);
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
    std::printf("TIME %s (2.0 degrees, Softness 0, 3840 x 2160, blocks of %d): sss_soft_pcss %.4f ms (halves %.4f / %.4f), sss_soft %.4f ms (halves %.4f / %.4f), ratio %.3f\n",
                scene.name, BLOCK, median(pcss_ms), half(pcss_ms, false), half(pcss_ms, true), median(before_ms), half(before_ms, false),
                half(before_ms, true), median(pcss_ms) / median(before_ms));
  }
}

// --march (R-2391): the add-on's own march in front of the pass, instead of the ideal one: sss_setup, sss_bend_extended_find with the
// add-on's defaults, then sss_soft_pcss at Softness 0. The arms (run.ps1's march_<arm>_<length>.cso): FIRST the shipped march, whose blocker
// is its first shadowing sample; LAST its last one, nearest the light (BEND_SSS_FIND_LAST), as the depth of the paper's shadow map; LAST
// without the block skip; two planted faults (at 240 samples).
constexpr std::array<const char*, 5> MARCH_ARMS = {"first", "last", "last_noskip", "fault_first", "fault_fade"};
constexpr std::array<int, 2> MARCH_LENGTHS = {240, 1920};
constexpr std::array<const char*, 4> MARCH_FORMS = {"FIRST", "LAST", "ideal first", "ideal nearest"};

struct MarchShaders {
  ComPtr<ID3D11ComputeShader> setup;
  std::array<std::array<ComPtr<ID3D11ComputeShader>, MARCH_ARMS.size()>, MARCH_LENGTHS.size()> arms;
};

struct Marched {
  Inputs inputs;  // the pass's, with the march's occlusion and penumbra
  std::vector<uint8_t> occlusion;
  std::vector<uint16_t> penumbra;
};

template <typename Texel>
std::vector<Texel> ReadTexture(const Gpu& gpu, ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  std::vector<Texel> result(size_t(WIDTH) * HEIGHT);
  ComPtr<ID3D11Texture2D> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (SUCCEEDED(gpu.device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) {
    gpu.context->CopyResource(staging.Get(), texture);
    if (SUCCEEDED(gpu.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      for (int y = 0; y < HEIGHT; ++y) {
        std::memcpy(result.data() + size_t(y) * WIDTH, static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, WIDTH * sizeof(Texel));
      }
      gpu.context->Unmap(staging.Get(), 0);
      return result;
    }
  }
  std::printf("  setup FAIL: a march's read back\n");
  ++failures;
  return result;
}

// screen_space_shadows.hpp's sss_setup, clears and march (its bindings) over `inputs`' depth.
Marched March(const Gpu& gpu, ID3D11ComputeShader* setup, ID3D11ComputeShader* march, const Inputs& inputs) {
  constexpr UINT DISPATCH_COUNT = 8;
  Marched marched = {.inputs = inputs};
  std::array<ComPtr<ID3D11Texture2D>, 2> textures;  // the occlusion, the penumbra
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> texture_views;
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11Buffer> parameters;
  ComPtr<ID3D11UnorderedAccessView> arguments_view;
  ComPtr<ID3D11UnorderedAccessView> parameters_view;
  ComPtr<ID3D11ShaderResourceView> parameters_input;
  ComPtr<ID3D11SamplerState> border;
  const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = DISPATCH_COUNT * 12, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                            .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                                .Buffer = {.NumElements = DISPATCH_COUNT * 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  const D3D11_BUFFER_DESC parameters_desc = {.ByteWidth = (1 + DISPATCH_COUNT) * 16, .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
                                             .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  // Past the screen the far depth.
  const D3D11_SAMPLER_DESC border_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .BorderColor = {1.f, 1.f, 1.f, 1.f}, .MaxLOD = D3D11_FLOAT32_MAX};
  bool made = SUCCEEDED(gpu.device->CreateBuffer(&arguments_desc, nullptr, arguments.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateUnorderedAccessView(arguments.Get(), &arguments_view_desc, arguments_view.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateBuffer(&parameters_desc, nullptr, parameters.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateUnorderedAccessView(parameters.Get(), nullptr, parameters_view.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateShaderResourceView(parameters.Get(), nullptr, parameters_input.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateSamplerState(&border_desc, border.GetAddressOf()));
  for (size_t index = 0; index < textures.size() && made; ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                       .Format = (index == 0) ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R16_FLOAT, .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
    made = SUCCEEDED(gpu.device->CreateTexture2D(&desc, nullptr, textures[index].GetAddressOf()))
           && SUCCEEDED(gpu.device->CreateUnorderedAccessView(textures[index].Get(), nullptr, texture_views[index].GetAddressOf()))
           && SUCCEEDED(gpu.device->CreateShaderResourceView(textures[index].Get(), nullptr, marched.inputs.views[1 + index].ReleaseAndGetAddressOf()));
  }
  if (!made) {
    std::printf("  setup FAIL: the march's resources\n");
    ++failures;
    return marched;
  }

  gpu.context->ClearState();
  constexpr std::array<FLOAT, 4> ZEROS = {};
  for (const auto& view : texture_views) gpu.context->ClearUnorderedAccessViewFloat(view.Get(), ZEROS.data());
  ID3D11Buffer* constants[] = {inputs.camera.Get(), inputs.lighting.Get(), inputs.settings.Get(), nullptr, inputs.extended.Get()};
  gpu.context->CSSetConstantBuffers(0, 5, constants);
  ID3D11UnorderedAccessView* list_views[] = {arguments_view.Get(), parameters_view.Get()};
  gpu.context->CSSetUnorderedAccessViews(0, 2, list_views, nullptr);
  gpu.context->CSSetShader(setup, nullptr, 0);
  gpu.context->Dispatch(1, 1, 1);
  ID3D11UnorderedAccessView* march_views[] = {texture_views[0].Get(), texture_views[1].Get()};
  gpu.context->CSSetUnorderedAccessViews(0, 2, march_views, nullptr);
  ID3D11ShaderResourceView* march_inputs[] = {inputs.views[0].Get(), parameters_input.Get()};
  gpu.context->CSSetShaderResources(0, 2, march_inputs);
  gpu.context->CSSetSamplers(0, 1, border.GetAddressOf());
  gpu.context->CSSetShader(march, nullptr, 0);
  for (uint32_t index = 0; index < DISPATCH_COUNT; ++index) {
    const std::array<uint32_t, 4> dispatch = {index, 0, 0, 0};  // its index, not the light mode
    const ComPtr<ID3D11Buffer> dispatch_constants = Constants(gpu, dispatch.data(), sizeof(dispatch));
    gpu.context->CSSetConstantBuffers(3, 1, dispatch_constants.GetAddressOf());
    gpu.context->DispatchIndirect(arguments.Get(), index * 12);
  }
  gpu.context->ClearState();
  marched.occlusion = ReadTexture<uint8_t>(gpu, textures[0].Get());
  marched.penumbra = ReadTexture<uint16_t>(gpu, textures[1].Get());
  return marched;
}

// The pass's codes over `inputs`.
std::vector<uint8_t> Softened(const Gpu& gpu, ID3D11ComputeShader* pcss, const Inputs& inputs) {
  Dispatch(gpu, pcss, inputs);
  return ReadBack(gpu, inputs);
}

// The ideal march's penumbra from the surface nearest the sun (the paper's shadow map, ShadowMapAbove) instead of the ray's first blocker.
void NearestTheSun(const Scene& scene, const Pose& pose, const Vector& sun, float disk_degrees, Frame* frame) {
  const float tan_half = std::tan(0.5f * disk_degrees * PI / 180.f);
  ParallelRows([&](int y) {
    for (int x = 0; x < WIDTH; ++x) {
      const size_t index = size_t(y) * WIDTH + x;
      if (frame->occlusion[index] == 0) continue;
      Vector position = {};
      Vector normal = {};
      const float view_z = PrimaryHit(scene, pose, x, y, &position, &normal);
      const float radius = ShadowMapAbove(scene, Add(position, Scale(normal, 1e-3f)), sun) * tan_half * 0.5f * HEIGHT * P11 / view_z;
      frame->penumbra[index] = DirectX::PackedVector::XMConvertFloatToHalf(std::min(radius, SOFT_RADIUS));
    }
  });
}

// One cell of --march: a sun, a camera, a scene and a disk. Its bars were written before any data (R-2391).
struct MarchCell {
  std::string sun;
  std::string camera;
  char scene;
  float disk;
};

struct MarchTotals {
  size_t fade_differs = 0;   // the planted fault_fade's pixels with another blocker than LAST's
  size_t fade_nearer = 0;    // of them: a nearer one
  bool first_gains = true;   // S88's box: FIRST passes B4 everywhere
  bool last_lower = true;    // and LAST's error is below FIRST's everywhere
};

// One cell's bars at each length. `penumbra`: the pixels traced.
void JudgeMarch(const MarchCell& cell, int length, const Frame& frame, const Pixels& penumbra, const std::array<const std::vector<uint8_t>*, MARCH_FORMS.size()>& forms,
                const std::vector<uint8_t>& march, MarchTotals* totals) {
  size_t truth_penumbra = 0;
  std::array<size_t, MARCH_FORMS.size()> form_penumbra = {};
  std::array<double, MARCH_FORMS.size()> error = {};
  double hard_error = 0.0;
  size_t counted = 0;
  for (const uint32_t index : penumbra) {
    if (frame.surface[index] == 0 || frame.grazed[index] != 0) continue;
    const float truth = frame.truth[index];
    const float hard = march[index] / 255.f;
    truth_penumbra += InPenumbra(truth) ? 1 : 0;
    std::array<float, MARCH_FORMS.size()> values = {};
    for (size_t form = 0; form < forms.size(); ++form) {
      values[form] = (*forms[form])[index] / 255.f;
      form_penumbra[form] += InPenumbra(values[form]) ? 1 : 0;
    }
    if (!Between(truth) && !Between(hard) && !Between(values[0]) && !Between(values[1])) continue;
    ++counted;
    hard_error += std::fabs(hard - truth);
    for (size_t form = 0; form < forms.size(); ++form) error[form] += std::fabs(values[form] - truth);
  }
  const bool judged = truth_penumbra >= 1000;
  std::array<double, MARCH_FORMS.size()> ratio = {};
  for (size_t form = 0; form < forms.size(); ++form) {
    ratio[form] = double(form_penumbra[form]) / double(std::max<size_t>(truth_penumbra, 1));
    error[form] /= double(std::max<size_t>(counted, 1));
  }
  hard_error /= double(std::max<size_t>(counted, 1));
  const auto width_passes = [&](size_t form) { return ratio[form] >= 0.6 && ratio[form] <= 1.6; };
  const auto error_passes = [&](size_t form) { return error[form] < hard_error; };
  std::printf("CELL %s %s %c %.1f length %d truth %zu counted %zu ratio %.3f %.3f %.3f %.3f error %.4f %.4f %.4f %.4f march %.4f%s\n", cell.sun.c_str(), cell.camera.c_str(),
              cell.scene, cell.disk, length, truth_penumbra, counted, ratio[0], ratio[1], ratio[2], ratio[3], error[0], error[1], error[2], error[3], hard_error,
              judged ? "" : " (under 1000 truth penumbra pixels)");
  char detail[300];
  const std::string name = cell.sun + " " + cell.camera + " " + cell.scene + ((cell.disk == 2.f) ? " 2.0" : " 0.5") + " length " + std::to_string(length);
  if (cell.sun == "S88" && cell.scene == 'B' && cell.disk == 2.f) {
    std::snprintf(detail, sizeof(detail), "%s: B4 %.3f in [0.6, 1.6] (FIRST %.3f), error %.4f (FIRST %.4f)", name.c_str(), ratio[1], ratio[0], error[1], error[0]);
    Check(judged && width_passes(1), "BAR 1", detail);
    totals->first_gains = totals->first_gains && width_passes(0);
    totals->last_lower = totals->last_lower && error[1] < error[0];
  }
  if (judged) {
    std::snprintf(detail, sizeof(detail), "%s: B4 %.3f -> %.3f, B5 %.4f -> %.4f (march %.4f)", name.c_str(), ratio[0], ratio[1], error[0], error[1], hard_error);
    Check((cell.disk != 2.f || !width_passes(0) || width_passes(1)) && (!error_passes(0) || error_passes(1)), "BAR 2", detail);
  }
  if ((cell.sun == "S40" || (cell.sun == "S88" && (cell.scene == 'P' || cell.scene == 'B'))) && counted >= 1000) {
    std::snprintf(detail, sizeof(detail), "%s: error %.4f -> %.4f (at most + 0.005)", name.c_str(), error[0], error[1]);
    Check(error[1] <= error[0] + 0.005, "BAR 3", detail);
  }
  if (cell.sun == "S88" && cell.scene == 'E') {
    std::printf("  BAR 4 (no bar) %s: the wall's error %.4f -> %.4f%s\n", name.c_str(), error[0], error[1], (error[1] > error[0] + 0.02) ? ": grown by more than 0.02, ATN's picture pair" : "");
  }
}

int JudgeMarches(const Gpu& gpu, ID3D11ComputeShader* pcss, const std::filesystem::path& folder, const std::filesystem::path& out_folder,
                 const std::vector<std::pair<const char*, Vector>>& suns, const std::vector<Pose>& cameras, const std::vector<Scene>& scenes) {
  const auto load = [&](const std::string& name, ComPtr<ID3D11ComputeShader>* shader) {
    const std::vector<char> bytes = ReadFile(folder / (name + ".cso"));
    if (SUCCEEDED(gpu.device->CreateComputeShader(bytes.data(), bytes.size(), nullptr, shader->GetAddressOf()))) return;
    std::printf("setup FAIL: %s.cso\n", name.c_str());
    ++failures;
  };
  MarchShaders shaders;
  load("march_setup", &shaders.setup);
  for (size_t length = 0; length < MARCH_LENGTHS.size(); ++length) {
    for (size_t arm = 0; arm < ((length == 0) ? MARCH_ARMS.size() : 3); ++arm) load(std::string("march_") + MARCH_ARMS[arm] + "_" + std::to_string(MARCH_LENGTHS[length]), &shaders.arms[length][arm]);
  }
  if (failures != 0) return 1;
  std::printf("CELL sun camera scene disk length, then ratio (B4) and error (B5) of: FIRST, LAST, ideal first, ideal nearest; the march's own error\n");
  MarchTotals totals;
  for (const auto& [sun_name, sun] : suns) {
    for (const Pose& pose : cameras) {
      for (const Scene& scene : scenes) {
        const bool plank_alone = &pose == &cameras[3];  // K10
        if (plank_alone && !(std::string(sun_name) == "S5" && scene.name[0] == 'P')) continue;
        for (const float disk : {2.f, 0.5f}) {
          const MarchCell cell = {.sun = sun_name, .camera = std::string(pose.name).substr(0, 2), .scene = scene.name[0], .disk = disk};
          const std::string name = cell.sun + " " + cell.camera + " " + cell.scene + ((disk == 2.f) ? " 2.0" : " 0.5");
          Frame frame = Trace(scene, pose, sun, disk);
          const std::vector<uint8_t> ideal_first = Softened(gpu, pcss, Upload(gpu, frame, pose, sun, disk, 0.f));
          NearestTheSun(scene, pose, sun, disk, &frame);
          const std::vector<uint8_t> ideal_nearest = Softened(gpu, pcss, Upload(gpu, frame, pose, sun, disk, 0.f));
          std::array<std::array<Marched, 2>, MARCH_LENGTHS.size()> marched;
          std::array<std::array<std::vector<uint8_t>, 2>, MARCH_LENGTHS.size()> codes;
          std::vector<const std::vector<uint8_t>*> outputs = {&ideal_first, &ideal_nearest};
          for (size_t length = 0; length < MARCH_LENGTHS.size(); ++length) {
            const Inputs inputs = Upload(gpu, frame, pose, sun, disk, 0.f, float(MARCH_LENGTHS[length]));
            for (size_t arm = 0; arm < 2; ++arm) {
              marched[length][arm] = March(gpu, shaders.setup.Get(), shaders.arms[length][arm].Get(), inputs);
              codes[length][arm] = Softened(gpu, pcss, marched[length][arm].inputs);
              outputs.push_back(&codes[length][arm]);
            }
            outputs.push_back(&marched[length][0].occlusion);
            const Marched& first = marched[length][0];
            const Marched& last = marched[length][1];
            const std::string at = name + " length " + std::to_string(MARCH_LENGTHS[length]);
            size_t blockers = 0;
            size_t moved = 0;
            size_t nearer = 0;
            size_t other_set = 0;
            for (size_t index = 0; index < first.penumbra.size(); ++index) {
              blockers += (first.penumbra[index] != 0) ? 1 : 0;
              moved += (first.penumbra[index] != last.penumbra[index]) ? 1 : 0;
              nearer += (last.penumbra[index] < first.penumbra[index]) ? 1 : 0;  // halves >= 0 order as their bits
              other_set += ((first.penumbra[index] != 0) != (last.penumbra[index] != 0)) ? 1 : 0;
            }
            std::printf("MARCH %s: %zu pixels with a blocker, LAST another one on %zu, a nearer one on %zu\n", at.c_str(), blockers, moved, nearer);
            Check(first.occlusion == last.occlusion, "W1", at + ": both arms' occlusion byte for byte");
            const Marched no_skip = March(gpu, shaders.setup.Get(), shaders.arms[length][2].Get(), inputs);
            Check(no_skip.penumbra == last.penumbra && no_skip.occlusion == last.occlusion, "W2", at + ": LAST without the block skip byte for byte");
            Check(other_set == 0, "W3", at + ": " + std::to_string(other_set) + " pixels with a blocker in one arm alone (0)");
            if (length != 0) continue;
            Check(March(gpu, shaders.setup.Get(), shaders.arms[0][3].Get(), inputs).penumbra == first.penumbra, "W4", at + ": the first sample put back gives FIRST byte for byte");
            const Marched fade = March(gpu, shaders.setup.Get(), shaders.arms[0][4].Get(), inputs);
            for (size_t index = 0; index < fade.penumbra.size(); ++index) {
              totals.fade_differs += (fade.penumbra[index] != last.penumbra[index]) ? 1 : 0;
              totals.fade_nearer += (fade.penumbra[index] < last.penumbra[index]) ? 1 : 0;
            }
          }
          const Pixels penumbra = PenumbraPixels(scene, pose, sun, disk, outputs, &frame);
          for (size_t length = 0; length < MARCH_LENGTHS.size(); ++length) {
            JudgeMarch(cell, MARCH_LENGTHS[length], frame, penumbra, {&codes[length][0], &codes[length][1], &ideal_first, &ideal_nearest}, marched[length][0].occlusion, &totals);
          }
          if (cell.sun == "S88" && cell.camera == "C0" && disk == 2.f && (cell.scene == 'B' || cell.scene == 'E')) {
            const std::string stem = std::string("march_") + cell.scene + "_S88";
            const int left = (cell.scene == 'E') ? 0 : ((WIDTH - CROP_W) / 2);
            WriteCrop(out_folder / (stem + "_first.pgm"), Values(codes[0][0]), left);
            WriteCrop(out_folder / (stem + "_last.pgm"), Values(codes[0][1]), left);
            WriteCrop(out_folder / (stem + "_ideal_nearest.pgm"), Values(ideal_nearest), left);
            WriteCrop(out_folder / (stem + "_march.pgm"), Values(marched[0][0].occlusion), left);
            WriteCrop(out_folder / (stem + "_truth.pgm"), frame.truth, left);
          }
          std::fflush(stdout);
        }
      }
    }
  }
  Check(totals.fade_differs != 0, "W5", "planted: fade_out left out of the choice must change the blockers; pixels " + std::to_string(totals.fade_differs) + ", a nearer one on "
                                            + std::to_string(totals.fade_nearer));
  std::printf("S88 box: FIRST passes B4 %s, LAST's error is below FIRST's %s\n", totals.first_gains ? "in every cell" : "not in every cell", totals.last_lower ? "in every cell" : "not in every cell");
  Check(!totals.first_gains || totals.last_lower, "BAR 1b", "where FIRST passes bar 1 too, LAST's error has to be lower in every cell of S88's box");
  return (failures == 0) ? 0 : 1;
}

}  // namespace

// tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <basis.cso> <basis_control.cso> <sss_soft.hlsli> <out folder> [--time | --time-dry | --march]
// --time: Time on the hardware GPU (run.ps1 -Step time, under an exclusive GPU lock ticket); --time-dry: its dry run on
// The dry run (scene B, 1 + 2 rounds, the numbers meaningless).
int main(int argc, char** argv) {
  const std::string mode = (argc == 8) ? argv[7] : "";
  if ((argc != 7 && argc != 8) || (argc == 8 && mode != "--time" && mode != "--time-dry" && mode != "--model" && mode != "--faults-full" && mode != "--march")) {
    std::printf("tests.exe <sss_soft_pcss.cso> <sss_soft.cso> <basis.cso> <basis_control.cso> <sss_soft.hlsli> <out folder> [--time | --time-dry | --march]\n");
    return 2;
  }
  const auto started = std::chrono::steady_clock::now();
  const std::filesystem::path out_folder = argv[6];
  std::filesystem::create_directories(out_folder);

  std::printf("B1 the disks (sss_soft.hlsli)\n");
  std::ifstream header(argv[5]);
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

  Gpu gpu;
  const auto adapter = (mode == "--model") ? nullptr : tw_test::Adapter();
  if (mode != "--model" && (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                           gpu.device.GetAddressOf(), nullptr, gpu.context.GetAddressOf())))) {
    std::printf("setup FAIL: no device\n");
    return 1;
  }
  std::array<ComPtr<ID3D11ComputeShader>, 4> shaders;  // the pass, the form before, R1's probe, its CONTROL
  for (size_t index = 0; index < shaders.size() && mode != "--model"; ++index) {
    const std::vector<char> bytes = ReadFile(argv[index + 1]);
    if (FAILED(gpu.device->CreateComputeShader(bytes.data(), bytes.size(), nullptr, shaders[index].GetAddressOf()))) {
      std::printf("setup FAIL: the cso %s\n", argv[index + 1]);
      return 1;
    }
  }
  std::array<ComPtr<ID3D11ComputeShader>, FAULTS.size()> faults;
  for (size_t index = 0; index < faults.size() && mode != "--model"; ++index) {
    const std::filesystem::path path = std::filesystem::path(argv[1]).parent_path() / ("fault_" + std::to_string(index) + ".cso");
    const std::vector<char> bytes = ReadFile(path);
    if (FAILED(gpu.device->CreateComputeShader(bytes.data(), bytes.size(), nullptr, faults[index].GetAddressOf()))) {
      std::printf("setup FAIL: the cso %s\n", path.string().c_str());
      return 1;
    }
  }
  ID3D11ComputeShader* pcss = shaders[0].Get();
  ID3D11ComputeShader* before = shaders[1].Get();

  const std::vector<Scene> scenes = {
      {.name = "P plank", .boxes = {{{-1.f, 1.f, 6.f}, {0.f, 1.05f, 9.f}}}},
      {.name = "L pole", .boxes = {{{POLE_X - 0.1f, 0.f, POLE_Z - 0.1f}, {POLE_X + 0.1f, POLE_HEIGHT, POLE_Z + 0.1f}}}},
      {.name = "B box, pole, step",
       .boxes = {{{-1.5f, 0.f, 5.f}, {-0.5f, 0.6f, 6.f}}, {{-0.2f, 0.f, 8.4f}, {0.f, 3.f, 8.6f}}, {{0.3f, 0.f, 8.f}, {2.5f, 0.3f, 10.f}}}},
      {.name = "E wall at the left edge", .boxes = {{{-7.f, 0.f, 5.f}, {-4.6f, 1.8f, 5.4f}}}},
  };
  const std::vector<Pose> cameras = {MakePose("C0 yaw 0 pitch 25", 0.f, 25.f), MakePose("C1 yaw -15 pitch 25", -15.f, 25.f),
                                     MakePose("C2 yaw -10 pitch 40", -10.f, 40.f), MakePose("C3 yaw -126 pitch 20", -126.f, 20.f)};
  if (mode == "--time") {
    Time(gpu, pcss, before, scenes, cameras[0], 10, 30);
    return (failures == 0) ? 0 : 1;
  }
  if (mode == "--time-dry") {
    Time(gpu, pcss, before, {scenes[2]}, cameras[0], 1, 2);
    std::printf("TIME DRY RUN done (the numbers mean nothing)\n");
    return (failures == 0) ? 0 : 1;
  }

  const std::vector<std::pair<const char*, Vector>> suns = {
      {"S40", SUN}, {"S88", SunAt(88.f)},
      {"S5", Normalize({std::sin(20.f * PI / 180.f) * std::cos(5.f * PI / 180.f), std::sin(5.f * PI / 180.f), std::cos(20.f * PI / 180.f) * std::cos(5.f * PI / 180.f)})}};
  if (mode == "--march") {
    const int result = JudgeMarches(gpu, pcss, std::filesystem::path(argv[1]).parent_path(), out_folder, suns, cameras, scenes);
    std::printf("%s: %d bars failed; %.0f s\n", (result == 0) ? "PASS" : "FAILED", failures, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
    return result;
  }

  if (mode != "--model") std::printf("R1 the light view's axes against the camera (basis.cso; R1c: 50a59ee90's files)\n");
  if (mode != "--model") {
    std::vector<Pose> poses;
    for (const float pitch : {25.f, 45.f}) {
      for (const float yaw : {0.f, 10.f, 12.f, 45.f, 90.f, 180.f, 300.f, 350.f}) poses.push_back(MakePose("", yaw, pitch));
    }
    const Frame frame = Trace(scenes[0], cameras[0], SUN, 2.f);
    Inputs inputs = Upload(gpu, frame, cameras[0], SUN, 2.f, 0.f);
    bool control_failed = false;
    for (const auto& [label, sun] : {std::pair{"S40 (39.5 degrees)", SUN}, std::pair{"60 degrees", SunAt(60.f)}, std::pair{"70 degrees", SunAt(70.f)},
                                     std::pair{"88 degrees (the second up axis)", SunAt(88.f)}}) {
      const float apart = BasisApart(gpu, shaders[2].Get(), &inputs, poses, sun);
      const float control = BasisApart(gpu, shaders[3].Get(), &inputs, poses, sun);
      control_failed = control_failed || !(control <= 1e-5f);
      char detail[200];
      std::snprintf(detail, sizeof(detail), "sun %s, %zu poses: the GPU's axes in world at most %.3g from the lookAt's (<= 1e-5); 50a59ee90's %.3g",
                    label, poses.size(), apart, control);
      Check(apart <= 1e-5f, "R1", detail);
    }
    Check(control_failed, "R1c", "CONTROL 50a59ee90's axes (must fail R1 under some sun)");
  }

  bool control_failed_everywhere = true;
  for (const auto& [sun_name, sun] : suns) {
    for (const Pose& pose : cameras) {
      for (const Scene& scene : scenes) {
        // K10: C3 for S5's plank alone (its shadow lies behind C0-C2).
        if (&pose == &cameras[3] && !(std::string(sun_name) == "S5" && scene.name[0] == 'P')) continue;
        for (const float disk : {2.f, 0.5f}) {
          if (mode == "--faults-full" && !(std::string(sun_name) != "S88" && &pose == &cameras[0] && disk == 2.f)) continue;
          Frame frame = Trace(scene, pose, sun, disk);
          const auto make_model = [&](uint32_t seed) { return Model(frame, pose, sun, search, filter, disk, seed); };
          const Reference reference(JudgedPixels(frame, false), make_model);
          if (mode == "--model") {
            // The bars' proof, no GPU: one more permitted arithmetic judged as if it were the pass.
            for (const uint32_t seed : {96u, 113u, 119u, 125u}) {  // both fusings, both orders, contracted or not
              const std::vector<Model::Result> other = ModelAt(make_model(seed), reference.pixels);
              for (const int soft : {0, 1}) {
                std::vector<uint8_t> codes(frame.occlusion.size());
                for (size_t place = 0; place < other.size(); ++place) codes[reference.pixels[place]] = other[place].codes[soft];
                const Agreement own = Compare(reference, frame, soft, [&](uint32_t index) { return codes[index]; });
                std::printf("MODEL %u %s, %s, %s, %.1f degrees, Softness %.0f: %s; B3 moved %zu, impossible %zu\n", seed, sun_name, pose.name, scene.name, disk,
                            SOFTNESS[soft], Describe(reference, soft, own).c_str(), own.moved, own.moved_impossible);
              }
            }
            continue;
          }
          // Both forms at both Softness on the GPU, whole pictures.
          std::array<std::vector<uint8_t>, 2> pass_codes;
          std::array<std::vector<uint8_t>, 2> before_codes;
          for (const int soft : {0, 1}) {
            const Inputs inputs = Upload(gpu, frame, pose, sun, disk, SOFTNESS[soft]);
            Dispatch(gpu, pcss, inputs);
            pass_codes[soft] = ReadBack(gpu, inputs);
            Dispatch(gpu, before, inputs);
            before_codes[soft] = ReadBack(gpu, inputs);
            if (scene.name[0] == 'L' && disk == 2.f && soft == 0) {
              Dispatch(gpu, pcss, inputs);
              Check(ReadBack(gpu, inputs) == pass_codes[0], "B6", "a second dispatch's bytes the first's");
            }
          }
          if (&pose == &cameras[0] && disk == 2.f) {
            // Each fault in its scene: the bar it is planted for must fail. --faults-full: the bars of before 12-22 on
            // every pixel beside them (B2 >= 99.9 % within 1 code and <= 16 codes, B3 no pixel moved).
            for (size_t index = 0; index < FAULTS.size(); ++index) {
              const Fault& fault = FAULTS[index];
              if (std::string(fault.sun) != sun_name || fault.scene != scene.name[0]) continue;
              const Inputs inputs = Upload(gpu, frame, pose, sun, disk, 0.f);
              Dispatch(gpu, faults[index].Get(), inputs);
              const std::vector<uint8_t> codes = ReadBack(gpu, inputs);
              const Agreement wrong = Compare(reference, frame, 0, [&](uint32_t pixel) { return codes[pixel]; });
              const std::array<std::pair<const char*, bool>, 3> bars = {std::pair{"B2", double(wrong.off) > reference.OffBar(0)}, std::pair{"B2p", wrong.impossible != 0},
                                                                        std::pair{"B3", wrong.moved_impossible != 0}};
              std::string failed;
              bool caught = false;
              for (const auto& [bar, fails] : bars) {
                if (fails) failed += std::string(" ") + bar;
                caught = caught || (fails && std::string(fault.bar) == bar);
              }
              Check(caught, "FAULT", std::string(fault.what) + " (" + sun_name + ", scene " + scene.name[0] + ") must fail " + fault.bar + "; fails" + (failed.empty() ? " nothing" : failed) + ": "
                                         + Describe(reference, 0, wrong) + "; B3 " + std::to_string(wrong.moved) + " moved, " + std::to_string(wrong.moved_impossible) + " impossible");
              if (mode == "--faults-full") {
                const Pixels all = JudgedPixels(frame, true);
                const std::vector<Model::Result> steps = ModelAt(make_model(0), all);
                size_t within = 0;
                size_t moved = 0;
                int largest = 0;
                for (size_t pixel = 0; pixel < all.size(); ++pixel) {
                  const int difference = std::abs(int(codes[pixel]) - int(steps[pixel].codes[0]));
                  within += (difference <= 1) ? 1 : 0;
                  largest = std::max(largest, difference);
                  moved += (!steps[pixel].blocker && codes[pixel] != frame.occlusion[pixel]) ? 1 : 0;
                }
                const double share = double(within) / double(all.size());
                std::printf("  every pixel, the bars of before 12-22: %.5f %% within 1 code, largest %d codes: B2 %s; %zu moved: B3 %s\n", 100.0 * share, largest,
                            (share >= 0.999 && largest <= 16) ? "passes" : "fails", moved, (moved == 0) ? "passes" : "fails");
              }
            }
          }
          if (std::string(sun_name) == "S40" && &pose == &cameras[0] && scene.name[0] == 'L' && disk == 2.f) {
            // B2p's long search must be able to fail. The four faults leave more than LONG_SEARCH_MOST pixels and never reach it, so: the
            // pass's own codes with one pixel of its penumbra 3 codes off, 16 such pictures. At least 12 must stay without an arithmetic.
            Pixels agreed;
            for (size_t place = 0; place < reference.pixels.size(); ++place) {
              const Model::Result& steps = reference.nominal[place];
              if (steps.blocker && steps.codes[0] > 8 && steps.codes[0] < 247 && pass_codes[0][reference.pixels[place]] == steps.codes[0]) agreed.push_back(reference.pixels[place]);
            }
            size_t refused = 0;
            for (size_t picture = 0; picture < 16 && agreed.size() >= 16; ++picture) {
              const uint32_t wrong = agreed[picture * agreed.size() / 16];
              const Agreement one = Compare(reference, frame, 0, [&](uint32_t index) { return uint8_t(pass_codes[0][index] + ((index == wrong) ? 3 : 0)); });
              refused += (one.impossible != 0) ? 1 : 0;
            }
            Check(refused >= 12, "FAULT", "one pixel 3 codes off must fail B2p through the long search: " + std::to_string(refused) + " of 16 pictures (12 or more)");
          }
          if (mode == "--faults-full") continue;
          const Pixels penumbra = PenumbraPixels(scene, pose, sun, disk, {&pass_codes[0], &before_codes[0]}, &frame);
          const std::vector<float> hard = Values(frame.occlusion);
          // K9: the receivers B4 / B5 judge (a surface, not grazed) and K10: the truth's penumbra on them.
          const size_t skipped = size_t(std::ranges::count(frame.grazed, uint8_t(1)));
          size_t truth_in_view = 0;
          for (const uint32_t index : penumbra) {
            truth_in_view += (frame.surface[index] != 0 && frame.grazed[index] == 0 && InPenumbra(frame.truth[index])) ? 1 : 0;
          }
          const auto known = [&](const char* bar, double number) {
            const std::string cell = std::string(sun_name) + " " + std::string(pose.name).substr(0, 2) + " " + scene.name[0] + " " + bar;
            return disk == 2.f && std::ranges::any_of(KNOWN_FAILS, [&](const KnownFail& fail) {
                     const bool held = (std::string(bar) == "B5" ? number <= fail.number + KNOWN_ERROR_DIGIT : std::fabs(number - fail.number) <= KNOWN_DRIFT);
                     return cell == fail.cell && held;
                   });
          };
          for (const int soft : {0, 1}) {
            const float softness = SOFTNESS[soft];
            std::printf("%s, %s, %s, %.1f degrees, Softness %.0f (%zu penumbra pixels traced)\n", sun_name, pose.name, scene.name, disk, softness, penumbra.size());
            const std::vector<uint8_t>& ours = pass_codes[soft];
            const std::vector<uint8_t>& old = before_codes[soft];
            const Agreement agreement = Compare(reference, frame, soft, [&](uint32_t index) { return ours[index]; });
            Check(double(agreement.off) <= reference.OffBar(soft), "B2", "the pass against the CPU's steps: " + Describe(reference, soft, agreement));
            Check(agreement.impossible == 0, "B2p", "every one of them a permitted arithmetic's: " + std::to_string(agreement.impossible) + " not");
            const Agreement control = Compare(reference, frame, soft, [&](uint32_t index) { return old[index]; });
            const bool control_fails = double(control.off) > reference.OffBar(soft) && control.impossible != 0;
            char detail[400];
            std::snprintf(detail, sizeof(detail), "CONTROL the form before (must fail B2 and B2p): %s", Describe(reference, soft, control).c_str());
            // K10: a control with no penumbra in view proves nothing.
            if (truth_in_view >= 500) {
              control_failed_everywhere = control_failed_everywhere && control_fails;
              Check(control_fails, "B2c", detail);
            } else {
              std::printf("  NOT PROVEN B2c (the truth's penumbra in view %zu pixels, under 500): %s\n", truth_in_view, detail);
            }

            if (softness == 0.f) {
              std::snprintf(detail, sizeof(detail), "%zu judged pixels without a blocker in the steps not the march's own code, %zu of them no permitted arithmetic gives (0)",
                            agreement.moved, agreement.moved_impossible);
              Check(agreement.moved_impossible == 0, "B3", detail);

              const std::vector<float> pass = Values(ours);
              const std::vector<float> before_values = Values(old);
              // K11 / K13 (no bar): the paper's PCSS on a real map without and with PCSS+'s clamp at the march's 32 px, against
              // the truth over B5's pixels with their own in (0.02, 0.98).
              const std::array<std::vector<float>, 2> papers = {Values(PaperModel(scene, pose, sun, search, filter, disk, INF, penumbra, frame)),
                                                                Values(PaperModel(scene, pose, sun, search, filter, disk, SOFT_RADIUS, penumbra, frame))};
              size_t pass_penumbra = 0;
              double pass_error = 0.0;
              double before_error = 0.0;
              double hard_error = 0.0;
              size_t counted = 0;
              std::array<size_t, 2> paper_penumbra = {};
              std::array<double, 2> paper_error = {};
              double paper_pass_error = 0.0;
              size_t paper_counted = 0;
              for (const uint32_t index : penumbra) {
                if (frame.surface[index] == 0 || frame.grazed[index] != 0) continue;
                pass_penumbra += InPenumbra(pass[index]) ? 1 : 0;
                const bool between = Between(frame.truth[index]) || Between(pass[index]) || Between(before_values[index]) || Between(hard[index]);
                for (size_t form = 0; form < papers.size(); ++form) paper_penumbra[form] += InPenumbra(papers[form][index]) ? 1 : 0;
                if (between || Between(papers[0][index]) || Between(papers[1][index])) {
                  ++paper_counted;
                  for (size_t form = 0; form < papers.size(); ++form) paper_error[form] += std::fabs(papers[form][index] - frame.truth[index]);
                  paper_pass_error += std::fabs(pass[index] - frame.truth[index]);
                }
                if (!between) continue;
                ++counted;
                pass_error += std::fabs(pass[index] - frame.truth[index]);
                before_error += std::fabs(before_values[index] - frame.truth[index]);
                hard_error += std::fabs(hard[index] - frame.truth[index]);
              }
              const bool judged = truth_in_view >= 1000;
              const double ratio = double(pass_penumbra) / double(std::max<size_t>(truth_in_view, 1));
              if (disk == 2.f) {
                std::snprintf(detail, sizeof(detail), "penumbra pixels %zu, the truth's %zu: ratio %.3f (0.6-1.6; K9: %zu grazed pixels skipped)",
                              pass_penumbra, truth_in_view, ratio, skipped);
                if (judged) {
                  Check(ratio >= 0.6 && ratio <= 1.6, "B4", detail, known("B4", ratio));
                } else {
                  std::printf("  not judged B4 (under 1000 truth penumbra pixels): %s\n", detail);
                }
              }
              const double mean = 1.0 / double(std::max<size_t>(counted, 1));
              std::snprintf(detail, sizeof(detail),
                            "mean |v - truth| over %zu pixels: the pass %.4f, the form before %.4f (%.3f x it), the march's own %.4f (K9: %zu grazed pixels skipped)",
                            counted, pass_error * mean, before_error * mean, pass_error / before_error, hard_error * mean, skipped);
              if (judged) {
                Check(pass_error < hard_error, "B5", detail, known("B5", pass_error * mean));
              } else {
                std::printf("  not judged B5 (under 1000 truth penumbra pixels): %s\n", detail);
              }
              // K9's skipped receivers (no bar): how far the pass moves them from the march's own.
              double grazed_moved = 0.0;
              for (size_t index = 0; index < pass.size(); ++index) {
                if (frame.surface[index] != 0 && frame.grazed[index] != 0) grazed_moved += std::fabs(pass[index] - hard[index]);
              }
              std::printf("  K9 the pass against the march's own on the %zu skipped pixels: mean |difference| %.4f\n", skipped,
                          grazed_moved / double(std::max<size_t>(skipped, 1)));
              // Diagnostics, no bar: K11's paper form, and the march's pixels at the 32 px cap (Q2).
              size_t shadowed = 0;
              size_t capped = 0;
              const uint16_t cap = DirectX::PackedVector::XMConvertFloatToHalf(SOFT_RADIUS);
              for (size_t index = 0; index < pass.size(); ++index) {
                shadowed += (frame.occlusion[index] != 0) ? 1 : 0;
                capped += (frame.occlusion[index] != 0 && frame.penumbra[index] == cap) ? 1 : 0;
              }
              const double paper_mean = 1.0 / double(std::max<size_t>(paper_counted, 1));
              const double truth_count = double(std::max<size_t>(truth_in_view, 1));
              std::printf("  K11 / K13 the paper's PCSS on a real map without / with PCSS+'s clamp (32 px): penumbra pixels %zu / %zu, the truth's %zu (ratio %.3f / %.3f; the pass %.3f); mean |v - truth| over %zu: the paper %.4f / %.4f, the pass %.4f; march pixels at the cap %zu of %zu shadowed\n",
                          paper_penumbra[0], paper_penumbra[1], truth_in_view, double(paper_penumbra[0]) / truth_count, double(paper_penumbra[1]) / truth_count,
                          ratio, paper_counted, paper_error[0] * paper_mean, paper_error[1] * paper_mean, paper_pass_error * paper_mean, capped, shadowed);

              if (scene.name[0] == 'L' && disk == 2.f && std::string(sun_name) == "S40") {
                // Along the shadow from the pole's foot (the sun's direction on the ground) and across it.
                const float along_x = -sun[0];
                const float along_z = -sun[2];
                const float length = std::hypot(along_x, along_z);
                const float shadow = POLE_HEIGHT * length / sun[1];
                std::array<size_t, 2> pass_halves = {};
                std::array<size_t, 2> truth_halves = {};
                for (const uint32_t index : penumbra) {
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
              if (&pose == &cameras[0] && (disk == 2.f || std::string(sun_name) == "S5")) {
                const std::string stem = std::string(1, scene.name[0]) + "_" + sun_name + ((disk == 2.f) ? "" : "_05");
                WriteCrop(out_folder / (stem + "_paper.pgm"), papers[0]);
                WriteCrop(out_folder / (stem + "_paper_clamp.pgm"), papers[1]);
                WriteCrop(out_folder / (stem + "_pcss.pgm"), pass);
                WriteCrop(out_folder / (stem + "_before.pgm"), before_values);
                WriteCrop(out_folder / (stem + "_truth.pgm"), frame.truth);
                WriteCrop(out_folder / (stem + "_hard.pgm"), hard);
              }
            }
          }
        }
      }
    }
  }
  std::printf("%s: %d bars failed, and %d known ones%s; %.0f s\n", (failures == 0) ? "PASS" : "FAILED", failures, known_failures,
              control_failed_everywhere ? "" : " (a CONTROL passed somewhere)",
              std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
  return (failures == 0) ? 0 : 1;
}
