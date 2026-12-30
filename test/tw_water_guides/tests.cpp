// R-2405 / R-2420: what Ray Reconstruction gets for Attila's water. Two parts, on the graphics card at 3840 x 2160:
// - The hit distance (ssr_hiz.hpp OnReflectionDraw / OnReflectionDrawn, ssr_rr_hits.cs): the shipped reflection shaders
//   (ssr01, ssr00: this build's) drawn between the add-on's hooks over a planted scene (a sea with waves, five boxes, a
//   sky; the camera, the parameters and the formats of a recorded battle frame), against a double-precision ray from each
//   water pixel along the shader's own direction.
// - The guides (anti_aliasing.hpp Settings::late_guides, aa_rr_late_guides.cs): the add-on's own frame (Update, the sun
//   light draw over the bed's G-buffer, the water: planted, or the game's own water shaders drawn, the reflection pass,
//   Apply with a fake helper) at one place.
// Bars, each written before the run it judges (B1-B8 12-21, B9-B15 and B2's truth 12-22):
// B1 100 % and DLSS 50 %, the hierarchical march: of the water's finite distances whose ray meets a box, >= 99 % within 2 %
//    + 0.05 m of it; where the ray meets nothing 65504 for >= 99.9 %; of the hits that are on screen, seen there and well
//    inside the march's fades, >= 50 % finite.
// B2 the start's depth bias is taken out: the mean signed error of the hits under 3 m within 0.02 m. Truth: the ray from the
//    game's own start, 0.1 m x depth nearer the camera; the distance from the surface to where that ray hits.
//    B2b the same term alone: every finite distance within 0.009 m + 0.1 % of |start + length x direction - surface| in
//    double, from the march's own length.
// B3 the game's march: >= 99 % of its finite distances within its own acceptance (1 m) + 2 %; misses as B1; B4 too.
// B4 the half-weight rule at every drawn pixel (the weight from the hit target and the depth, in double).
// B5 the reduced-size pass (ssr00, 0.5): as B1, >= 97 %, against the rays of the 4 texels around the pixel, each its own whole
//    pixel's (reflection_pixel.hlsli). B5b our shader alone: at every pixel the distance of the texel nearest in depth, finite where
//    that has half the weight, its length less the bias (0.009 m + 0.1 %).
//    B18 (12-22) where those rays start, by the pass itself: on water within 110 m, >= 99.9 % of the texels within 0.1 cm of the
//    water's surface and 0.1 pixels of their pixel's centre.
// B6 the guides Ray Reconstruction is given: the water's normal; its roughness and albedos blended with the bed's by
//    NVIDIA's RTXPT (DenoisingGuidesBaker.hlsl:357-452), each within 2 / 255 at >= 99.9 % of the water; every other pixel the
//    sun light draw's bytes; the same without a reflection pass and after RewriteGuides (whose own values, which the rays
//    read, are the water's alone). Ray Reconstruction off: untouched. The request says a hit distance was written.
// B7 the rays' distances stay where the march drew nothing (`keep_rays`), else 65504.
// B8 as before without Ray Reconstruction: no hit target, no copy of the bed; ssr00 / ssr01 colour outputs at full size bit for
//    bit the base build's in both marches (ssr00's half size is new: B18); "off" mode's digests (the denoiser over 4 frames) the base tree's (run.ps1 compares).
// B9 B6 with the game's own water shaders: the bed's share is what their light changes by with the bed's colour; the share
//    spans < 0.1 to > 0.6; the draws' constants are overwritten after them. addon.cpp's table against their bindings.
// B10 what is drawn after the reflection pass: a matte surface of its own and no hit distance (0), at every pixel.
// B24 (12-23) every texel's hit distance, armour in five glosses (0.97, 0.5, 0.33: under 0.25; 0.31, 0: over it): the sky 65504;
//    without a reflection pass by the roughness (rr_specular.hlsli RrHitDistanceWithoutRay): 65504 under 0.25 and on water, 0
//    over it; with one the march's at every roughness (a length or 65504, never 0). 0 texels off.
//    Over 1000 lengths where the guide is over 0.25 as the march is read: water over such a bed; the armour here mirrors the sky alone.
// B11 B6 at DLSS 50 %. B11b (12-22) the same with waves of 0.2 and the refraction as it is drawn there, whole, its alpha 1 in the
//    view's left half and 0 in the right: B16's bar, the bend at alpha 1 >= 2 pixels (median).
// B13 rays on armour and the march on water in one pass (through rt_scene's hooks; full and half size): no armour pixel
//    whose nearest texel is the rays' loses their distance. B14 the game's compute stage is put back.
// B15 the write into the shared target waits for the helper's reads, and only a pass that marched does.
// B16 the bed's guides are those of the place the picture shows it at: rivers, planes and seas, the game's own shaders with waves
//    as strong as a recorded river's over a bed with detail, the refraction's alpha 0, 0.5 and 1. Truth: the place, drawn by
//    the shader itself over a picture that holds its own coordinates, in clear water. (12-22, step B: the shaders write their
//    wave's normal, PatchWaveNormal.) B9's bar over ALL the water but 16 pixels at the view's border, folded rays too; the river
//    and the sea at DLSS 50 % as well, with view_share's patch and the refraction drawn whole. A bend of >= 2 pixels (rivers
//    where alpha is 1; median; 1 at DLSS 50 %), else VOID. B17 the views of the game kept for a frame go with its device.
// B19 (12-22) PatchWaveNormal on all 18 water shaders, with and without the caustics' patch: made by the device; the lines
//    added before the bend, the temps and o1's last write apart, the disassembly is the game's line for line; the six that
//    bend nothing are refused.
// B30 (12-25) the campaign's shroud: after the reflection pass it writes a depth of its own, nearer, into the game's copy of the depth (the
//    pass's), not into the frame's: no byte of any guide changes under it, water, armour and sky.
// B20 a frame without a water draw and without a rope draw: the late pass does not run, and its run would change no byte; a
//    water draw (under Water Only too, which keeps no bed) or a rope draw alone brings it. B21 at DLSS 50 % the bed's three
//    guides are kept over the render size alone (B11 judges what is read there).
// B22 (12-22, R-2612) ssr_resolve_scene_pixel.cs through ssr_hiz.hpp's hooks: where the Reflection Denoiser reads the last
//    frame's reflection, against the place in double (the texel's centre + the way of the scene pixel it stands for): half
//    size with a still camera (the texel's own centre), and one that slid 5 cm since the last frame, at 100 % and DLSS 50 %:
//    99.9 % of the drawn texels within 0.01 of a texel, the worst within 0.1. At full size ssr_resolve.cs's places bit for bit.
// B25 (R-2757) the late guides behind whole reflections traced from the water's own surface (dlaa_bridge.hpp normals_bent): the
//    normals the helper wrote stay, at every pixel, while the water's other guides are written; without it B9's rows have the water's.
// B27 (12-25, OLD37 S1; B27 to B29 written before their data) Water Clarity's constants at 2, 4, 16 and 0.25, through water_effects.hpp's own
//    callback: a sea's absorption (1 - rgb x w of c10) is the game's over the clarity within 1e-6; a river's in the same frame each number to
//    1 / clarity within 1e-5; every other number the game's bits.
// B28 B9's bar for the battle sea with Water Clarity at 4 and at 0.5, alone and after a river's draw in the same frame: the bed's share is what
//    the sea's own shader shows under those constants.
// B29 (OLD37 S2) Water Clarity's buffer, the caustics' tile and the torches' records refused by the device: one question at the first of
//    five draws, the game's constants bound meanwhile, another after 60 frames (0.96 s) and none before, all three there once it gives them.
// F (12-25, R-2586; tests.exe ... fog | fog_gray | fog_off | fog_time <weathers.tsv>, fog.hpp; bars written before any number) the
//    battle fog over the two colour guides (aa_rr_guides_last.cs), both in the bridge's R11G11B10_FLOAT, by the bytes the helper has at the evaluation. A step
//    is one code of a channel. F1 64 weathers, 5 ways, 3 heights, Fog Strength 1 and 0.5: a CPU copy in double, at most a step off.
//    F2 T is the game's own fog draw's (A6A0F887). F3 behind a black fog that hides everything no channel is under 2^-10. F4 clear air
//    keeps its bytes. F5 ropes at their own distance, F6 water at its own, F10 the sky at the far plane (the gray arm leaves its 0.5).
//    F7 a frame without a fog draw keeps its bytes. F8 the helper gets the fogged guides, the next frame's rays (its trace request,
//    before its sun light draws, too) the others. F9 off.
//    F12 a frame whose shared paths brought what the mirrors show: the helper gets the guides without the fog and lays it itself (dlaa_helper/
//    rr_guides.hpp, tw_rr_psr): told so, with numbers by which this pass writes the very bytes it writes for the add-on; in no other frame.
//    F11 DLSS 50 %. fog_time: the pass's GPU time, no bar. Each with its planted faults ("arm", named by the bar that must catch it).
// S (12-29, R-3741; tests.exe ... fog_shine; bars written before any number) RTX Remix's roughness factor over the shine guide (Settings::
//    shine_detail), by the bytes the helper has at the evaluation, against her line in double: at most a step off, the matte guide's bytes as without
//    it, the sky 0. S1 without fog, over ground, ropes and water; S2 under the fog; S3 a frame whose shared paths brought what the mirrors show: the
//    helper is told, and lays it itself; S4 the row off, Ray Reconstruction refused (NRD cleans then) and Ray Reconstruction off: the bytes as
//    without the pass; S5 the rays' requests, before the evaluation and in the next frame, meet the guide without it; S6 DLSS 50 %. NVIDIA room:
//    none. Looked at: RTXPT's rooms, Khronos' and RTXDI's (tools\nvsdk\nv_rooms): they end in a picture, none has a guide to read back or a fog.
// B31 (12-25, R-2060) a frame whose shared paths brought the shine (a bounce request with RT_REFLECTION_UNIFIED): the lengths they left
//    stay through RewriteGuides, at every pixel, on the land and on the water (after the sun light draws' guides it writes the water alone:
//    WATER_ALONE); without that bit nothing of the last frame's paths is left anywhere, every pixel has the guides' own; the upscaler is told
//    that request's frame, and none (UINT32_MAX) after a reflections request that was refused or not whole, or without the bit.
// B32 (12-25) the normals' alpha after the late pass and the surfaces' pass behind it: water -1, what was drawn since -2 with a surface of its
//    own or without, all else 0, at every pixel.
// Must-fail arms, each printed as "arm Mx ... fails" and counted a failure when it passes: M1 65504 everywhere (B1), M2 no
// bias term (B2, B2b), M3 no half-weight rule (B4), M4 late_guides off (B6), M5 keep_rays ignored (B7), M6 the pass's scale
// ignored (B5, B5b), M7 a colour line changed in ssr01 (B8), M8 0.02 at a river (B9), M9 the bed left out (B9), M10 no
// Fresnel in its share (B9), M11 what was drawn since left out (B10), M12 the rays' texels left out (B13), M13 a texel's
// depth of pixel 2t + 1 (B13), M14 the bed at the pixel itself, M15 without the alpha (B16),
// M23 65504 at every roughness, M24 the sky 0, M26 the march's lengths left out over 0.25 (B24), M25 the guides' distances over the rays' (B13),
// M16 the alpha read where the picture would stand in a texture of the screen's size (B11b), M17 the half-size
// rays from the corner of 4 pixels, as the game has them, M18 that with the depth a quarter pixel on (B18), M19 the
// wave's normal not read, M20 the folded ray's Fresnel whole, M31 the bend not x the view's part of the texture (B16),
// M21 ssr_resolve.cs at half size, the depth at the
// texel's own number (B22, sliding), M22 the history not put back to the texel's centre (B22, still), M27 the late pass without
// LATE_BENT (B25), M29 the river's form for a sea (B27),
// M28 the sea's share from the river's constants (B28), M30 any other depth than the pass's taken for a thing drawn since (B30),
// M31 the fill without the paths' condition (B31), M32 the surfaces' pass with 0 (B32).
// TW_WATER_GUIDES_HELD (run.ps1): the tree has the shared hunks; without them B3 and the frame's bars are SKIPPED.
// tests.exe <repo root> <base csos' folder> <the game's shaders' .cso folder> [time <rounds> | frame | fog... <weathers.tsv>]   |   tests.exe off
// tables (in place of time): S7 and B9's table alone, no card.
// time: no bar, the GPU time of the three passes this adds, with water in view and without (run.ps1 -Time, alone on the GPU). frame: the frame's bars alone (B6, B9-B11, B14, B15, the hooks' B13).
#define RENODX_TW_TRACED_GI_FORM  // as the 64-bit add-on
#include <windows.h>

#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_guide_albedo.hpp"
#include "../tw_ssr_shared.hpp"
#include "./fog.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/shared.h"
#ifdef TW_WATER_GUIDES_HELD
#include "src/games/twattila/water_effects.hpp"
#endif
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Water guides test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

using Microsoft::WRL::ComPtr;
using tw_ssr_test::Must;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;
namespace ssr = twattila::ssr_hiz;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr float SKY_DISTANCE = 65504.f;

int failures = 0;

bool Bar(bool passed, bool must_fail, const std::string& text) {
  if (must_fail) {
    std::printf("%s arm %s\n", passed ? "FAIL (the arm passes)" : "PASS", text.c_str());
    failures += passed ? 1 : 0;
  } else {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
    failures += passed ? 0 : 1;
  }
  return passed;
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device mock_device;
mock::CommandList commands;

// Double vectors and matrices (row vectors, as the game's mul(v, M)).
using Vec = std::array<double, 3>;
using Matrix = std::array<std::array<double, 4>, 4>;

Vec Add(const Vec& a, const Vec& b, double scale = 1.) { return {a[0] + b[0] * scale, a[1] + b[1] * scale, a[2] + b[2] * scale}; }
double Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec Normal(const Vec& a) {
  const double length = std::sqrt(Dot(a, a));
  return {a[0] / length, a[1] / length, a[2] / length};
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) product[row][column] += a[row][k] * b[k][column];
    }
  }
  return product;
}

Matrix Inverse(Matrix a) {
  Matrix b = {};
  for (int i = 0; i < 4; ++i) b[i][i] = 1.;
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(a[row][column]) > std::abs(a[pivot][column])) pivot = row;
    }
    std::swap(a[column], a[pivot]);
    std::swap(b[column], b[pivot]);
    const double scale = 1. / a[column][column];
    for (int k = 0; k < 4; ++k) {
      a[column][k] *= scale;
      b[column][k] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = a[row][column];
      for (int k = 0; k < 4; ++k) {
        a[row][k] -= factor * a[column][k];
        b[row][k] -= factor * b[column][k];
      }
    }
  }
  return b;
}

// The camera: 7 m above the sea, 6 degrees down; the recorded frame's projection (near 1 m, no far plane: depth 1 - 1 / z).
constexpr double SCALE_X = 0.883;
constexpr double SCALE_Y = 1.57;
constexpr Vec EYE = {3., 7., -2.};
const double PITCH = 6. * 3.14159265358979 / 180.;
const Vec RIGHT = {1., 0., 0.};
const Vec FORWARD = {0., -std::sin(PITCH), std::cos(PITCH)};
const Vec UP = {0., std::cos(PITCH), std::sin(PITCH)};

Matrix View(const Vec& eye = EYE) {
  Matrix view = {};
  for (int row = 0; row < 3; ++row) view[row] = {RIGHT[row], UP[row], FORWARD[row], 0.};
  view[3] = {-Dot(eye, RIGHT), -Dot(eye, UP), -Dot(eye, FORWARD), 1.};
  return view;
}
constexpr Matrix PROJECTION = {{{SCALE_X, 0., 0., 0.}, {0., SCALE_Y, 0., 0.}, {0., 0., 1., 1.}, {0., 0., -1., 0.}}};

struct Box {
  Vec low;
  Vec high;
};
// A boat, a hull, a tower, a far hull and the coast.
constexpr std::array<Box, 5> BOXES = {{{{1., 0., 14.}, {3.5, 1.2, 17.}},
                                       {{-24., 0., 30.}, {-6., 5., 34.}},
                                       {{9., 0., 58.}, {14., 13., 62.}},
                                       {{-60., 0., 105.}, {-10., 9., 112.}},
                                       {{-150., 0., 215.}, {260., 28., 240.}}}};

// The nearest box a ray meets (0: none), its distance in `distance`, the axis of its face in `axis`.
bool Trace(const Vec& from, const Vec& direction, double* distance, int* axis) {
  bool met = false;
  for (const Box& box : BOXES) {
    double near_t = -1e30;
    double far_t = 1e30;
    int near_axis = 0;
    for (int k = 0; k < 3; ++k) {
      double a = (box.low[k] - from[k]) / direction[k];
      double b = (box.high[k] - from[k]) / direction[k];
      if (a > b) std::swap(a, b);
      if (a > near_t) {
        near_t = a;
        near_axis = k;
      }
      far_t = std::min(far_t, b);
    }
    if (near_t > far_t || near_t <= 0. || (met && near_t >= *distance)) continue;
    met = true;
    *distance = near_t;
    *axis = near_axis;
  }
  return met;
}

enum Kind : uint8_t { SKY, WATER, SOLID };

uint32_t Pack(double r, double g, double b, double a) {
  const auto byte = [](double value) { return static_cast<uint32_t>(std::clamp(value, 0., 1.) * 255. + 0.5); };
  return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
}

uint32_t JitterTexel(uint32_t x, uint32_t y) {
  uint32_t h = (x * 73856093u) ^ (y * 19349663u) ^ 83492791u;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  return h ^ (h >> 15);
}

// The G-buffer in display-size textures, the `width` x `height` view in their top left: with the water, and as the sun
// light draws had it (the sea bed in its place).
struct Scene {
  UINT width = 0;
  UINT height = 0;
  std::vector<uint8_t> kind;
  std::vector<double> view_depth;
  std::vector<uint32_t> normal, colour, material, depth_stencil;
  std::vector<uint32_t> bed_normal, bed_colour, bed_material, bed_depth_stencil;
};

void Parallel(UINT rows, const std::function<void(UINT)>& row) {
  std::atomic<UINT> next = 0;
  std::vector<std::thread> threads;
  for (int index = 0; index < 4; ++index) {
    threads.emplace_back([&] {
      for (UINT y = next++; y < rows; y = next++) row(y);
    });
  }
  for (auto& thread : threads) thread.join();
}

Vec PixelRay(double x, double y, UINT width, UINT height) {
  const double view_x = ((x / width) * 2. - 1.) / SCALE_X;
  const double view_y = (1. - (y / height) * 2.) / SCALE_Y;
  return Add(Add(FORWARD, RIGHT, view_x), UP, view_y);  // view z 1
}

Scene MakeScene(UINT width, UINT height, uint32_t water_reflectance = 5u, double wave_height = 0.02) {
  Scene scene = {.width = width, .height = height};
  scene.kind.resize(size_t{W} * H, SKY);
  scene.view_depth.resize(size_t{W} * H, 0.);
  for (auto* texels : {&scene.normal, &scene.colour, &scene.material, &scene.bed_normal, &scene.bed_colour, &scene.bed_material}) {
    texels->resize(size_t{W} * H, 0u);
  }
  scene.depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
  scene.bed_depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
  const auto depth = [](double z) { return static_cast<uint32_t>((1. - 1. / z) * 16777215. + 0.5) | (1u << 24); };
  Parallel(height, [&](UINT y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t at = size_t{y} * W + x;
      const Vec ray = PixelRay(x + 0.5, y + 0.5, width, height);
      double t = 1e30;
      int axis = 0;
      const bool solid = Trace(EYE, ray, &t, &axis);
      const double sea = (ray[1] < 0.) ? (-EYE[1] / ray[1]) : 1e30;
      if (sea < t && sea < 3000.) {
        const Vec point = Add(EYE, ray, sea);
        const Vec wave = Normal({wave_height * std::sin(point[0] * 1.3 + point[2] * 0.4), 1., wave_height * std::cos(point[2] * 0.9 - point[0] * 0.3)});
        scene.kind[at] = WATER;
        scene.view_depth[at] = sea;
        scene.normal[at] = Pack(wave[0] * 0.5 + 0.5, wave[1] * 0.5 + 0.5, wave[2] * 0.5 + 0.5, 31. / 255.);
        scene.colour[at] = Pack(0., 0., 0., water_reflectance / 255.);
        scene.material[at] = Pack(1., 1., 1., 4. / 255.);
        scene.depth_stencil[at] = depth(sea);
        const Vec bed = Normal({0.35 * std::sin(point[0]), 1., 0.25 * std::cos(point[2])});
        // Detail of 96 pixels (B16).
        const double along = std::sin(x * 6.28318530718 / 96.) * std::cos(y * 6.28318530718 / 96.);
        const double across = std::cos(x * 6.28318530718 / 96.) * std::sin(y * 6.28318530718 / 96.);
        scene.bed_normal[at] = Pack(bed[0] * 0.5 + 0.5, bed[1] * 0.5 + 0.5, bed[2] * 0.5 + 0.5, 0.3 + 0.25 * across);
        scene.bed_colour[at] = Pack(0.75 + 0.2 * along, 0.7 + 0.2 * across, 0.6 - 0.2 * along, 40. / 255.);
        scene.bed_material[at] = Pack(0.7 + 0.3 * across, 0.7 + 0.3 * along, 0.7 - 0.3 * across, 1. / 255.);
        // The water is 0.02 m to 6 m deep.
        const double shallow = 0.5 + 0.5 * std::sin(point[0] * 0.11 + 1.) * std::cos(point[2] * 0.07);
        scene.bed_depth_stencil[at] = depth(sea * (1. + (0.02 + 6. * shallow * shallow) / EYE[1]));
      } else if (solid) {
        Vec normal = {};
        normal[axis] = (ray[axis] > 0.) ? -1. : 1.;
        scene.kind[at] = SOLID;
        scene.view_depth[at] = t;
        scene.normal[at] = Pack(normal[0] * 0.5 + 0.5, normal[1] * 0.5 + 0.5, normal[2] * 0.5 + 0.5, 0.4);
        scene.colour[at] = Pack(0.5, 0.4, 0.3, 0.);
        scene.material[at] = Pack(1., 1., 1., 1. / 255.);
        scene.depth_stencil[at] = depth(t);
        scene.bed_normal[at] = scene.normal[at];
        scene.bed_colour[at] = scene.colour[at];
        scene.bed_material[at] = scene.material[at];
        scene.bed_depth_stencil[at] = scene.depth_stencil[at];
      }
    }
  });
  return scene;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* texels = nullptr, UINT bytes = 4) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * bytes};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, (texels != nullptr ? &data : nullptr), texture.GetAddressOf()), "a texture");
  return texture;
}

ComPtr<ID3D11ShaderResourceView> ViewOf(ID3D11Texture2D* texture, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture, (format == DXGI_FORMAT_UNKNOWN ? nullptr : &desc), view.GetAddressOf()), "a view");
  return view;
}

bridge_ns::Texture Storage(DXGI_FORMAT format) {
  bridge_ns::Texture made;
  made.texture = Texture(W, H, format, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
  made.srv = ViewOf(made.texture.Get());
  Must(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf()), "a storage view");
  return made;
}

template <typename T>
std::vector<T> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

template <typename T>
uint64_t Digest(const std::vector<T>& texels) {
  uint64_t digest = 0xcbf29ce484222325ull;
  const auto bytes = std::as_bytes(std::span(texels));
  for (const std::byte byte : bytes) digest = (digest ^ static_cast<uint8_t>(byte)) * 0x100000001b3ull;
  return digest;
}

float Half(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  const float magnitude = (exponent == 0u) ? std::ldexp(static_cast<float>(mantissa), -24)
                                           : std::ldexp(static_cast<float>(mantissa + 1024u), static_cast<int>(exponent) - 25);
  return (half & 0x8000u) != 0u ? -magnitude : magnitude;
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constants");
  return buffer;
}

// The reflection pass's inputs and targets over one scene.
struct Pass {
  const Scene* scene = nullptr;
  float scale = 1.f;  // g_buffers_scale
  std::array<ComPtr<ID3D11Texture2D>, 4> gbuffer;  // channels 1-3, the depth-stencil
  std::array<ComPtr<ID3D11ShaderResourceView>, 10> views;
  ComPtr<ID3D11Buffer> camera, lighting, parameters;
  ComPtr<ID3D11Texture2D> reflection, blur;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
};

Pass MakePass(const Scene& scene, float scale, const Vec& eye = EYE) {
  Pass pass = {.scene = &scene, .scale = scale};
  pass.gbuffer = {Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.normal.data()),
                  Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.colour.data()),
                  Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.material.data()),
                  Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_stencil.data())};
  for (size_t index = 0; index < 3; ++index) pass.views[index] = ViewOf(pass.gbuffer[index].Get());
  pass.views[3] = ViewOf(pass.gbuffer[3].Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  {
    const std::array<float, 4> sky = {0.4f, 0.6f, 0.9f, 1.f};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
    for (auto& face : faces) face = {.pSysMem = sky.data(), .SysMemPitch = 16};
    ComPtr<ID3D11Texture2D> cube;
    Must(device->CreateTexture2D(&desc, faces.data(), cube.GetAddressOf()), "the cube");
    Must(device->CreateShaderResourceView(cube.Get(), nullptr, pass.views[4].GetAddressOf()), "the cube's view");
  }
  const uint32_t white = 0xFFFFFFFFu;
  pass.views[5] = ViewOf(Texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &white).Get());
  std::vector<uint32_t> light(256 * 256);
  for (uint32_t index = 0; index < light.size(); ++index) light[index] = JitterTexel(index % 256, index / 256);
  pass.views[6] = ViewOf(Texture(256, 256, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, light.data()).Get());
  pass.views[7] = pass.views[5];
  pass.views[8] = ViewOf(pass.gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
  std::vector<uint32_t> jitter(64 * 64);
  for (uint32_t index = 0; index < jitter.size(); ++index) jitter[index] = JitterTexel(index % 64, index / 64);
  pass.views[9] = ViewOf(Texture(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, jitter.data()).Get());

  std::array<float, 144> camera = {};
  const auto put = [&camera](size_t at, const Matrix& matrix) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) camera[at * 4 + column * 4 + row] = static_cast<float>(matrix[row][column]);
    }
  };
  const Matrix view = View(eye);
  const Matrix view_projection = Multiply(view, PROJECTION);
  for (int k = 0; k < 3; ++k) camera[k] = static_cast<float>(eye[k]);
  put(1, view);
  put(5, PROJECTION);
  put(9, view_projection);
  put(13, Inverse(view));
  put(17, Inverse(PROJECTION));
  put(21, Inverse(view_projection));
  camera[100] = 1.f;
  camera[101] = 13000.f;
  const auto size = [&camera](size_t at, float width, float height) {
    camera[at] = width;
    camera[at + 1] = height;
    camera[at + 2] = 1.f / width;
    camera[at + 3] = 1.f / height;
  };
  size(108, W, H);
  size(116, static_cast<float>(scene.width), static_cast<float>(scene.height));
  pass.camera = Constants(camera.data(), sizeof(camera));
  std::array<float, 48> lighting = {};
  lighting[2] = -1.f;  // the sun straight down
  lighting[45] = std::bit_cast<float>(1u);
  pass.lighting = Constants(lighting.data(), sizeof(lighting));
  // The recorded frame's b2 (d11 dumps 12-04 / 12-13, the same in all 10 looked at).
  const std::array<float, 24> parameters = {0.f, 1.f, 20.f, 0.f, 0.4f, 1.f, 0.9f, 1.f, 0.1f, 0.996f, 0.99f, 0.f,
                                            2.f, 5.f, 0.06f, 0.f, 0.5f, 0.5f, 28672.f, -28672.f, scale, 0.f, 0.f, 0.f};
  pass.parameters = Constants(parameters.data(), sizeof(parameters));
  const UINT width = static_cast<UINT>(W * scale);
  const UINT height = static_cast<UINT>(H * scale);
  pass.reflection = Texture(width, height, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  pass.blur = Texture(width, height, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  Must(device->CreateRenderTargetView(pass.reflection.Get(), nullptr, pass.targets[0].GetAddressOf()), "a target");
  Must(device->CreateRenderTargetView(pass.blur.Get(), nullptr, pass.targets[1].GetAddressOf()), "a target");
  return pass;
}

ComPtr<ID3D11VertexShader> triangle;
std::array<ComPtr<ID3D11SamplerState>, 8> samplers;

void MakeShared() {
  constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  Must(D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr), "the triangle");
  Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, triangle.GetAddressOf()), "the triangle");
  for (UINT slot = 0; slot < 8; ++slot) {
    // As recorded: the G-buffer's four by point, the rest linear.
    const bool point = slot >= 2 && slot <= 5;
    const D3D11_SAMPLER_DESC desc = {.Filter = (point ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR),
                                     .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1,
                                     .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Must(device->CreateSamplerState(&desc, samplers[slot].GetAddressOf()), "a sampler");
  }
}

// `traced`: Reflection Rays (1 half: the pixels take turns, by `frame`).
ComPtr<ID3D11Buffer> Settings(bool hierarchical, float traced = 0.f, int frame = 0) {
  ShaderInjectData data = {};
  data.ssr_hierarchical = hierarchical ? 1.f : 0.f;
  data.units_per_metre = 1.f;  // the base's program too: it draws with this tree's shaders
  data.ssr_quality = 1.f;
  data.ssr_traced = traced;
  data.ssr_frame = static_cast<float>(frame);
  data.effects_share = 1.f;
  data.reflection_occlusion = 1.f;
  std::vector<uint8_t> bytes((sizeof(data) + 15) / 16 * 16);
  std::memcpy(bytes.data(), &data, sizeof(data));
  return Constants(bytes.data(), static_cast<UINT>(bytes.size()));
}

// The game's reflection draw (`before` and `after`: the hooks), its state left bound for them.
void DrawPass(const Pass& pass, ID3D11PixelShader* shader, ID3D11Buffer* settings, const std::function<void()>& before,
              const std::function<void()>& after) {
  constexpr std::array<float, 4> ZERO = {};
  for (const auto& target : pass.targets) context->ClearRenderTargetView(target.Get(), ZERO.data());
  const std::array<ID3D11RenderTargetView*, 2> targets = {pass.targets[0].Get(), pass.targets[1].Get()};
  context->OMSetRenderTargets(2, targets.data(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = pass.scene->width * pass.scale, .Height = pass.scene->height * pass.scale, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  std::array<ID3D11ShaderResourceView*, 10> views = {};
  for (size_t index = 0; index < views.size(); ++index) views[index] = pass.views[index].Get();
  context->PSSetShaderResources(0, 10, views.data());
  const std::array<ID3D11Buffer*, 3> buffers = {pass.camera.Get(), pass.lighting.Get(), pass.parameters.Get()};
  context->PSSetConstantBuffers(0, 3, buffers.data());
  context->PSSetConstantBuffers(13, 1, &settings);
  std::array<ID3D11SamplerState*, 8> states = {};
  for (size_t slot = 0; slot < states.size(); ++slot) states[slot] = samplers[slot].Get();
  context->PSSetSamplers(0, 8, states.data());
  before();
  context->Draw(3, 0);
  after();
  constexpr std::array<ID3D11ShaderResourceView*, 10> NONE = {};
  context->PSSetShaderResources(0, 10, NONE.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

ComPtr<ID3D11PixelShader> PixelShader(const void* code, size_t bytes) {
  ComPtr<ID3D11PixelShader> shader;
  Must(device->CreatePixelShader(code, bytes, nullptr, shader.GetAddressOf()), "a pixel shader");
  return shader;
}

// Denoiser frames through the hooks both trees have ("off" mode; half the rays, so each frame leans on the last one's
// history): one line of digests a frame.
void OffDigests() {
  const Scene scene = MakeScene(W / 2, H / 2);
  const Pass pass = MakePass(scene, 1.f);
  const auto shader = PixelShader(__0x47D75349.data(), __0x47D75349.size());
  for (const bool hierarchical : {true, false}) {
    for (int frame = 0; frame < 4; ++frame) {
      const auto settings = Settings(hierarchical, 1.f, frame);
      ssr::Update(hierarchical, true, 1);
      DrawPass(pass, shader.Get(), settings.Get(), [] { ssr::OnReflectionDraw(&commands); }, [] { ssr::OnReflectionDrawn(&commands); });
      std::printf("OFF march %d frame %d: %016llx %016llx\n", hierarchical ? 1 : 0, frame, Digest(Read<uint32_t>(pass.reflection.Get())),
                  Digest(Read<uint16_t>(pass.blur.Get())));
    }
  }
}

#ifndef TW_WATER_GUIDES_BASE

std::string repo_root;

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::printf("FAIL setup: %s is missing\n", path.string().c_str());
    std::exit(1);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

// A shader of twattila's from its source, each old text (there once) replaced by the new one.
std::vector<uint8_t> Variant(const char* name, const char* target, const std::vector<std::pair<std::string, std::string>>& edits,
                             const std::string& defines = {}) {
  const std::filesystem::path path = std::filesystem::path(repo_root) / "src/games/twattila" / name;
  const std::vector<uint8_t> bytes = ReadFile(path);
  std::string text(bytes.begin(), bytes.end());
  for (const auto& [old_text, new_text] : edits) {
    const size_t at = text.find(old_text);
    if (at == std::string::npos || text.find(old_text, at + 1) != std::string::npos) {
      std::printf("FAIL setup: \"%s\" is not in %s once\n", old_text.c_str(), name);
      std::exit(1);
    }
    text.replace(at, old_text.size(), new_text);
  }
  text.insert(0, defines);
  tw_ssr_test::RelativeInclude includes(path.parent_path());
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT compiled = D3DCompile(text.data(), text.size(), name, nullptr, &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                      code.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(compiled) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  Must(compiled, "a mutant");
  const auto* begin = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {begin, begin + code->GetBufferSize()};
}

// A must-fail arm.
std::vector<uint8_t> Mutant(const char* name, const char* target, const std::string& old_text, const std::string& new_text,
                            const std::string& defines = {}) {
  return Variant(name, target, {{old_text, new_text}}, defines);
}

struct Hits {
  std::vector<uint16_t> distance;
  std::vector<uint32_t> hit;  // the hit target: length and confidence, FP16
  UINT hit_width = 0;
};

// One reflection pass's hit distance; `code`: ssr_rr_hits.cs (or an arm of it). The target holds `before` first.
Hits HitDistance(const Pass& pass, ID3D11PixelShader* shader, bool hierarchical, std::span<const uint8_t> code, bool keep_rays, float before) {
  static const bridge_ns::Texture target = Storage(DXGI_FORMAT_R16_FLOAT);
  const std::array<float, 4> fill = {before, before, before, before};
  context->ClearUnorderedAccessViewFloat(target.uav.Get(), fill.data());
  ssr::hit_distance_shader = code;
  {
    const std::unique_lock lock(ssr::internal::runtime.mutex);
    ssr::internal::runtime.objects = {};
  }
  ssr::Update(hierarchical, false, 0);
  const auto settings = Settings(hierarchical);
  bool written = false;
  DrawPass(pass, shader, settings.Get(), [] { ssr::OnReflectionDraw(&commands, ssr::internal::DEPTH_SLOT, true, true); },
           [&] { written = ssr::OnReflectionDrawn(&commands, target.uav.Get(), keep_rays); });
  if (!written) {
    std::printf("FAIL setup: no hit distance was written\n");
    std::exit(1);
  }
  Hits hits = {.distance = Read<uint16_t>(target.texture.Get())};
  ComPtr<ID3D11Resource> resource;
  ssr::internal::runtime.objects.hit_srv->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  Must(resource.As(&texture), "the hit target");
  hits.hit = Read<uint32_t>(texture.Get());
  hits.hit_width = ssr::internal::runtime.objects.hit_width;
  return hits;
}

// The full-size pixel a texel of the half-size pass stands for (reflection_pixel.hlsli; B18: the pass's own rays start there).
std::array<UINT, 2> PassPixel(int texel_x, int texel_y) {
  return {static_cast<UINT>(2 * texel_x + (texel_y & 1)), static_cast<UINT>(2 * texel_y + (texel_x & 1))};
}

struct Judged {
  size_t water = 0, down = 0, finite = 0, finite_true = 0, right = 0, misses = 0, misses_far = 0, seen = 0, seen_finite = 0, near_hits = 0;
  size_t term_wrong = 0;     // B2b
  double term_worst = 0.;    // metres over its tolerance
  double near_error = 0.;    // B2: against the ray from the march's own start
  std::vector<float> errors;  // |distance - truth| / truth of finite_true
};

// The pass's ray at full-size pixel (`x`, `y`): the surface, the direction with the shader's jitter; false: down into the sea,
// or no water.
bool PassRay(const Scene& scene, UINT x, UINT y, Vec* point, Vec* direction) {
  const size_t at = size_t{y} * W + x;
  if (scene.kind[at] != WATER) return false;
  const uint32_t jitter = JitterTexel(x % 64, y % 64);
  *point = Add(EYE, PixelRay(x + 0.5, y + 0.5, scene.width, scene.height), scene.view_depth[at]);
  const uint32_t packed = scene.normal[at];
  const Vec normal = Normal({(packed & 255u) / 255. * 2. - 1., ((packed >> 8) & 255u) / 255. * 2. - 1., ((packed >> 16) & 255u) / 255. * 2. - 1.});
  const Vec incoming = Normal(Add(*point, EYE, -1.));
  const Vec noise = {(jitter & 255u) / 255. * 2. - 1., ((jitter >> 8) & 255u) / 255. * 2. - 1., ((jitter >> 16) & 255u) / 255. * 2. - 1.};
  *direction = Normal(Add(Add(incoming, normal, -2. * Dot(incoming, normal)), noise, (1. - 31. / 255.) * 0.05));
  return (*direction)[1] > 0.002;
}

// Every water pixel's distance against its own ray (the reduced-size pass: the rays of the 4 texels around it, right by
// one of them, a miss where none meets anything). `slack`: the allowed metres beside 2 %.
Judged Judge(const Pass& pass, const Hits& hits, double slack) {
  const Scene& scene = *pass.scene;
  const bool reduced = pass.scale != 1.f;
  const int texels_x = static_cast<int>(std::ceil(scene.width * pass.scale));
  const int texels_y = static_cast<int>(std::ceil(scene.height * pass.scale));
  std::vector<Judged> rows(scene.height);
  Parallel(scene.height, [&](UINT y) {
    Judged& row = rows[y];
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      if (scene.kind[at] != WATER) continue;
      ++row.water;
      Vec point = {};
      Vec direction = {};
      // Down into the sea: the ray has no start above the surface.
      if (!PassRay(scene, x, y, &point, &direction)) {
        ++row.down;
        continue;
      }
      const float distance = Half(hits.distance[at]);
      const bool finite = distance != SKY_DISTANCE;
      row.finite += finite ? 1 : 0;
      double truth = 0.;
      int axis = 0;
      bool met = false;
      if (reduced) {
        const int first_x = static_cast<int>(std::floor((x + 0.5) * pass.scale - 0.5));
        const int first_y = static_cast<int>(std::floor((y + 0.5) * pass.scale - 0.5));
        double best = 1e30;
        for (int index = 0; index < 4; ++index) {
          const int texel_x = std::clamp(first_x + (index & 1), 0, texels_x - 1);
          const int texel_y = std::clamp(first_y + (index >> 1), 0, texels_y - 1);
          const auto [from_x, from_y] = PassPixel(texel_x, texel_y);
          Vec from = {};
          Vec along = {};
          double one = 0.;
          if (!PassRay(scene, from_x, from_y, &from, &along) || !Trace(from, along, &one, &axis)) continue;
          met = true;
          if (std::abs(distance - one) < best) {
            best = std::abs(distance - one);
            truth = one;
          }
        }
      } else {
        met = Trace(point, direction, &truth, &axis);
        if (finite) {
          // The march's own length, back on the surface in double.
          const uint32_t texel = hits.hit[size_t{y} * hits.hit_width + x];
          const double depth = (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.;
          const Vec found = Add(Add(Add(point, FORWARD, -0.1 * depth), direction, Half(static_cast<uint16_t>(texel))), point, -1.);
          const double expected = std::sqrt(Dot(found, found));
          const double over = std::abs(distance - expected) - 0.009 - expected * 0.001;
          row.term_wrong += over > 0. ? 1 : 0;
          row.term_worst = std::max(row.term_worst, over);
          // B2: the game's ray starts that 0.1 m nearer the camera, so its hit is another point than the surface's own ray's.
          double from_start = 0.;
          int start_axis = 0;
          const Vec start = Add(point, FORWARD, -0.1 * depth);
          if (Trace(start, direction, &from_start, &start_axis)) {
            const Vec hit = Add(Add(start, direction, from_start), point, -1.);
            const double start_truth = std::sqrt(Dot(hit, hit));
            if (start_truth < 3.) {
              ++row.near_hits;
              row.near_error += distance - start_truth;
            }
          }
        }
      }
      if (!met) {
        ++row.misses;
        row.misses_far += finite ? 0 : 1;
        continue;
      }
      if (finite) {
        ++row.finite_true;
        const double error = distance - truth;
        row.right += std::abs(error) <= truth * 0.02 + slack ? 1 : 0;
        row.errors.push_back(static_cast<float>(std::abs(error) / truth));
      }
      // Seen on screen, well inside the fades (10 % from the borders; the depth fade's half at 142 m): its own ray's.
      if (reduced && !Trace(point, direction, &truth, &axis)) continue;
      const Vec from_eye = Add(Add(point, direction, truth), EYE, -1.);
      const double z = Dot(from_eye, FORWARD);
      if (z <= 1. || scene.view_depth[at] > 110.) continue;
      const double u = Dot(from_eye, RIGHT) * SCALE_X / z * 0.5 + 0.5;
      const double v = 0.5 - Dot(from_eye, UP) * SCALE_Y / z * 0.5;
      if (u < 0.1 || u > 0.9 || v < 0.1 || v > 0.9) continue;
      const size_t hit_at = static_cast<size_t>(v * scene.height) * W + static_cast<size_t>(u * scene.width);
      if (std::abs(scene.view_depth[hit_at] - z) > z * 0.01 + 0.1) continue;
      ++row.seen;
      row.seen_finite += finite ? 1 : 0;
    }
  });
  Judged all;
  for (const Judged& row : rows) {
    for (const auto field : {&Judged::water, &Judged::down, &Judged::finite, &Judged::finite_true, &Judged::right, &Judged::misses, &Judged::misses_far,
                             &Judged::seen, &Judged::seen_finite, &Judged::near_hits, &Judged::term_wrong}) {
      all.*field += row.*field;
    }
    all.term_worst = std::max(all.term_worst, row.term_worst);
    all.near_error += row.near_error;
    all.errors.insert(all.errors.end(), row.errors.begin(), row.errors.end());
  }
  return all;
}

double Share(size_t part, size_t whole) { return whole == 0 ? 0. : 100. * static_cast<double>(part) / static_cast<double>(whole); }

// B1 / B3 / B5's bars: the finite distances right for `right_bar` %, the misses 65504, the seen hits found.
void JudgeBars(const char* bar, const std::string& name, const Judged& j, double right_bar, double found_bar, bool must_fail) {
  std::vector<float> errors = j.errors;
  std::ranges::sort(errors);
  const auto at = [&](double p) { return errors.empty() ? 0.f : 100.f * errors[static_cast<size_t>(p * (errors.size() - 1))]; };
  std::printf("  %s %s: water %zu, rays into the sea %zu, finite %zu (a true hit %zu), errors %% p50 / 90 / 99 %.3f / %.3f / %.3f, seen hits %zu\n",
              bar, name.c_str(), j.water, j.down, j.finite, j.finite_true, at(.5), at(.9), at(.99), j.seen);
  const double right = Share(j.right, j.finite_true);
  const double far_share = Share(j.misses_far, j.misses);
  const double found = Share(j.seen_finite, j.seen);
  const bool passed = j.finite_true > 10000 && j.seen > 10000 && right >= right_bar && far_share >= 99.9 && found >= found_bar;
  Bar(passed, must_fail,
      std::format("{} {}: right {:.3f} % (bar {}), misses 65504 {:.3f} % (bar 99.9), seen hits given {:.2f} % (bar {})", bar, name, right, right_bar,
                  far_share, found, found_bar));
}

// B4: the rule at every pixel of a full-size pass, from the hit target and the depth buffer.
size_t RuleBreaks(const Pass& pass, const Hits& hits, size_t* finite, size_t* faded) {
  const Scene& scene = *pass.scene;
  size_t breaks = 0;
  for (UINT y = 0; y < scene.height; ++y) {
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      const double confidence = Half(static_cast<uint16_t>(hits.hit[size_t{y} * hits.hit_width + x] >> 16));
      const float distance = Half(hits.distance[at]);
      if (confidence < -1.5) {
        breaks += distance == SKY_DISTANCE ? 0 : 1;
        continue;
      }
      const double depth = (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.;
      const double fade = std::clamp((0.99 - depth) / (0.99 - 0.996), 0., 1.);
      const double weight = std::min(confidence, 1. - fade);
      if (std::abs(weight - 0.5) < 1e-3) continue;
      const bool is_finite = distance != SKY_DISTANCE;
      *finite += is_finite ? 1 : 0;
      *faded += (confidence > 0.5 && weight < 0.5) ? 1 : 0;
      breaks += is_finite == (weight > 0.5) ? 0 : 1;
    }
  }
  return breaks;
}

// B5b: the reduced-size pass's output against the distances, every water pixel.
size_t ReducedBreaks(const Pass& pass, const Hits& hits, size_t* finite) {
  const Scene& scene = *pass.scene;
  const int texels_x = static_cast<int>(std::ceil(scene.width * pass.scale));
  const int texels_y = static_cast<int>(std::ceil(scene.height * pass.scale));
  const auto depth_at = [&](size_t at) { return (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.; };
  std::atomic<size_t> breaks = 0;
  std::atomic<size_t> given = 0;
  Parallel(scene.height, [&](UINT y) {
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      if (scene.kind[at] != WATER) continue;
      const double z = 1. / (1. - depth_at(at));
      const int first_x = static_cast<int>(std::floor((x + 0.5) * pass.scale - 0.5));
      const int first_y = static_cast<int>(std::floor((y + 0.5) * pass.scale - 0.5));
      std::array<double, 4> apart = {1e30, 1e30, 1e30, 1e30};
      std::array<uint32_t, 4> texels = {};
      for (int index = 0; index < 4; ++index) {
        const int texel_x = std::clamp(first_x + (index & 1), 0, texels_x - 1);
        const int texel_y = std::clamp(first_y + (index >> 1), 0, texels_y - 1);
        texels[index] = hits.hit[size_t(texel_y) * hits.hit_width + texel_x];
        if (Half(static_cast<uint16_t>(texels[index] >> 16)) <= -1.5f) continue;
        const auto [from_x, from_y] = PassPixel(texel_x, texel_y);
        apart[index] = std::abs(1. / (1. - depth_at(size_t{from_y} * W + from_x)) - z);
      }
      const double nearest = *std::ranges::min_element(apart);
      const float distance = Half(hits.distance[at]);
      const bool is_finite = distance != SKY_DISTANCE;
      given += is_finite ? 1 : 0;
      bool right = nearest == 1e30 && !is_finite;
      Vec point = {};
      Vec direction = {};
      PassRay(scene, x, y, &point, &direction);
      for (int index = 0; index < 4 && !right; ++index) {
        if (apart[index] == 1e30 || apart[index] > nearest + z * 0.001) continue;
        const double fade = std::clamp((0.99 - depth_at(at)) / (0.99 - 0.996), 0., 1.);
        const double weight = std::min<double>(Half(static_cast<uint16_t>(texels[index] >> 16)), 1. - fade);
        const Vec found = Add(Add({}, FORWARD, -0.1 * depth_at(at)), direction, Half(static_cast<uint16_t>(texels[index])));
        const double expected = std::sqrt(Dot(found, found));
        const bool on_edge = std::abs(weight - 0.5) < 1e-3;
        right = is_finite ? ((weight > 0.5 || on_edge) && std::abs(distance - expected) <= 0.009 + expected * 0.001) : (weight < 0.5 || on_edge);
      }
      breaks += right ? 0 : 1;
    }
  });
  *finite = given;
  return breaks;
}

void HitDistanceTests(const std::string& base_folder) {
  const auto ssr01 = PixelShader(__0x47D75349.data(), __0x47D75349.size());
  const auto ssr00 = PixelShader(__0x66006BEA.data(), __0x66006BEA.size());
  const std::span<const uint8_t> real(__ssr_rr_hits.data(), __ssr_rr_hits.size());
  const std::vector<uint8_t> no_bias = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "= depth * g_depth_bias_intensity;", "= 0.f;");
  const std::vector<uint8_t> no_rule = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "< 0.5f)\r\n", "<= 0.f)\r\n");
  const std::vector<uint8_t> no_keep = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "if (g_keep_rays == 0u) ", "");
  const std::vector<uint8_t> no_scale = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "if (g_buffers_scale == 1.f)", "if (g_buffers_scale > 0.f)");
  const std::vector<uint8_t> fixed_pixel = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "ReflectionPixel(uint2(texel), g_buffers_scale, g_viewport_dimensions.xy)", "uint2(texel) * 2u + 1u");
  const std::vector<uint8_t> rays_left_out = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "(candidate.y > -1.5f || g_keep_rays != 0u)", "(candidate.y > -1.5f)");
#ifdef TW_WATER_GUIDES_HELD
  constexpr bool game_hits = true;
#else
  constexpr bool game_hits = false;
#endif

  for (const UINT divide : {1u, 2u}) {
    const Scene scene = MakeScene(W / divide, H / divide);
    const Pass pass = MakePass(scene, 1.f);
    const std::string name = divide == 1 ? "100 %" : "DLSS 50 %";
    {
      const Hits hits = HitDistance(pass, ssr01.Get(), true, real, false, 7.f);
      const Judged judged = Judge(pass, hits, 0.05);
      JudgeBars("B1", name, judged, 99., 50., false);
      const double near_hits = static_cast<double>(std::max<size_t>(judged.near_hits, 1));
      Bar(judged.near_hits > 1000 && std::abs(judged.near_error / near_hits) <= 0.02, false,
          std::format("B2 {}: mean error of {} hits under 3 m {:+.4f} m (bar 0.02), from the march's own start", name, judged.near_hits,
                      judged.near_error / near_hits));
      Bar(judged.near_hits > 1000 && judged.term_wrong == 0, false,
          std::format("B2b {}: {} of {} distances off the march's own length less the bias (worst {:.4f} m over)", name, judged.term_wrong, judged.finite,
                      judged.term_worst));
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, hits, &finite, &faded);
      Bar(breaks == 0 && finite > 10000 && faded > 1000, false,
          std::format("B4 {}: {} pixels break the half-weight rule (finite {}, hits faded under half {})", name, breaks, finite, faded));
      if (divide == 1) {
        Hits today = hits;
        std::ranges::fill(today.distance, uint16_t{0x7BFF});
        JudgeBars("M1", "65504 everywhere (B1)", Judge(pass, today, 0.05), 99., 50., true);
      }
    }
    {
      const Judged judged = Judge(pass, HitDistance(pass, ssr01.Get(), true, no_bias, false, 7.f), 0.05);
      Bar(judged.near_hits > 1000 && judged.term_wrong == 0, true,
          std::format("M2 no bias term (B2b) {}: {} of {} off", name, judged.term_wrong, judged.finite));
      const double mean = judged.near_error / static_cast<double>(std::max<size_t>(judged.near_hits, 1));
      Bar(judged.near_hits > 1000 && std::abs(mean) <= 0.02, true, std::format("M2 no bias term (B2) {}: mean error {:+.4f} m", name, mean));
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, HitDistance(pass, ssr01.Get(), true, no_rule, false, 7.f), &finite, &faded);
      Bar(breaks == 0, true, std::format("M3 no half-weight rule (B4) {}: {} pixels break it", name, breaks));
    }
    if (game_hits) {
      const Hits hits = HitDistance(pass, ssr01.Get(), false, real, false, 7.f);
      JudgeBars("B3", name + ", the game's march", Judge(pass, hits, 1.), 99., 0., false);
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, hits, &finite, &faded);
      Bar(breaks == 0 && finite > 10000, false, std::format("B4 {}, the game's march: {} pixels break the half-weight rule (finite {})", name, breaks, finite));
    } else {
      std::printf("SKIPPED B3: this tree has no hit output in the game's march (the held hunks)\n");
    }
    // B7: the sky (stencil 0) is not drawn.
    for (const bool mutant : {false, true}) {
      const Hits kept = HitDistance(pass, ssr01.Get(), true, mutant ? std::span<const uint8_t>(no_keep) : real, true, 7.f);
      const Hits filled = HitDistance(pass, ssr01.Get(), true, mutant ? std::span<const uint8_t>(no_keep) : real, false, 7.f);
      size_t not_drawn = 0;
      size_t wrong = 0;
      for (UINT y = 0; y < scene.height; ++y) {
        for (UINT x = 0; x < scene.width; ++x) {
          const size_t at = size_t{y} * W + x;
          if (scene.kind[at] == SKY) {
            ++not_drawn;
            wrong += (Half(kept.distance[at]) == 7.f && Half(filled.distance[at]) == SKY_DISTANCE) ? 0 : 1;
          } else {
            wrong += kept.distance[at] == filled.distance[at] ? 0 : 1;
          }
        }
      }
      Bar(wrong == 0 && not_drawn > 10000, mutant,
          std::format("{} {}: {} pixels wrong ({} not drawn)", mutant ? "M5 keep_rays ignored (B7)" : "B7 the rays' distances kept", name, wrong, not_drawn));
    }
    // B5: the reduced-size pass; B18: where its rays start, written out by the pass itself.
    const Pass reduced = MakePass(scene, 0.5f);
    const std::pair<std::string, std::string> starts_out = {"  r4.xyz = r4.xyz / r0.xxx;\r\n", "  o0 = r4.xyz / r0.xxx;\r\n  o1 = 0.f;\r\n  return;\r\n"};
    const std::string own_pixel = "  r0.xy = g_vpos_texel_offset + (pass_pixel + 0.5f);\r\n  r0.zw = g_screen_size.zw * r0.xy;\r\n";
    const auto judge_starts = [&](const std::string& what, const std::vector<std::pair<std::string, std::string>>& edits, bool must_fail) {
      const auto code = Variant("shaders/ssr00_0x66006BEA.ps_5_0.hlsl", "ps_5_0", edits);
      const auto shader = PixelShader(code.data(), code.size());
      const auto target = Texture(W / 2, H / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
      ComPtr<ID3D11RenderTargetView> view;
      Must(device->CreateRenderTargetView(target.Get(), nullptr, view.GetAddressOf()), "the starts' target");
      const auto settings = Settings(true);
      DrawPass(reduced, shader.Get(), settings.Get(), [&] { context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr); }, [] {});
      const auto starts = Read<std::array<float, 4>>(target.Get());
      std::vector<double> heights;
      size_t wrong = 0;
      double worst_place = 0.;
      for (UINT y = 0; y < scene.height / 2; ++y) {
        for (UINT x = 0; x < scene.width / 2; ++x) {
          const auto [from_x, from_y] = PassPixel(static_cast<int>(x), static_cast<int>(y));
          const size_t at = size_t{from_y} * W + from_x;
          if (scene.kind[at] != WATER || scene.view_depth[at] > 110.) continue;
          const auto& from = starts[size_t{y} * (W / 2) + x];
          const Vec from_eye = Add({from[0], from[1], from[2]}, EYE, -1.);
          const double z = Dot(from_eye, FORWARD);
          const double place = std::hypot((Dot(from_eye, RIGHT) * SCALE_X / z * 0.5 + 0.5) * scene.width - (from_x + 0.5),
                                          (0.5 - Dot(from_eye, UP) * SCALE_Y / z * 0.5) * scene.height - (from_y + 0.5));
          heights.push_back(std::abs(from[1]));
          worst_place = std::max(worst_place, place);
          wrong += (std::abs(from[1]) <= 0.001 && place <= 0.1) ? 0 : 1;
        }
      }
      std::ranges::sort(heights);
      Bar(heights.size() > 100000 && wrong <= heights.size() / 1000, must_fail,
          std::format("{} {}: {} texels of water, {} start elsewhere (allowed {}); off the water's surface by {:.4f} / {:.4f} cm (median, most), off their pixel by {:.3f} at most", what,
                      name, heights.size(), wrong, heights.size() / 1000, heights[heights.size() / 2] * 100., heights.back() * 100., worst_place));
    };
    judge_starts("B18 the half-size pass's rays start on the surface at their own pixel", {starts_out}, false);
    judge_starts("M17 on the corner of 4 pixels, the game's (B18)",
                 {starts_out, {own_pixel, "  r0.xy = v0.xy / g_buffers_scale;\r\n  r0.zw = g_screen_size.zw * r0.xy;\r\n"}}, true);
    judge_starts("M18 there, with the depth a quarter pixel on (B18)",
                 {starts_out, {own_pixel, "  r0.xy = v0.xy / g_buffers_scale;\r\n  r0.zw = g_screen_size.zw * (r0.xy + 0.25f);\r\n"}}, true);
    for (const bool mutant : {false, true}) {
      const Hits hits = HitDistance(reduced, ssr00.Get(), true, mutant ? std::span<const uint8_t>(no_scale) : real, false, 7.f);
      JudgeBars(mutant ? "M6" : "B5", name + (mutant ? ", the scale ignored (B5)" : ", the pass at half size"), Judge(reduced, hits, 0.05), 97., 50., mutant);
      size_t finite = 0;
      const size_t breaks = ReducedBreaks(reduced, hits, &finite);
      Bar(breaks == 0 && finite > 10000, mutant,
          std::format("{} {}: {} pixels off the pass's own texel nearest in depth (finite {})", mutant ? "M6 the scale ignored (B5b)" : "B5b", name, breaks, finite));
    }

    // B13 at both sizes: t47 bound, so the armour is the rays' and the water the march's.
    for (const int mutant : {0, 12, 13}) {
      for (const Pass* mixed : {&pass, &reduced}) {
        const bool half_size = mixed == &reduced;
        if (mutant && !half_size) continue;
        const std::vector<uint64_t> ones(size_t{W} * H, 0x3C003C003C003C00ull);
        const auto rays = ViewOf(Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, ones.data(), 8).Get());
        context->PSSetShaderResources(47, 1, rays.GetAddressOf());
        const Hits hits = HitDistance(*mixed, (half_size ? ssr00 : ssr01).Get(), true, mutant == 12 ? std::span<const uint8_t>(rays_left_out) : (mutant == 13 ? std::span<const uint8_t>(fixed_pixel) : real), true, 7.f);
        ID3D11ShaderResourceView* none = nullptr;
        context->PSSetShaderResources(47, 1, &none);
        size_t solid = 0, lost = 0, lost_nearest = 0, marched = 0;
        for (UINT y = 0; y < scene.height; ++y) {
          for (UINT x = 0; x < scene.width; ++x) {
            const size_t at = size_t{y} * W + x;
            const float distance = Half(hits.distance[at]);
            if (scene.kind[at] == WATER) marched += distance != SKY_DISTANCE && distance != 7.f ? 1 : 0;
            if (scene.kind[at] != SOLID) continue;
            ++solid;
            if (distance == 7.f) continue;
            ++lost;
            if (!half_size) {
              ++lost_nearest;
              continue;
            }
            const double z = scene.view_depth[at];
            double nearest = 1e30;
            bool the_rays = false;
            for (int index = 0; index < 4; ++index) {
              const int texel_x = std::clamp(static_cast<int>(std::floor((x + 0.5) * 0.5 - 0.5)) + (index & 1), 0, static_cast<int>(scene.width / 2) - 1);
              const int texel_y = std::clamp(static_cast<int>(std::floor((y + 0.5) * 0.5 - 0.5)) + (index >> 1), 0, static_cast<int>(scene.height / 2) - 1);
              const auto [from_x, from_y] = PassPixel(texel_x, texel_y);
              const double apart = std::abs(scene.view_depth[size_t{from_y} * W + from_x] - z);
              if (apart >= nearest) continue;
              nearest = apart;
              the_rays = Half(static_cast<uint16_t>(hits.hit[size_t(texel_y) * hits.hit_width + texel_x] >> 16)) <= -1.5f;
            }
            lost_nearest += the_rays ? 1 : 0;
          }
        }
        Bar(lost_nearest == 0 && solid > 10000 && marched > 10000, mutant != 0,
            std::format("{} {}, {} pass: of {} solid pixels {} lost the rays' distance, {} of them nearest to a texel of the rays'; the march's hits on water {}",
                        mutant == 12 ? "M12 the rays' texels left out (B13)" : (mutant == 13 ? "M13 a texel's depth of pixel 2t + 1 (B13)" : "B13"), name, half_size ? "the half-size" : "the full-size", solid, lost, lost_nearest, marched));
      }
    }

    // B8: the colour outputs, no hit target.
    if (divide == 2) {
      const auto base01 = ReadFile(std::filesystem::path(base_folder) / "0x47D75349.cso");
      const auto base00 = ReadFile(std::filesystem::path(base_folder) / "0x66006BEA.cso");
      const auto draw = [&](const Pass& drawn, ID3D11PixelShader* shader, bool hierarchical) {
        ssr::Update(hierarchical, false, 0);
        const auto settings = Settings(hierarchical);
        bool third = false;
        DrawPass(drawn, shader, settings.Get(), [&] {
          ssr::OnReflectionDraw(&commands);
          std::array<ID3D11RenderTargetView*, 3> bound = {};
          context->OMGetRenderTargets(3, bound.data(), nullptr);
          third = bound[2] != nullptr;
          for (auto* view : bound) {
            if (view != nullptr) view->Release();
          } }, [&] { third = ssr::OnReflectionDrawn(&commands) || third; });
        return std::tuple{Digest(Read<uint32_t>(drawn.reflection.Get())), Digest(Read<uint16_t>(drawn.blur.Get())), third};
      };
      const auto mutant_code = Mutant("shaders/ssr01_0x47D75349.ps_5_0.hlsl", "ps_5_0", "r10.yzw = r10.zzz * r12.xyz + r11.xyz;",
                                      "r10.yzw = r10.zzz * r12.xyz + r11.xyz * 1.01f;");
      const auto mutant = PixelShader(mutant_code.data(), mutant_code.size());
      for (const bool hierarchical : {true, false}) {
        const auto ours01 = draw(pass, ssr01.Get(), hierarchical);
        const auto ours00 = draw(pass, ssr00.Get(), hierarchical);
        Bar(ours01 == draw(pass, PixelShader(base01.data(), base01.size()).Get(), hierarchical)
                && ours00 == draw(pass, PixelShader(base00.data(), base00.size()).Get(), hierarchical) && !std::get<2>(ours01) && !std::get<2>(ours00),
            false, std::format("B8 ssr01 and ssr00 at full size, {} march: the base build's bits, no third target", hierarchical ? "the hierarchical" : "the game's"));
        if (!hierarchical) Bar(ours01 == draw(pass, mutant.Get(), hierarchical), true, "M7 a colour line of ssr01 changed (B8)");
      }
    }
  }
}

// B22: the texels' history places (x, y in texels, the reflected length, 2 where the history is read) of a pass at `scale`
// after one from `last_eye`.
std::vector<std::array<float, 4>> HistoryPlaces(const Scene& scene, float scale, const Vec& last_eye, std::span<const uint8_t> code) {
  ssr::hit_distance_shader = {};
  ssr::resolve_shader = code;
  {
    const std::unique_lock lock(ssr::internal::runtime.mutex);
    ssr::internal::runtime.objects = {};
    ssr::internal::runtime.history_valid = false;
  }
  twattila::frame_history::render_width.store(scene.width < W ? scene.width : 0);
  twattila::frame_history::render_height.store(scene.width < W ? scene.height : 0);
  const auto shader = scale == 1.f ? PixelShader(__0x47D75349.data(), __0x47D75349.size()) : PixelShader(__0x66006BEA.data(), __0x66006BEA.size());
  const auto settings = Settings(true);
  std::vector<std::array<float, 4>> places;
  for (const Vec& eye : {last_eye, EYE}) {
    Pass pass = MakePass(scene, scale, eye);
    pass.reflection = Texture(static_cast<UINT>(W * scale), static_cast<UINT>(H * scale), DXGI_FORMAT_R32G32B32A32_FLOAT,
                              D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    Must(device->CreateRenderTargetView(pass.reflection.Get(), nullptr, pass.targets[0].ReleaseAndGetAddressOf()), "a target");
    ssr::Update(true, true, 0);
    DrawPass(pass, shader.Get(), settings.Get(), [] { ssr::OnReflectionDraw(&commands); }, [] { ssr::OnReflectionDrawn(&commands); });
    places = Read<std::array<float, 4>>(pass.reflection.Get());
    context->ClearState();
    context->Flush();  // frees the pass before this one
  }
  twattila::frame_history::render_width.store(0);
  twattila::frame_history::render_height.store(0);
  ssr::resolve_shader = {};
  const std::unique_lock lock(ssr::internal::runtime.mutex);
  ssr::internal::runtime.objects = {};
  return places;
}

void HistoryPlaceTests() {
  const std::string valid = "  const bool valid = g_reset == 0.f && before.w > 0.f && all(history_uv >= 0.f) && all(history_uv <= 1.f);";
  const std::pair<std::string, std::string> written = {valid, valid + "\n  t_rw_result[pixel] = float4(history_uv * g_size, reflected, valid ? 2.f : 3.f);\n  return;"};
  constexpr const char* NAME = "ssr_resolve.cs_5_0.hlsl";
  constexpr const char* SCENE_PIXEL = "#define TW_SSR_SCENE_PIXEL\n";
  const std::vector<uint8_t> ours = Variant(NAME, "cs_5_0", {written}, SCENE_PIXEL);
  const std::vector<uint8_t> before = Variant(NAME, "cs_5_0", {written});
  const std::vector<uint8_t> no_centre = Variant(NAME, "cs_5_0", {written, {"  history_uv += (float2(pixel) + 0.5f) * g_inverse_size - uv;", ""}}, SCENE_PIXEL);
  const Vec slid = Add(EYE, RIGHT, -0.05);
  for (const UINT divide : {1u, 2u}) {
    const Scene scene = MakeScene(W / divide, H / divide);
    const UINT width = W / 2;  // the target's
    const UINT view_width = scene.width / 2;
    const UINT view_height = scene.height / 2;
    const auto row = [&](const char* name, const Vec& last_eye, std::span<const uint8_t> code, bool must_fail) {
      const auto places = HistoryPlaces(scene, 0.5f, last_eye, code);
      const Matrix inverse = Inverse(Multiply(View(), PROJECTION));
      const Matrix last = Multiply(View(last_eye), PROJECTION);
      std::vector<float> errors;
      std::vector<float> ways;
      for (UINT y = 0; y < view_height; ++y) {
        for (UINT x = 0; x < view_width; ++x) {
          const auto& place = places[size_t{y} * width + x];
          if (place[3] != 2.f) continue;
          const auto [pixel_x, pixel_y] = PassPixel(static_cast<int>(x), static_cast<int>(y));
          const double u = (pixel_x + 0.5) / scene.width;
          const double v = (pixel_y + 0.5) / scene.height;
          const double depth = (scene.depth_stencil[size_t{pixel_y} * W + pixel_x] & 0xFFFFFFu) / 16777215.;
          const auto apply = [](const Matrix& matrix, const std::array<double, 4>& vector) {
            std::array<double, 4> product = {};
            for (int column = 0; column < 4; ++column) {
              for (int k = 0; k < 4; ++k) product[column] += vector[k] * matrix[k][column];
            }
            return product;
          };
          const auto surface = apply(inverse, {u * 2. - 1., 1. - v * 2., depth, 1.});
          const Vec point = {surface[0] / surface[3], surface[1] / surface[3], surface[2] / surface[3]};
          const Vec mirrored = Add(point, Normal(Add(point, EYE, -1.)), place[2]);
          const auto clip = apply(last, {mirrored[0], mirrored[1], mirrored[2], 1.});
          const double way_x = ((clip[0] / clip[3] * 0.5 + 0.5) - u) * view_width;
          const double way_y = ((0.5 - clip[1] / clip[3] * 0.5) - v) * view_height;
          ways.push_back(static_cast<float>(std::hypot(way_x, way_y)));
          errors.push_back(static_cast<float>(std::hypot(place[0] - (x + 0.5 + way_x), place[1] - (y + 0.5 + way_y))));
        }
      }
      std::ranges::sort(errors);
      std::ranges::sort(ways);
      const size_t count = errors.size();
      const auto at = [count](const std::vector<float>& sorted, double share) { return count == 0 ? 1e9f : sorted[static_cast<size_t>((count - 1) * share)]; };
      Bar(count > 50000 && at(errors, 0.999) <= 0.01f && at(errors, 1.) <= 0.1f, must_fail,
          std::format("{}, {}: {} texels, off by {:.4f} / {:.4f} / {:.4f} texels (median, 99.9 %, worst); the reflections moved {:.2f} (median)", name,
                      divide == 1 ? "100 %" : "DLSS 50 %", count, at(errors, 0.5), at(errors, 0.999), at(errors, 1.), at(ways, 0.5)));
    };
    row("B22 half size, a still camera", EYE, ours, false);
    row("B22 half size, 5 cm to the side", slid, ours, false);
    row("M21 the depth at the texel's own number (B22)", slid, before, true);
    row("M22 not from the texel's centre (B22)", EYE, no_centre, true);
    Bar(HistoryPlaces(scene, 1.f, slid, ours) == HistoryPlaces(scene, 1.f, slid, before), false,
        std::format("B22 full size, {}: ssr_resolve.cs's places bit for bit", divide == 1 ? "100 %" : "DLSS 50 %"));
  }
}

#ifdef TW_WATER_GUIDES_HELD
// The add-on's frame -----------------------------------------------------------------------------------------------------

namespace water = twattila::water_effects;
constexpr uint32_t RIVER = 0x2E9F5935;
constexpr uint32_t PLANE = 0xC9FBACCB;
constexpr uint32_t SEA = 0x2BD86A89;
constexpr uint32_t CAMPAIGN_SEA = 0x05A111E1;
constexpr double WATER_ROUGHNESS = 0.0300061;
// K2's ropes, packed as surface_export.hpp says: the normal (1, 0, 0), albedo (128, 64, 64) / 255, white specular colour, roughness 0.5
// (186 / 255 to the 2.2), reflectance 0.2.
constexpr std::array<uint32_t, 4> ROPE_MATERIAL = {65534u | (32767u << 16), 0u, 1028u | (514u << 11) | (257u << 22), 0xFFFFFFu | (186u << 24)};

// NVIDIA's EnvBRDFApprox2 (DLSS-RR Integration Guide 310.9.16, Appendix) in double.
double SpecularAlbedo(double f0, double f0_green, double linear_roughness, double n_dot_v) {
  const double a = linear_roughness * linear_roughness;
  const double c = std::abs(n_dot_v);
  const double c2 = c * c;
  const double c3 = c2 * c;
  const double a3 = a * a * a;
  const double bias = ((0.99044 - 1.28514 * c) + (1.29678 - 0.755907 * c) * a)
                      / ((1. + 2.92338 * c + 59.4188 * c3) + (20.3225 - 27.0302 * c + 222.592 * c3) * a + (121.563 + 626.13 * c + 316.627 * c3) * a3);
  const double scale = ((0.0365463 + 3.32707 * c) + (9.0632 - 9.04756 * c) * a)
                       / ((1. + 3.59685 * c2 - 1.36772 * c3) + (9.04401 - 16.3174 * c2 + 9.22949 * c3) * a + (5.56589 + 19.7886 * c2 - 20.2123 * c3) * a3);
  return std::clamp(f0 * std::max(scale, 0.) + std::max(bias * std::clamp(f0_green * 50., 0., 1.), 0.), 0., 1.);
}

// The water draws' constants: g_deep_water_colour (c8), g_sea_bed_light_scatter and g_refraction_light_scatter (c10),
// g_ssr_enabled (no cube in the light); no sun, no ambient.
constexpr std::array<double, 4> SCATTER = {0.55, 0.75, 0.8, 0.9};
constexpr double SEA_SCALE = 0.12;
std::array<float, 48> WaterLighting() {
  std::array<float, 48> lighting = {};
  lighting[2] = -1.f;
  lighting[32] = 0.02f;
  lighting[33] = 0.05f;
  lighting[34] = 0.06f;
  for (int k = 0; k < 4; ++k) lighting[40 + k] = static_cast<float>(SCATTER[k]);
  lighting[45] = std::bit_cast<float>(1u);
  return lighting;
}

// The bed's share by the forms read from the game's shaders, in double: `reflectance` the G-buffer's, view depths of the
// water and the bed at a pixel, n.v.
double FormShare(double reflectance, const Vec& ray, double water_z, double bed_z, double n_dot_v) {
  const Vec way = Add({}, ray, bed_z - water_z);
  const double c = std::max(1. - 2. * n_dot_v * n_dot_v, 1e-4);
  double share = 0.;
  for (int k = 0; k < 3; ++k) {
    if (reflectance > 0.1) {
      const double height = std::max(-way[1], 0.);
      share += std::pow(SCATTER[k], height) * std::min(std::pow(SCATTER[3], std::max(bed_z - water_z, 0.)), 1.)
               * (1. - (0.15 + 0.25 * std::pow(c, 5.)) * std::min(4. * height, 1.)) / 3.;
    } else {
      share += std::exp(-2. * std::sqrt(Dot(way, way)) * SEA_SCALE * (1. - SCATTER[k] * SCATTER[3])) * (1. - (0.02 + 0.453839 * std::pow(c, 10.))) / 3.;
    }
  }
  return share;
}

// The game's own bytes of one of its shaders, whatever its shader model.
std::vector<uint8_t> GameCode(const std::filesystem::path& game_shaders, uint32_t hash) {
  for (const auto& file : std::filesystem::directory_iterator(game_shaders)) {
    if (file.path().extension() == ".cso" && file.path().filename().string().starts_with(std::format("0x{:08X}.", hash))) return ReadFile(file.path());
  }
  return {};
}

// The add-on's own table of the game's water draws (addon.cpp WATER_SHADERS), against the bindings the shaders themselves
// name (their reflection data): `game_shaders`, the pack's .cso folder.
std::vector<water::WaterShader> WaterTable(const std::filesystem::path& game_shaders) {
  const std::vector<uint8_t> bytes = ReadFile(std::filesystem::path(repo_root) / "src/games/twattila/addon.cpp");
  const std::string text(bytes.begin(), bytes.end());
  const std::regex row(R"(\{\.hash = 0x([0-9A-F]{8}), \.lighting_slot = (\d+), \.world_input = \d+, \.refraction_slot = (\d+)(?:, \.caustics = false)?, \.bed_depth_slot = (\d+)(?:, \.sea_slot = (\d+))?(?:, \.bend = (RIVER|SEA)_BEND)?\})");
  std::vector<water::WaterShader> table;
  size_t wrong = 0;
  for (std::sregex_iterator found(text.begin(), text.end(), row), end; found != end; ++found) {
    const auto number = [&](int group) { return (*found)[group].matched ? static_cast<UINT>(std::stoul((*found)[group].str())) : 0u; };
    const water::WaterShader shader = {.hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)), .lighting_slot = number(2),
                                       .refraction_slot = number(3), .bed_depth_slot = number(4), .sea_slot = number(5),
                                       .bend = (!(*found)[6].matched ? water::Bend::NONE : ((*found)[6].str() == "SEA" ? water::Bend::SEA : water::Bend::RIVER))};
    table.push_back(shader);
    const std::vector<uint8_t> code = GameCode(game_shaders, shader.hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) {
      ++wrong;
      std::printf("  %08X: %s\n", shader.hash, code.empty() ? "no such file" : "no reflection data");
      continue;
    }
    const auto slot = [&](const char* name, D3D_SHADER_INPUT_TYPE type) {
      D3D11_SHADER_DESC desc = {};
      reflection->GetDesc(&desc);
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bound = {};
        reflection->GetResourceBindingDesc(index, &bound);
        if (bound.Type == type && std::string(bound.Name) == name) return bound.BindPoint;
      }
      return 0u;
    };
    const std::array<UINT, 3> named = {slot("lighting_VS_PS", D3D_SIT_CBUFFER), slot("gbuffer_channel_4_sampler", D3D_SIT_TEXTURE), slot("OceanSharedConstants", D3D_SIT_CBUFFER)};
    if (named != std::array<UINT, 3>{shader.lighting_slot, shader.bed_depth_slot, shader.sea_slot}) {
      ++wrong;
      std::printf("  %08X names b%u, t%u, b%u, the table b%u, t%u, b%u\n", shader.hash, named[0], named[1], named[2], shader.lighting_slot, shader.bed_depth_slot, shader.sea_slot);
    }
  }
  Bar(table.size() == 18 && wrong == 0, false, std::format("B9 the table of the game's water draws: {} rows, {} off the shaders' own bindings", table.size(), wrong));
  return table;
}

// S7 the add-on's table of the game's sun draws (addon.cpp LIGHT_BOUNCE_DRAWS), its sun_map_slot against the textures the shaders themselves name:
// every standard draw with a sun map has its slot, the map's constants at b1 and 720 bytes long; the others none, the skins' on purpose (a standard
// draw comes before them). Planted fault 11: C64DB947's map at another slot. The light on the waters' beds takes its hook at these draws behind the one
// that binds the shadows' mask, else the mask is not there yet. Planted fault 12: that one registered last.
void SunMapTable(const std::filesystem::path& game_shaders) {
  const std::vector<uint8_t> bytes = ReadFile(std::filesystem::path(repo_root) / "src/games/twattila/addon.cpp");
  const std::string addon(bytes.begin(), bytes.end());
  const size_t from = addon.find("LIGHT_BOUNCE_DRAWS = {{");
  const size_t to = addon.find("}};", from);
  const std::string table = ((from == std::string::npos || to == std::string::npos) ? std::string() : addon.substr(from, to + 2 - from));
  struct Read {
    size_t rows = 0;
    size_t standard_maps = 0;
    size_t skin_maps = 0;
    size_t wrong = 0;
  };
  const auto read = [&](const std::string& text) {
    static const std::regex ROW(R"(\{\.shader_hash = 0x([0-9A-F]{8}),([^}]*)\})");
    static const std::regex SLOT(R"(\.sun_map_slot = (\d+))");
    Read result;
    for (std::sregex_iterator found(text.begin(), text.end(), ROW), end; found != end; ++found) {
      ++result.rows;
      const auto hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16));
      const std::string fields = (*found)[2].str();
      const bool standard = fields.find(".standard = true") != std::string::npos;
      std::smatch slot;
      const UINT told = (std::regex_search(fields, slot, SLOT) ? static_cast<UINT>(std::stoul(slot[1].str())) : UINT_MAX);
      const std::vector<uint8_t> code = GameCode(game_shaders, hash);
      ComPtr<ID3D11ShaderReflection> reflection;
      if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) {
        ++result.wrong;
        continue;
      }
      UINT map = UINT_MAX;
      UINT constants = UINT_MAX;
      D3D11_SHADER_DESC desc = {};
      reflection->GetDesc(&desc);
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bound = {};
        reflection->GetResourceBindingDesc(index, &bound);
        const std::string_view name = bound.Name;
        if (bound.Type == D3D_SIT_TEXTURE && (name == "g_tShadowBuffer_SM50" || name == "g_tHardShadowBuffer_SM41" || name == "sHardShadowBuffer")) {
          map = bound.BindPoint;
        } else if (bound.Type == D3D_SIT_CBUFFER && name == "shadowmap_PS") {
          constants = bound.BindPoint;
        }
      }
      D3D11_SHADER_BUFFER_DESC shadow = {};
      if (constants != UINT_MAX) reflection->GetConstantBufferByName("shadowmap_PS")->GetDesc(&shadow);
      result.standard_maps += (standard && map != UINT_MAX) ? 1 : 0;
      result.skin_maps += (!standard && map != UINT_MAX) ? 1 : 0;
      const bool right = told == (standard ? map : UINT_MAX) && (told == UINT_MAX || (constants == 1 && shadow.Size == 720));
      if (!right) {
        ++result.wrong;
        std::printf("  %08X: the table's sun map t%d, the shader's t%d, its constants b%d, %u bytes\n", hash, static_cast<int>(told), static_cast<int>(map), static_cast<int>(constants), shadow.Size);
      }
    }
    return result;
  };
  const Read ours = read(table);
  Bar(ours.rows == 50 && ours.standard_maps == 20 && ours.skin_maps == 20 && ours.wrong == 0, false,
      std::format("S7 the sun draws' maps: {} rows, {} standard ones with a map, {} skins' left out on purpose, {} off the shaders' own bindings", ours.rows, ours.standard_maps, ours.skin_maps, ours.wrong));
  const Read fault = read(std::regex_replace(table, std::regex(R"((0xC64DB947,[^}]*\.sun_map_slot = )8)"), "$014"));
  Bar(fault.wrong == 0, true, std::format("S7 planted fault 11, C64DB947's map at t4: {} off", fault.wrong));
  constexpr std::string_view MASK = "twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);";
  constexpr std::string_view BED_LIGHT = "twattila::water_light::OnSunDraw, {";
  const auto behind = [&](const std::string& text) {
    const size_t bed_light = text.find(BED_LIGHT);
    return bed_light != std::string::npos && text.rfind(MASK) < bed_light;
  };
  Bar(behind(addon), false, "S7 addon.cpp takes the bed light's hook behind the shadow mask's");
  Bar(behind(addon + std::string(MASK)), true, "S7 planted fault 12, the shadow mask's hook last");
}

// One of the game's water pixel shaders with a vertex shader that hands it a flat sea at height 0.
struct GameWater {
  uint32_t hash = 0;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11VertexShader> vertex;
};

// `with_normal`: as the add-on has it write its wave's normal; `scaled`: with its patch for a render size below 100 % first.
GameWater LoadWater(const std::filesystem::path& game_shaders, uint32_t hash, bool with_normal = false, bool scaled = false) {
  GameWater loaded = {.hash = hash};
  std::vector<uint8_t> code = GameCode(game_shaders, hash);
  if (scaled) {
    namespace share = twattila::view_share;
    const std::vector<std::string> whole(share::WHOLE_TEXTURES.begin(), share::WHOLE_TEXTURES.end());
    const auto program = twattila::dxbc::Read(code);
    code = share::internal::Patch(code, share::internal::Reflect(code, program, whole, {}), 0, false).code;
  }
  if (with_normal) code = water::PatchWaveNormal(code, std::ranges::find(water::water_shaders, hash, &water::WaterShader::hash)->bend);
  if (code.empty()) {
    std::printf("FAIL setup: the water shader %08X was not patched\n", hash);
    std::exit(1);
  }
  loaded.pixel = PixelShader(code.data(), code.size());
  // Each shader's input signature, in its order: the registers must match.
  const char* outputs = nullptr;
  const char* writes = nullptr;
  switch (hash) {
    case RIVER:
      outputs = "float4 a : TEXCOORD0; float3 b : TEXCOORD2; float4 c : TEXCOORD4; float4 d : TEXCOORD5; float4 e : TEXCOORD6; float4 f : TEXCOORD1; float2 g : TEXCOORD7;";
      writes = "o.a = float4(world, o.p.w); o.d = uv.xyxy;";
      break;
    case PLANE:
      outputs = "float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD3; float4 d : TEXCOORD4;";
      writes = "o.a = uv.xyxy; o.b = uv.xyyx; o.c = float4(world, o.p.w);";
      break;
    case SEA:
      outputs = "float3 a : COLOR0; float4 b : TEXCOORD1; float4 c : TEXCOORD2; float4 d : TEXCOORD3; float3 e : TEXCOORD4; float4 f : TEXCOORD5; float4 g : TEXCOORD6;";
      writes = "o.b = float4(world, 1); o.c = o.p; o.d = o.p; o.f = uv.xyyx; o.g = o.p.wwww;";
      break;
    default:
      outputs = "float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD3; float4 d : TEXCOORD4;";
      writes = "o.c = float4(world, 1); o.d = o.p;";
      break;
  }
  const std::string source = std::format(R"(
cbuffer camera : register(b0) {{ float4 m[4] : packoffset(c9); }}
struct Output {{ float4 p : SV_Position; {} }};
Output main(uint id : SV_VertexID) {{
  Output o = (Output)0;
  const float3 world = float3((id == 1 || id == 2 || id == 4) ? 6000 : -6000, 0, (id == 2 || id == 4 || id == 5) ? 6000 : -50);
  const float2 uv = world.xz * 0.05;
  o.p = float4(dot(m[0], float4(world, 1)), dot(m[1], float4(world, 1)), dot(m[2], float4(world, 1)), dot(m[3], float4(world, 1)));
  {}
  return o;
}})", outputs, writes);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  const HRESULT compiled = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, blob.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(compiled) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  Must(compiled, "the water's vertex shader");
  Must(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, loaded.vertex.GetAddressOf()), "the water's vertex shader");
  return loaded;
}

// Every compute slot the add-on's passes use, with something of the "game's" in it (B14).
struct ComputeStage {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, 11> views;
  ComPtr<ID3D11SamplerState> sampler;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 8> storage;
  std::array<ComPtr<ID3D11Buffer>, 3> constants;

  ComputeStage() {
    Must(device->CreateComputeShader(__ssr_rr_hits.data(), __ssr_rr_hits.size(), nullptr, shader.GetAddressOf()), "a compute shader");
    const uint32_t texel = 0;
    for (auto& view : views) view = ViewOf(Texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &texel).Get());
    for (auto& view : storage) {
      Must(device->CreateUnorderedAccessView(Texture(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS).Get(), nullptr, view.GetAddressOf()), "a storage view");
    }
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_MIRROR, .AddressV = D3D11_TEXTURE_ADDRESS_MIRROR,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_MIRROR, .MaxAnisotropy = 2, .ComparisonFunc = D3D11_COMPARISON_NEVER};
    Must(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "a sampler");
    const std::array<float, 4> zeros = {};
    for (auto& buffer : constants) buffer = Constants(zeros.data(), sizeof(zeros));
  }
  void Bind() const {
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    for (UINT slot = 0; slot < views.size(); ++slot) context->CSSetShaderResources(slot, 1, views[slot].GetAddressOf());
    for (UINT slot = 0; slot < storage.size(); ++slot) context->CSSetUnorderedAccessViews(slot, 1, storage[slot].GetAddressOf(), nullptr);
    for (UINT slot = 0; slot < constants.size(); ++slot) context->CSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  }
  // The slots that hold something else now; the stage left empty.
  size_t Changed() const {
    size_t changed = 0;
    ComPtr<ID3D11ComputeShader> bound;
    context->CSGetShader(bound.GetAddressOf(), nullptr, nullptr);
    changed += bound == shader ? 0 : 1;
    ComPtr<ID3D11SamplerState> bound_sampler;
    context->CSGetSamplers(0, 1, bound_sampler.GetAddressOf());
    changed += bound_sampler == sampler ? 0 : 1;
    for (UINT slot = 0; slot < views.size(); ++slot) {
      ComPtr<ID3D11ShaderResourceView> view;
      context->CSGetShaderResources(slot, 1, view.GetAddressOf());
      changed += view == views[slot] ? 0 : 1;
    }
    for (UINT slot = 0; slot < storage.size(); ++slot) {
      ComPtr<ID3D11UnorderedAccessView> view;
      context->CSGetUnorderedAccessViews(slot, 1, view.GetAddressOf());
      changed += view == storage[slot] ? 0 : 1;
    }
    for (UINT slot = 0; slot < constants.size(); ++slot) {
      ComPtr<ID3D11Buffer> buffer;
      context->CSGetConstantBuffers(slot, 1, buffer.GetAddressOf());
      changed += buffer == constants[slot] ? 0 : 1;
    }
    context->ClearState();
    return changed;
  }
};

struct Guides {
  std::vector<uint32_t> diffuse, specular;
  std::vector<uint64_t> normals;
  std::vector<uint8_t> roughness;
  bool operator==(const Guides&) const = default;
};

// One scene's textures for frames: the bed's G-buffer and the water's, copied into the game's own.
struct FrameScene {
  const Scene* scene = nullptr;
  Pass pass;
  std::array<ComPtr<ID3D11Texture2D>, 4> water, bed;
};

FrameScene MakeFrameScene(const Scene& scene) {
  FrameScene made = {.scene = &scene, .pass = MakePass(scene, 1.f)};
  made.water = made.pass.gbuffer;
  made.bed = {Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_normal.data()),
              Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_colour.data()),
              Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_material.data()),
              Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.bed_depth_stencil.data())};
  return made;
}

// B29: the device's CreateBuffer and CreateTexture2D with some of the add-on's refused.
struct Refusing {
  using Buffer = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
  using Texture = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
  static constexpr size_t CREATE_BUFFER = 3;
  static constexpr size_t CREATE_TEXTURE_2D = 5;
  static inline Buffer buffer = nullptr;
  static inline Texture texture = nullptr;
  static inline UINT lighting_bytes = 0;
  static inline std::array<size_t, 3> asked = {};  // Water Clarity's copy, the caustics' tile, the torches' records

  static HRESULT __stdcall CreateBuffer(ID3D11Device* self, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Buffer** made) {
    const bool clarity = desc->ByteWidth == lighting_bytes && desc->BindFlags == D3D11_BIND_SHADER_RESOURCE;
    const bool torches = desc->ByteWidth == twattila::screen_space_lights::internal::MAX_DRAWS * 16 && desc->BindFlags == D3D11_BIND_SHADER_RESOURCE;
    if (!clarity && !torches) return buffer(self, desc, data, made);
    ++asked[clarity ? 0 : 2];
    return E_OUTOFMEMORY;
  }
  static HRESULT __stdcall CreateTexture2D(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** made) {
    if (desc->Width != water::WATER_CAUSTICS_SIZE || desc->Format != DXGI_FORMAT_R16_FLOAT) return texture(self, desc, data, made);
    ++asked[1];
    return E_OUTOFMEMORY;
  }
  static void Patch(size_t slot, void* body) {
    void** const entry = &(*reinterpret_cast<void***>(device.Get()))[slot];
    DWORD protection = 0;
    if (VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &protection) == FALSE) {
      std::printf("FAIL setup: the device's table\n");
      std::exit(1);
    }
    *entry = body;
    VirtualProtect(entry, sizeof(void*), protection, &protection);
  }

  explicit Refusing(UINT bytes) {
    void** const table = *reinterpret_cast<void***>(device.Get());
    buffer = reinterpret_cast<Buffer>(table[CREATE_BUFFER]);
    texture = reinterpret_cast<Texture>(table[CREATE_TEXTURE_2D]);
    lighting_bytes = bytes;
    asked = {};
    Patch(CREATE_BUFFER, reinterpret_cast<void*>(&CreateBuffer));
    Patch(CREATE_TEXTURE_2D, reinterpret_cast<void*>(&CreateTexture2D));
  }
  ~Refusing() {
    Patch(CREATE_BUFFER, reinterpret_cast<void*>(buffer));
    Patch(CREATE_TEXTURE_2D, reinterpret_cast<void*>(texture));
  }
  Refusing(const Refusing&) = delete;
  Refusing& operator=(const Refusing&) = delete;
};

// `fog_mode`: part F alone, in the program's mode of that name; `weathers_path`: its table.
void GuidesTests(const std::filesystem::path& game_shaders, int rounds = 0, const std::string& fog_mode = {}, const std::string& weathers_path = {}) {
  // The guides' switches as in the game (part F sets its own): read once, at the first evaluation.
  SetEnvironmentVariableW(L"RENODX_TW_RR_FOG_GUIDES", nullptr);
  SetEnvironmentVariableW(L"RENODX_TW_RR_GRAY_GUIDES", nullptr);
  ssr::hit_distance_shader = __ssr_rr_hits;
  aa::late_guides_shader = __aa_rr_late_guides;
  aa::surface_guides_shader = __aa_rr_surface_guides;
  aa::last_guides_shader = __aa_rr_guides_last;
  SunMapTable(game_shaders);
  const std::vector<water::WaterShader> table = WaterTable(game_shaders);
  water::water_shaders = table;
  // Rivers' reflectance (38 / 255) in the planted water: the river form of the bed's share.
  const Scene scene = MakeScene(W, H, 38);
  const Scene half_scene = MakeScene(W / 2, H / 2, 38);
  FrameScene full = MakeFrameScene(scene);
  FrameScene half = MakeFrameScene(half_scene);
  const Scene wavy_scene = MakeScene(W / 2, H / 2, 38, 0.2);  // B11b's: the bed bent by pixels
  FrameScene wavy = MakeFrameScene(wavy_scene);
  const auto ssr01 = PixelShader(__0x47D75349.data(), __0x47D75349.size());

  // The game's G-buffer: the bed's copied in before the sun light draw, the water after it; its copy of the depth, made
  // before the water and again after it.
  constexpr UINT COLOUR = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  std::array<ComPtr<ID3D11Texture2D>, 4> gbuffer;
  for (size_t index = 0; index < 3; ++index) gbuffer[index] = Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, COLOUR);
  gbuffer[3] = Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  const auto depth_copy = Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE);
  const auto depth_copy_view = ViewOf(depth_copy.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  const auto depth_view = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  const auto fill = [&](const std::array<ComPtr<ID3D11Texture2D>, 4>& from) {
    for (size_t index = 0; index < 4; ++index) context->CopyResource(gbuffer[index].Get(), from[index].Get());
  };
  for (Pass* pass : {&full.pass, &half.pass, &wavy.pass}) {
    for (size_t index = 0; index < 3; ++index) pass->views[index] = ViewOf(gbuffer[index].Get());
    pass->views[3] = depth_copy_view;
    pass->views[8] = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
  }
  D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11DepthStencilView> dsv;
  Must(device->CreateDepthStencilView(gbuffer[3].Get(), &dsv_desc, dsv.GetAddressOf()), "the depth-stencil view");
  dsv_desc.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
  ComPtr<ID3D11DepthStencilView> read_only_dsv;
  Must(device->CreateDepthStencilView(gbuffer[3].Get(), &dsv_desc, read_only_dsv.GetAddressOf()), "the depth-stencil view");
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  ComPtr<ID3D11DepthStencilState> depth_state;
  Must(device->CreateDepthStencilState(&depth_desc, depth_state.GetAddressOf()), "the depth state");
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> raster_state;
  Must(device->CreateRasterizerState(&raster_desc, raster_state.GetAddressOf()), "the raster state");

  // The game's water draws' other inputs.
  const auto lighting_values = WaterLighting();
  const auto lighting = Constants(lighting_values.data(), sizeof(lighting_values));
  std::array<float, 20> sea_values = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.05f, 0.11f, 1.f, 1.f, static_cast<float>(SEA_SCALE)};
  const auto sea_constants = Constants(sea_values.data(), sizeof(sea_values));
  std::array<float, 16> fog_values = {};
  fog_values[7] = 1.f;
  const auto fog = Constants(fog_values.data(), sizeof(fog_values));
  const std::array<float, 180> no_values = {};
  const auto zeros = Constants(no_values.data(), sizeof(no_values));
  const std::array<float, 8> world_values = {0.05f, 0.11f, 0.f, 0.f, 100.f, 100.f, 0.f, 0.f};  // g_sea_uv_scale, g_swell_uv_scale; g_wp_world_size
  const auto world_constants = Constants(world_values.data(), sizeof(world_values));
  const auto make_waves = [](double strength) {
    std::vector<uint32_t> waves(64 * 64);
    for (uint32_t index = 0; index < waves.size(); ++index) {
      const double x = (index % 64) * 6.28318530718 / 64.;
      const double y = (index / 64) * 6.28318530718 / 64.;
      const double a = 0.5 + strength * std::sin(x) * std::cos(2. * y);
      const double b = 0.5 + strength * std::cos(x + y);
      waves[index] = Pack(a, b, a, b);
    }
    return ViewOf(Texture(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, waves.data()).Get());
  };
  const auto weak_waves = make_waves(0.03);
  const auto river_waves = make_waves(0.2);  // the recorded river's bend at alpha 1: 4 pixels median
  auto wave_view = weak_waves;
  const uint32_t opaque_black = 0xFF000000u;
  const uint32_t white = 0xFFFFFFFFu;
  const auto black_view = ViewOf(Texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &opaque_black).Get());
  const auto white_view = ViewOf(Texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &white).Get());
  const D3D11_SAMPLER_DESC wrap_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                        .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> wrap;
  Must(device->CreateSamplerState(&wrap_desc, wrap.GetAddressOf()), "a sampler");
  auto clamp_desc = wrap_desc;
  clamp_desc.AddressU = clamp_desc.AddressV = clamp_desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  ComPtr<ID3D11SamplerState> clamp;
  Must(device->CreateSamplerState(&clamp_desc, clamp.GetAddressOf()), "a sampler");
  const auto light = Texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, COLOUR);
  std::array<ComPtr<ID3D11RenderTargetView>, 4> water_targets;
  for (size_t index = 0; index < 4; ++index) {
    Must(device->CreateRenderTargetView((index < 3 ? gbuffer[index] : light).Get(), nullptr, water_targets[index].GetAddressOf()), "a target");
  }
  // Binds one of the game's water draws over a bed of one colour (the refraction's texture), then `draw`s.
  const std::array<float, 4> half_share = {0.5f, 0.5f, 0.5f, 0.5f};
  const auto share_constants = Constants(half_share.data(), sizeof(half_share));  // view_share's b12 at DLSS 50 %
  const auto draw_water = [&](const GameWater& shader, ID3D11ShaderResourceView* bed_colour, const std::function<void()>& before, bool scaled = false,
                              ID3D11Buffer* water_lighting = nullptr) {
    const Pass& view = (scaled ? half : full).pass;
    const UINT share = scaled ? 2 : 1;
    std::array<ID3D11RenderTargetView*, 4> targets = {};
    for (size_t index = 0; index < 4; ++index) targets[index] = water_targets[index].Get();
    context->OMSetRenderTargets(4, targets.data(), dsv.Get());
    context->OMSetDepthStencilState(depth_state.Get(), 0);
    context->RSSetState(raster_state.Get());
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W / share), .Height = static_cast<float>(H / share), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shader.vertex.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, view.camera.GetAddressOf());
    if (scaled) context->PSSetConstantBuffers(12, 1, share_constants.GetAddressOf());
    context->PSSetShader(shader.pixel.Get(), nullptr, 0);
    std::array<ID3D11SamplerState*, 11> states = {};
    states.fill(wrap.Get());
    std::array<ID3D11ShaderResourceView*, 11> views = {};
    std::array<ID3D11Buffer*, 7> buffers = {view.camera.Get(), zeros.Get(), (water_lighting != nullptr ? water_lighting : lighting.Get())};
    views[0] = wave_view.Get();
    size_t depth_sampler = 2;
    size_t bed_sampler = 5;  // the refraction's
    if (shader.hash == RIVER || shader.hash == PLANE) {
      views[2] = bed_colour;
      views[3] = depth_copy_view.Get();
      buffers[3] = fog.Get();
      buffers[4] = zeros.Get();
      if (shader.hash == RIVER) {
        depth_sampler = 3;
      } else {
        bed_sampler = 4;
      }
    } else if (shader.hash == SEA) {
      views[1] = wave_view.Get();
      views[2] = wave_view.Get();
      views[3] = depth_copy_view.Get();
      views[5] = bed_colour;
      bed_sampler = 7;
      buffers[3] = sea_constants.Get();
    } else {
      views[1] = wave_view.Get();
      views[2] = wave_view.Get();
      views[3] = wave_view.Get();
      views[4] = depth_copy_view.Get();
      views[6] = bed_colour;
      bed_sampler = 6;
      views[8] = black_view.Get();
      buffers[3] = zeros.Get();
      buffers[4] = sea_constants.Get();
      buffers[5] = world_constants.Get();
      buffers[6] = world_constants.Get();
    }
    states[depth_sampler] = samplers[2].Get();
    states[bed_sampler] = clamp.Get();
    context->PSSetSamplers(0, 11, states.data());
    context->PSSetShaderResources(0, 11, views.data());
    context->PSSetConstantBuffers(0, 7, buffers.data());
    if (before) before();
    context->Draw(6, 0);
    context->ClearState();
  };
  const auto on_water_bed = [&](uint32_t hash) {
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 6, .instance_count = 1}, .matched_shader_hash = hash};
    water::OnWaterBed(command);
  };

  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  const auto camera_at = [](const Vec& eye) {
    aa::internal::Camera camera = {.projection_z = {1.f, -1.f}, .valid = true};
    const auto put = [](std::array<float, 16>* registers, const Matrix& matrix) {
      for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) (*registers)[column * 4 + row] = static_cast<float>(matrix[row][column]);
      }
    };
    const Matrix view_projection = Multiply(View(eye), PROJECTION);
    put(&camera.view_projection, view_projection);
    put(&camera.inverse_view_projection, Inverse(view_projection));
    put(&camera.projection, PROJECTION);
    put(&camera.inverse_projection, Inverse(PROJECTION));
    for (int k = 0; k < 3; ++k) camera.position[k] = static_cast<float>(eye[k]);
    return camera;
  };

  aa::Settings settings = {.method = aa::Method::DLAA, .ray_reconstruction = true};
  settings.motion_format = DXGI_FORMAT_R16G16_FLOAT;
  settings.water_guide = aa::WATER_GUIDE_NVIDIA;
  settings.late_guides = true;

  // The bridge as Prepare leaves it for these settings, its textures plain ones; a fake helper that answers each request.
  auto& bridge = bridge_ns::bridge;
  static bridge_ns::Shared shared = {};
  shared.ready = 1;
  bridge.shared = &shared;
  bridge.started = true;
  Must(device.As(&bridge.device), "ID3D11Device5");
  bridge.width = W;
  bridge.height = H;
  bridge.input_width = W;
  bridge.input_height = H;
  bridge.guides = true;
  bridge.fg_format = twattila::frame_generation::Format();
  bridge.upscaler = aa::UpscalerOf(settings.method);
  bridge.fg_backend = settings.frame_backend;
  bridge.hit_distance_fill = true;
  const auto formats = aa::internal::MotionFormatsFor(settings);
  // Without ray tracing Prepare asks for none of its textures: options that differ make the whole set anew.
  bridge.options = {.motion_format = formats.upscaler, .depth_format = formats.depth, .exposure_texture = false,
                    .bounce = false, .light_mask = false, .tint = false, .vertex_rows = 0};
  bridge.color = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.depth = Storage(formats.depth);
  bridge.motion = Storage(formats.upscaler);
  bridge.output = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
  // Part F: the bridge's own format, which its pass reads in place.
  const DXGI_FORMAT albedo_format = fog_mode.empty() ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R11G11B10_FLOAT;
  bridge.diffuse_albedo = Storage(albedo_format);
  bridge.specular_albedo = Storage(albedo_format);
  bridge.normals = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.roughness = Storage(DXGI_FORMAT_R8_UNORM);
  bridge.rr_hit_distance = Storage(DXGI_FORMAT_R16_FLOAT);
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  Must(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())), "the fence");
  std::atomic<bool> stop = false;
  std::atomic<uint32_t> evaluations = 0;
  std::atomic<uint32_t> hit_distances = 0;
  std::array<ComPtr<ID3D11Texture2D>, 2> given;  // part F: the colour guides as the helper gets them
  if (!fog_mode.empty()) {
    for (auto& texture : given) texture = Texture(W, H, albedo_format, D3D11_BIND_SHADER_RESOURCE);
  }
  std::atomic<uint32_t> evaluated_frame = 0;         // rt_frame of the last request to the upscaler
  std::atomic<uint32_t> bounce_flags = 0;            // rt_reflection_flags of the last bounce request
  std::atomic<bool> refuse_reflections = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      ++evaluations;
      hit_distances += shared.rr_hit_distance_written;
      if (given[0]) {
        // The frame's thread waits for the answer (`steady` is taken back before each evaluation): the context is this one's.
        context->CopyResource(given[0].Get(), bridge.diffuse_albedo.texture.Get());
        context->CopyResource(given[1].Get(), bridge.specular_albedo.texture.Get());
      }
      if (shared.rt_request == 0 && shared.fg_request == 0) {
        evaluated_frame = shared.rt_frame;
      }
      if (shared.rt_request == 2) {
        bounce_flags = shared.rt_reflection_flags;
      }
      shared.evaluated = (shared.rt_request == 3 && refuse_reflections) ? 0 : 1;
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });

  auto& runtime = aa::internal::runtime;
  static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};
  const auto frame_target = Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, COLOUR);
  const auto pass_settings = Settings(true);
  const ComputeStage compute;
  size_t compute_changed = 0;
  const auto read_guides = [&] {
    return Guides{.diffuse = tw_test::AlbedoBytes<uint32_t>(Read<uint64_t>(bridge.diffuse_albedo.texture.Get())),
                  .specular = tw_test::AlbedoBytes<uint32_t>(Read<uint64_t>(bridge.specular_albedo.texture.Get())),
                  .normals = Read<uint64_t>(bridge.normals.texture.Get()), .roughness = Read<uint8_t>(bridge.roughness.texture.Get())};
  };
  Guides sun_guides;
  // Part F: `judged_rows` rows of a guide from `judged_top` on, and the sun light draw's guides there.
  constexpr UINT judged_rows = 32;
  UINT judged_top = 0;
  const auto read_rows = [&](ID3D11Texture2D* texture) {
    const D3D11_BOX box = {.left = 0, .top = judged_top, .front = 0, .right = W, .bottom = judged_top + judged_rows, .back = 1};
    const auto rows = Texture(W, judged_rows, albedo_format, D3D11_BIND_SHADER_RESOURCE);
    context->CopySubresourceRegion(rows.Get(), 0, 0, 0, 0, texture, 0, &box);
    return Read<uint32_t>(rows.Get());
  };
  fog_test::GuideWords sun_words;
  // B24: what is not the sky in five upright stripes, each a gloss.
  constexpr std::array<double, 5> GLOSSES = {0.97, 0.5, 0.33, 0.31, 0.};
  const auto stripe = [](size_t at) { return std::min<size_t>((at % W) * 5 / W, 4); };
  FrameScene striped = full;
  for (const bool bed : {false, true}) {
    auto texels = bed ? scene.bed_normal : Read<uint32_t>(full.water[0].Get());
    for (size_t at = 0; at < texels.size(); ++at) {
      if (scene.kind[at] == SKY || (!bed && scene.kind[at] == WATER)) continue;
      texels[at] = (texels[at] & 0xFFFFFFu) | (static_cast<uint32_t>(GLOSSES[stripe(at)] * 255. + 0.5) << 24);
    }
    (bed ? striped.bed : striped.water)[0] = Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, texels.data());
  }
  struct Options {
    aa::Settings settings;
    bool reflection_pass = true;           // Screen Space Reflections on
    std::function<void()> water;           // the water's draws (default: the hook, then the planted water)
    std::function<void()> before_pass;     // right before the reflection pass's hooks
    std::function<void()> middle;          // between the hooks after the reflection draw and the rest of the frame
    std::function<void()> after;           // drawn since
    bool scaled = false;                   // DLSS 50 %
    bool glosses = false;                  // B24's armour
    Vec eye = EYE;
  };
  const auto frame = [&](const Options& options) {
    FrameScene& drawn = options.glosses ? striped : (options.scaled ? half : full);
    aa::Update(&swapchain, options.settings);
    ssr::Update(true, false, 0);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.uploads.clear();
      runtime.uploads.push_back({.buffer = drawn.pass.camera.Get(), .camera = camera_at(options.eye)});
      if (options.scaled) {
        runtime.render_width = W / 2;
        runtime.render_height = H / 2;
      }
    }
    fill(drawn.bed);
    context->CopyResource(depth_copy.Get(), gbuffer[3].Get());
    context->OMSetRenderTargets(0, nullptr, read_only_dsv.Get());
    std::array<ID3D11ShaderResourceView*, 4> views = {drawn.pass.views[0].Get(), drawn.pass.views[1].Get(), drawn.pass.views[2].Get(), depth_view.Get()};
    context->PSSetShaderResources(0, 4, views.data());
    context->PSSetConstantBuffers(0, 1, drawn.pass.camera.GetAddressOf());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    context->ClearState();
    if (!bridge.diffuse_albedo.texture) {
      std::printf("FAIL setup: Prepare let the planted set go to make another: bridge.options is not what it asks for\n");
      std::exit(1);
    }
    if (fog_mode.empty()) {
      sun_guides = read_guides();
    } else {
      sun_words = {.diffuse = read_rows(bridge.diffuse_albedo.texture.Get()), .specular = read_rows(bridge.specular_albedo.texture.Get())};
      bridge.steady = {};
    }
    if (options.water) {
      options.water();
    } else {
      const std::array<ID3D11Buffer*, 3> buffers = {nullptr, nullptr, lighting.Get()};
      context->PSSetShaderResources(2, 1, white_view.GetAddressOf());
      context->PSSetShaderResources(3, 1, depth_copy_view.GetAddressOf());
      context->PSSetConstantBuffers(0, 3, buffers.data());
      on_water_bed(RIVER);
      context->ClearState();
      fill(drawn.water);
    }
    // The next draw's constants, and the game's copy of the depth right after its last water draw.
    context->UpdateSubresource(lighting.Get(), 0, nullptr, no_values.data(), 0, 0);
    context->UpdateSubresource(sea_constants.Get(), 0, nullptr, no_values.data(), 0, 0);
    context->CopyResource(depth_copy.Get(), gbuffer[3].Get());
    if (options.reflection_pass) {
      DrawPass(drawn.pass, ssr01.Get(), pass_settings.Get(),
               [&] {
                 if (options.before_pass) options.before_pass();
                 twattila::rt_scene::OnReflectionDraw(&commands);
                 compute.Bind();
               },
               [&] {
                 twattila::rt_scene::OnReflectionDrawn(&commands);
                 if (options.middle) options.middle();
               });
      compute_changed += compute.Changed();
    }
    if (options.after) options.after();
    context->UpdateSubresource(lighting.Get(), 0, nullptr, lighting_values.data(), 0, 0);
    context->UpdateSubresource(sea_constants.Get(), 0, nullptr, sea_values.data(), 0, 0);
    compute.Bind();
    {
      const std::unique_lock lock(runtime.mutex);
      if (!aa::internal::PrepareSize(device.Get(), W, H, options.settings.method)) {
        std::printf("FAIL setup: the frame's textures\n");
        std::exit(1);
      }
      aa::internal::Apply(context.Get(), frame_target.Get(), options.scaled, twattila::upscaler_feed::ColorStage::TONE_MAPPED);
    }
    compute_changed += compute.Changed();
  };

  // What the guides are against NVIDIA's blend in double: the bed's share `shares` (a value a pixel, the game's own; null:
  // the forms'), the water's values from the G-buffer as it was drawn, the bed's the sun light draw's guides. Every other
  // pixel: the sun light draw's bytes, but in `since` (drawn after the reflection pass).
  struct Expected {
    const Scene* scene = nullptr;
    const std::vector<float>* shares = nullptr;
    bool bed = true;
    std::array<UINT, 4> since = {};  // left, top, right, bottom
    const std::vector<std::array<float, 2>>* places = nullptr;  // the pixel the picture shows the bed of (null: the river's by the form)
    const std::vector<uint8_t>* left_out = nullptr;             // 1: a water pixel not judged
  };
  // The pixel a river or plane shader shows the bed of at (x, y), by its form: bent by the same part of the view (`seen`'s size) at every
  // render size; `alpha`: the refraction's.
  const auto river_place = [](const Scene& seen, double x, double y, const Vec& normal, double height, double alpha) {
    const double amount = alpha * std::min(4. * std::max(height, 0.), 1.) / 120.;
    return std::array<double, 2>{x + normal[0] * amount * seen.width, y + normal[2] * amount * seen.height};
  };
  struct Judgement {
    std::array<size_t, 7> wrong = {};  // the water's normals, roughness, diffuse, specular; other pixels; drawn since; form against game
    size_t water = 0;
    double least = 1., most = 0.;
  };
  const auto judge = [&](const Guides& guides, const Expected& expected) {
    const auto normals = Read<uint32_t>(gbuffer[0].Get());
    const auto colours = Read<uint32_t>(gbuffer[1].Get());
    const auto materials = Read<uint32_t>(gbuffer[2].Get());
    const auto depths = Read<uint32_t>(depth_copy.Get());
    const auto hits = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
    std::vector<Judgement> rows(H);
    Parallel(H, [&](UINT y) {
      Judgement& row = rows[y];
      for (UINT x = 0; x < W; ++x) {
        const size_t at = size_t{y} * W + x;
        const Vec given_normal = {Half(static_cast<uint16_t>(guides.normals[at])), Half(static_cast<uint16_t>(guides.normals[at] >> 16)),
                                  Half(static_cast<uint16_t>(guides.normals[at] >> 32))};
        const bool inside = x < expected.scene->width && y < expected.scene->height;
        const Vec ray = PixelRay(x + 0.5, y + 0.5, expected.scene->width, expected.scene->height);
        const Vec to_eye = Normal(Add({}, ray, -1.));
        if (x >= expected.since[0] && x < expected.since[2] && y >= expected.since[1] && y < expected.since[3]) {
          row.wrong[5] += ((guides.diffuse[at] & 0xFFu) >= 127u && (guides.diffuse[at] & 0xFFu) <= 128u && (guides.specular[at] & 0xFFFFFFu) == 0u
                           && guides.roughness[at] == 255u && Dot(given_normal, to_eye) >= 0.999 && hits[at] == 0u)
                              ? 0
                              : 1;
          continue;
        }
        if (!inside || ((materials[at] >> 24) & 4u) == 0u) {
          row.wrong[4] += (guides.diffuse[at] == sun_guides.diffuse[at] && guides.specular[at] == sun_guides.specular[at]
                           && guides.normals[at] == sun_guides.normals[at] && guides.roughness[at] == sun_guides.roughness[at])
                              ? 0
                              : 1;
          continue;
        }
        if (expected.left_out != nullptr && (*expected.left_out)[at] != 0) continue;
        ++row.water;
        const auto channel = [](uint32_t texel, int k) { return ((texel >> (8 * k)) & 255u) / 255.; };
        const Vec normal = Normal({channel(normals[at], 0) * 2. - 1., channel(normals[at], 1) * 2. - 1., channel(normals[at], 2) * 2. - 1.});
        const double n_dot_v = Dot(normal, to_eye);
        const double reflectance = channel(colours[at], 3);
        const uint32_t bed_depth = expected.scene->bed_depth_stencil[at] & 0xFFFFFFu;
        const auto z_of = [](uint32_t depth) { return 1. / (1. - (depth & 0xFFFFFFu) / 16777215.); };
        const double form = FormShare(reflectance, ray, z_of(depths[at]), z_of(bed_depth), n_dot_v);
        const double share = expected.shares != nullptr ? (*expected.shares)[at] : form;
        row.wrong[6] += std::abs(share - form) <= 0.01 ? 0 : 1;
        row.least = std::min(row.least, share);
        row.most = std::max(row.most, share);
        const double weight = expected.bed && bed_depth != 0xFFFFFFu ? (std::clamp(share, 0., 1.) * 0.2 + 0.01) / 0.27 : 0.;
        std::array<double, 2> place = {static_cast<double>(x), static_cast<double>(y)};
        if (expected.places != nullptr) {
          place = {(*expected.places)[at][0], (*expected.places)[at][1]};
        } else if (reflectance > 0.1 && weight > 0.) {
          place = river_place(*expected.scene, x, y, normal, -ray[1] * (z_of(bed_depth) - z_of(depths[at])), 1.);
        }
        place[0] = std::clamp(place[0], 0., expected.scene->width - 1.);
        place[1] = std::clamp(place[1], 0., expected.scene->height - 1.);
        const size_t corner = static_cast<size_t>(place[1]) * W + static_cast<size_t>(place[0]);
        const double u = place[0] - std::floor(place[0]);
        const double v = place[1] - std::floor(place[1]);
        // A guide of the bed there, bilinear.
        const auto bed_at = [&](const auto& value) {
          const size_t right = corner + (u > 0. ? 1 : 0);
          const size_t down = v > 0. ? W : 0;
          return (value(corner) * (1. - u) + value(right) * u) * (1. - v) + (value(corner + down) * (1. - u) + value(right + down) * u) * v;
        };
        bool diffuse = true;
        bool specular = true;
        for (int k = 0; k < 3; ++k) {
          const double f0 = SpecularAlbedo(reflectance * channel(materials[at], k), reflectance * channel(materials[at], 1), WATER_ROUGHNESS, n_dot_v);
          diffuse = diffuse && std::abs(channel(guides.diffuse[at], k) - weight * bed_at([&](size_t texel) { return channel(sun_guides.diffuse[texel], k); })) <= 2. / 255.;
          specular = specular && std::abs(channel(guides.specular[at], k) - (f0 + (bed_at([&](size_t texel) { return channel(sun_guides.specular[texel], k); }) - f0) * weight)) <= 2. / 255.;
        }
        row.wrong[0] += Dot(normal, given_normal) >= 0.999 ? 0 : 1;
        row.wrong[1] += std::abs(guides.roughness[at] / 255. - (WATER_ROUGHNESS + (bed_at([&](size_t texel) { return sun_guides.roughness[texel] / 255.; }) - WATER_ROUGHNESS) * weight)) <= 2. / 255. ? 0 : 1;
        row.wrong[2] += diffuse ? 0 : 1;
        row.wrong[3] += specular ? 0 : 1;
      }
    });
    Judgement all;
    for (const Judgement& row : rows) {
      for (size_t index = 0; index < all.wrong.size(); ++index) all.wrong[index] += row.wrong[index];
      all.water += row.water;
      all.least = std::min(all.least, row.least);
      all.most = std::max(all.most, row.most);
    }
    return all;
  };
  // >= 99.9 % of the water in each guide, the share's span, no other pixel.
  const auto report = [&](const std::string& name, const Judgement& j, bool extra, const std::string& extra_text, bool must_fail) {
    const size_t allowed = j.water / 1000;
    const bool passed = j.water > 100000 && j.least < 0.1 && j.most > 0.6 && std::ranges::all_of(std::span(j.wrong).first(4), [&](size_t wrong) { return wrong <= allowed; })
                        && j.wrong[4] == 0 && j.wrong[5] == 0 && extra;
    Bar(passed, must_fail,
        std::format("{}: water {} (allowed off {}), off: normals {}, roughness {}, diffuse {}, specular {}; other pixels {}, drawn since {}; the bed's share {:.3f} to "
                    "{:.3f}, form off the truth by > 0.01 at {}; {}",
                    name, j.water, allowed, j.wrong[0], j.wrong[1], j.wrong[2], j.wrong[3], j.wrong[4], j.wrong[5], j.least, j.most, j.wrong[6], extra_text));
  };
  // The texels that hold a length: neither 65504 nor a rough surface's 0.
  const auto finite_hits = [&] {
    const auto texels = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
    return static_cast<size_t>(std::ranges::count_if(texels, [](uint16_t texel) { return texel != 0x7BFF && texel != 0; }));
  };
  aa::Update(&swapchain, settings);
  if (!aa::internal::PrepareDevice(device.Get())) {
    std::printf("FAIL setup: anti_aliasing's objects\n");
    std::exit(1);
  }
  const auto late_shader = runtime.objects.rr_late_guides;
  const auto late_mutant = [&](const std::string& old_text, const std::string& new_text) {
    const auto code = Mutant("aa_rr_guides.cs_5_0.hlsl", "cs_5_0", old_text, new_text, "#define TW_RR_LATE\n#define TW_RR_MODELS\n");
    Must(device->CreateComputeShader(code.data(), code.size(), nullptr, runtime.objects.rr_late_guides.ReleaseAndGetAddressOf()), "a mutant");
  };
  const auto query = [](D3D11_QUERY kind) {
    const D3D11_QUERY_DESC desc = {.Query = kind};
    ComPtr<ID3D11Query> made;
    Must(device->CreateQuery(&desc, made.GetAddressOf()), "a query");
    return made;
  };
  const auto disjoint = query(D3D11_QUERY_TIMESTAMP_DISJOINT);
  const std::array<ComPtr<ID3D11Query>, 2> stamps = {query(D3D11_QUERY_TIMESTAMP), query(D3D11_QUERY_TIMESTAMP)};
  constexpr int REPEATS = 8;
  // Milliseconds of one `work` (0: a disjoint clock).
  const auto gpu_ms = [&](const std::function<void()>& work) {
    context->Begin(disjoint.Get());
    context->End(stamps[0].Get());
    for (int repeat = 0; repeat < REPEATS; ++repeat) work();
    context->End(stamps[1].Get());
    context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) Sleep(0);
    std::array<UINT64, 2> ticks = {};
    for (size_t index = 0; index < 2; ++index) context->GetData(stamps[index].Get(), &ticks[index], sizeof(UINT64), 0);
    return clock.Disjoint ? 0. : 1000. * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(clock.Frequency) / REPEATS;
  };
  if (!fog_mode.empty()) {
    // F: the battle fog over the two colour guides, by what the helper gets at the evaluation.
    using fog_test::GuideWords;
    using fog_test::Weather;
    namespace scene_rays = twattila::rt_scene::internal;
    SetEnvironmentVariableW(L"RENODX_TW_RR_FOG_GUIDES", (fog_mode == "fog_off") ? L"0" : L"1");
    if (fog_mode == "fog_gray") SetEnvironmentVariableW(L"RENODX_TW_RR_GRAY_GUIDES", L"1");
    const auto last_shader = runtime.objects.rr_last_guides;
    if (!last_shader) {
      std::printf("FAIL setup: the card reads no R11G11B10_FLOAT while it writes it, or refuses aa_rr_guides_last\n");
      std::exit(1);
    }
    const std::vector<Weather> weathers = fog_test::ReadWeathers(weathers_path);
    std::vector<Weather> chosen;  // 12 whose fog has no colour of its own, 52 others
    for (const auto& [black, wanted] : {std::pair{true, size_t{12}}, std::pair{false, size_t{52}}}) {
      std::vector<Weather> kind;
      for (const Weather& weather : weathers) {
        if ((std::ranges::count(weather.colour, 0.f) == 3) == black) kind.push_back(weather);
      }
      for (size_t index = 0; index < wanted && kind.size() >= wanted; ++index) chosen.push_back(kind[index * kind.size() / wanted]);
    }
    if (chosen.size() != 64) {
      std::printf("FAIL setup: %zu weathers in %s\n", weathers.size(), weathers_path.c_str());
      std::exit(1);
    }
    static float fog_strength = 1.f;
    scene_rays::host.fog_numbers = __rt_fog_numbers;
    scene_rays::host.fog_strength = &fog_strength;
    auto& rays = scene_rays::runtime;
    rays.objects.constants = Constants(no_values.data(), 96);
    rays.settings.ray_reconstruction = true;
    bridge.rt_sun.texture = Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    bridge.rt_sun.srv = ViewOf(bridge.rt_sun.texture.Get());
    Must(device->CreateUnorderedAccessView(bridge.rt_sun.texture.Get(), nullptr, bridge.rt_sun.uav.GetAddressOf()), "a storage view");
    context->ClearUnorderedAccessViewFloat(bridge.rt_sun.uav.Get(), std::array<float, 4>{}.data());

    // The game's fog draw as the add-on's hook meets it, its lighting and fog buffers bound.
    const auto draw_fog = [&](const Weather& weather, float strength) {
      std::array<float, 48> sun = {};
      sun[2] = -1.f;  // sun_direction.y
      std::fill_n(sun.begin() + 4, 3, 1.f);
      const std::array<float, 12> numbers = {weather.colour[0], weather.colour[1], weather.colour[2], weather.start, weather.strength, weather.scale, 0.f, weather.top,
                                             weather.height_strength, weather.blend, weather.clear_distance, 0.f};
      const std::array<ComPtr<ID3D11Buffer>, 2> buffers = {Constants(sun.data(), sizeof(sun)), Constants(numbers.data(), sizeof(numbers))};
      const std::array<ID3D11Buffer*, 2> bound = {buffers[0].Get(), buffers[1].Get()};
      context->PSSetConstantBuffers(1, 2, bound.data());
      fog_strength = strength;
      ++rays.frame;
      bridge.ray_tracing = true;
      scene_rays::active.store(true);
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .matched_shader_hash = 0xA6A0F887};
      twattila::rt_scene::OnFogDraw(command);
      scene_rays::active.store(false);
      bridge.ray_tracing = false;
    };
    // The faults of the order: the pass run now, and none at the evaluation.
    const auto without_pass = [&] { runtime.fog_numbers_frame = UINT64_MAX; };
    const auto run_now = [&](UINT share = 1, const std::array<float, twattila::dlaa_bridge::RR_LAST_CAMERA>* told = nullptr, uint32_t parts = twattila::dlaa_bridge::RR_LAST_FOG) {
      const auto camera = camera_at(EYE);
      aa::internal::GuidesCamera values = {.inverse_view_projection = camera.inverse_view_projection, .position = camera.position, .inverse_render_size = {static_cast<float>(share) / W, static_cast<float>(share) / H}};
      if (told != nullptr) std::memcpy(&values, told->data(), sizeof(*told));
      const auto buffer = Constants(&values, sizeof(values));
      const std::array<ID3D11ShaderResourceView*, 3> views = {depth_view.Get(), ((parts & twattila::dlaa_bridge::RR_LAST_FOG) != 0 ? bridge.rt_sun.srv.Get() : nullptr),
                                                              ((parts & twattila::dlaa_bridge::RR_LAST_ROUGHNESS) != 0 ? bridge.roughness.srv.Get() : nullptr)};
      const std::array<ID3D11UnorderedAccessView*, 2> storage = {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get()};
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context->CSSetShader(runtime.objects.rr_last_guides.Get(), nullptr, 0);
      context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
      context->CSSetShaderResources(0, 3, views.data());
      context->CSSetUnorderedAccessViews(0, 2, storage.data(), nullptr);
      context->Dispatch((W / share + 7) / 8, (H / share + 7) / 8, 1);
      context->ClearState();
      without_pass();
    };
    const auto last_mutant = [&](const std::vector<std::pair<std::string, std::string>>& edits) {
      const auto code = Variant("aa_rr_guides_last.cs_5_0.hlsl", "cs_5_0", edits);
      Must(device->CreateComputeShader(code.data(), code.size(), nullptr, runtime.objects.rr_last_guides.ReleaseAndGetAddressOf()), "a mutant");
    };

    // Two scenes, both at full and at half size: solid ground at five ways, a neighbour never at the same one; and in four upright
    // stripes the sky, the ground (100 m) twice, water (50 m) over its bed (400 m).
    constexpr std::array<double, 5> WAYS = {30., 100., 300., 1000., 2000.};
    constexpr double GROUND_Z = 100.;
    constexpr double WATER_Z = 50.;
    constexpr double BED_Z = 400.;
    constexpr double ROPE_DEPTH = 0.8;  // 5 m
    enum Stripe : size_t { OVER_SKY, OVER_GROUND, OVER_ROPE, OVER_WATER };
    const auto stripe_at = [](UINT x, UINT width) {
      const UINT place = x * 20 / width;
      return place < 5 ? OVER_SKY : (place >= 15 ? OVER_WATER : ((place >= 11 && place < 14) ? OVER_ROPE : OVER_GROUND));
    };
    const auto depth_of = [](double z) { return static_cast<uint32_t>((1. - 1. / z) * 16777215. + 0.5) | (1u << 24); };
    const auto make_scene = [&](UINT width, UINT height, bool stripes) {
      Scene made = {.width = width, .height = height};
      made.kind.resize(size_t{W} * H, SKY);
      for (auto* texels : {&made.normal, &made.colour, &made.material, &made.bed_normal, &made.bed_colour, &made.bed_material}) texels->resize(size_t{W} * H, 0u);
      made.depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
      made.bed_depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
      Parallel(height, [&](UINT y) {
        for (UINT x = 0; x < width; ++x) {
          const size_t at = size_t{y} * W + x;
          const Stripe stripe = stripes ? stripe_at(x, width) : OVER_GROUND;
          if (stripe == OVER_SKY) continue;
          const Vec ray = PixelRay(x + 0.5, y + 0.5, width, height);
          const bool wet = stripe == OVER_WATER;
          const uint32_t shade = (x / 7 + y / 5) % 4;  // near black to bright, with and without a reflectance
          made.kind[at] = wet ? WATER : SOLID;
          made.bed_normal[at] = Pack(0.5, 1., 0.5, 0.4);
          made.bed_colour[at] = Pack(0.02 + 0.3 * shade, 0.05 + 0.25 * shade, 0.01 + 0.2 * shade, 12. * shade / 255.);
          made.bed_material[at] = Pack(1., 1., 1., 1. / 255.);
          made.bed_depth_stencil[at] = depth_of(stripes ? (wet ? BED_Z : GROUND_Z) : (WAYS[(x + 2 * y) % 5] / std::sqrt(Dot(ray, ray))));
          made.normal[at] = wet ? Pack(0.5, 1., 0.5, 31. / 255.) : made.bed_normal[at];
          made.colour[at] = wet ? Pack(0., 0., 0., 38. / 255.) : made.bed_colour[at];
          made.material[at] = wet ? Pack(1., 1., 1., 4. / 255.) : made.bed_material[at];
          made.depth_stencil[at] = wet ? depth_of(WATER_Z) : made.bed_depth_stencil[at];
        }
      });
      return made;
    };
    struct Place {
      Scene scene;
      FrameScene drawn;
      std::vector<uint32_t> depth;  // the final one, the ropes in it
      std::array<ComPtr<ID3D11ShaderResourceView>, twattila::surface_export::TARGETS> rope;
    };
    const auto make_place = [&](Place* place, UINT share, bool stripes) {
      place->scene = make_scene(W / share, H / share, stripes);
      place->drawn = MakeFrameScene(place->scene);
      for (size_t index = 0; index < 3; ++index) place->drawn.pass.views[index] = ViewOf(gbuffer[index].Get());
      place->drawn.pass.views[3] = depth_copy_view;
      place->drawn.pass.views[8] = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
      place->depth = place->scene.depth_stencil;
      if (!stripes) return;
      std::vector<std::array<uint32_t, 2>> rope_drawn(size_t{W} * H);  // K2's ropes, packed as there
      for (UINT y = 0; y < H / share; ++y) {
        for (UINT x = 0; x < W / share; ++x) {
          if (stripe_at(x, W / share) != OVER_ROPE) continue;
          rope_drawn[size_t{y} * W + x] = {std::bit_cast<uint32_t>(static_cast<float>(ROPE_DEPTH)), 0xFFFFu | (51u << 16) | (255u << 24)};
          place->depth[size_t{y} * W + x] = static_cast<uint32_t>(ROPE_DEPTH * 16777215. + 0.5);
        }
      }
      namespace se = twattila::surface_export;
      const std::vector<std::array<uint32_t, 4>> rope_material(size_t{W} * H, ROPE_MATERIAL);
      place->rope = {ViewOf(Texture(W, H, se::FORMATS[se::MATERIAL], D3D11_BIND_SHADER_RESOURCE, rope_material.data(), 16).Get()),
                     ViewOf(Texture(W, H, se::FORMATS[se::DRAWN], D3D11_BIND_SHADER_RESOURCE, rope_drawn.data(), 8).Get())};
    };
    static std::array<Place, 2> ways;     // at 100 %, at DLSS 50 %
    static std::array<Place, 2> stripes;
    for (UINT index = 0; index < 2; ++index) {
      make_place(&ways[index], index + 1, false);
      make_place(&stripes[index], index + 1, true);
    }

    // One frame of a place: what the helper got in the judged rows; `sun_words`: the sun light draw's.
    const auto shoot = [&](Place& place, const std::function<void()>& after, const Vec& eye = EYE) {
      const bool scaled = place.scene.width != W;
      const bool wet = place.rope[0] != nullptr;
      FrameScene& slot = scaled ? half : full;
      std::swap(slot, place.drawn);
      Options options = {.settings = settings, .reflection_pass = false, .after = after, .scaled = scaled, .eye = eye};
      if (!wet) options.water = [] {};
      frame(options);
      std::swap(slot, place.drawn);
      return GuideWords{.diffuse = read_rows(given[0].Get()), .specular = read_rows(given[1].Get())};
    };
    // The stripes with their ropes, `fog` if there is one, then `last`.
    const auto shoot_stripes = [&](Place& place, const Weather* fog, const std::function<void()>& last = {}) {
      auto& surface = twattila::object_motion::internal::state.objects.surface;
      surface.srvs = place.rope;
      return shoot(place, [&] {
        surface.frame = runtime.frame;
        context->OMSetRenderTargets(0, nullptr, dsv.Get());
        const D3D11_DEPTH_STENCIL_DESC always_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
        ComPtr<ID3D11DepthStencilState> always;
        Must(device->CreateDepthStencilState(&always_desc, always.GetAddressOf()), "a depth state");
        context->OMSetDepthStencilState(always.Get(), 0);
        const float width = static_cast<float>(place.scene.width);
        const D3D11_VIEWPORT viewport = {.TopLeftX = width * 11.f / 20.f, .Width = width * 3.f / 20.f, .Height = static_cast<float>(place.scene.height),
                                         .MinDepth = static_cast<float>(ROPE_DEPTH), .MaxDepth = static_cast<float>(ROPE_DEPTH)};
        context->RSSetViewports(1, &viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(triangle.Get(), nullptr, 0);
        context->Draw(3, 0);
        context->ClearState();
        if (fog != nullptr) draw_fog(*fog, 1.f);
        if (last) last();
      });
    };

    struct Tally {
      size_t cells = 0, fogged = 0, off = 0;
      uint32_t worst = 0;
      void Add(const Tally& other) {
        cells += other.cells;
        fogged += other.fogged;
        off += other.off;
        worst = std::max(worst, other.worst);
      }
      // `least` fogged cells, none more than one code off. A fault is seen in more than one cell of 1000.
      bool Right(size_t least) const { return fogged >= least && off == 0; }
      bool Unseen() const { return off * 1000 <= fogged; }
      std::string Text() const { return std::format("{} cells, {} in fog, {} more than a code off (worst {})", cells, fogged, off, worst); }
    };
    // The judged rows' cells of `stripe` (none: all) against the CPU's copy. The card works in single precision: a cell may have what the
    // depth half a step nearer or farther gives, and the height off by the rounding of the camera's own height (over w, far away).
    // `rough`: the roughness guide, the whole texture, with Shine Detail under the fog; every cell counts then.
    const auto judge_fog = [&](const Place& place, const GuideWords& before, const GuideWords& after, const Weather& weather, double strength, const Vec& eye = EYE,
                               std::optional<Stripe> stripe = {}, const std::vector<uint8_t>* rough = nullptr) {
      const auto camera = camera_at(eye);
      std::vector<Tally> rows(judged_rows);
      Parallel(judged_rows, [&](UINT row) {
        for (UINT x = 0; x < place.scene.width; ++x) {
          if (stripe && stripe_at(x, place.scene.width) != *stripe) continue;
          const size_t at = size_t{row} * W + x;
          const double depth = (place.depth[size_t{judged_top + row} * W + x] & 0xFFFFFFu) / 16777215.;
          const double u = (x + 0.5) / place.scene.width * 2. - 1.;
          const double v = 1. - (judged_top + row + 0.5) / place.scene.height * 2.;
          fog_test::Expected expected;
          const std::optional<double> factor = (rough != nullptr ? std::optional(fog_test::ShineFactor((*rough)[size_t{judged_top + row} * W + x] / 255.)) : std::nullopt);
          for (const double step : {-3e-8, 0., 3e-8}) {
            const std::array<double, 4> point = {u, v, std::min(depth + step, 1.), 1.};
            std::array<double, 4> there = {};
            for (int column = 0; column < 4; ++column) {
              for (int k = 0; k < 4; ++k) there[column] += point[k] * camera.inverse_view_projection[column * 4 + k];
            }
            const Vec to = {there[0] / there[3] - camera.position[0], there[1] / there[3] - camera.position[1], there[2] / there[3] - camera.position[2]};
            const double rounding = there[3] > 1e-6 ? 1.2e-7 * (std::abs(eye[1]) + 1.) / there[3] : 0.;
            for (const double higher : {-rounding, 0., rounding}) {
              expected.Add(before.diffuse[at], before.specular[at],
                           fog_test::GameFog(weather, strength, std::sqrt(Dot(to, to)), std::hypot(to[0], to[2]), there[1] / there[3] + higher), weather, factor);
            }
          }
          const uint32_t off = expected.Off(after.diffuse[at], after.specular[at]);
          rows[row].Add({.cells = 1, .fogged = (expected.fogged || factor) ? size_t{1} : size_t{0}, .off = off > 1 ? size_t{1} : size_t{0}, .worst = off});
        }
      });
      Tally all;
      for (const Tally& row : rows) all.Add(row);
      return all;
    };
    const auto look_level = [&](const Place& place) { judged_top = place.scene.height * 418 / 1000 - judged_rows / 2; };  // the horizon

    // Planted weathers: opaque from 1 km on without a colour; clear air; one whose fog differs at 5, 50, 100 and 400 m.
    const Weather black = {.start = 0.5375f, .scale = 2.f, .clear_distance = 500.f};
    const Weather thin = {.colour = {0.3f, 0.35f, 0.4f}, .start = 0.5f, .strength = 0.98f, .scale = 0.0005f, .clear_distance = 10.f, .blend = 0.4f};
    const Weather near_fog = {.colour = {0.3f, 0.35f, 0.4f}, .start = 0.5f, .strength = 0.98f, .scale = 0.9f, .clear_distance = 10.f, .blend = 0.4f};
    const auto fog_row = [&](Place& place, const Weather& weather) { return shoot(place, [&] { draw_fog(weather, 1.f); }); };

    // F12. A frame of the stripes whose shared paths brought what the mirrors show: the helper got the add-on's guides without its last pass
    // (`bare`), the word for `parts` of it, and numbers by which the pass gives `own`, what it gives where the add-on runs it.
    constexpr uint32_t PATHS_FRAME = 4711;
    const auto handed_row = [&](const std::string& name, Place& place, const GuideWords& bare, const GuideWords& own, uint32_t parts, bool must_fail, uint32_t runs = 1) {
      const GuideWords handed = shoot_stripes(place, ((parts & twattila::dlaa_bridge::RR_LAST_FOG) != 0 ? &near_fog : nullptr), [&] { bridge.unified_frame = PATHS_FRAME; });
      const uint32_t word = shared.rr_last_guides;
      const bool told = word == parts && evaluated_frame == PATHS_FRAME && handed == bare;
      const auto numbers = std::to_array(shared.rr_last_camera);
      for (uint32_t run = 0; run < runs; ++run) run_now(W / place.scene.width, &numbers, parts);
      const GuideWords laid = {.diffuse = read_rows(bridge.diffuse_albedo.texture.Get()), .specular = read_rows(bridge.specular_albedo.texture.Get())};
      Bar(told && laid == own && own != bare, must_fail,
          std::format("{}: the word {}, the paths' frame {}, the guides {}; the pass by its numbers gives {}", name, word, evaluated_frame.load(), handed == bare ? "bare" : "NOT bare", laid == own ? "the add-on's bytes" : "other bytes"));
    };

    if (fog_mode == "fog_time") {
      for (const UINT share : {1u, 2u}) {
        shoot_stripes(stripes[share - 1], &near_fog);
        std::vector<double> times;
        for (int round = 0; round < 100; ++round) times.push_back(gpu_ms([&] { run_now(share); }));
        std::ranges::sort(times);
        std::printf("TIME the fog over the colour guides at %u x %u: median %.4f ms (10 %% %.4f, 90 %% %.4f)\n", W / share, H / share, times[50], times[10], times[90]);
      }
    } else if (fog_mode == "fog_off") {
      look_level(stripes[0]);
      const GuideWords bare = shoot_stripes(stripes[0], nullptr);
      const GuideWords after = shoot_stripes(stripes[0], &near_fog);
      Bar(after == bare && runtime.fog_numbers_frame != runtime.frame, false,
          "F9 RENODX_TW_RR_FOG_GUIDES=0: nobody asks for the fog's numbers, the guides' bytes as without a fog draw");
      Bar(shoot_stripes(stripes[0], &near_fog, [&] { bridge.unified_frame = PATHS_FRAME; }) == bare && evaluated_frame == PATHS_FRAME && shared.rr_last_guides == 0u, false,
          "F12 RENODX_TW_RR_FOG_GUIDES=0: the helper lays no fog either");
      rays.settings.reflections = rays.settings.reflection_fog = true;
      const GuideWords beside = shoot_stripes(stripes[0], &near_fog);
      rays.settings.reflections = rays.settings.reflection_fog = false;
      Bar(beside == bare && runtime.fog_numbers_frame == runtime.frame && judge_fog(stripes[0], bare, bare, near_fog, 1.).off > 100000, false,
          "F9 RENODX_TW_RR_FOG_GUIDES=0: the fog's numbers written for the reflections, the guides' bytes as without a fog draw");
    } else if (fog_mode == "fog_shine") {
      namespace parts = twattila::dlaa_bridge;
      const Weather no_fog = {};
      look_level(stripes[0]);
      const GuideWords bare = shoot_stripes(stripes[0], nullptr);
      const GuideWords bare_sun = sun_words;
      const GuideWords fogged = shoot_stripes(stripes[0], &near_fog);
      const bool untold = shared.rr_last_guides == 0u;
      const GuideWords untold_paths = shoot_stripes(stripes[0], nullptr, [&] { bridge.unified_frame = PATHS_FRAME; });
      Bar(untold && untold_paths == bare && shared.rr_last_guides == 0u, false, "S4 the row off: nothing laid, nothing told");
      // What the frame's requests meet, right before the evaluation.
      const auto asked = [&](const std::function<void()>& before = {}) {
        GuideWords words;
        shoot_stripes(stripes[0], nullptr, [&] {
          if (before) before();
          words = {.diffuse = read_rows(bridge.diffuse_albedo.texture.Get()), .specular = read_rows(bridge.specular_albedo.texture.Get())};
        });
        return words;
      };
      const GuideWords asked_without = asked();
      settings.shine_detail = true;
      const auto shine_rows = [&](const std::string& name, Place& place, const GuideWords& without, const Weather* fog, bool must_fail, const std::function<void()>& last = {},
                                  std::optional<Stripe> alone = {}) {
        const GuideWords after = shoot_stripes(place, fog, last);
        const std::vector<uint8_t> rough = Read<uint8_t>(bridge.roughness.texture.Get());
        for (const auto& [stripe, over] : {std::pair{OVER_SKY, "the sky"}, std::pair{OVER_GROUND, "ground"}, std::pair{OVER_ROPE, "ropes"}, std::pair{OVER_WATER, "water"}}) {
          if ((must_fail && stripe == OVER_SKY) || (alone && stripe != *alone)) continue;  // the sky: 0 with any factor
          const Tally tally = judge_fog(place, without, after, (fog != nullptr ? *fog : no_fog), 1., EYE, stripe, &rough);
          Bar((must_fail ? tally.Unseen() : tally.Right(5000)) && (must_fail || fog != nullptr || after.diffuse == without.diffuse), must_fail, std::format("{}, {}: {}", name, over, tally.Text()));
        }
        Bar(shared.rr_last_guides == 0u, false, std::format("{}: the helper is told nothing, the add-on ran the pass", name));
        return after;
      };
      const GuideWords own = shine_rows("S1 the factor alone", stripes[0], bare, nullptr, false);
      Bar(own != bare, false, "S1 it changes the shine guide");
      const GuideWords own_fogged = shine_rows("S2 under the fog", stripes[0], bare, &near_fog, false);
      Bar(own_fogged != own && own_fogged != fogged, false, "S2 it is neither of the two alone");
      // S3, and its planted faults: both of them lay it, none does.
      handed_row("S3 the helper lays the factor", stripes[0], bare, own, parts::RR_LAST_ROUGHNESS, false);
      handed_row("S3 the helper lays the fog and the factor", stripes[0], bare, own_fogged, parts::RR_LAST_FOG | parts::RR_LAST_ROUGHNESS, false);
      handed_row("the factor in both places (S3)", stripes[0], bare, own, parts::RR_LAST_ROUGHNESS, true, 2);
      handed_row("the factor in neither (S3)", stripes[0], bare, own, parts::RR_LAST_ROUGHNESS, true, 0);
      // S4. Its planted fault, no question for a refused one, is a program of its own (run.ps1): NRD's frames would get it too.
      const GuideWords refused = shoot_stripes(stripes[0], nullptr, [&] { bridge.rr_refused = true; });
      bridge.rr_refused = false;
      Bar(refused == bare && shared.rr_last_guides == 0u, false, "S4 Ray Reconstruction refused, NRD in its place: the bytes as without the pass");
      // S5, and its planted fault: laid before the rays ask.
      const auto lay_now = [&] { run_now(1, nullptr, parts::RR_LAST_ROUGHNESS); };
      const GuideWords asked_with = asked();
      Bar(asked_with == asked_without && sun_words == bare_sun, false, "S5 the requests before the evaluation, behind a frame with the factor, meet the guides without it");
      Bar(asked(lay_now) == asked_without, true, "the factor before the Light Bounce's request (S5)");
      // The late guides are written behind this first one: on the ground alone it stands.
      shine_rows("the factor laid twice (S1)", stripes[0], bare, nullptr, true, lay_now, OVER_GROUND);
      // S6
      look_level(stripes[1]);
      settings.shine_detail = false;
      const GuideWords bare_half = shoot_stripes(stripes[1], nullptr);
      settings.shine_detail = true;
      shine_rows("S6 DLSS 50 %", stripes[1], bare_half, nullptr, false);
      look_level(stripes[0]);
      last_mutant({{"t_roughness[id.xy] + 0.1f", "t_roughness[id.xy] * t_roughness[id.xy] + 0.1f"}});
      shine_rows("roughness squared (S1)", stripes[0], bare, nullptr, true, {}, OVER_GROUND);  // the water's is 0, squared too
      last_mutant({{"roughness_size.x != 0u;", "roughness_size.x != 0u && t_sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)].w == BATTLE_FOG_MARK;"}});
      shine_rows("no factor without fog (S1)", stripes[0], bare, nullptr, true);
      last_mutant({{"if (factored) shine = saturate(", "if (false) shine = saturate("}});
      shine_rows("the factor left out under the fog (S2)", stripes[0], bare, &near_fog, true);
      last_mutant({{"shine *= left;", "shine = saturate(specular_albedo[id.xy].rgb * (0.15f * pow(1.f / (t_roughness[id.xy] + 0.1f), 1.5f)) * left);"}});
      shine_rows("the end at 1 behind the fog (S2)", stripes[0], bare, &near_fog, true, {}, OVER_WATER);  // the ground's shine never comes to it
      runtime.objects.rr_last_guides = last_shader;
      const GuideWords before = shoot_stripes(stripes[0], nullptr);
      settings.ray_reconstruction = false;
      bridge.guides = false;
      bridge.hit_distance_fill = false;
      Bar(before == own && shoot_stripes(stripes[0], nullptr) == before, false, "S4 Ray Reconstruction off: the guides stay as the frame before left them");
    } else if (fog_mode == "fog_gray") {
      look_level(stripes[0]);
      const auto gray_row = [&](const std::string& name, bool must_fail) {
        const GuideWords after = shoot_stripes(stripes[0], &near_fog);
        const Tally sky = judge_fog(stripes[0], sun_words, after, near_fog, 1., EYE, OVER_SKY);
        const Tally ground = judge_fog(stripes[0], sun_words, after, near_fog, 1., EYE, OVER_GROUND);
        Bar(must_fail ? (sky.Unseen() || ground.Unseen()) : (sky.Right(10000) && !ground.Unseen()), must_fail, std::format("{}: the sky {}; the ground changed by the arm at {}", name, sky.Text(), ground.off));
      };
      gray_row("F10 the gray arm, the sky's 0.5 as without it", false);
      {
        const GuideWords own = shoot_stripes(stripes[0], &near_fog);
        const uint32_t beside = shared.rr_last_guides;
        runtime.objects.rr_last_guides = nullptr;
        const GuideWords bare = shoot_stripes(stripes[0], &near_fog);
        runtime.objects.rr_last_guides = last_shader;
        handed_row("F12 the gray arm goes with the fog", stripes[0], bare, own, twattila::dlaa_bridge::RR_LAST_FOG | twattila::dlaa_bridge::RR_LAST_GRAY, false);
        shoot_stripes(stripes[0], nullptr, [&] { bridge.unified_frame = PATHS_FRAME; });
        Bar(beside == 0u && shared.rr_last_guides == twattila::dlaa_bridge::RR_LAST_GRAY, false, std::format("F12 the gray arm without a fog draw: the word {}; {} where the add-on runs the pass", shared.rr_last_guides, beside));
      }
      last_mutant({{" && depth < 1.f", ""}});
      gray_row("the gray arm on the sky too (F10)", true);
    } else {
      // F1: at three heights each, the fog's ground, half its top and over it (10 m where a weather has none).
      const auto weather_row = [&](const Weather& weather, float strength, double share) {
        const Vec eye = {EYE[0], share * (weather.top > 0.f ? weather.top : 10.), EYE[2]};
        const GuideWords after = shoot(ways[0], [&] { draw_fog(weather, strength); }, eye);
        return judge_fog(ways[0], sun_words, after, weather, strength, eye);
      };
      look_level(ways[0]);
      for (const float strength : {1.f, 0.5f}) {
        std::array<Tally, 3> tallies;
        for (const Weather& weather : chosen) {
          for (size_t index = 0; index < 3; ++index) tallies[index].Add(weather_row(weather, strength, std::array{0., 0.5, 1.1}[index]));
        }
        for (size_t index = 0; index < 3; ++index) {
          Bar(tallies[index].Right(1000000), false,
              std::format("F1 64 weathers at Fog Strength {}, {}: {}", strength, std::array{"at the fog's ground", "at half its top", "over it"}[index], tallies[index].Text()));
        }
      }
      struct Fault {
        const char* name;
        std::vector<std::pair<std::string, std::string>> edits;
        float strength = 1.f;
      };
      const std::vector<Fault> faults = {
          {"the fog's colour alone", {{"saturate(2.f * fog.y * numbers.y)", "0.f"}}},
          {"T turned round", {{".rgb, left), 1.f);", ".rgb, 1.f - left), 1.f);"}, {"shine *= left;", "shine *= 1.f - left;"}}},
          {"the height part left out", {{"length(ray.xz), place.y);", "length(ray.xz), 1e9f);"}}},
          {"the opacity in place of the amount", {{"2.f * fog.y * numbers.y", "2.f * fog.x * numbers.y"}}},
          {"Fog Strength left out", {{"+ 1u, 0)], numbers,", "+ 1u, 0)], float4(numbers.xy, 1.f, numbers.w),"}}, 0.5f}};
      for (const Fault& fault : faults) {
        last_mutant(fault.edits);
        Tally all;
        for (size_t index = 0; index < chosen.size(); index += 8) all.Add(weather_row(chosen[index], fault.strength, 0.5));
        Bar(all.Unseen(), true, std::format("{} (F1): {}", fault.name, all.Text()));
      }
      runtime.objects.rr_last_guides = last_shader;

      // F2: a white guide under a black fog holds what the game's own fog draw lets through, over its floor.
      {
        const auto alpha = Texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, COLOUR);
        ComPtr<ID3D11RenderTargetView> alpha_view;
        Must(device->CreateRenderTargetView(alpha.Get(), nullptr, alpha_view.GetAddressOf()), "a target");
        const auto game_code = GameCode(game_shaders, 0xA6A0F887);
        if (game_code.empty()) {
          std::printf("FAIL setup: the game's A6A0F887 is missing\n");
          std::exit(1);
        }
        const std::array<ComPtr<ID3D11PixelShader>, 2> fogs = {PixelShader(game_code.data(), game_code.size()), PixelShader(__0xA6A0F887.data(), __0xA6A0F887.size())};
        ShaderInjectData injected = {};
        injected.fog_strength = 0.5f;
        std::vector<uint8_t> injected_bytes((sizeof(injected) + 15) / 16 * 16);
        std::memcpy(injected_bytes.data(), &injected, sizeof(injected));
        const auto injection = Constants(injected_bytes.data(), static_cast<UINT>(injected_bytes.size()));
        judged_top = 2100;  // seen from above
        const auto game_row = [&](const std::string& name, bool half_strength, bool must_fail) {
          Tally all;
          for (size_t weather_index = 0; weather_index < chosen.size(); weather_index += 4) {
            Weather weather = chosen[weather_index];
            weather.colour = {};
            weather.blend = 0.f;
            const GuideWords after = shoot(ways[0], [&] {
              constexpr std::array<float, 4> WHITE = {1.f, 1.f, 1.f, 1.f};
              context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), WHITE.data());
              draw_fog(weather, half_strength ? 0.5f : 1.f);  // leaves the fog's buffers bound
              const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W), .Height = static_cast<float>(H), .MaxDepth = 1.f};
              context->RSSetViewports(1, &viewport);
              context->OMSetRenderTargets(1, alpha_view.GetAddressOf(), nullptr);
              context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
              context->VSSetShader(triangle.Get(), nullptr, 0);
              context->PSSetShader(fogs[half_strength ? 1 : 0].Get(), nullptr, 0);
              context->PSSetConstantBuffers(0, 1, full.pass.camera.GetAddressOf());
              context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
              const std::array<ID3D11ShaderResourceView*, 2> views = {depth_view.Get(), full.pass.views[4].Get()};
              context->PSSetShaderResources(0, 2, views.data());
              const std::array<ID3D11SamplerState*, 2> states = {samplers[0].Get(), samplers[2].Get()};
              context->PSSetSamplers(0, 2, states.data());
              context->Draw(3, 0);
              context->ClearState();
            });
            const auto drawn = Read<std::array<float, 4>>(alpha.Get());
            for (UINT row = 0; row < judged_rows; ++row) {
              for (UINT x = 0; x < W; ++x) {
                const double opacity = drawn[size_t{judged_top + row} * W + x][3];
                const uint32_t code = fog_test::CodeOf(after.diffuse[size_t{row} * W + x], 0);
                const auto distance = [&](double value) {
                  const uint32_t wanted = fog_test::ToCode(value, 0);
                  return code > wanted ? code - wanted : wanted - code;
                };
                uint32_t off = distance(1. - opacity + opacity / 1023.);
                if (1. - opacity >= 0.999 + 1e-6) off = distance(1.);
                if (std::abs(1. - opacity - 0.999) < 1e-6) off = std::min(off, distance(1.));
                all.Add({.cells = 1, .fogged = 1. - opacity < 0.999 ? size_t{1} : size_t{0}, .off = off > 1 ? size_t{1} : size_t{0}, .worst = off});
              }
            }
          }
          Bar(must_fail ? all.Unseen() : all.Right(500000), must_fail, std::format("{}: {}", name, all.Text()));
        };
        game_row("F2 the game's own fog draw, 16 weathers", false, false);
        game_row("F2 the add-on's at Fog Strength 0.5", true, false);
        last_mutant({{"t_depth[id.xy]", "t_depth[id.xy + uint2(1u, 0u)]"}});
        game_row("T of the pixel beside it (F2)", false, true);
        last_mutant({{"length(ray.xz)", "length(ray)"}});
        game_row("the clear distance along the ray (F2)", false, true);
        runtime.objects.rr_last_guides = last_shader;
      }

      // F3, F4
      look_level(ways[0]);
      {
        const auto floor_row = [&](const std::string& name, bool must_fail) {
          const GuideWords after = fog_row(ways[0], black);
          size_t opaque = 0, dark = 0;
          for (UINT row = 0; row < judged_rows; ++row) {
            for (UINT x = 0; x < W; ++x) {
              if (WAYS[(x + 2 * (judged_top + row)) % 5] < 2000.) continue;
              const uint32_t texel = after.diffuse[size_t{row} * W + x];
              ++opaque;
              dark += std::ranges::all_of(std::array{0, 1, 2}, [&](int k) { return fog_test::FromCode(fog_test::CodeOf(texel, k), k) >= 0x1p-10; }) ? 0 : 1;
            }
          }
          const Tally all = judge_fog(ways[0], sun_words, after, black, 1.);
          Bar(opaque > 10000 && dark == 0 && (must_fail || all.Right(10000)), must_fail,
              std::format("{}: behind {} pixels of opaque fog a channel under 2^-10 at {}; {}", name, opaque, dark, all.Text()));
        };
        floor_row("F3 a black fog that hides everything", false);
        last_mutant({{"1.f / 1023.f, 1.f);", "0.f, 1.f);"}});
        floor_row("no floor (F3)", true);
        runtime.objects.rr_last_guides = last_shader;
        const auto thin_row = [&](const std::string& name, bool must_fail) {
          const GuideWords after = fog_row(ways[0], thin);
          size_t changed = 0;
          for (size_t at = 0; at < after.diffuse.size(); ++at) changed += (after.diffuse[at] != sun_words.diffuse[at] || after.specular[at] != sun_words.specular[at]) ? 1 : 0;
          Bar(changed == 0 && runtime.fog_numbers_frame == runtime.frame, must_fail, std::format("{}: {} of {} pixels changed", name, changed, after.diffuse.size()));
        };
        thin_row("F4 clear air, T between 0.999 and 0.9999", false);
        last_mutant({{"if (left < 0.999f) {", "{"}});
        thin_row("the test for clear air left out (F4)", true);
        runtime.objects.rr_last_guides = last_shader;
      }

      // F5 the ropes, F6 the water, F10 the sky, F8 the order: everything by the bytes the helper got.
      look_level(stripes[0]);
      const GuideWords bare = shoot_stripes(stripes[0], nullptr);
      const GuideWords bare_sun = sun_words;
      const auto stripe_row = [&](const std::string& name, Stripe stripe, bool must_fail, const std::function<void()>& last = {}) {
        const Tally tally = judge_fog(stripes[0], bare, shoot_stripes(stripes[0], &near_fog, last), near_fog, 1., EYE, stripe);
        Bar(must_fail ? tally.Unseen() : tally.Right(10000), must_fail, std::format("{}: {}", name, tally.Text()));
      };
      stripe_row("F5 ropes before a far ground, their own colour at their own distance", OVER_ROPE, false);
      stripe_row("F5 the ground beside them", OVER_GROUND, false);
      stripe_row("the pass before the surface guides (F5)", OVER_ROPE, true, [&] { run_now(); });
      stripe_row("F6 water, the late guides' values at its distance", OVER_WATER, false);
      stripe_row("the pass at the fog draw (F8)", OVER_WATER, true, [&] { run_now(); });
      {
        const auto middle = [](const std::vector<uint32_t>& texels) { return texels[size_t{judged_rows / 2} * W + W / 8]; };
        const uint32_t sky = middle(bare.diffuse);
        Bar(std::ranges::all_of(std::array{0, 1, 2}, [&](int k) { return fog_test::CodeOf(sky, k) == fog_test::ToCode(0.5, k); }) && middle(bare.specular) == 0u, false,
            "F10 the sky's guides before the fog: 0.5 and 0");
      }
      stripe_row("F10 the sky at the far plane", OVER_SKY, false);
      last_mutant({{"const float depth = t_depth[id.xy];", "const float depth = 0.99f;"}});
      stripe_row("the fog at the ground behind the ropes (F5)", OVER_ROPE, true);
      last_mutant({{"const float depth = t_depth[id.xy];", "const float depth = 0.9975f;"}});
      stripe_row("the fog at the ground under the water (F6)", OVER_WATER, true);
      runtime.objects.rr_last_guides = last_shader;
      for (const Stripe stripe : {OVER_SKY, OVER_GROUND, OVER_ROPE, OVER_WATER}) stripe_row(std::format("the pass left out, stripe {} (F8)", static_cast<size_t>(stripe)), stripe, true, without_pass);
      Bar(shoot_stripes(stripes[0], &near_fog) != bare, false, "F8 this frame's guides at the evaluation are the fogged ones");
      const GuideWords next = shoot_stripes(stripes[0], nullptr);
      Bar(sun_words == bare_sun, false, "F8 the next frame's rays get the guides without the fog");
      // F8, the trace request: before the frame's sun light draws, cloth's colour looked up in the guides (rt_sun.hlsli ThinColour).
      const auto trace_row = [&](const std::string& name, bool rewritten, bool must_fail) {
        shoot_stripes(stripes[0], &near_fog);
        aa::Settings next = settings;
        next.trace_guides = scene_rays::TraceTakesGuides({.coloured_shadows = true, .ray_reconstruction = true, .guides_rewritten = rewritten}, false, false);
        aa::Update(&swapchain, next);
        fill(stripes[0].drawn.bed);
        aa::TraceGuides(context.Get(), depth_view.Get());
        Bar(GuideWords{.diffuse = read_rows(bridge.diffuse_albedo.texture.Get()), .specular = read_rows(bridge.specular_albedo.texture.Get())} == bare_sun, must_fail, name);
      };
      trace_row("F8 the next frame's trace request meets the guides without the fog", true, false);
      trace_row("the last frame's guides left to it (F8)", false, true);
      Bar(next == bare, false, "F7 a frame without a fog draw after one with it: the bytes as without the pass");
      shoot_stripes(stripes[0], &near_fog);
      Bar(shoot_stripes(stripes[0], nullptr, [&] { runtime.fog_numbers_frame = runtime.frame; }) == bare, true, "the mark alone asked, not whose frame wrote it (F7)");

      // F12, and its planted faults: the fog in both places, in neither.
      {
        const GuideWords own = shoot_stripes(stripes[0], &near_fog);
        const uint32_t beside = shared.rr_last_guides;
        handed_row("F12 the helper lays the fog", stripes[0], bare, own, twattila::dlaa_bridge::RR_LAST_FOG, false);
        handed_row("the fog in both places (F12)", stripes[0], bare, own, twattila::dlaa_bridge::RR_LAST_FOG, true, 2);
        handed_row("the fog in neither (F12)", stripes[0], bare, own, twattila::dlaa_bridge::RR_LAST_FOG, true, 0);
        const bool again = shoot_stripes(stripes[0], &near_fog) == own && shared.rr_last_guides == 0u;
        const bool none = shoot_stripes(stripes[0], nullptr, [&] { bridge.unified_frame = PATHS_FRAME; }) == bare && evaluated_frame == PATHS_FRAME && shared.rr_last_guides == 0u;
        Bar(beside == 0u && again && none, false, std::format("F12 the word is 0 where the add-on runs the pass ({}), also behind such a frame ({}), and without a fog draw ({})", beside == 0u, again, none));
        look_level(stripes[1]);
        const GuideWords bare_half = shoot_stripes(stripes[1], nullptr);
        handed_row("F12 DLSS 50 %", stripes[1], bare_half, shoot_stripes(stripes[1], &near_fog), twattila::dlaa_bridge::RR_LAST_FOG, false);
      }

      // F11: DLSS 50 %, over the render size alone.
      {
        const Weather mid = *std::ranges::min_element(weathers, {}, [](const Weather& weather) { return std::abs(fog_test::GameFog(weather, 1., 1000., 1000., 0.).opacity - 0.5); });
        const auto scaled_rows = [&](bool must_fail) {
          const std::string prefix = must_fail ? "the display's size in place of the render size (F11), " : "F11 DLSS 50 %, ";
          look_level(ways[1]);
          const GuideWords after = fog_row(ways[1], mid);
          const Tally plain = judge_fog(ways[1], sun_words, after, mid, 1.);
          Bar(must_fail ? plain.Unseen() : plain.Right(10000), must_fail, std::format("{}the mid weather: {}", prefix, plain.Text()));
          if (must_fail) return;
          look_level(stripes[1]);
          const GuideWords bare_half = shoot_stripes(stripes[1], nullptr);
          const std::array<std::vector<uint32_t>, 2> whole_bare = {Read<uint32_t>(given[0].Get()), Read<uint32_t>(given[1].Get())};
          const GuideWords fogged_half = shoot_stripes(stripes[1], &near_fog);
          const std::array<std::vector<uint32_t>, 2> whole_after = {Read<uint32_t>(given[0].Get()), Read<uint32_t>(given[1].Get())};
          for (const auto& [stripe, name] : {std::pair{OVER_ROPE, "the ropes"}, std::pair{OVER_WATER, "the water"}}) {
            const Tally tally = judge_fog(stripes[1], bare_half, fogged_half, near_fog, 1., EYE, stripe);
            Bar(tally.Right(5000), false, std::format("{}{}: {}", prefix, name, tally.Text()));
          }
          size_t inside = 0, outside = 0;
          for (size_t at = 0; at < whole_bare[0].size(); ++at) {
            const bool changed = whole_bare[0][at] != whole_after[0][at] || whole_bare[1][at] != whole_after[1][at];
            (at % W < W / 2 && at / W < H / 2 ? inside : outside) += changed ? 1 : 0;
          }
          Bar(outside == 0 && inside > 1000000, false, std::format("{}pixels changed over the render size {}, outside it {}", prefix, inside, outside));
        };
        scaled_rows(false);
        last_mutant({{"* g_inverse_render_size;", "* float2(1.f / 3840.f, 1.f / 2160.f);"}});
        scaled_rows(true);
        runtime.objects.rr_last_guides = last_shader;
      }

      // F9: the switch on, but no shader; no Ray Reconstruction.
      look_level(stripes[0]);
      runtime.objects.rr_last_guides = nullptr;
      Bar(shoot_stripes(stripes[0], &near_fog) == bare, false, "F9 no shader set: the bytes as without the pass");
      runtime.objects.rr_last_guides = last_shader;
      settings.ray_reconstruction = false;
      bridge.guides = false;
      bridge.hit_distance_fill = false;
      Bar(shoot_stripes(stripes[0], &near_fog) == bare, false, "F9 Ray Reconstruction off: no guide is written");
    }
    runtime.objects.rr_last_guides = last_shader;
    twattila::object_motion::internal::state.objects.surface = {};
    stop.store(true);
    helper.join();
    bridge.shared = nullptr;
    return;
  }
  if (rounds > 0) {
    std::map<std::string, std::vector<double>> times;
    for (int round = 0; round < rounds; ++round) {
      for (const bool wet : {true, false}) {
        frame({.settings = settings, .water = (wet ? std::function<void()>() : [&] { fill(full.bed); })});
        const std::string view = wet ? "water in view" : "no water";
        times[view + ", the late guides (Apply)"].push_back(gpu_ms([&] {
          aa::internal::WriteGuides(context.Get(), {full.pass.views[0].Get(), full.pass.views[1].Get(), full.pass.views[2].Get()}, nullptr, depth_view.Get());
        }));
        if (wet) {
          const std::array<ID3D11Buffer*, 3> buffers = {nullptr, nullptr, lighting.Get()};
          context->PSSetShaderResources(3, 1, depth_copy_view.GetAddressOf());
          context->PSSetConstantBuffers(0, 3, buffers.data());
          times[view + ", the bed's copies (the first water draw)"].push_back(gpu_ms([&] {
            runtime.objects.water_bed.frame = UINT64_MAX;
            on_water_bed(RIVER);
          }));
          context->ClearState();
        }
        for (const bool asked : {round % 2 == 0, round % 2 != 0}) {
          times[view + (asked ? ", the reflection pass with its hits" : ", the reflection pass without")].push_back(gpu_ms([&] {
            DrawPass(full.pass, ssr01.Get(), pass_settings.Get(), [&] { ssr::OnReflectionDraw(&commands, ssr::internal::DEPTH_SLOT, true, asked); },
                     [&] { ssr::OnReflectionDrawn(&commands, asked ? bridge.rr_hit_distance.uav.Get() : nullptr, false); });
          }));
        }
      }
    }
    for (auto& [name, values] : times) {
      std::ranges::sort(values);
      std::printf("TIME %s: median %.4f ms (10 %% %.4f, 90 %% %.4f, %zu rounds)\n", name.c_str(), values[values.size() / 2], values[values.size() / 10],
                  values[values.size() * 9 / 10], values.size());
    }
    stop.store(true);
    helper.join();
    bridge.shared = nullptr;
    return;
  }
  const Expected planted = {.scene = &scene};

  frame({.settings = settings});  // Ray Reconstruction starts: the next frame's pass gives its hits
  report("B6 its first frame", judge(read_guides(), planted), evaluations == 1 && hit_distances == 1 && bridge.reconstructing && finite_hits() == 0,
         std::format("a hit distance given {}, finite {}", hit_distances.load(), finite_hits()), false);
  frame({.settings = settings});
  report("B6 Screen Space Reflections on", judge(read_guides(), planted), hit_distances == 2 && finite_hits() > 100000,
         std::format("hit distances finite at {} pixels", finite_hits()), false);
  frame({.settings = settings, .reflection_pass = false});
  report("B6 Screen Space Reflections off (no pass)", judge(read_guides(), planted), hit_distances == 3 && finite_hits() == 0,
         std::format("hit distances finite at {} pixels (bar 0)", finite_hits()), false);
  {
    // The rays' own write (RewriteGuides) at the reflection pass: the water alone, which they read; the blend after it.
    size_t blended = 0;
    frame({.settings = settings, .middle = [&] {
             aa::RewriteGuides(context.Get());
             const Guides own = read_guides();
             for (size_t at = 0; at < scene.kind.size(); ++at) {
               blended += scene.kind[at] != WATER || ((own.diffuse[at] & 0xFFFFFFu) == 0u && own.roughness[at] == 8u) ? 0 : 1;
             }
           }});
    report("B6 after RewriteGuides", judge(read_guides(), planted), blended == 0, std::format("water pixels blended before the rays {}", blended), false);
  }

  // B24
  {
    const auto rule = [&](const std::string& name, bool pass, bool must_fail) {
      frame({.settings = settings, .reflection_pass = pass, .glosses = true});
      const auto hits = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
      std::array<size_t, 4> count = {};  // the sky, smooth, rough, water
      std::array<size_t, 4> wrong = {};
      size_t lengths = 0;
      size_t rough_lengths = 0;
      for (size_t at = 0; at < hits.size(); ++at) {
        const size_t kind = scene.kind[at] == SKY ? 0 : scene.kind[at] == WATER ? 3 : stripe(at) < 3 ? 1 : 2;
        ++count[kind];
        const bool right = kind == 0 ? hits[at] == 0x7BFF : pass ? hits[at] != 0 : hits[at] == (kind == 2 ? 0 : 0x7BFF);
        wrong[kind] += right ? 0 : 1;
        const bool length = hits[at] != 0 && hits[at] != 0x7BFF;
        lengths += length ? 1 : 0;
        rough_lengths += (length && stripe(at) >= 3) ? 1 : 0;
      }
      Bar(std::ranges::all_of(count, [](size_t texels) { return texels > 10000; }) && wrong == std::array<size_t, 4>{} && (lengths > 100000) == pass && (rough_lengths > 1000) == pass, must_fail,
          std::format("{}{}: off: the sky {} of {}, armour under 0.25 {} of {}, over it {} of {}, water {} of {}; lengths {}, over 0.25 {}", name, pass ? "" : ", no reflection pass",
                      wrong[0], count[0], wrong[1], count[1], wrong[2], count[2], wrong[3], count[3], lengths, rough_lengths));
    };
    rule("B24 the hit distance", false, false);
    rule("B24 the hit distance", true, false);
    const auto shipped = runtime.objects.rr_guides;
    for (const auto& [name, text] : std::array<std::pair<const char*, const char*>, 2>{
             {{"M23 65504 at every roughness (B24)", "65504.f"}, {"M24 the sky's 0 (B24)", "sky ? 0.f : RrHitDistanceWithoutRay(far_water ? max(0.0300061f, g_water_roughness) : given_roughness)"}}}) {
      const auto code = Mutant("aa_rr_guides.cs_5_0.hlsl", "cs_5_0", "RrHitDistanceWithoutRay(far_water ? max(0.0300061f, g_water_roughness) : given_roughness)", text, "#define TW_RR_MODELS\n");
      Must(device->CreateComputeShader(code.data(), code.size(), nullptr, runtime.objects.rr_guides.ReleaseAndGetAddressOf()), "a mutant");
      rule(name, false, true);
    }
    runtime.objects.rr_guides = shipped;
    const auto march = [](std::span<const uint8_t> code) {
      ssr::hit_distance_shader = code;
      const std::unique_lock lock(ssr::internal::runtime.mutex);
      ssr::internal::runtime.objects = {};
    };
    const auto by_roughness = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "= min(sqrt(max(", "= (t_roughness.Load(int3(pixel, 0)) < 0.25f) * min(sqrt(max(");
    march(by_roughness);
    frame({.settings = settings, .glosses = true});  // its objects are made again: the next frame's pass gives its hits
    rule("M26 the march's lengths left out over 0.25 (B24)", true, true);
    march(__ssr_rr_hits);
  }

  // B9: the game's own water shaders.
  for (const auto& [hash, name] : std::array<std::pair<uint32_t, const char*>, 4>{
           {{RIVER, "the river's"}, {PLANE, "the battle plane's"}, {SEA, "the battle sea's"}, {CAMPAIGN_SEA, "the campaign sea's"}}}) {
    const GameWater shader = LoadWater(game_shaders, hash);
    std::vector<float> shares(size_t{W} * H, 0.f);
    size_t broken = 0;
    {
      std::array<std::vector<std::array<float, 4>>, 2> lights;
      for (const bool lit : {false, true}) {
        fill(full.bed);
        context->CopyResource(depth_copy.Get(), gbuffer[3].Get());
        constexpr std::array<float, 4> ZERO = {};
        context->ClearRenderTargetView(water_targets[3].Get(), ZERO.data());
        draw_water(shader, (lit ? white_view : black_view).Get(), {});
        lights[lit ? 1 : 0] = Read<std::array<float, 4>>(light.Get());
      }
      for (size_t at = 0; at < shares.size(); ++at) {
        for (int k = 0; k < 3; ++k) shares[at] += (lights[1][at][k] - lights[0][at][k]) / 3.f;
        broken += std::isfinite(shares[at]) ? 0 : 1;
      }
    }
    const Expected by_game = {.scene = &scene, .shares = &shares};
    const Options drawn = {.settings = settings, .water = [&] { draw_water(shader, white_view.Get(), [&] { on_water_bed(hash); }); }};
    frame(drawn);
    report(std::format("B9 {} own shader {:08X}", name, hash), judge(read_guides(), by_game), broken == 0, std::format("not finite {}", broken), false);
    if (hash == RIVER) {
      late_mutant("RrSpecularAlbedo(colour.a * material.rgb, water_roughness, guide_n_dot_v)", "RrSpecularAlbedo((float3)WATER_F0, water_roughness, guide_n_dot_v)");
      frame(drawn);
      report("M8 a reflection strength of 0.02 at the river (B9)", judge(read_guides(), by_game), true, "", true);
      late_mutant("(1.f - fresnel * fold * shore)", "1.f");
      frame(drawn);
      report("M10 no Fresnel in the bed's share (B9)", judge(read_guides(), by_game), true, "", true);
      runtime.objects.rr_late_guides = late_shader;
      Options water_only = drawn;
      water_only.settings.water_guide = aa::WATER_GUIDE_WATER_ONLY;
      frame(water_only);
      const Guides given = read_guides();
      report("M9 Water Only, no bed (B9)", judge(given, by_game), true, "", true);
      report("B9 Water Only gives the water alone", judge(given, {.scene = &scene, .shares = &shares, .bed = false}), true, "black diffuse albedo", false);
    }
  }

  // B27 to B29: Water Clarity.
  {
    const GameWater sea = LoadWater(game_shaders, SEA);
    const GameWater river = LoadWater(game_shaders, RIVER);
    const float caustics = std::exchange(water::water_caustics, 0.f);
    const auto set_clarity = [](float clarity) {
      water::water_clarity = clarity;
      Sleep(20);  // past the draws of "the same frame" (4 ms)
    };
    // One of the game's water draws as the add-on's callbacks see it; `shown` false: its hooks alone. The lighting constants it had.
    const auto clear_draw = [&](const GameWater& shader, ID3D11ShaderResourceView* bed_colour, bool keep_bed, bool shown) {
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &commands, .arguments = {.vertex_count = 6, .instance_count = 1}, .matched_shader_hash = shader.hash};
      decltype(water::OnWaterDraw(command)) result = {};
      std::vector<float> constants(lighting_values.size());
      draw_water(shader, bed_colour, [&] {
        result = water::OnWaterDraw(command);
        ComPtr<ID3D11Buffer> bound;
        context->PSGetConstantBuffers(std::ranges::find(water::water_shaders, shader.hash, &water::WaterShader::hash)->lighting_slot, 1, bound.GetAddressOf());
        D3D11_BUFFER_DESC desc = {};
        bound->GetDesc(&desc);
        desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        ComPtr<ID3D11Buffer> staging;
        Must(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "a staging buffer");
        context->CopyResource(staging.Get(), bound.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the constants");
        std::memcpy(constants.data(), mapped.pData, std::min<size_t>(desc.ByteWidth, constants.size() * 4));
        context->Unmap(staging.Get(), 0);
        if (keep_bed) on_water_bed(shader.hash);
        if (!shown) {
          const D3D11_VIEWPORT nothing = {.TopLeftX = -8.f, .TopLeftY = -8.f, .Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
          context->RSSetViewports(1, &nothing);
        }
      });
      if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
      return constants;
    };

    const auto constants_row = [&](const std::string& name, float clarity, bool must_fail) {
      set_clarity(clarity);
      const std::vector<float> of_sea = clear_draw(sea, black_view.Get(), false, false);
      const std::vector<float> of_river = clear_draw(river, black_view.Get(), false, false);
      double absorption = 0.;
      double power = 0.;
      size_t others = 0;
      for (size_t index = 0; index < lighting_values.size(); ++index) {
        if (index < 40 || index > 43) {
          others += std::memcmp(&of_sea[index], &lighting_values[index], 4) != 0 || std::memcmp(&of_river[index], &lighting_values[index], 4) != 0;
          continue;
        }
        power = std::max(power, std::abs(of_river[index] - std::pow(double{lighting_values[index]}, 1. / clarity)));
        if (index == 43) continue;
        absorption = std::max(absorption, std::abs((1. - double{of_sea[index]} * of_sea[43]) - (1. - double{lighting_values[index]} * lighting_values[43]) / clarity));
      }
      Bar(absorption <= 1e-6 && power <= 1e-5 && others == 0, must_fail,
          std::format("{} at {}: the sea's absorption off the game's / clarity by {:.2e}, the river's numbers off theirs by {:.2e}, {} others changed", name, clarity, absorption, power,
                      others));
    };
    for (const float clarity : {2.f, 4.f, 16.f, 0.25f}) constants_row("B27 Water Clarity", clarity, false);
    {
      const auto code = Mutant("water_clarity.cs_5_0.hlsl", "cs_5_0", "water_clarity.z == 0u", "true");
      const auto shipped = water::water_objects[1].shader;
      Must(device->CreateComputeShader(code.data(), code.size(), nullptr, water::water_objects[1].shader.ReleaseAndGetAddressOf()), "a mutant");
      constants_row("M29 the river's form for a sea (B27)", 4.f, true);
      water::water_objects[1].shader = shipped;
    }

    for (const float clarity : {4.f, 0.5f}) {
      set_clarity(clarity);
      std::array<std::vector<std::array<float, 4>>, 2> lights;
      for (const bool lit : {false, true}) {
        fill(full.bed);
        context->CopyResource(depth_copy.Get(), gbuffer[3].Get());
        constexpr std::array<float, 4> ZERO = {};
        context->ClearRenderTargetView(water_targets[3].Get(), ZERO.data());
        clear_draw(sea, (lit ? white_view : black_view).Get(), false, true);
        lights[lit ? 1 : 0] = Read<std::array<float, 4>>(light.Get());
      }
      std::vector<float> shares(size_t{W} * H, 0.f);
      size_t broken = 0;
      for (size_t at = 0; at < shares.size(); ++at) {
        for (int k = 0; k < 3; ++k) shares[at] += (lights[1][at][k] - lights[0][at][k]) / 3.f;
        broken += std::isfinite(shares[at]) ? 0 : 1;
      }
      const auto guides_row = [&](const std::string& name, bool after_river, bool must_fail) {
        frame({.settings = settings, .water = [&] {
                 if (after_river) clear_draw(river, white_view.Get(), true, false);
                 clear_draw(sea, white_view.Get(), true, true);
               }});
        const Judgement j = judge(read_guides(), {.scene = &scene, .shares = &shares});
        const size_t allowed = j.water / 1000;
        Bar(j.water > 100000 && broken == 0 && std::ranges::all_of(std::span(j.wrong).first(4), [&](size_t wrong) { return wrong <= allowed; }) && j.wrong[4] == 0, must_fail,
            std::format("{} at {}{}: water {} (allowed off {}), off: normals {}, roughness {}, diffuse {}, specular {}; other pixels {}; the bed's share {:.3f} to {:.3f}, not finite {}",
                        name, clarity, after_river ? " after a river" : "", j.water, allowed, j.wrong[0], j.wrong[1], j.wrong[2], j.wrong[3], j.wrong[4], j.least, j.most, broken));
      };
      guides_row("B28 the battle sea's bed under Water Clarity", false, false);
      guides_row("B28 the battle sea's bed under Water Clarity", true, false);
      if (clarity == 4.f) {
        late_mutant("g_sea_absorption.rgb * g_sea_absorption.w", "g_sea_bed_light_scatter * g_refraction_light_scatter");
        guides_row("M28 the river's constants for the sea (B28)", true, true);
        runtime.objects.rr_late_guides = late_shader;
      }
    }

    // B29
    {
      water::water_objects = {};
      water::caustics_objects = {};
      water::water_caustics = 0.5f;
      set_clarity(4.f);
      auto& shadows = twattila::screen_space_shadows::internal::runtime;
      shadows.settings.enabled = true;
      shadows.settings.lights = 1;
      shadows.objects.device = device;
      shadows.objects.bend_extended[0] = runtime.objects.rr_guides;  // any: the sun's own are there
      const auto torches = [&](uint64_t frames) {
        shadows.frame += frames;
        twattila::screen_space_lights::OnLightDraw(context.Get(), {.count = 1, .stride = 64});
        context->ClearState();
      };
      size_t others_bound = 0;
      const auto draws = [&](int count) {
        for (int draw = 0; draw < count; ++draw) others_bound += std::memcmp(clear_draw(sea, black_view.Get(), false, false).data(), lighting_values.data(), sizeof(lighting_values)) != 0;
      };
      std::array<std::array<size_t, 3>, 3> asked = {};
      {
        const Refusing refusing(sizeof(lighting_values));
        draws(5);
        torches(1);
        asked[0] = refusing.asked;
        draws(1);
        torches(59);
        asked[1] = refusing.asked;
        Sleep(1100);
        draws(2);
        torches(1);
        asked[2] = refusing.asked;
      }
      Sleep(2100);
      clear_draw(sea, black_view.Get(), false, false);
      torches(120);
      const std::array<std::array<size_t, 3>, 3> wanted = {{{1, 1, 1}, {1, 1, 1}, {2, 2, 2}}};
      Bar(asked == wanted && others_bound == 0, false,
          std::format("B29 refused: Water Clarity's copy asked for {} {} {} times, the caustics' tile {} {} {}, the torches' records {} {} {} (1 1 2 each) after the first draws, before "
                      "and after the wait; {} draws without the game's constants",
                      asked[0][0], asked[1][0], asked[2][0], asked[0][1], asked[1][1], asked[2][1], asked[0][2], asked[1][2], asked[2][2], others_bound));
      Bar(water::water_objects[1].bytes == sizeof(lighting_values) && water::caustics_objects.srv != nullptr && shadows.objects.lights.shader != nullptr, false,
          std::format("B29 given again: Water Clarity {}, the caustics {}, the torches {}", water::water_objects[1].bytes == sizeof(lighting_values),
                      water::caustics_objects.srv != nullptr, shadows.objects.lights.shader != nullptr));
      shadows.objects = {};
      shadows.settings = {};
    }
    set_clarity(1.f);
    water::water_caustics = caustics;
    context->ClearState();
  }

  // B16: the place of the bed, under the game's shaders as the add-on has them write their wave's normal.
  {
    // Clear water: the place shows at every depth.
    auto clear_values = lighting_values;
    for (int k = 0; k < 4; ++k) clear_values[40 + k] = 1.f;
    const auto clear_lighting = Constants(clear_values.data(), sizeof(clear_values));
    struct Row {
      uint32_t hash;
      const char* name;
      bool scaled;  // DLSS 50 %: the add-on's render-scale patch, the refraction's picture drawn whole
    };
    for (const Row& row : {Row{RIVER, "the river's", false}, Row{PLANE, "the battle plane's", false}, Row{SEA, "the battle sea's", false},
                           Row{CAMPAIGN_SEA, "the campaign sea's", false}, Row{RIVER, "the river's, DLSS 50 %,", true}, Row{SEA, "the battle sea's, DLSS 50 %,", true}}) {
      const bool river = row.hash == RIVER || row.hash == PLANE;
      const Scene& seen = row.scaled ? half_scene : scene;
      // A picture of the bed at the refraction's half size that holds the view's own pixel coordinates; alpha 0, 0.5, 1 from left to right.
      std::vector<std::array<float, 4>> texels(size_t{W / 2} * (H / 2));
      for (UINT y = 0; y < H / 2; ++y) {
        for (UINT x = 0; x < W / 2; ++x) {
          const float at_x = (x + 0.5f) * 2.f * seen.width / W - 0.5f;
          const float at_y = (y + 0.5f) * 2.f * seen.height / H - 0.5f;
          texels[size_t{y} * (W / 2) + x] = {at_x, at_y, 0.f, static_cast<float>(std::floor(x * 3. / (W / 2.)) * 0.5)};
        }
      }
      const auto place_view = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), 16).Get());
      wave_view = river ? river_waves : weak_waves;
      const GameWater shader = LoadWater(game_shaders, row.hash, true, row.scaled);
      std::array<std::vector<std::array<float, 4>>, 5> lights;  // black, white in the water as it is; black, white, places in clear water
      const std::array<ID3D11ShaderResourceView*, 5> pictures = {black_view.Get(), white_view.Get(), black_view.Get(), white_view.Get(), place_view.Get()};
      for (size_t index = 0; index < pictures.size(); ++index) {
        fill((row.scaled ? half : full).bed);
        context->CopyResource(depth_copy.Get(), gbuffer[3].Get());
        constexpr std::array<float, 4> ZERO = {};
        context->ClearRenderTargetView(water_targets[3].Get(), ZERO.data());
        draw_water(shader, pictures[index], {}, row.scaled, (index < 2 ? lighting : clear_lighting).Get());
        lights[index] = Read<std::array<float, 4>>(light.Get());
      }
      std::vector<float> shares(size_t{W} * H, 0.f);
      std::vector<std::array<float, 2>> places(size_t{W} * H);
      std::vector<uint8_t> margin(size_t{W} * H, 0);  // the picture's border: not judged
      std::vector<float> bends;
      size_t water = 0, edge = 0, dark = 0;
      for (UINT y = 0; y < seen.height; ++y) {
        for (UINT x = 0; x < seen.width; ++x) {
          const size_t at = size_t{y} * W + x;
          places[at] = {static_cast<float>(x), static_cast<float>(y)};
          if (seen.kind[at] != WATER) continue;
          ++water;
          for (int k = 0; k < 3; ++k) shares[at] += (lights[1][at][k] - lights[0][at][k]) / 3.f;
          if (x < 16 || x >= seen.width - 16 || y >= seen.height - 16 || y < 16) {
            margin[at] = 1;
            ++edge;
            continue;
          }
          std::array<double, 2> shown = {};
          for (int k = 0; k < 2; ++k) {
            const double through = static_cast<double>(lights[3][at][k]) - lights[2][at][k];
            dark += through > 0.2 ? 0 : 1;
            shown[k] = (static_cast<double>(lights[4][at][k]) - lights[2][at][k]) / through;
          }
          places[at] = {static_cast<float>(shown[0]), static_cast<float>(shown[1])};
          bends.push_back(static_cast<float>(std::hypot(shown[0] - x, shown[1] - y)));
        }
      }
      // The rivers' third with alpha 1 holds the largest bends: their median is the 83 % point of all.
      std::ranges::sort(bends);
      const float bend = bends[static_cast<size_t>((river ? 0.83 : 0.5) * static_cast<double>(bends.size() - 1))];
      const std::string text = std::format("bent by {:.2f} pixels ({}), {:.2f} at most; not judged: the border {} of {}, too dark {}", bend, river ? "median at alpha 1" : "median",
                                           bends.back(), edge, water, dark);
      const Options drawn = {.settings = settings, .water = [&] { draw_water(shader, place_view.Get(), [&] { on_water_bed(row.hash); }, row.scaled); }, .scaled = row.scaled};
      const Expected by_game = {.scene = &seen, .shares = &shares, .places = &places, .left_out = &margin};
      const auto judge_row = [&](const std::string& what, bool must_fail) {
        frame(drawn);
        report(what, judge(read_guides(), by_game), must_fail || (bend >= 2.f * seen.width / W && dark == 0), text, must_fail);
      };
      judge_row(std::format("B16 {} bed where the picture shows it", row.name), false);
      const auto arm = [&](const std::string& what, const std::string& old_text, const std::string& new_text) {
        late_mutant(old_text, new_text);
        judge_row(std::format("{} (B16 {})", what, row.name), true);
        runtime.objects.rr_late_guides = late_shader;
      };
      if (row.hash != PLANE && row.hash != CAMPAIGN_SEA && !row.scaled) {
        arm("M14 the bed at the pixel itself", "float2 shift = wave * bend;", "float2 shift = 0.f;");
        arm("M19 the wave's normal not read", "any(written != 0u)", "false");
      }
      if (row.hash == RIVER) {
        arm(row.scaled ? "M16 the refraction's alpha read at the pixel's share of its texture" : "M15 without the refraction's alpha", "water_refraction.SampleLevel(linear_clamp, uv, 0.f).a",
            row.scaled ? "water_refraction.SampleLevel(linear_clamp, bed_place, 0.f).a" : "1.f");
      }
      if (row.hash == RIVER && !row.scaled) arm("M20 the folded ray's Fresnel whole", "fresnel * fold * shore", "fresnel * shore");
      if (row.scaled) arm("M31 the bend not x the view's part of the texture", "drawn_share = round(1.f / g_inverse_render_size) / size", "drawn_share = 1.f");
    }
    wave_view = weak_waves;
  }

  // B19: the patch, on every water shader of the table: the disassembly less the added lines is the game's; one without a bend refused.
  {
    const auto lines_of = [](std::span<const uint8_t> code) {
      ComPtr<ID3DBlob> text;
      std::vector<std::string> lines;
      if (FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, text.GetAddressOf()))) return lines;
      std::istringstream stream(static_cast<const char*>(text->GetBufferPointer()));
      for (std::string line; std::getline(stream, line);) {
        if (!line.empty() && !line.starts_with("//")) lines.push_back(line);
      }
      return lines;
    };
    constexpr std::array<std::string_view, 8> ADDED = {"mad ", "round_ni ", "mul ", "round_ni ", "mad ", "mul o1.xy, ", "mad ", "mul o1.z, "};
    for (const water::WaterShader& row : table) {
      const std::vector<uint8_t> code = GameCode(game_shaders, row.hash);
      const auto caustics = row.caustics ? water::PatchWaterCaustics(code, row) : std::vector<uint8_t>();
      namespace share = twattila::view_share;
      const std::vector<std::string> whole(share::WHOLE_TEXTURES.begin(), share::WHOLE_TEXTURES.end());
      const std::vector<uint8_t> at_scale = share::internal::Patch(code, share::internal::Reflect(code, twattila::dxbc::Read(code), whole, {}), 0, false).code;
      const auto at_scale_caustics = row.caustics ? water::PatchWaterCaustics(at_scale, row) : std::vector<uint8_t>();
      Bar(!at_scale.empty() && (!row.caustics || !at_scale_caustics.empty()), false, std::format("K3 {:08X}: the render scale's patch made, {} bytes, with the caustics {}", row.hash, at_scale.size(), at_scale_caustics.size()));
      if (row.bend != water::Bend::NONE) {
        // The bend is x the share, and what is written stays the wave's normal: the same registers as without the render scale's patch
        // (its own temporaries come after the game's, so the game's keep their numbers).
        const auto normal_of = [&](const std::vector<uint8_t>& from) {
          const auto lines = lines_of(water::PatchWaveNormal(from, row.bend));
          const auto line = std::ranges::find_if(lines, [](const std::string& text) { return text.find("2047.000000") != std::string::npos; });
          return line == lines.end() ? std::string("none") : line->substr(line->find(", ") + 2, line->find(", l(") - line->find(", ") - 2);
        };
        const uint32_t bends = share::internal::Patch(code, share::internal::Reflect(code, twattila::dxbc::Read(code), whole, {}), 0, false).offset;
        Bar(bends == 1 && normal_of(at_scale) == normal_of(code) && normal_of(code) != "none", false,
            std::format("K4 {:08X}: the bend x the share {} time(s), the wave's normal {} with the render scale's patch, {} without", row.hash, bends, normal_of(at_scale), normal_of(code)));
      }
      for (const std::vector<uint8_t>* from : {&code, &caustics, &at_scale, &at_scale_caustics}) {
        if (from->empty()) continue;
        if (row.bend == water::Bend::NONE) {
          Bar(water::PatchWaveNormal(*from, water::Bend::SEA).empty() && water::PatchWaveNormal(*from, water::Bend::RIVER).empty(), false,
              std::format("B19 {:08X} bends nothing: refused", row.hash));
          continue;
        }
        const std::vector<uint8_t> patched = water::PatchWaveNormal(*from, row.bend);
        const auto games = lines_of(*from);
        auto ours = lines_of(patched);
        ComPtr<ID3D11PixelShader> made;
        const bool runs = !patched.empty() && SUCCEEDED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, made.GetAddressOf()));
        const auto first = std::ranges::find_if(ours, [](const std::string& line) { return line.find("2047.000000") != std::string::npos; });
        bool added = ours.end() - first >= static_cast<ptrdiff_t>(ADDED.size());
        for (size_t index = 0; added && index < ADDED.size(); ++index) added = first[static_cast<ptrdiff_t>(index)].starts_with(ADDED[index]);
        if (added) ours.erase(first, first + static_cast<ptrdiff_t>(ADDED.size()));
        size_t other = games.size() == ours.size() ? 0 : games.size() + ours.size();
        std::string changed;
        for (size_t index = 0; index < std::min(games.size(), ours.size()); ++index) {
          if (games[index] == ours[index]) continue;
          const bool temps = games[index].starts_with("dcl_temps ") && ours[index].starts_with("dcl_temps ");
          const bool reflectance = games[index].starts_with("mov o1.xyzw, l(0,0,0,") && ours[index].starts_with("mov o1.w, l(")
                                   && games[index].substr(21) == ours[index].substr(12);
          other += temps || reflectance ? 0 : 1;
          changed += std::format(" [{} -> {}]", games[index], ours[index]);
        }
        Bar(runs && added && other == 0, false,
            std::format("B19 {:08X}{}: made {}, the 8 lines before the bend {}, other lines changed {};{}", row.hash, from == &caustics ? " with the caustics" : "", runs, added, other, changed));
      }
    }
  }

  // B10: a rectangle drawn after the reflection pass, 5 m from the camera, over water, armour and sky.
  {
    constexpr std::array<UINT, 4> SINCE = {1300, 500, 2900, 1700};
    std::array<size_t, 3> under = {};
    for (UINT y = SINCE[1]; y < SINCE[3]; ++y) {
      for (UINT x = SINCE[0]; x < SINCE[2]; ++x) ++under[scene.kind[size_t{y} * W + x]];
    }
    const Options since = {.settings = settings, .after = [&] {
      context->OMSetRenderTargets(0, nullptr, dsv.Get());
      const D3D11_DEPTH_STENCIL_DESC always_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
      ComPtr<ID3D11DepthStencilState> always;
      Must(device->CreateDepthStencilState(&always_desc, always.GetAddressOf()), "a depth state");
      context->OMSetDepthStencilState(always.Get(), 0);
      const D3D11_VIEWPORT viewport = {.TopLeftX = SINCE[0], .TopLeftY = SINCE[1], .Width = SINCE[2] - SINCE[0], .Height = SINCE[3] - SINCE[1], .MinDepth = 0.8f, .MaxDepth = 0.8f};
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(triangle.Get(), nullptr, 0);
      context->Draw(3, 0);
      context->ClearState();
    }};
    const Expected expected = {.scene = &scene, .since = SINCE};
    frame(since);
    report("B10 drawn after the reflection pass", judge(read_guides(), expected), under[SKY] > 1000 && under[WATER] > 1000 && under[SOLID] > 1000 && finite_hits() > 10000,
           std::format("over sky {}, water {}, armour {}", under[SKY], under[WATER], under[SOLID]), false);
    late_mutant("depth < pass_depth[id.xy]", "false");
    frame(since);
    report("M11 what was drawn since left out (B10)", judge(read_guides(), expected), true, "", true);
    runtime.objects.rr_late_guides = late_shader;
  }

  // B30: a rectangle of the pass's copy at 2 m, over water, armour and sky.
  {
    constexpr D3D11_BOX SHROUD = {.left = 1300, .top = 500, .front = 0, .right = 2900, .bottom = 1700, .back = 1};
    const std::vector<uint32_t> nearer(size_t{SHROUD.right - SHROUD.left} * (SHROUD.bottom - SHROUD.top), 0x7FFFFFu | (1u << 24));
    std::array<size_t, 3> under = {};
    for (UINT y = SHROUD.top; y < SHROUD.bottom; ++y) {
      for (UINT x = SHROUD.left; x < SHROUD.right; ++x) ++under[scene.kind[size_t{y} * W + x]];
    }
    const auto shroud_row = [&](const std::string& name, bool must_fail) {
      frame({.settings = settings, .after = [&] {
               context->UpdateSubresource(depth_copy.Get(), 0, &SHROUD, nearer.data(), (SHROUD.right - SHROUD.left) * 4, 0);
             }});
      const Guides given = read_guides();
      context->CopyResource(depth_copy.Get(), gbuffer[3].Get());  // the judge reads the water's depth there
      report(name, judge(given, {.scene = &scene}), under[SKY] > 1000 && under[WATER] > 1000 && under[SOLID] > 1000,
             std::format("over sky {}, water {}, armour {}", under[SKY], under[WATER], under[SOLID]), must_fail);
    };
    shroud_row("B30 the shroud's depth in the pass's copy", false);
    late_mutant("depth < pass_depth[id.xy]", "depth != pass_depth[id.xy]");
    shroud_row("M30 any other depth taken for a thing drawn since (B30)", true);
    runtime.objects.rr_late_guides = late_shader;
  }

  // B20
  {
    enum class Drawn { NOTHING, NOTHING_BUT_MARKED, WATER, ROPES };
    const auto same_as_sun = [&](Drawn what) {
      Options options = {.settings = settings, .water = [&] {
                           if (what == Drawn::WATER) on_water_bed(RIVER);
                         }, .after = [&] {
                           if (what == Drawn::NOTHING_BUT_MARKED) runtime.late_draw_frame = runtime.frame;
                           if (what != Drawn::ROPES) return;
                           renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
                               .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .matched_shader_hash = 0x897B04AF};
                           aa::OnLateDepthDraw(command);
                         }};
      options.settings.water_guide = aa::WATER_GUIDE_WATER_ONLY;
      frame(options);
      return read_guides() == sun_guides;
    };
    const bool as_before = same_as_sun(Drawn::NOTHING) && same_as_sun(Drawn::NOTHING_BUT_MARKED);
    late_mutant("if (!water && !drawn_since) return;", "if (!water && !drawn_since) { diffuse_albedo[id.xy] = float4(1.f, 0.f, 1.f, 1.f); return; }");
    const bool left_out = same_as_sun(Drawn::NOTHING);
    const bool runs_marked = !same_as_sun(Drawn::NOTHING_BUT_MARKED);
    const bool runs_water = !same_as_sun(Drawn::WATER);
    const bool runs_ropes = !same_as_sun(Drawn::ROPES);
    runtime.objects.rr_late_guides = late_shader;
    Bar(as_before && left_out && runs_marked && runs_water && runs_ropes, false,
        std::format("B20 no water and no rope drawn: the late pass left out {}, its run changes nothing {}; it runs with a water draw {}, with a rope draw {}",
                    left_out, as_before, runs_water, runs_ropes));
  }

  // B25
  {
    const auto bent_row = [&](const std::string& what, bool must_fail) {
      frame({.settings = settings, .after = [&] { bridge.normals_bent = true; }});
      const Guides given = read_guides();
      size_t normals_off = 0, others_written = 0;
      for (size_t at = 0; at < given.normals.size(); ++at) {
        normals_off += (given.normals[at] != sun_guides.normals[at]) ? 1 : 0;
        others_written += (scene.kind[at] == WATER && given.specular[at] != sun_guides.specular[at]) ? 1 : 0;
      }
      Bar(normals_off == 0 && others_written > 100000, must_fail,
          std::format("{}: normals written {}, the water's specular albedo {}", what, normals_off, others_written));
    };
    bent_row("B25 the helper's normals stay behind whole reflections", false);
    late_mutant("if ((g_late_layers & LATE_BENT) == 0u) normals", "normals");
    bent_row("M27 the late pass without LATE_BENT (B25)", true);
    runtime.objects.rr_late_guides = late_shader;
    bridge.normals_bent = false;
  }

  // K1: bare skin whose third channel has the water flag's bit (stencil 3), dry and under water. K2: ropes with their own surface.
  {
    Scene skin_scene = scene;
    std::vector<uint8_t> dry(size_t{W} * H, 0);
    size_t dry_count = 0, wet_count = 0;
    constexpr uint32_t SKIN = 0x5A6E90C8u;     // colour (200, 144, 110), the Phong scale 90
    constexpr uint32_t SKIN_MATERIAL = 0x15408020u;  // alpha 21: bits 1, 4, 16
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t at = size_t{y} * W + x;
        if (((x / 240) + (y / 240)) % 2 != 0) continue;
        if (scene.kind[at] == SOLID) {
          skin_scene.colour[at] = skin_scene.bed_colour[at] = SKIN;
          skin_scene.material[at] = skin_scene.bed_material[at] = SKIN_MATERIAL;
          skin_scene.depth_stencil[at] = (skin_scene.depth_stencil[at] & 0xFFFFFFu) | 0x03000000u;
          skin_scene.bed_depth_stencil[at] = (skin_scene.bed_depth_stencil[at] & 0xFFFFFFu) | 0x03000000u;
          dry[at] = 1;
          ++dry_count;
        } else if (scene.kind[at] == WATER && (scene.bed_depth_stencil[at] & 0xFFFFFFu) != 0xFFFFFFu) {
          skin_scene.bed_colour[at] = SKIN;
          skin_scene.bed_material[at] = SKIN_MATERIAL;
          skin_scene.bed_depth_stencil[at] = (skin_scene.bed_depth_stencil[at] & 0xFFFFFFu) | 0x03000000u;
          ++wet_count;
        }
      }
    }
    FrameScene skinny = MakeFrameScene(skin_scene);
    for (size_t index = 0; index < 3; ++index) skinny.pass.views[index] = ViewOf(gbuffer[index].Get());
    skinny.pass.views[3] = depth_copy_view;
    skinny.pass.views[8] = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
    std::swap(full, skinny);
    const auto skin_row = [&](const std::string& what, bool must_fail) {
      frame({.settings = settings});
      const Guides given = read_guides();
      size_t off_sun = 0, off_colour = 0, wet_black = 0, wet_seen = 0;
      for (size_t at = 0; at < dry.size(); ++at) {
        if (dry[at] != 0) {
          off_sun += (given.diffuse[at] == sun_guides.diffuse[at] && given.specular[at] == sun_guides.specular[at] && given.normals[at] == sun_guides.normals[at]
                      && given.roughness[at] == sun_guides.roughness[at]) ? 0 : 1;
          off_colour += (given.diffuse[at] & 0xFFFFFFu) == (SKIN & 0xFFFFFFu) ? 0 : 1;
        } else if (skin_scene.kind[at] == WATER && (skin_scene.bed_depth_stencil[at] >> 24) == 3u) {
          ++wet_seen;
          wet_black += (sun_guides.diffuse[at] & 0xFFFFFFu) == (SKIN & 0xFFFFFFu) ? 0 : 1;
        }
      }
      report(what, judge(given, {.scene = &skin_scene, .left_out = &dry}), dry_count > 100000 && wet_count > 100000 && off_sun == 0 && off_colour == 0 && wet_black == 0,
             std::format("dry skin {}: off the sun light draw's {}, its colour not skin's {}; skin under water {} ({}): not skin before the water {}", dry_count, off_sun, off_colour,
                         wet_count, wet_seen, wet_black), must_fail);
    };
    skin_row("K1 bare skin, dry and under the water", false);
    late_mutant("game_stencil[id.xy].g & 15u", "0u");
    skin_row("K1 arm: the late pass without the models' stencil", true);
    runtime.objects.rr_late_guides = late_shader;
    std::swap(full, skinny);

    constexpr std::array<UINT, 4> ROPE = {1300, 500, 2900, 1700};
    namespace se = twattila::surface_export;
    const std::vector<std::array<uint32_t, 4>> rope_material(size_t{W} * H, ROPE_MATERIAL);
    const auto made = [&](size_t at) {  // half of what is drawn since has no surface of its own
      const auto x = static_cast<UINT>(at % W);
      const auto y = static_cast<UINT>(at / W);
      return x >= ROPE[0] && x < ROPE[2] && y >= ROPE[1] && y < ROPE[3] && ((x / 8) + (y / 8)) % 2 != 0;
    };
    constexpr std::array<uint32_t, 3> COVERS = {26, 128, 255};  // 0.1, 0.5 and 1, a column each
    const auto cover_at = [&](size_t at) { return COVERS[(at % W) % COVERS.size()]; };
    auto& surface = twattila::object_motion::internal::state.objects.surface;
    std::array<size_t, 6> marks = {};  // B32: of the last row, water, drawn since and the rest, and of each those with another mark
    // The ropes' draws after the reflection pass; `mixed`: their covers, else 1 everywhere.
    const auto rope_frame = [&](bool own_surface, bool mixed, bool drawn) {
      std::vector<std::array<uint32_t, 2>> rope_drawn(size_t{W} * H);
      for (size_t at = 0; at < rope_drawn.size(); ++at) {
        if (made(at)) rope_drawn[at] = {std::bit_cast<uint32_t>(0.8f), 0xFFFFu | (51u << 16) | ((mixed ? cover_at(at) : 255u) << 24)};
      }
      surface.srvs = {ViewOf(Texture(W, H, se::FORMATS[se::MATERIAL], D3D11_BIND_SHADER_RESOURCE, rope_material.data(), 16).Get()),
                      ViewOf(Texture(W, H, se::FORMATS[se::DRAWN], D3D11_BIND_SHADER_RESOURCE, rope_drawn.data(), 8).Get())};
      frame({.settings = settings, .after = [&] {
        surface.frame = own_surface ? runtime.frame : UINT64_MAX;
        if (!drawn) return;
        context->OMSetRenderTargets(0, nullptr, dsv.Get());
        const D3D11_DEPTH_STENCIL_DESC always_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
        ComPtr<ID3D11DepthStencilState> always;
        Must(device->CreateDepthStencilState(&always_desc, always.GetAddressOf()), "a depth state");
        context->OMSetDepthStencilState(always.Get(), 0);
        const D3D11_VIEWPORT viewport = {.TopLeftX = ROPE[0], .TopLeftY = ROPE[1], .Width = ROPE[2] - ROPE[0], .Height = ROPE[3] - ROPE[1], .MinDepth = 0.8f, .MaxDepth = 0.8f};
        context->RSSetViewports(1, &viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(triangle.Get(), nullptr, 0);
        context->Draw(3, 0);
        context->ClearState();
      }});
      return read_guides();
    };
    const auto rope_row = [&](const Guides& given, bool own_surface) {
      const auto hits = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
      marks = {};
      for (size_t at = 0; at < given.normals.size(); ++at) {
        const size_t x = at % W;
        const size_t y = at / W;
        const bool since = x >= ROPE[0] && x < ROPE[2] && y >= ROPE[1] && y < ROPE[3];
        const size_t place = since ? 1 : (scene.kind[at] == WATER ? 0 : 2);
        constexpr std::array<float, 3> MARKS = {-1.f, -2.f, 0.f};
        ++marks[place];
        marks[3 + place] += Half(static_cast<uint16_t>(given.normals[at] >> 48)) == MARKS[place] ? 0 : 1;
      }
      std::array<size_t, 6> count = {};  // rope: own, grey, else; no surface: grey, else; a hit distance left
      for (UINT y = ROPE[1]; y < ROPE[3]; ++y) {
        for (UINT x = ROPE[0]; x < ROPE[2]; ++x) {
          const size_t at = size_t{y} * W + x;
          const bool rope = made(at);
          const bool grey = (given.diffuse[at] & 0xFFu) >= 127u && (given.diffuse[at] & 0xFFu) <= 128u && given.roughness[at] == 255u;
          const uint32_t red = given.diffuse[at] & 0xFFu;
          const bool own = red >= 101u && red <= 103u && (given.normals[at] & 0xFFFFull) - 0x3BFFull <= 1ull && given.roughness[at] < 255u && (given.specular[at] & 0xFFu) > 20u;
          ++count[rope ? (own ? 0 : grey ? 1 : 2) : (grey ? 3 : 4)];
          count[5] += hits[at] == ((rope && own_surface) ? 0x7BFF : 0) ? 0 : 1;  // the rope's lobe 0.16; matte 0
        }
      }
      return count;
    };
    // K3: under a cover the guides are what stands behind (the same frame without the ropes) x (1 - it) + the ropes' own (K2's frame) x it, within
    // 2 steps of 8 bits (two frames' own cuts and this one's); the normal the ropes' own, bit for bit.
    const Guides without = rope_frame(false, false, false);
    const auto mix_row = [&](const std::string& what, const Guides& whole, const Guides& given, bool must_fail) {
      std::array<size_t, 5> wrong = {};  // diffuse, specular, roughness, normal; pixels without a rope that are not K2's
      std::array<size_t, 3> under = {};
      for (size_t at = 0; at < whole.diffuse.size(); ++at) {
        if (!made(at)) {
          wrong[4] += (given.diffuse[at] == whole.diffuse[at] && given.specular[at] == whole.specular[at] && given.normals[at] == whole.normals[at] && given.roughness[at] == whole.roughness[at]) ? 0 : 1;
          continue;
        }
        ++under[scene.kind[at]];
        const double cover = cover_at(at) / 255.;
        const auto off = [cover](uint32_t behind, uint32_t own, uint32_t now) { return std::abs(now - ((behind * (1. - cover)) + (own * cover))) > 2.; };
        bool diffuse = false;
        bool specular = false;
        for (int shift = 0; shift < 24; shift += 8) {
          diffuse = diffuse || off((without.diffuse[at] >> shift) & 255u, (whole.diffuse[at] >> shift) & 255u, (given.diffuse[at] >> shift) & 255u);
          specular = specular || off((without.specular[at] >> shift) & 255u, (whole.specular[at] >> shift) & 255u, (given.specular[at] >> shift) & 255u);
        }
        wrong[0] += diffuse ? 1 : 0;
        wrong[1] += specular ? 1 : 0;
        wrong[2] += off(without.roughness[at], whole.roughness[at], given.roughness[at]) ? 1 : 0;
        wrong[3] += given.normals[at] == whole.normals[at] ? 0 : 1;
      }
      Bar(std::ranges::all_of(wrong, [](size_t count) { return count == 0; }) && under[SKY] > 1000 && under[WATER] > 1000 && under[SOLID] > 1000, must_fail,
          std::format("{}: over sky {}, water {}, armour {}: wrong diffuse {}, specular {}, roughness {}, normal {}; pixels without a rope {}", what, under[SKY], under[WATER], under[SOLID],
                      wrong[0], wrong[1], wrong[2], wrong[3], wrong[4]));
    };
    const Guides whole = rope_frame(true, false, true);
    const auto own = rope_row(whole, true);
    Bar(own[0] > 900000 && own[1] == 0 && own[2] == 0 && own[3] > 900000 && own[4] == 0 && own[5] == 0, false,
        std::format("K2 ropes after the late guides: own surface {}, grey {}, else {}; drawn since without one: grey {}, else {}; another hit distance than its surface's {}", own[0], own[1], own[2], own[3], own[4], own[5]));
    const auto say_marks = [&] { return std::format("water {} of {} not -1, drawn since {} of {} not -2, the rest {} of {} not 0", marks[3], marks[0], marks[4], marks[1], marks[5], marks[2]); };
    const auto marked = [&] { return marks[0] > 100000 && marks[1] > 1000000 && marks[2] > 100000 && marks[3] + marks[4] + marks[5] == 0; };
    Bar(marked(), false, "B32 the normals' alpha behind the surfaces' pass: " + say_marks());
    mix_row("K3 fading ropes over what stands behind them", whole, rope_frame(true, true, true), false);
    late_mutant("const uint own_depth = forward_drawn[id.xy].x;", "const uint own_depth = 0u;");
    mix_row("K3 arm: the late pass paints them grey first, as before", whole, rope_frame(true, true, true), true);
    runtime.objects.rr_late_guides = late_shader;
    const auto none = rope_row(rope_frame(false, false, true), false);
    Bar(marked(), false, "B32 the same without a surface of the ropes' own: " + say_marks());
    const auto surface_shader = runtime.objects.rr_surface_guides;
    const auto unmarked = Mutant("aa_rr_surface_guides.cs_5_0.hlsl", "cs_5_0", "float4(normal, -2.f)", "float4(normal, 0.f)");
    Must(device->CreateComputeShader(unmarked.data(), unmarked.size(), nullptr, runtime.objects.rr_surface_guides.ReleaseAndGetAddressOf()), "a mutant");
    rope_row(rope_frame(true, false, true), true);
    Bar(marked() || marks[4] < 900000, true, "M32 the surfaces' pass with 0 (B32): " + say_marks());
    runtime.objects.rr_surface_guides = surface_shader;
    Bar(none[0] == 0 && none[1] > 900000, false, std::format("K2 the same ropes without a surface: own {}, grey {}", none[0], none[1]));
    surface = {};
  }

  // B11: below 100 %. B21: after a frame at 100 %.
  frame({.settings = settings});
  const Guides whole = sun_guides;
  const ComPtr<ID3D11Buffer> bed_lighting = runtime.objects.water_bed.lighting;  // held: no other buffer comes to its address
  frame({.settings = settings, .scaled = true});
  Bar(bed_lighting && runtime.objects.water_bed.lighting == bed_lighting, false, "B23 the water's lighting constants kept in the same buffer from frame to frame");
  {
    const auto& kept = runtime.objects.water_bed.textures;
    const auto diffuse = tw_test::AlbedoBytes<uint32_t>(Read<uint64_t>(kept[1].texture.Get()));
    const auto specular = tw_test::AlbedoBytes<uint32_t>(Read<uint64_t>(kept[2].texture.Get()));
    const auto rough = Read<uint8_t>(kept[3].texture.Get());
    size_t wrong = 0;
    size_t told_apart = 0;
    for (size_t at = 0; at < diffuse.size(); ++at) {
      const bool rendered = at % W < W / 2 && at / W < H / 2;
      const Guides& expected = rendered ? sun_guides : whole;
      wrong += (diffuse[at] == expected.diffuse[at] && specular[at] == expected.specular[at] && rough[at] == expected.roughness[at]) ? 0 : 1;
      told_apart += (!rendered && whole.diffuse[at] != sun_guides.diffuse[at]) ? 1 : 0;
    }
    Bar(wrong == 0 && told_apart > 100000, false,
        std::format("B21 the bed's guides kept over the render size alone: {} pixels wrong, {} outside it tell the frames apart", wrong, told_apart));
  }
  report("B11 DLSS 50 %", judge(read_guides(), {.scene = &half_scene}), finite_hits() > 10000, std::format("hit distances finite at {} pixels", finite_hits()), false);
  {
    // The refraction as it is drawn below 100 %: its whole texture holds the view. Alpha 1 in the view's left half, 0 in the right.
    std::vector<uint32_t> picture(size_t{W / 2} * (H / 2));
    for (size_t at = 0; at < picture.size(); ++at) picture[at] = at % (W / 2) < W / 4 ? white : (white & 0xFFFFFFu);
    const auto picture_view = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, picture.data()).Get());
    std::vector<std::array<float, 2>> places(size_t{W} * H);
    std::vector<uint8_t> edge(size_t{W} * H, 0);
    std::vector<float> bends;
    for (UINT y = 0; y < H / 2; ++y) {
      for (UINT x = 0; x < W / 2; ++x) {
        const size_t at = size_t{y} * W + x;
        places[at] = {static_cast<float>(x), static_cast<float>(y)};
        edge[at] = std::abs(static_cast<int>(x) - static_cast<int>(W / 4)) < 4 ? 1 : 0;
        if (wavy_scene.kind[at] != WATER || x >= W / 4) continue;
        const uint32_t packed = wavy_scene.normal[at];
        const Vec normal = Normal({(packed & 255u) / 255. * 2. - 1., ((packed >> 8) & 255u) / 255. * 2. - 1., ((packed >> 16) & 255u) / 255. * 2. - 1.});
        const double bed_z = 1. / (1. - (wavy_scene.bed_depth_stencil[at] & 0xFFFFFFu) / 16777215.);
        const double water_z = 1. / (1. - (wavy_scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.);
        const auto place = river_place(wavy_scene, x, y, normal, -PixelRay(x + 0.5, y + 0.5, W / 2, H / 2)[1] * (bed_z - water_z), 1.);
        places[at] = {static_cast<float>(place[0]), static_cast<float>(place[1])};
        bends.push_back(static_cast<float>(std::hypot(place[0] - x, place[1] - y)));
      }
    }
    std::ranges::sort(bends);
    const Options drawn = {.settings = settings, .water = [&] {
      const std::array<ID3D11Buffer*, 3> buffers = {nullptr, nullptr, lighting.Get()};
      context->PSSetShaderResources(2, 1, picture_view.GetAddressOf());
      context->PSSetShaderResources(3, 1, depth_copy_view.GetAddressOf());
      context->PSSetConstantBuffers(0, 3, buffers.data());
      on_water_bed(RIVER);
      context->ClearState();
      fill(half.water);
    }, .scaled = true};
    const Expected expected = {.scene = &wavy_scene, .places = &places, .left_out = &edge};
    const std::string text = std::format("bent by {:.2f} pixels (median, alpha 1)", bends[bends.size() / 2]);
    std::swap(half, wavy);
    frame(drawn);
    report("B11b DLSS 50 %, the refraction drawn whole, its alpha 1 left and 0 right", judge(read_guides(), expected), bends[bends.size() / 2] >= 2.f, text, false);
    late_mutant("SampleLevel(linear_clamp, uv, 0.f).a", "SampleLevel(linear_clamp, bed_place, 0.f).a");
    frame(drawn);
    report("M16 the refraction's alpha read at the pixel's share of its texture (B11b)", judge(read_guides(), expected), true, text, true);
    runtime.objects.rr_late_guides = late_shader;
    std::swap(half, wavy);
  }

  // B13: the rays' reflections in the reflection pass, the water left to the march; B15: the write into the shared target.
  {
    auto& rays = twattila::rt_scene::internal::runtime;
    // The pass's b10, which BindReflections fills where the water was traced: the rays' PrepareDevice makes it, and no row here runs that.
    constexpr std::array<uint32_t, 4> NO_FLAGS = {};
    rays.objects.reflection_flags = Constants(NO_FLAGS.data(), sizeof(NO_FLAGS));
    const auto plant = [&](bool water_traced) {
      const std::unique_lock lock(rays.mutex);
      rays.settings.reflections = true;
      rays.settings.water_reflections = water_traced;
      rays.traced_frame = rays.frame;
      rays.reflected_frame = rays.frame;
      rays.reflected = true;
      rays.water_traced = water_traced;
      twattila::rt_scene::internal::active.store(true);
      constexpr std::array<float, 4> LIGHT = {1.f, 1.f, 1.f, 1.f};
      constexpr std::array<float, 4> SEVEN = {7.f, 7.f, 7.f, 7.f};
      context->ClearUnorderedAccessViewFloat(bridge.rt_reflection.uav.Get(), LIGHT.data());
      context->ClearUnorderedAccessViewFloat(bridge.rr_hit_distance.uav.Get(), SEVEN.data());
      bridge.hit_distance_written = true;
      bridge.hit_distance_filled = false;
      // The helper still reads the shared textures: a value its fence has reached, so the wait passes.
      bridge.deferred = std::max<uint64_t>(bridge.fence->GetCompletedValue(), 1);
      if (bridge.fence->GetCompletedValue() == 0) {
        ComPtr<ID3D11DeviceContext4> context4;
        Must(context.As(&context4), "ID3D11DeviceContext4");
        Must(context4->Signal(bridge.fence.Get(), 1), "a signal");
      }
    };
    bridge.rt_reflection = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
    uint64_t deferred_after = 1;
    // The guides are written again between the rays and the pass (rt_core.hpp Reflections): their distances stay off the rays'.
    for (const bool over_rays : {true, false}) {
      frame({.settings = settings, .before_pass = [&] {
               plant(false);
               bridge.hit_distance_written = !over_rays;
               aa::RewriteGuides(context.Get());
               bridge.hit_distance_written = true;
               bridge.hit_distance_filled = false;
             }, .middle = [&] { deferred_after = bridge.deferred; }});
      if (!over_rays) break;
      const auto spoilt = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
      size_t gone = 0;
      for (size_t at = 0; at < spoilt.size(); ++at) gone += (scene.kind[at] == SOLID && Half(spoilt[at]) != 7.f) ? 1 : 0;
      Bar(gone == 0, true, std::format("M25 the guides' distances over the rays' (B13): {} solid pixels lost theirs", gone));
      deferred_after = 1;
    }
    const auto mixed = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
    size_t solid = 0, lost = 0, marched = 0, stale = 0;
    for (size_t at = 0; at < mixed.size(); ++at) {
      const float distance = Half(mixed[at]);
      if (scene.kind[at] == SOLID) {
        ++solid;
        lost += distance == 7.f ? 0 : 1;
      } else if (scene.kind[at] == WATER) {
        marched += distance != 7.f && distance != SKY_DISTANCE ? 1 : 0;
        stale += distance == 7.f ? 1 : 0;
      }
    }
    Bar(solid > 100000 && lost == 0 && marched > 100000 && stale < 100, false,
        std::format("B13 rays on armour, the march on water, one frame: of {} solid pixels {} lost the rays' distance; the march's hits on water {}, the rays' left there {}", solid,
                    lost, marched, stale));
    Bar(deferred_after == 0, false, "B15 the march's hits wait for the helper's reads of the shared target");
    uint64_t deferred_kept = 0;
    size_t kept_wrong = 1;
    frame({.settings = settings, .before_pass = [&] { plant(true); }, .middle = [&] {
             deferred_kept = bridge.deferred;
             const auto kept = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
             kept_wrong = static_cast<size_t>(std::ranges::count_if(kept, [](uint16_t texel) { return Half(texel) != 7.f; }));
           }});
    Bar(deferred_kept != 0 && kept_wrong == 0, false, std::format("B15 with the water traced too nothing is written ({} pixels) and nothing waits", kept_wrong));
    const std::unique_lock lock(rays.mutex);
    rays.settings.reflections = false;
    rays.settings.water_reflections = false;
    rays.reflected = false;
    rays.water_traced = false;
    rays.objects.reflection_flags.Reset();
    twattila::rt_scene::internal::active.store(false);
    bridge.deferred = 0;
  }
  // B31
  {
    constexpr uint32_t FRAME = 4711;  // no frame number of the add-on's own
    constexpr std::array<float, 4> SEVEN = {7.f, 7.f, 7.f, 7.f};
    bridge.rt_bounce = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
    struct Sent {
      uint32_t bounce = bridge_ns::RT_REFLECTION_UNIFIED;
      uint32_t reflections = bridge_ns::RT_REFLECTION_WHOLE;
      bool refused = false;
      bool unasked = false;  // M31: the fill does not ask for the paths' frame
    };
    struct Lengths {
      size_t pixels = 0;
      size_t gone = 0;  // not the paths' 7
    };
    Lengths land;
    Lengths water;
    bool traced = false;
    const auto run = [&](const Sent& sent) {
      frame({.settings = settings, .before_pass = [&] {
               bridge.ray_tracing = true;  // for the two requests alone: else Prepare makes the bridge again
               shared.rt_reflection_flags = bridge_ns::RT_REFLECTION_LOBE_GUIDE | bridge_ns::RT_REFLECTION_WHOLE;  // as the last reflections left it
               traced = bridge_ns::TraceBounce(context.Get(), {.frame = FRAME, .width = W, .height = H, .bounce_width = W, .bounce_height = H, .guides = true, .reflection_flags = sent.bounce});
               // The paths' own write. A bounce without the shine writes none: what lies there is the last frame's 7, or this frame's guides'.
               if (sent.bounce != 0) {
                 bridge_ns::BeforeSharedWrites(context.Get());
                 context->ClearUnorderedAccessViewFloat(bridge.rr_hit_distance.uav.Get(), SEVEN.data());
               }
               const uint32_t paths_frame = bridge.unified_frame;
               if (sent.unasked) {
                 bridge.unified_frame = UINT32_MAX;
               }
               aa::RewriteGuides(context.Get());
               bridge.unified_frame = paths_frame;
               const auto hits = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
               land = water = {};
               for (size_t at = 0; at < hits.size(); ++at) {
                 auto& tally = scene.kind[at] == WATER ? water : land;
                 ++tally.pixels;
                 tally.gone += Half(hits[at]) == 7.f ? 0 : 1;
               }
               refuse_reflections = sent.refused;
               bridge_ns::TraceReflections(context.Get(), {.frame = FRAME, .width = W, .height = H, .flags = bridge_ns::RT_REFLECTIONS | bridge_ns::RT_REFLECTIONS_RAW, .reflection_flags = sent.reflections, .guides = true});
               refuse_reflections = false;
               bridge.ray_tracing = false;
             }});
      return evaluated_frame.load();
    };
    const auto kept = [&] { return traced && land.pixels > 100000 && water.pixels > 100000 && land.gone == 0 && water.gone == 0; };
    const auto lost = [&] { return std::format("{} of {} land and {} of {} water pixels", land.gone, land.pixels, water.gone, water.pixels); };
    uint32_t told = run({});
    Bar(kept() && told == FRAME, false, std::format("B31 the shared paths' lengths through RewriteGuides: {} lost theirs; the upscaler is told frame {}", lost(), told));
    const uint32_t shine_flags = bounce_flags;
    told = run({.unasked = true});
    Bar(water.gone * 10 < water.pixels * 9, true, std::format("M31 the fill without the paths' condition (B31): {} lost theirs", lost()));
    told = run({.refused = true});
    Bar(kept() && told == UINT32_MAX, false, std::format("B31 the reflections refused: {} lost theirs; the upscaler is told {:X}", lost(), told));
    told = run({.reflections = 0});
    Bar(kept() && told == UINT32_MAX, false, std::format("B31 reflections that are not whole: {} lost theirs; the upscaler is told {:X}", lost(), told));
    told = run({.bounce = 0});
    Bar(traced && land.gone == land.pixels && water.gone == water.pixels && told == UINT32_MAX, false,
        std::format("B31 a bounce without the shine: {} have the guides' own; the upscaler is told {:X}", lost(), told));
    Bar(shine_flags == (bridge_ns::RT_REFLECTION_UNIFIED | bridge_ns::RT_REFLECTION_LOBE_GUIDE) && bounce_flags == bridge_ns::RT_REFLECTION_LOBE_GUIDE, false,
        std::format("B31 the bounce request keeps the guide's unit, for AMD's denoiser, and no other flag of the reflections: {:X} with the shine, {:X} without", shine_flags, bounce_flags.load()));
    bridge.rt_bounce = {};
    bridge.deferred = 0;
  }
  Bar(compute_changed == 0, false, std::format("B14 the game's compute stage after the hooks and the upscaler: {} slots changed over all frames", compute_changed));

  {
    auto off = settings;
    off.late_guides = false;
    frame({.settings = off});
    report("M4 late_guides off (B6)", judge(read_guides(), planted), true, "", true);
    Bar(read_guides() == sun_guides, false, "B8 late_guides off: the sun light draw's bytes, as before");
    Bar(!runtime.objects.water_bed.textures[0].texture, false, "B8 late_guides off: no copy of the bed kept");
  }
  {
    auto dlss = settings;
    dlss.ray_reconstruction = false;
    const auto before = read_guides();
    bridge.guides = false;
    bridge.hit_distance_fill = false;
    const uint32_t given = hit_distances;
    const uint32_t asked = evaluations;
    frame({.settings = dlss});
    Bar(read_guides() == before && hit_distances == given && evaluations == asked + 1 && !runtime.objects.water_bed.textures[0].texture, false,
        "B8 without Ray Reconstruction: no guide written, no hit distance given, no copy of the bed kept");
    size_t views_kept = 0;
    frame({.settings = dlss, .middle = [&] { views_kept = (runtime.pass_depth ? 1 : 0) + (runtime.water_refraction ? 1 : 0); }});
    Bar(views_kept == 0, false, std::format("B8 without Ray Reconstruction: {} views of the game's held after the reflection pass", views_kept));
    const size_t finite = finite_hits();
    frame({.settings = dlss});
    Bar(!ssr::internal::runtime.objects.hit_rtv || ssr::internal::runtime.hit_distance_frame != ssr::internal::runtime.frame, false,
        std::format("B8 without Ray Reconstruction the pass gives no hits (texture as it was: {})", finite == finite_hits()));
  }
  stop.store(true);
  helper.join();
  bridge.shared = nullptr;
  // B17: the device goes between the reflection pass and the present (the card idle: a texture read back).
  finite_hits();
  runtime.pass_depth = depth_copy_view;
  runtime.water_refraction = white_view;
  aa::OnDestroyDevice(&mock_device);
  Bar(!runtime.pass_depth && !runtime.water_refraction && !runtime.objects.water_bed.textures[0].texture, false, "B17 the views of the game's kept for a frame go with its device");
}
#endif  // TW_WATER_GUIDES_HELD

#endif  // TW_WATER_GUIDES_BASE

}  // namespace

int main(int argc, char** argv) {
#ifdef TW_WATER_GUIDES_HELD
  if (argc > 4 && std::string(argv[4]) == "tables") {
    repo_root = argv[1];
    SunMapTable(argv[3]);
    WaterTable(argv[3]);
    std::printf("WATER GUIDES, the tables: %s (%d)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures;
  }
#endif
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  commands.owner = &mock_device;
  commands.native = context;
  MakeShared();
  if (argc > 1 && std::string(argv[1]) == "off") {
    OffDigests();
    return 0;
  }
#ifndef TW_WATER_GUIDES_BASE
  if (argc < 4) {
    std::printf("FAIL setup: tests.exe <repo root> <base csos' folder> <the game's .cso folder>\n");
    return 1;
  }
  repo_root = argv[1];
#ifdef TW_WATER_GUIDES_HELD
  if (argc > 5 && std::string(argv[4]) == "time") {
    GuidesTests(argv[3], std::max(std::atoi(argv[5]), 1));
    return failures;
  }
  if (argc > 5 && std::string(argv[4]).starts_with("fog")) {
    GuidesTests(argv[3], 0, argv[4], argv[5]);
    std::printf("WATER GUIDES, part F (%s): %s (%d), peak private %.2f GB\n", argv[4], failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
    return failures;
  }
#endif
  if (argc < 5) {
    HitDistanceTests(argv[2]);
    HistoryPlaceTests();
  }
#ifdef TW_WATER_GUIDES_HELD
  GuidesTests(argv[3]);
#else
  std::printf("SKIPPED B6, B9-B11, B14, B15: this tree has no Settings::late_guides (the held hunks)\n");
#endif
  std::printf("WATER GUIDES: %s (%d), peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
#endif
  return failures;
}
