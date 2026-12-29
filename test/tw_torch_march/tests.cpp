/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and Fire Shadows "All" (screen_space_lights.hpp, torch_march.hlsli): the short shadow every torch without lit bits marches in
// its own light draw, on the graphics card at 3840 x 2160 (run.ps1: tests.exe <folder of the shaders>).
// The reference is Stachowiak's march (gist 9c8356bdaefbe80b1a22ae0aaee192db) as Bevy 7d2000788 calls it, in 64-bit sums on the CPU, written
// from their text and not from our HLSL, over the same stored 32-bit depth. "Dark": less light than the same draw without the march.
// The bars, fixed before the first run; each planted fault (run.ps1 builds them) must break its test:
//    1  the march not asked for: the eight shaders' whole pictures byte for byte 6483bf7c1's, nothing bound, a list and its bits bound.
//    2  bare ground at 10 / 45 / 144 / 300 / 600 m under 30 / 8 / 8 / 15 / 10 degrees, a torch .5 m high 3 m away in 12 directions, 100 and
//       67 %: at most .01 % dark. Fault A: the smoothed depth left out.
//    2b bare ground at 600 m under 60 degrees, a torch .5 m high 30 m away in 36 directions: at most .01 % dark. Fault B: the grain left out.
//    3  a man (.5 x .3 x 1.8 m), a torch 2 m high 1.5 m from him on four sides, 10 / 45 / 144 m under 30 / 20 / 20 degrees, 100 and 67 %: of
//       the pixels dark in either, within .02 of the reference 98 % at 10 and 45 m, 85 % at 144 m; dark at least 1 % (the torch before him
//       .1 % at 10 and 45 m, at 144 m not judged). Faults C: the texels' rows swapped; D: the lighter end left out (the torch behind him).
//    4  3 at 100 % with every length x .04 and .04 units a metre, its bars. Fault E: the units left out.
//    5  67 % in the corner of the 4K target, the depth 0 outside (3's own 67 %). Fault F: the draw's render share left out.
//    6  forty torches over the whole picture, more than the two screens Bend's march takes: a listed torch without bits draws as it does
//       when not listed. Faults G: the light shaders take its bits; H: the pick leaves it unmarked.
//    7  forty torches, 32 marched: those draw byte for byte as at the step 32, the other eight have the short shadow; the step 32's list
//       and bits the same (the bits do not depend on the writers' order: sss_bend.cs_5_0.hlsl). Fault I: every torch marches.
//    8  the range 20 m: a torch at 25 m draws as without the march, one at 15 m does not. Fault J: the range left out.
//    9  skin turned from the torch, its wrap light whole (at half of it such skin has no light), draws as without the march. Fault K: its
//       side left out.
//    10 a torch .15 m high 3 cm before a crate: the ground before it within 1.6 m has no dark pixel. Fault L: the march past the torch.
//    11 a frame in which nothing was marched (no torch the frame before; the sun's draw missing): every torch has its short shadow.
//       Control: the list not bound.
//    12 the game's predicate on at the light draws: the same list and bits as without it, and the predicate on again after them.
//       Faults Q: it is not put back; R: it is left on.
//    13 a man at the picture's right or left edge, his torch 1.5 m farther out of the picture, 10 m under 30 degrees, 100 and 67 %: within
//       .02 of the reference 98 % of the dark pixels in the 2.5 m beside the edge and in its last four columns, at least 1 % dark. Faults
//       M: the way not cut at the picture's edge; N: the depth read past the view (67 %, the right edge, the four columns).
//    14 3 at 10 m with the view off the target's corner, half its size: 98 %, at least 1 % dark. Fault P: the view's place left out. And 13's
//       man at that view's left edge, its first four columns: the same bars. Fault N.
//    15 ground nearer than 1.6 m, the torch behind the camera, 100 and 67 %: of the pixels whose way ends behind the camera 98 % within
//       .02, at least .3 % dark. Fault O: the way not turned round.
//       Of the pixels asked, tests 3, 4, 13 and 14 judge at least 99 %, test 15 at least 20 % (a light shader that lights less: red).
//    16 the range the add-on hands over: the list's last row its units, with a march and without one, a torch past it as without the march.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header

#include <windows.h>
#include <d3d11.h>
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
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/screen_space_lights.hpp"

#include <screen_space_lights_left_on.hpp>  // faults R and Q (run.ps1)
#include <screen_space_lights_put_back.hpp>

#include "test/no_dialogs.hpp"

// The sites' pass_timing.hpp includes utils/settings.hpp (the add-on's NAME).
extern "C" __declspec(dllexport) const char* const NAME = "Torch march test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace sss = twattila::screen_space_shadows;
namespace lights = twattila::screen_space_lights;
namespace left_on_fault = twattila::screen_space_lights_left_on;
namespace put_back_fault = twattila::screen_space_lights_put_back;

using Vector = std::array<double, 3>;
using Matrix = std::array<std::array<double, 4>, 4>;  // m[row][column], row vectors: clip = position x m
using Row = std::array<float, 4>;

static int failures = 0;
static void Judge(bool good, const std::string& what) {
  std::printf("  %s  %s\n", good ? "ok  " : "FAIL", what.c_str());
  failures += good ? 0 : 1;
}
#define REQUIRE(x) do { if (!(x)) { std::printf("STOP line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

template <typename... Values>
static std::string Text(const char* format, Values... values) {
  std::array<char, 512> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

constexpr UINT W = 3840;
constexpr UINT H = 2160;
// The game's lens (night1): 65 degrees down, its projection's two numbers.
constexpr double FIELD = 65.;
constexpr float M22 = 1.000077f;
constexpr double M32 = -1.000077;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

// ---- Vectors ----------------------------------------------------------------------------------------------------------

static Vector Add(const Vector& a, const Vector& b, double scale = 1.) { return {a[0] + (b[0] * scale), a[1] + (b[1] * scale), a[2] + (b[2] * scale)}; }
static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
static double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
static Vector Scaled(const Vector& a, double scale) { return {a[0] * scale, a[1] * scale, a[2] * scale}; }

static std::array<double, 4> Times(const std::array<double, 4>& v, const Matrix& m) {
  std::array<double, 4> result = {};
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) result[column] += v[row] * m[row][column];
  }
  return result;
}

static Matrix Product(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (int row = 0; row < 4; ++row) result[row] = Times(a[row], b);
  return result;
}

// Rows [0, count) over a few threads.
static void Rows(int count, const std::function<void(int)>& row) {
  std::atomic<int> next = 0;
  std::vector<std::jthread> threads;
  for (int thread = 0; thread < 8; ++thread) {
    threads.emplace_back([&] {
      for (int at = next++; at < count; at = next++) row(at);
    });
  }
}

// ---- D3D11 ------------------------------------------------------------------------------------------------------------

static ComPtr<ID3D11Buffer> MakeBuffer(UINT bytes, UINT bind, const void* data) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr) ? &initial : nullptr, buffer.GetAddressOf())));
  return buffer;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
};

static Texture MakeTexture(UINT width, UINT height, DXGI_FORMAT format, const void* data, UINT pitch, UINT bind = D3D11_BIND_SHADER_RESOURCE) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0};
  const D3D11_SUBRESOURCE_DATA initial = {data, pitch, 0};
  Texture made;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made.texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf())));
  return made;
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                        errors.GetAddressOf()))) {
    std::printf("compile: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  return code;
}

// ---- Scenes -----------------------------------------------------------------------------------------------------------

// On the ground: its middle to the right and away from the camera, half its width and depth, its height (metres).
struct Crate {
  double right = 0.;
  double away = 0.;
  double half_width = 0.;
  double half_depth = 0.;
  double height = 0.;
};

constexpr Crate MAN = {.half_width = .25, .half_depth = .15, .height = 1.8};

// The ground's point `distance` metres before the camera is in the picture's middle, seen under `pitch` degrees; `share` of the game's
// view drawn, the view itself `view` of the target, its corner at the texel (`left`, `top`); `unit` world units a metre.
struct Scene {
  double distance = 10.;
  double pitch = 30.;
  double share = 1.;
  double view = 1.;
  int left = 0;
  int top = 0;
  double unit = 1.;
  std::vector<Crate> crates;
};

struct Rect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
  int Width() const { return right - left; }
  size_t Pixels() const { return static_cast<size_t>(right - left) * static_cast<size_t>(bottom - top); }
};

struct Frame {
  Scene scene;
  int width = 0;   // drawn
  int height = 0;
  double focal = 0.;  // pixels
  Vector down;        // the world's axes in the camera's (x right, y down, z ahead, metres)
  Vector away;
  Vector centre;
  Matrix projection;  // world units
  Matrix view_projection;
  Matrix inverse;  // of view_projection
  std::vector<float> depth;  // width x height
  Texture target_depth;      // 4K, 0 outside
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> render_scale;
  ComPtr<ID3D11Buffer> viewport;  // g_viewport_offset_scale

  // `right` and `away` on the ground from the middle, `up` above it (metres, the camera's axes).
  Vector Place(double right, double away_by, double up) const { return Add(Add(Add(centre, {1., 0., 0.}, right), away, away_by), down, -up); }
  // The way a pixel's middle is seen, its z 1.
  Vector Way(int x, int y) const { return {(x + .5 - (width / 2.)) / focal, (y + .5 - (height / 2.)) / focal, 1.}; }
  // The pixel square `metres` about the middle, or `pixels` where given.
  Rect Middle(double metres, int pixels = 0) const {
    const int half = (pixels != 0) ? pixels : static_cast<int>(metres * focal / scene.distance);
    const int across = std::min(half, (width / 2) - 1);
    const int down_by = std::min(half, (height / 2) - 1);
    return {(width / 2) - across, (height / 2) - down_by, (width / 2) + across, (height / 2) + down_by};
  }
};

// The camera's axes turned and moved in the world (the torches 500 m and more from its origin, as in a battle).
static const Matrix TURN = [] {
  const std::array<Vector, 3> given = {{{.8, .2, -.56}, {-.1, .97, .2}, {.59, -.1, .8}}};
  std::array<Vector, 3> axes = {};
  for (int axis = 0; axis < 3; ++axis) {
    axes[axis] = given[axis];
    for (int before = 0; before < axis; ++before) axes[axis] = Add(axes[axis], axes[before], -Dot(axes[axis], axes[before]));
    axes[axis] = Scaled(axes[axis], 1. / Length(axes[axis]));
  }
  Matrix turn = {};
  for (int axis = 0; axis < 3; ++axis) {
    for (int row = 0; row < 3; ++row) turn[row][axis] = axes[axis][row];
  }
  turn[3][3] = 1.;
  return turn;
}();
constexpr Vector MOVE = {512.3, 41.7, -377.9};

static Vector World(const Scene& scene, const Vector& place) {
  const auto turned = Times({place[0], place[1], place[2], 0.}, TURN);
  return Scaled({turned[0] + MOVE[0], turned[1] + MOVE[1], turned[2] + MOVE[2]}, scene.unit);
}

// How far along `way` the ground or a crate is first met (the way's z 1: the view depth).
static double Seen(const Frame& frame, const Vector& way) {
  const double fall = Dot(way, frame.down);
  double nearest = (fall > 1e-9) ? (Dot(frame.centre, frame.down) / fall) : 1e5;
  const std::array<Vector, 3> axes = {{{1., 0., 0.}, frame.away, Scaled(frame.down, -1.)}};
  for (const Crate& crate : frame.scene.crates) {
    const Vector low = {crate.right - crate.half_width, crate.away - crate.half_depth, 0.};
    const Vector high = {crate.right + crate.half_width, crate.away + crate.half_depth, crate.height};
    double enter = 1e-6;
    double leave = std::numeric_limits<double>::infinity();
    for (int axis = 0; axis < 3; ++axis) {
      const double from = -Dot(frame.centre, axes[axis]);
      const double along = Dot(way, axes[axis]);
      const double first = (low[axis] - from) / along;
      const double second = (high[axis] - from) / along;
      enter = std::max(enter, std::min(first, second));
      leave = std::min(leave, std::max(first, second));
    }
    if (enter <= leave) nearest = std::min(nearest, enter);
  }
  return nearest;
}

static void Put(std::vector<float>* registers, UINT base, const Matrix& m) {
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) (*registers)[((base + column) * 4) + row] = static_cast<float>(m[row][column]);
  }
}

static Frame MakeFrame(const Scene& scene) {
  Frame frame = {.scene = scene,
                 .width = static_cast<int>(std::lround(W * scene.view * scene.share)),
                 .height = static_cast<int>(std::lround(H * scene.view * scene.share))};
  const double pitch = scene.pitch * 3.14159265358979323846 / 180.;
  frame.focal = frame.height / 2. / std::tan(FIELD / 2. * 3.14159265358979323846 / 180.);
  frame.down = {0., std::cos(pitch), std::sin(pitch)};
  frame.away = {0., -std::sin(pitch), std::cos(pitch)};
  frame.centre = {0., 0., scene.distance};
  const double across = frame.focal / (frame.width / 2.);
  const double upright = frame.focal / (frame.height / 2.);
  const double near_term = M32 * scene.unit;
  frame.projection = {{{across, 0., 0., 0.}, {0., -upright, 0., 0.}, {0., 0., M22, 1.}, {0., 0., near_term, 0.}}};
  const Vector eye = Scaled(MOVE, scene.unit);
  Matrix view = {};
  Matrix inverse_view = TURN;
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) view[row][column] = TURN[column][row];
    inverse_view[3][row] = eye[row];
  }
  view[3] = Times({-eye[0], -eye[1], -eye[2], 0.}, view);
  view[3][3] = 1.;
  const Matrix inverse_projection = {{{1. / across, 0., 0., 0.}, {0., -1. / upright, 0., 0.}, {0., 0., 0., 1. / near_term}, {0., 0., 1., -M22 / near_term}}};
  frame.view_projection = Product(view, frame.projection);
  frame.inverse = Product(inverse_projection, inverse_view);

  frame.depth.resize(static_cast<size_t>(frame.width) * frame.height);
  std::vector<float> target(static_cast<size_t>(W) * H, 0.f);
  Rows(frame.height, [&](int y) {
    for (int x = 0; x < frame.width; ++x) {
      const auto stored = static_cast<float>(M22 + (M32 / Seen(frame, frame.Way(x, y))));
      frame.depth[(static_cast<size_t>(y) * frame.width) + x] = stored;
      target[(static_cast<size_t>(scene.top + y) * W) + scene.left + x] = stored;
    }
  });
  frame.target_depth = MakeTexture(W, H, DXGI_FORMAT_R32_FLOAT, target.data(), W * 4);

  // camera_VS_PS, c0 to c35.
  std::vector<float> camera(36 * 4, 0.f);
  for (int axis = 0; axis < 3; ++axis) camera[axis] = static_cast<float>(eye[axis]);
  Put(&camera, 1, view);
  Put(&camera, 5, frame.projection);
  Put(&camera, 9, frame.view_projection);
  Put(&camera, 13, inverse_view);
  Put(&camera, 17, inverse_projection);
  Put(&camera, 21, frame.inverse);
  for (const UINT base : {27u, 30u}) {
    const Row size = {static_cast<float>(W), static_cast<float>(H), 1.f / W, 1.f / H};
    std::ranges::copy(size, camera.begin() + (base * 4));
  }
  camera[29 * 4] = static_cast<float>(frame.width);
  camera[(29 * 4) + 1] = static_cast<float>(frame.height);
  frame.camera = MakeBuffer(static_cast<UINT>(camera.size() * 4), D3D11_BIND_CONSTANT_BUFFER, camera.data());
  const auto view_share = static_cast<float>(scene.view);
  const float share_across = static_cast<float>(frame.width) / (W * view_share);
  const float share_down = static_cast<float>(frame.height) / (H * view_share);
  const Row share = (scene.share == 1.) ? Row{} : Row{share_across, share_down, share_across, share_down};
  frame.render_scale = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, share.data());
  const Row viewport = {static_cast<float>(scene.left) / W, static_cast<float>(scene.top) / H, view_share, view_share};
  frame.viewport = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, viewport.data());
  return frame;
}

// ---- The reference ----------------------------------------------------------------------------------------------------

// The light left at a pixel (0 none, 1 all) by the published march, `torch` in world units; whether its way ends behind the camera.
static double Reference(const Frame& frame, int x, int y, const Vector& torch, bool* behind_camera) {
  constexpr double LONGEST = 1.6;
  constexpr double THICK = .1;
  constexpr int MOST_STEPS = 16;
  const double unit = frame.scene.unit;
  const double m22 = M22;
  const double m32 = static_cast<float>(M32 * unit);
  const std::array<double, 2> size = {static_cast<double>(frame.width), static_cast<double>(frame.height)};
  const auto stored = [&](int column, int line) {
    return static_cast<double>(frame.depth[(static_cast<size_t>(std::clamp(line, 0, frame.height - 1)) * frame.width) + std::clamp(column, 0, frame.width - 1)]);
  };
  // To clip space: the pixel, and the end of the way toward the light.
  const Vector from = {((x + .5) / size[0] * 2.) - 1., 1. - ((y + .5) / size[1] * 2.), stored(x, y)};
  const auto place = Times({from[0], from[1], from[2], 1.}, frame.inverse);
  const Vector toward = Add(torch, {place[0] / place[3], place[1] / place[3], place[2] / place[3]}, -1.);
  const double far_light = Length(toward);
  const Vector way = Scaled(toward, std::min(LONGEST * unit, far_light) / far_light);
  const auto moved = Times({way[0], way[1], way[2], 0.}, frame.view_projection);
  const double w = m32 / (from[2] - m22);
  std::array<double, 4> end = {};
  for (int axis = 0; axis < 4; ++axis) end[axis] = ((axis < 3 ? from[axis] : 1.) * w) + moved[axis];
  const double side = (end[3] >= 0.) ? 1. : -1.;
  *behind_camera = side < 0.;
  Vector ray = {};
  double kept = 1.;
  for (int axis = 0; axis < 3; ++axis) {
    ray[axis] = ((end[axis] / (side * std::max(std::abs(end[3]), 1e-10))) - from[axis]) * side;
    // Cut at the picture's edges and the depth's ends.
    const double limit = (ray[axis] >= 0.) ? 1. : ((axis == 2) ? 0. : -1.);
    if (ray[axis] != 0.) kept = std::min(kept, (limit - from[axis]) / ray[axis]);
  }
  ray = Scaled(ray, kept);
  const double steps = std::max(2., std::min<double>(MOST_STEPS, std::floor(std::hypot(ray[0] * .5 * size[0], ray[1] * .5 * size[1]))));
  // The target's pixel, not the view's.
  const double inner = ((frame.scene.left + x + .5) * static_cast<double>(.06711056f)) + ((frame.scene.top + y + .5) * static_cast<double>(.00583715f));
  const double turned = static_cast<double>(52.9829189f) * (inner - std::floor(inner));
  const double offset = turned - std::floor(turned);
  const double thick = THICK * unit;
  for (int step = 0; step < steps; ++step) {
    const Vector at = Add(from, ray, (step + offset) / steps);
    const double column = std::clamp(((at[0] * .5) + .5) * size[0], .5, size[0] - .5) - .5;
    const double line = std::clamp((.5 - (at[1] * .5)) * size[1], .5, size[1] - .5) - .5;
    const int left = static_cast<int>(std::floor(column));
    const int top = static_cast<int>(std::floor(line));
    const double across = column - left;
    const double down = line - top;
    const double upper = stored(left, top) + ((stored(left + 1, top) - stored(left, top)) * across);
    const double lower = stored(left, top + 1) + ((stored(left + 1, top + 1) - stored(left, top + 1)) * across);
    const double smooth = m32 / ((upper + ((lower - upper) * down)) - m22);
    const double texel = m32 / (stored(left + (across >= .5 ? 1 : 0), top + (down >= .5 ? 1 : 0)) - m22);
    const double ray_at = m32 / (at[2] - m22);
    const double farther = std::max(smooth, texel);
    const double behind = ray_at - std::min(smooth, texel);
    // Two steps of the stored depth at that distance.
    const double grain = farther * farther * std::ldexp(1., -23) / std::abs(m32);
    if ((farther * (1. + 2e-6)) + grain < ray_at && behind < thick) return std::clamp((behind / thick * 2.) - 1., 0., 1.);
  }
  return 1.;
}

// ---- The light draws --------------------------------------------------------------------------------------------------

// A light draw's instance as the pick reads it: POSITION1 the colour, POSITION2 the place and the reach.
struct Torch {
  Row colour = {4.f, 2.f, .5f, 0.f};
  Row light = {};
};

// What the light shaders read beside the game's: b9 as floats, and t42.
struct Bound {
  std::vector<Row> list;  // empty: nothing bound at b9
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11ShaderResourceView> mask;
  uint32_t Count() const { return std::bit_cast<uint32_t>(list[lights::internal::LIST_LIGHTS][0]); }
  bool Unmarched(uint32_t index) const { return list[lights::internal::LIST_LIGHTS + 1 + index][3] != 0.f; }
};

static Bound Bind(std::vector<Row> list, ComPtr<ID3D11ShaderResourceView> mask = nullptr) {
  Bound bound = {.list = std::move(list), .mask = std::move(mask)};
  bound.constants = MakeBuffer(static_cast<UINT>(bound.list.size() * 16), D3D11_BIND_CONSTANT_BUFFER, bound.list.data());
  return bound;
}

// No light listed, its last row asking every torch for its march (`unit` 0: for none) within `range`.
static Bound Every(double unit, double range = 0.) {
  std::vector<Row> list(lights::internal::LIGHT_LIST);
  list.back() = {0.f, 0.f, static_cast<float>(range), static_cast<float>(unit)};
  return Bind(std::move(list));
}

struct Bench {
  std::map<std::string, ComPtr<ID3D11PixelShader>> shaders;
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11ComputeShader> turn;
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11RasterizerState> scissor;
  ComPtr<ID3D11Buffer> draw;
  ComPtr<ID3D11Buffer> turning;
  ComPtr<ID3D11Buffer> lighting;
  Texture normals;
  ComPtr<ID3D11UnorderedAccessView> normals_uav;
  std::array<Texture, 3> noise;
  Texture grey;
  Texture white;
  Texture target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11Texture2D> staging;
};
static Bench bench;

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if (bytes.empty()) std::printf("missing %s\n", path.c_str());
  REQUIRE(!bytes.empty());
  return bytes;
}

static void MakeBench(const std::string& folder) {
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  std::ifstream names(folder + "\\pixel_shaders.txt");
  for (std::string name; std::getline(names, name);) {
    while (!name.empty() && name.back() == '\r') name.pop_back();
    if (name.empty()) continue;
    const auto code = ReadFile(folder + "\\" + name + ".cso");
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, bench.shaders[name].GetAddressOf())));
  }
  REQUIRE(bench.shaders.size() >= 16);
  const auto vertex = Compile(
      "cbuffer draw : register(b0) { float4 colour; float4 light; };\n"
      "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 t : TEXCOORD0, out float4 c : POSITION1,\n"
      "          out float4 l : POSITION2) {\n"
      "  const float2 uv = float2((id << 1) & 2, id & 2);\n"
      "  position = float4((uv * float2(2, -2)) + float2(-1, 1), 0, 1);\n"
      "  t = 0; c = colour; l = light;\n"
      "}\n",
      "vs_5_0");
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, bench.vertex.GetAddressOf())));
  // The G-buffer's normal at every pixel: `facing` its cosine to the light.
  const auto turn = Compile(
      "cbuffer turn : register(b0) { float4x4 inverse_view_projection; float3 light; float facing; float2 size; uint2 corner; };\n"
      "Texture2D<float> depth : register(t0);\n"
      "RWTexture2D<float4> normals : register(u0);\n"
      "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {\n"
      "  const uint2 texel = corner + id.xy;\n"
      "  const float4 place = mul(float4(((id.xy + 0.5f) / size * float2(2, -2)) + float2(-1, 1), depth[texel], 1), inverse_view_projection);\n"
      "  const float3 way = normalize(light - (place.xyz / place.w));\n"
      "  const float3 beside = normalize(cross(way, abs(way.y) < 0.9f ? float3(0, 1, 0) : float3(1, 0, 0)));\n"
      "  normals[texel] = float4((((way * facing) + (beside * sqrt(1 - (facing * facing)))) * 0.5f) + 0.5f, 0.5f);\n"
      "}\n",
      "cs_5_0");
  REQUIRE(SUCCEEDED(device->CreateComputeShader(turn->GetBufferPointer(), turn->GetBufferSize(), nullptr, bench.turn.GetAddressOf())));
  const D3D11_SAMPLER_DESC point = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                    .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&point, bench.point.GetAddressOf())));
  const D3D11_RASTERIZER_DESC scissor = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE, .ScissorEnable = TRUE};
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&scissor, bench.scissor.GetAddressOf())));
  bench.draw = MakeBuffer(32, D3D11_BIND_CONSTANT_BUFFER, nullptr);
  bench.turning = MakeBuffer(96, D3D11_BIND_CONSTANT_BUFFER, nullptr);
  // lighting_VS_PS: the sun from above (its first float 1), g_hdr_on.
  std::array<float, 48> lighting = {};
  lighting[2] = 1.f;
  lighting[11 * 4] = 1.f;
  bench.lighting = MakeBuffer(sizeof(lighting), D3D11_BIND_CONSTANT_BUFFER, lighting.data());
  bench.normals = MakeTexture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(bench.normals.texture.Get(), nullptr, bench.normals_uav.GetAddressOf())));
  std::vector<uint32_t> texels(static_cast<size_t>(W) * H);
  uint32_t state = 18;
  for (Texture& channel : bench.noise) {
    for (uint32_t& texel : texels) {
      state = (state * 1664525u) + 1013904223u;
      texel = state ^ (state >> 15);
    }
    channel = MakeTexture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, texels.data(), W * 4);
  }
  constexpr Row GREY = {.5f, .5f, .5f, .5f};
  constexpr Row WHITE = {1.f, 1.f, 1.f, 1.f};
  bench.grey = MakeTexture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, GREY.data(), 16);
  bench.white = MakeTexture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, WHITE.data(), 16);
  bench.target = MakeTexture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(bench.target.texture.Get(), nullptr, bench.target_view.GetAddressOf())));
  const D3D11_TEXTURE2D_DESC staging = {W, H, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging, nullptr, bench.staging.GetAddressOf())));
}

// `facing`: the surface's cosine to the torch at every pixel; NOISE: the G-buffer noise instead. `channel_3`: skin's y is the share of
// its wrap light, all the light it has turned from the torch.
constexpr float NOISE = 2.f;

static std::vector<Row> Draw(const std::string& shader, const Frame& frame, const Torch& torch, const Bound* bound, const Rect& rect, float facing = 1.f,
                             const Texture& channel_3 = bench.grey) {
  REQUIRE(bench.shaders.contains(shader));
  context->ClearState();
  if (facing != NOISE) {
    std::vector<float> turning(24, 0.f);
    Put(&turning, 0, frame.inverse);
    std::copy_n(torch.light.begin(), 3, turning.begin() + 16);
    turning[19] = facing;
    turning[20] = static_cast<float>(frame.width);
    turning[21] = static_cast<float>(frame.height);
    turning[22] = std::bit_cast<float>(frame.scene.left);
    turning[23] = std::bit_cast<float>(frame.scene.top);
    context->UpdateSubresource(bench.turning.Get(), 0, nullptr, turning.data(), 0, 0);
    context->CSSetShader(bench.turn.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, bench.turning.GetAddressOf());
    context->CSSetShaderResources(0, 1, frame.target_depth.srv.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, bench.normals_uav.GetAddressOf(), nullptr);
    context->Dispatch((frame.width + 7) / 8, (frame.height + 7) / 8, 1);
    context->ClearState();
  }
  const D3D11_VIEWPORT viewport = {static_cast<float>(frame.scene.left), static_cast<float>(frame.scene.top), static_cast<float>(frame.width), static_cast<float>(frame.height), 0.f, 1.f};
  // `rect` in the target.
  const D3D11_RECT cut = {frame.scene.left + rect.left, frame.scene.top + rect.top, frame.scene.left + rect.right, frame.scene.top + rect.bottom};
  constexpr Row BLACK = {};
  context->UpdateSubresource(bench.draw.Get(), 0, nullptr, &torch, 0, 0);
  context->ClearRenderTargetView(bench.target_view.Get(), BLACK.data());
  context->OMSetRenderTargets(1, bench.target_view.GetAddressOf(), nullptr);
  context->RSSetViewports(1, &viewport);
  context->RSSetScissorRects(1, &cut);
  context->RSSetState(bench.scissor.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(bench.vertex.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, bench.draw.GetAddressOf());
  context->PSSetShader(bench.shaders[shader].Get(), nullptr, 0);
  const bool noise = facing == NOISE;
  const std::array<ID3D11ShaderResourceView*, 5> views = {(noise ? bench.noise[0] : bench.normals).srv.Get(), (noise ? bench.noise[1] : bench.grey).srv.Get(),
                                                          (noise ? bench.noise[2] : channel_3).srv.Get(), frame.target_depth.srv.Get(), bench.white.srv.Get()};
  const std::array<ID3D11SamplerState*, 5> samplers = {bench.point.Get(), bench.point.Get(), bench.point.Get(), bench.point.Get(), bench.point.Get()};
  const std::array<ID3D11Buffer*, 3> constants = {frame.camera.Get(), bench.lighting.Get(), frame.viewport.Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetConstantBuffers(12, 1, frame.render_scale.GetAddressOf());
  if (bound != nullptr) {
    context->PSSetConstantBuffers(lights::internal::LIGHT_CONSTANTS_SLOT, 1, bound->constants.GetAddressOf());
    context->PSSetShaderResources(lights::internal::LIGHT_MASK_SLOT, 1, bound->mask.GetAddressOf());
  }
  context->Draw(3, 0);
  context->ClearState();
  const D3D11_BOX box = {static_cast<UINT>(cut.left), static_cast<UINT>(cut.top), 0, static_cast<UINT>(cut.right), static_cast<UINT>(cut.bottom), 1};
  context->CopySubresourceRegion(bench.staging.Get(), 0, 0, 0, 0, bench.target.texture.Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(bench.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Row> picture(rect.Pixels());
  for (int y = 0; y < rect.bottom - rect.top; ++y) {
    std::memcpy(picture.data() + (static_cast<size_t>(y) * rect.Width()), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch),
                static_cast<size_t>(rect.Width()) * sizeof(Row));
  }
  context->Unmap(bench.staging.Get(), 0);
  return picture;
}

static size_t Apart(const std::vector<Row>& a, const std::vector<Row>& b) {
  size_t apart = 0;
  for (size_t pixel = 0; pixel < a.size(); ++pixel) apart += (std::memcmp(&a[pixel], &b[pixel], sizeof(Row)) != 0) ? 1 : 0;
  return apart;
}

static size_t Lit(const std::vector<Row>& picture) {
  return std::ranges::count_if(picture, [](const Row& pixel) { return std::isfinite(pixel[0]) && pixel[0] > 0.f; });
}

// The share of the torch's light the march leaves at each pixel; below 0 where the torch gives none.
static std::vector<float> Left(const std::vector<Row>& with, const std::vector<Row>& without) {
  std::vector<float> left(with.size(), -1.f);
  for (size_t pixel = 0; pixel < left.size(); ++pixel) {
    if (without[pixel][0] > 0.f) left[pixel] = with[pixel][0] / without[pixel][0];
  }
  return left;
}

static std::vector<float> Left(const std::string& shader, const Frame& frame, const Torch& torch, const Rect& rect) {
  const Bound every = Every(frame.scene.unit);
  const Bound none = Every(0.);
  return Left(Draw(shader, frame, torch, &every, rect), Draw(shader, frame, torch, &none, rect));
}

static size_t Dark(const std::vector<float>& left) {
  return std::ranges::count_if(left, [](float share) { return share >= 0.f && share < 1.f; });
}

static Torch MakeTorch(const Frame& frame, const Vector& place, double reach = 60.) {
  const Vector world = World(frame.scene, place);
  return {.light = {static_cast<float>(world[0]), static_cast<float>(world[1]), static_cast<float>(world[2]), static_cast<float>(reach * frame.scene.unit)}};
}

static Torch Around(const Frame& frame, double degrees, double metres, double up, double reach = 60.) {
  const double angle = degrees * 3.14159265358979323846 / 180.;
  return MakeTorch(frame, frame.Place(metres * std::cos(angle), metres * std::sin(angle), up), reach);
}

// ---- 1 ----------------------------------------------------------------------------------------------------------------

static const std::array<std::string, 8> SHADERS = {"0", "1", "2", "3", "4", "5", "6", "7"};

static void TestOff() {
  std::printf("1. The march not asked for: byte for byte 6483bf7c1's pictures\n");
  for (const double share : {1., 2. / 3.}) {
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .share = share, .crates = {MAN}});
    const Rect whole = {0, 0, frame.width, frame.height};
    const Torch torch = Around(frame, 0., 1.5, 2.);
    std::vector<Row> list(lights::internal::LIGHT_LIST);
    list[0] = torch.light;
    list[lights::internal::LIST_LIGHTS][0] = std::bit_cast<float>(1u);
    list[lights::internal::LIST_LIGHTS + 1] = {4.f, 2.f, .5f, 1.f};  // marked as past the march's work
    std::vector<uint32_t> bits(static_cast<size_t>(W) * H);
    for (size_t pixel = 0; pixel < bits.size(); ++pixel) bits[pixel] = static_cast<uint32_t>((pixel * 2654435761u) >> 7);
    const Bound listed = Bind(std::move(list), MakeTexture(W, H, DXGI_FORMAT_R32_UINT, bits.data(), W * 4).srv);
    const Bound empty = Every(0., 20.);
    size_t apart = 0;
    size_t lit = std::numeric_limits<size_t>::max();
    size_t shaded = 0;
    for (const std::string& shader : SHADERS) {
      const auto open = Draw("base_" + shader, frame, torch, nullptr, whole, NOISE);
      const auto before = Draw("base_" + shader, frame, torch, &listed, whole, NOISE);
      apart += Apart(open, Draw("own_" + shader, frame, torch, nullptr, whole, NOISE));
      apart += Apart(open, Draw("own_" + shader, frame, torch, &empty, whole, NOISE));
      apart += Apart(before, Draw("own_" + shader, frame, torch, &listed, whole, NOISE));
      lit = std::min(lit, Lit(open));
      shaded += Apart(open, before);
    }
    Judge(apart == 0 && lit > 100000 && shaded > 100000,
          Text("%3.0f %%: %zu pixels apart in 24 pictures of 8 shaders (at least %zu lit in each, the bits change %zu)", share * 100., apart, lit, shaded));
  }
}

// ---- 2, 2b ------------------------------------------------------------------------------------------------------------

struct Ground {
  double distance;
  double pitch;
  double metres;  // the torch's from the middle
  double reach;
  int directions;
  int pixels;  // half the square judged
};

// The share of dark pixels on bare ground, all directions together (percent).
static double DarkGround(const std::string& shader, const Ground& ground, double share) {
  const Frame frame = MakeFrame({.distance = ground.distance, .pitch = ground.pitch, .share = share});
  const Rect rect = frame.Middle(0., ground.pixels);
  size_t dark = 0;
  size_t lit = 0;
  for (int direction = 0; direction < ground.directions; ++direction) {
    const auto left = Left(shader, frame, Around(frame, 360. * direction / ground.directions, ground.metres, .5, ground.reach), rect);
    dark += Dark(left);
    lit += std::ranges::count_if(left, [](float value) { return value >= 0.f; });
  }
  REQUIRE(lit == rect.Pixels() * ground.directions);
  return 100. * static_cast<double>(dark) / static_cast<double>(lit);
}

static void TestGround() {
  constexpr double MOST = .01;
  std::printf("2. Bare ground: no pixel dark\n");
  constexpr std::array<Ground, 5> GROUNDS = {{{10., 30., 3., 200., 12, 40}, {45., 8., 3., 200., 12, 40}, {144., 8., 3., 200., 12, 40}, {300., 15., 3., 200., 12, 40}, {600., 10., 3., 200., 12, 40}}};
  double worst_fault = 0.;
  for (const Ground& ground : GROUNDS) {
    const double full = DarkGround("own_0", ground, 1.);
    const double less = DarkGround("own_0", ground, 2. / 3.);
    const double fault = DarkGround("A_0", ground, 1.);
    worst_fault = std::max(worst_fault, fault);
    Judge(full <= MOST && less <= MOST, Text("%3.0f m, %2.0f degrees: %.4f %% dark, at 67 %% %.4f %% (fault A %.2f %%)", ground.distance, ground.pitch, full, less, fault));
  }
  Judge(worst_fault > MOST, Text("fault A (the smoothed depth left out) breaks it: %.2f %%", worst_fault));
  constexpr Ground FAR_GROUND = {600., 60., 30., 60., 36, 20};
  for (const double share : {1., 2. / 3.}) {
    const double dark = DarkGround("own_0", FAR_GROUND, share);
    const double fault = DarkGround("B_0", FAR_GROUND, share);
    Judge(dark <= MOST, Text("2b, 600 m, 60 degrees, %3.0f %%: %.4f %% dark", share * 100., dark));
    Judge(fault > MOST, Text("fault B (the grain left out) breaks it: %.2f %%", fault));
  }
}

// ---- 3, 4, 5 ----------------------------------------------------------------------------------------------------------

struct Match {
  double within = 0.;  // of the pixels dark in either, percent within .02
  double dark = 0.;    // the reference's, percent of the judged
  double judged = 0.;  // percent of the rectangle
};

// `turned`: only the pixels whose way ends behind the camera.
static Match Compare(const std::string& shader, const Frame& frame, const Torch& torch, const Rect& rect, bool turned = false) {
  const auto left = Left(shader, frame, torch, rect);
  std::vector<double> right(left.size(), -1.);
  Rows(rect.bottom - rect.top, [&](int y) {
    for (int x = 0; x < rect.Width(); ++x) {
      const size_t pixel = (static_cast<size_t>(y) * rect.Width()) + x;
      if (left[pixel] < 0.f) continue;
      bool behind_camera = false;
      const double reached = Reference(frame, rect.left + x, rect.top + y, {torch.light[0], torch.light[1], torch.light[2]}, &behind_camera);
      if (behind_camera || !turned) {
        right[pixel] = reached;
      }
    }
  });
  size_t judged = 0;
  size_t dark = 0;
  size_t either = 0;
  size_t within = 0;
  for (size_t pixel = 0; pixel < left.size(); ++pixel) {
    if (right[pixel] < 0.) continue;
    ++judged;
    dark += (right[pixel] < 1.) ? 1 : 0;
    if (right[pixel] >= 1. && left[pixel] >= 1.f) continue;
    ++either;
    within += (std::abs(right[pixel] - left[pixel]) <= .02) ? 1 : 0;
  }
  REQUIRE(judged > 0);
  return {.within = (either == 0) ? 100. : (100. * static_cast<double>(within) / static_cast<double>(either)),
          .dark = 100. * static_cast<double>(dark) / static_cast<double>(judged),
          .judged = 100. * static_cast<double>(judged) / static_cast<double>(rect.Pixels())};
}

constexpr double WHOLE = 99.;  // the least share judged where no pixel is left out, percent

static void TestMan() {
  std::printf("3. The man's shadow against the published march in 64 bits (5: 67 %% in the target's corner)\n");
  struct Cell {
    double distance;
    double pitch;
    double least;  // within .02, percent
  };
  constexpr std::array<Cell, 3> CELLS = {{{10., 30., 98.}, {45., 20., 98.}, {144., 20., 85.}}};
  for (const Cell& cell : CELLS) {
    for (const double share : {1., 2. / 3.}) {
      const Frame frame = MakeFrame({.distance = cell.distance, .pitch = cell.pitch, .share = share, .crates = {MAN}});
      const Rect rect = frame.Middle(3.);
      for (const int side : {0, 90, 180, 270}) {
        const Torch torch = Around(frame, side, 1.5, 2.);
        const Match match = Compare("own_0", frame, torch, rect);
        const bool before = side == 270;
        if (before && cell.distance > 100.) {
          std::printf("  told  %3.0f m, %3.0f %%, the torch before him: %.2f %% dark, %.1f %% within .02\n", cell.distance, share * 100., match.dark, match.within);
          continue;
        }
        Judge(match.within >= cell.least && match.dark >= (before ? .1 : 1.) && match.judged >= WHOLE,
              Text("%3.0f m, %3.0f %%, the torch at %3d degrees: %.2f %% dark, %.2f %% within .02, %.1f %% judged", cell.distance, share * 100., side, match.dark, match.within, match.judged));
        if (side == 90 && share == 1.) {
          const Match fault = Compare("D_0", frame, torch, rect);
          Judge(fault.within < cell.least, Text("fault D (the lighter end left out) breaks it: %.1f %% within", fault.within));
        }
        if (side == 0 && share == 1.) {
          const Match fault = Compare("C_0", frame, torch, rect);
          Judge(fault.within < cell.least, Text("fault C (the texels' rows swapped) breaks it: %.1f %% within", fault.within));
        }
        if (side == 0 && share != 1.) {
          const Match fault = Compare("F_0", frame, torch, rect);
          Judge(fault.within < cell.least, Text("5, fault F (the draw's render share left out) breaks it: %.1f %% within", fault.within));
        }
      }
    }
  }
  // The other seven shaders march as the first.
  {
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .crates = {MAN}});
    const Rect rect = frame.Middle(3.);
    const Torch torch = Around(frame, 0., 1.5, 2.);
    const auto first = Left("own_0", frame, torch, rect);
    size_t apart = 0;
    size_t judged = 0;
    for (const std::string& shader : SHADERS) {
      const auto other = Left("own_" + shader, frame, torch, rect);
      for (size_t pixel = 0; pixel < first.size(); ++pixel) {
        if (first[pixel] < 0.f || other[pixel] < 0.f) continue;
        ++judged;
        apart += (std::abs(first[pixel] - other[pixel]) > 1e-4f) ? 1 : 0;
      }
    }
    Judge(apart == 0 && judged >= rect.Pixels() * 7, Text("the eight shaders' shadows the same: %zu of %zu pixels apart", apart, judged));
  }
  std::printf("4. The same at .04 units a metre\n");
  for (const Cell& cell : CELLS) {
    const Frame frame = MakeFrame({.distance = cell.distance, .pitch = cell.pitch, .unit = .04, .crates = {MAN}});
    const Rect rect = frame.Middle(3.);
    for (const int side : {0, 90, 180, 270}) {
      const Torch torch = Around(frame, side, 1.5, 2.);
      const Match match = Compare("own_0", frame, torch, rect);
      const bool before = side == 270;
      if (before && cell.distance > 100.) {
        std::printf("  told  %3.0f m, the torch before him: %.2f %% dark, %.1f %% within .02\n", cell.distance, match.dark, match.within);
        continue;
      }
      Judge(match.within >= cell.least && match.dark >= (before ? .1 : 1.) && match.judged >= WHOLE,
            Text("%3.0f m, the torch at %3d degrees: %.2f %% dark, %.2f %% within .02, %.1f %% judged", cell.distance, side, match.dark, match.within, match.judged));
      if (side == 0) {
        const Match fault = Compare("E_0", frame, torch, rect);
        Judge(fault.within < cell.least, Text("fault E (the units left out) breaks it: %.1f %% within", fault.within));
      }
    }
  }
}

// ---- 13, 14, 15 -------------------------------------------------------------------------------------------------------

static void TestEdges() {
  constexpr double LEAST = 98.;  // within .02, percent
  std::printf("13. A man at the picture's edge, his torch past it\n");
  for (const double share : {1., 2. / 3.}) {
    for (const int side : {1, -1}) {
      const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .share = share, .crates = {{.right = 11.2 * side, .half_width = .25, .half_depth = .15, .height = 1.8}}});
      const Torch torch = MakeTorch(frame, frame.Place(12.7 * side, 0., 2.));
      const Rect middle = frame.Middle(3.);
      const auto beside = [&](int columns) {
        return (side > 0) ? Rect{frame.width - columns, middle.top, frame.width, middle.bottom} : Rect{0, middle.top, columns, middle.bottom};
      };
      const char* const where = (side > 0) ? "right" : "left";
      const Rect strip = beside(static_cast<int>(2.5 * frame.focal / frame.scene.distance));
      const Match match = Compare("own_0", frame, torch, strip);
      Judge(match.within >= LEAST && match.dark >= 1. && match.judged >= WHOLE,
            Text("%3.0f %%, the %s edge: %.2f %% dark, %.2f %% within .02, %.1f %% judged", share * 100., where, match.dark, match.within, match.judged));
      const Match uncut = Compare("M_0", frame, torch, strip);
      Judge(uncut.within < LEAST, Text("fault M (the way not cut at the edge) breaks it: %.1f %% within", uncut.within));
      const Rect last = beside(4);
      const Match columns = Compare("own_0", frame, torch, last);
      Judge(columns.within >= LEAST && columns.dark >= 1. && columns.judged >= WHOLE,
            Text("its last four columns: %.2f %% dark, %.2f %% within .02, %.1f %% judged", columns.dark, columns.within, columns.judged));
      if (side > 0 && share != 1.) {
        const Match unheld = Compare("N_0", frame, torch, last);
        Judge(unheld.within < LEAST, Text("fault N (the depth read past the view) breaks it: %.1f %% within", unheld.within));
      }
    }
  }
  std::printf("14. The view off the target's corner\n");
  {
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .share = 2. / 3., .view = .75, .left = 640, .top = 360, .crates = {MAN}});
    const Rect rect = frame.Middle(3.);
    const Torch torch = Around(frame, 0., 1.5, 2.);
    const Match match = Compare("own_0", frame, torch, rect);
    Judge(match.within >= LEAST && match.dark >= 1. && match.judged >= WHOLE,
          Text("%d x %d at (%d, %d): %.2f %% dark, %.2f %% within .02, %.1f %% judged", frame.width, frame.height, frame.scene.left, frame.scene.top, match.dark, match.within, match.judged));
    const Match fault = Compare("P_0", frame, torch, rect);
    Judge(fault.within < LEAST, Text("fault P (the view's place left out) breaks it: %.1f %% within", fault.within));
  }
  {
    // Here the view's left edge is not the target's, where the sampler holds by itself.
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .share = 2. / 3., .view = .75, .left = 640, .top = 360, .crates = {{.right = -11.2, .half_width = .25, .half_depth = .15, .height = 1.8}}});
    const Torch torch = MakeTorch(frame, frame.Place(-12.7, 0., 2.));
    const Rect middle = frame.Middle(3.);
    const Rect first = {0, middle.top, 4, middle.bottom};
    const Match match = Compare("own_0", frame, torch, first);
    Judge(match.within >= LEAST && match.dark >= 1. && match.judged >= WHOLE,
          Text("a man at its left edge, its first four columns: %.2f %% dark, %.2f %% within .02, %.1f %% judged", match.dark, match.within, match.judged));
    const Match unheld = Compare("N_0", frame, torch, first);
    Judge(unheld.within < LEAST, Text("fault N (the depth read past the view) breaks it: %.1f %% within", unheld.within));
  }
  std::printf("15. The torch behind the camera\n");
  for (const double share : {1., 2. / 3.}) {
    const Frame frame = MakeFrame({.distance = 1.5, .pitch = 60., .share = share, .crates = {{.away = -.3, .half_width = .15, .half_depth = .1, .height = .2}}});
    const Rect whole = {0, 0, frame.width, frame.height};
    const Torch torch = MakeTorch(frame, frame.Place(.6, -.94, 1.6));
    const Match match = Compare("own_0", frame, torch, whole, true);
    Judge(match.within >= LEAST && match.dark >= .3 && match.judged >= 20., Text("%3.0f %%: %.2f %% dark, %.2f %% within .02, %.1f %% judged", share * 100., match.dark, match.within, match.judged));
    const Match fault = Compare("O_0", frame, torch, whole, true);
    Judge(fault.within < LEAST, Text("fault O (the way not turned round) breaks it: %.1f %% within", fault.within));
  }
}

// ---- 6, 7, 11, 12, 16: through the add-on's own code ------------------------------------------------------------------

// The state of one light frame.
struct Ask {
  bool every = true;
  bool sun = true;          // the sun's draw before the lights'
  ID3D11Predicate* predicate = nullptr;
  BOOL predicate_value = FALSE;
  bool* put_back = nullptr;  // made false where the predicate is not on again after the light draw
  bool (*draw)(ID3D11DeviceContext*, const lights::Instances&) = lights::OnLightDraw;  // or a fault's
  ID3D11ComputeShader* pick = nullptr;  // in place of the add-on's
  float range = 0.f;                    // metres
};

static std::vector<Row> ReadRows(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Row> rows(desc.ByteWidth / sizeof(Row));
  std::memcpy(rows.data(), mapped.pData, rows.size() * sizeof(Row));
  context->Unmap(staging.Get(), 0);
  return rows;
}

// One frame of the add-on's march and its light draw; what the draw got bound (its list empty: nothing).
static Bound LightFrame(const Frame& frame, std::span<const Torch> torches, const Ask& ask) {
  auto& runtime = sss::internal::runtime;
  ++runtime.frame;
  runtime.settings = {.enabled = true, .lights_every = ask.every, .lights = 32, .light_range = ask.range};
  runtime.display_width = W;
  runtime.display_height = H;
  context->ClearState();
  REQUIRE(sss::internal::Prepare(device.Get(), W, H));
  if (ask.sun) {
    sss::internal::Compute(context.Get(), frame.target_depth.srv.Get(), false, frame.camera.Get(), bench.lighting.Get(), 1, nullptr, nullptr);
    runtime.computed_frame = runtime.frame;
  }
  auto& marched = runtime.objects.lights;
  if (ask.pick != nullptr && marched.shader) {
    marched.shader = ask.pick;
    marched.noreach_shader = ask.pick;
  }
  context->ClearState();
  const auto instances = torches.empty() ? nullptr : MakeBuffer(static_cast<UINT>(torches.size_bytes()), D3D11_BIND_VERTEX_BUFFER, torches.data());
  if (ask.predicate != nullptr) context->SetPredication(ask.predicate, ask.predicate_value);
  const lights::Instances given = {.buffer = instances.Get(),
                                   .first = 0,
                                   .count = static_cast<UINT>(torches.size()),
                                   .stride = sizeof(Torch),
                                   .position = offsetof(Torch, light),
                                   .colour = offsetof(Torch, colour)};
  const bool drawn = ask.draw(context.Get(), given);
  if (ask.put_back != nullptr) {
    ComPtr<ID3D11Predicate> after;
    BOOL after_value = FALSE;
    context->GetPredication(after.GetAddressOf(), &after_value);
    *ask.put_back = *ask.put_back && after.Get() == ask.predicate && after_value == ask.predicate_value;
  }
  context->SetPredication(nullptr, FALSE);
  if (!drawn) return {};
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11ShaderResourceView> mask;
  context->PSGetConstantBuffers(lights::internal::LIGHT_CONSTANTS_SLOT, 1, constants.GetAddressOf());
  context->PSGetShaderResources(lights::internal::LIGHT_MASK_SLOT, 1, mask.GetAddressOf());
  if (!constants) return {};
  // Copies: the next frame writes the add-on's own again.
  ComPtr<ID3D11ShaderResourceView> kept;
  if (mask) {
    ComPtr<ID3D11Resource> own;
    mask->GetResource(own.GetAddressOf());
    const Texture copy = MakeTexture(W, H, DXGI_FORMAT_R32_UINT, nullptr, 0);
    context->CopyResource(copy.texture.Get(), own.Get());
    kept = copy.srv;
  }
  return Bind(ReadRows(constants.Get()), kept);
}

// Two frames of the same torches, the second marching the first's, on objects made new.
static Bound LightFrames(const Frame& frame, std::span<const Torch> torches, const Ask& ask) {
  sss::internal::runtime.objects = {};
  LightFrame(frame, torches, ask);
  return LightFrame(frame, torches, ask);
}

static std::vector<uint32_t> ReadBits(const Bound& bound) {
  ComPtr<ID3D11Resource> own;
  bound.mask->GetResource(own.GetAddressOf());
  const D3D11_TEXTURE2D_DESC desc = {W, H, 1, 1, DXGI_FORMAT_R32_UINT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), own.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint32_t> bits(static_cast<size_t>(W) * H);
  for (UINT y = 0; y < H; ++y) std::memcpy(bits.data() + (static_cast<size_t>(y) * W), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), W * 4);
  context->Unmap(staging.Get(), 0);
  return bits;
}

// The place of `torch` in the list, its count where it is not there.
static uint32_t Listed(const Bound& bound, const Torch& torch) {
  uint32_t index = 0;
  while (index < bound.Count() && bound.list[index] != torch.light) ++index;
  return index;
}

// The list with its last row's units taken out: what the step 32 binds.
static Bound WithoutEvery(const Bound& bound) {
  auto list = bound.list;
  list.back() = {};
  return Bind(std::move(list), bound.mask);
}

// Forty torches 2 m high round three men, `reach` metres each.
static std::vector<Torch> Forty(const Frame& frame, double reach) {
  std::vector<Torch> torches;
  for (int index = 0; index < 40; ++index) {
    Torch torch = Around(frame, index * 137.5, 1.2 + (.12 * index), 2., reach);
    torch.colour[0] += .05f * static_cast<float>(index);
    torches.push_back(torch);
  }
  return torches;
}

static const std::vector<Crate> MEN = {MAN, {.right = 2.4, .away = .8, .half_width = .25, .half_depth = .15, .height = 1.8},
                                       {.right = -2.1, .away = -1.3, .half_width = .25, .half_depth = .15, .height = 1.8}};

static void TestLists(const std::string& folder) {
  std::printf("6. More torches than the two screens' work\n");
  const auto unmarked_code = ReadFile(folder + "\\H_pick.cso");
  ComPtr<ID3D11ComputeShader> unmarked_pick;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(unmarked_code.data(), unmarked_code.size(), nullptr, unmarked_pick.GetAddressOf())));
  const Bound every = Every(1.);
  const Bound none = Every(0.);
  {
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .crates = MEN});
    const Rect rect = frame.Middle(3.);
    const auto torches = Forty(frame, 60.);
    const Bound bound = LightFrames(frame, torches, {});
    REQUIRE(!bound.list.empty() && bound.mask);
    const Bound unmarked = LightFrames(frame, torches, {.pick = unmarked_pick.Get()});
    REQUIRE(!unmarked.list.empty() && unmarked.mask);
    size_t marked = 0;
    size_t unlisted = 0;
    size_t dark = 0;
    size_t apart = 0;
    size_t unmarked_apart = 0;
    size_t taken_apart = 0;
    for (const Torch& torch : torches) {
      const uint32_t index = Listed(bound, torch);
      const bool listed = index < bound.Count();
      if (listed && !bound.Unmarched(index)) continue;
      (listed ? marked : unlisted) += 1;
      const auto right = Draw("own_0", frame, torch, &every, rect);
      apart += Apart(right, Draw("own_0", frame, torch, &bound, rect));
      dark += Dark(Left(right, Draw("own_0", frame, torch, &none, rect)));
      if (!listed) continue;
      taken_apart += Apart(right, Draw("G_0", frame, torch, &bound, rect));
      unmarked_apart += Apart(right, Draw("own_0", frame, torch, &unmarked, rect));
    }
    Judge(bound.Count() == 32 && marked > 0 && marked < 32 && unlisted == 8 && dark > 10000 && apart == 0,
          Text("%u listed, %zu of them without bits, %zu not listed: %zu pixels apart from their own march (%zu dark)", bound.Count(), marked, unlisted, apart, dark));
    Judge(taken_apart > 0, Text("fault G (the light shaders take its bits) breaks it: %zu pixels", taken_apart));
    Judge(unmarked_apart > 0, Text("fault H (the pick leaves it unmarked) breaks it: %zu pixels", unmarked_apart));
    const Row& row = bound.list.back();
    Judge(row[0] == 0.f && row[1] == 0.f && row[2] == 0.f && row[3] == 1.f, Text("the list's last row: %g %g %g %g", row[0], row[1], row[2], row[3]));
  }
  std::printf("7. Thirty-two marched torches beside the rest\n");
  const Frame frame = MakeFrame({.distance = 45., .pitch = 20., .crates = MEN});
  const Rect rect = frame.Middle(6.);
  const auto torches = Forty(frame, 3.);
  const Bound bound = LightFrames(frame, torches, {});
  const Bound step = LightFrames(frame, torches, {.every = false});
  REQUIRE(!bound.list.empty() && bound.mask && !step.list.empty() && step.mask);
  const Bound before = WithoutEvery(bound);
  size_t marched = 0;
  size_t apart = 0;
  size_t fault_apart = 0;
  size_t others = 0;
  size_t others_apart = 0;
  size_t others_dark = 0;
  size_t marched_dark = 0;
  for (const Torch& torch : torches) {
    const uint32_t index = Listed(bound, torch);
    if (index < bound.Count()) {
      REQUIRE(!bound.Unmarched(index));
      ++marched;
      const auto right = Draw("own_0", frame, torch, &before, rect);
      apart += Apart(right, Draw("own_0", frame, torch, &bound, rect));
      fault_apart += Apart(right, Draw("I_0", frame, torch, &bound, rect));
      marched_dark += Dark(Left(right, Draw("own_0", frame, torch, &none, rect)));
    } else {
      ++others;
      const auto right = Draw("own_0", frame, torch, &every, rect);
      others_apart += Apart(right, Draw("own_0", frame, torch, &bound, rect));
      others_dark += Dark(Left(right, Draw("own_0", frame, torch, &none, rect)));
    }
  }
  Judge(marched == 32 && apart == 0 && marched_dark > 100, Text("%zu marched: %zu pixels apart from the step 32's (%zu dark)", marched, apart, marched_dark));
  Judge(others == 8 && others_apart == 0 && others_dark > 100, Text("%zu others: %zu pixels apart from their own march (%zu dark)", others, others_apart, others_dark));
  Judge(fault_apart > 0, Text("fault I (every torch marches) breaks it: %zu pixels", fault_apart));
  // The step 32 itself: the same list but for the last row, the same bits.
  bool same_list = std::ranges::equal(std::span(bound.list).first(bound.list.size() - 1), std::span(step.list).first(step.list.size() - 1));
  same_list = same_list && step.list.back()[3] == 0.f;
  const auto bits = ReadBits(bound);
  const auto step_bits = ReadBits(step);
  size_t bits_apart = 0;
  for (size_t pixel = 0; pixel < bits.size(); ++pixel) bits_apart += (bits[pixel] != step_bits[pixel]) ? 1 : 0;
  Judge(same_list && bits_apart == 0, Text("the step 32 has the same list (%s) and bits (%zu of %zu pixels apart)", same_list ? "yes" : "NO", bits_apart, bits.size()));

  std::printf("11. Nothing marched\n");
  const Torch& torch = torches[3];
  const auto right = Draw("own_0", frame, torch, &every, rect);
  const auto open = Draw("own_0", frame, torch, &none, rect);
  REQUIRE(Dark(Left(right, open)) > 100);
  for (const bool sun : {true, false}) {
    sss::internal::runtime.objects = {};
    if (sun) {
      LightFrame(frame, {}, {});
    } else {
      LightFrame(frame, torches, {});
      LightFrame(frame, torches, {});
    }
    const Bound empty = LightFrame(frame, torches, {.sun = sun});
    const bool there = !empty.list.empty() && !empty.mask && empty.Count() == 0;
    const size_t differ = there ? Apart(right, Draw("own_0", frame, torch, &empty, rect)) : right.size();
    Judge(there && differ == 0, Text("%s: the torches have their short shadow (%zu pixels apart)", sun ? "no torch the frame before" : "the sun's draw missing", differ));
    Judge(LightFrame(frame, torches, {.every = false, .sun = false}).list.empty(), "without \"All\" such a frame binds nothing");
  }
  const size_t control = Apart(right, Draw("own_0", frame, torch, nullptr, rect));
  Judge(control > 0, Text("control (the list not bound) breaks it: %zu pixels", control));

  std::printf("12. The game's predicate on\n");
  const D3D11_QUERY_DESC query = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
  ComPtr<ID3D11Predicate> predicate;
  REQUIRE(SUCCEEDED(device->CreatePredicate(&query, predicate.GetAddressOf())));
  context->Begin(predicate.Get());
  context->End(predicate.Get());
  BOOL seen = TRUE;
  while (context->GetData(predicate.Get(), &seen, sizeof(seen), 0) == S_FALSE) std::this_thread::yield();
  REQUIRE(seen == FALSE);
  // The value under which this device skips a copy.
  BOOL skips = FALSE;
  int skipping = 0;
  for (const BOOL value : {FALSE, TRUE}) {
    constexpr Row ONE = {1.f, 1.f, 1.f, 1.f};
    constexpr Row TWO = {2.f, 2.f, 2.f, 2.f};
    const auto from = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, TWO.data());
    const auto to = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, ONE.data());
    context->SetPredication(predicate.Get(), value);
    context->CopyResource(to.Get(), from.Get());
    context->SetPredication(nullptr, FALSE);
    if (ReadRows(to.Get())[0] == ONE) {
      skips = value;
      ++skipping;
    }
  }
  REQUIRE(skipping == 1);
  // Eight torches' march between: the next objects' memory cannot hold all forty's from the run before.
  const auto forget = [&] { LightFrames(frame, std::span(torches).first(8), {}); };
  forget();
  bool put_back = true;
  const Bound skipped = LightFrames(frame, torches, {.predicate = predicate.Get(), .predicate_value = skips, .put_back = &put_back});
  REQUIRE(!skipped.list.empty() && skipped.mask);
  const auto skipped_bits = ReadBits(skipped);
  size_t skipped_apart = 0;
  for (size_t pixel = 0; pixel < bits.size(); ++pixel) skipped_apart += (bits[pixel] != skipped_bits[pixel]) ? 1 : 0;
  Judge(skipped.list == bound.list && skipped_apart == 0,
        Text("the same list (%s) and bits (%zu pixels apart)", (skipped.list == bound.list) ? "yes" : "NO", skipped_apart));
  Judge(put_back, "the predicate is on again after the light draws");
  bool fault_put_back = true;
  LightFrames(frame, torches, {.predicate = predicate.Get(), .predicate_value = skips, .put_back = &fault_put_back, .draw = [](ID3D11DeviceContext* native, const lights::Instances& given) {
    return put_back_fault::OnLightDraw(native, std::bit_cast<put_back_fault::Instances>(given));
  }});
  Judge(!fault_put_back, "fault Q (the predicate not put back) breaks it");
  forget();
  const Bound left_on = LightFrames(frame, torches, {.predicate = predicate.Get(), .predicate_value = skips, .draw = [](ID3D11DeviceContext* native, const lights::Instances& given) {
    return left_on_fault::OnLightDraw(native, std::bit_cast<left_on_fault::Instances>(given));
  }});
  REQUIRE(!left_on.list.empty() && left_on.mask);
  Judge(left_on.list != bound.list || ReadBits(left_on) != bits, "fault R (the predicate left on) breaks it");

  std::printf("16. The range the add-on hands over\n");
  const auto unlisted = std::ranges::find_if(torches, [&](const Torch& one) { return Listed(bound, one) == bound.Count(); });
  REQUIRE(unlisted != torches.end());
  const auto short_shadow = Draw("own_0", frame, *unlisted, &every, rect);
  const auto no_shadow = Draw("own_0", frame, *unlisted, &none, rect);
  REQUIRE(Dark(Left(short_shadow, no_shadow)) > 100);
  for (const float range : {20.f, 60.f}) {
    const Row asked = {0.f, 0.f, range, 1.f};
    const Bound ranged = LightFrames(frame, torches, {.range = range});
    REQUIRE(!ranged.list.empty());
    const bool reached = range > 45.f;
    const size_t differ = Apart(reached ? short_shadow : no_shadow, Draw("own_0", frame, *unlisted, &ranged, rect));
    Judge(ranged.list.back() == asked && differ == 0, Text("%.0f m: the last row %g %g; a torch 45 m away %zu pixels apart from %s", range, ranged.list.back()[2], ranged.list.back()[3], differ,
                                                           reached ? "its own march" : "no march"));
    // Another range: the marched frame's row is still bound where this one's is not written.
    const Bound empty = LightFrame(frame, torches, {.sun = false, .range = range + 10.f});
    REQUIRE(!empty.list.empty());
    Judge(empty.list.back() == Row{0.f, 0.f, range + 10.f, 1.f}, Text("nothing marched: the last row %g %g", empty.list.back()[2], empty.list.back()[3]));
  }
  auto& metres_per_unit = twattila::dlaa_bridge::bridge.metres_per_unit;
  const float before_metres = metres_per_unit;
  metres_per_unit = 25.f;
  const Bound campaign = LightFrames(frame, torches, {.range = 20.f});
  metres_per_unit = before_metres;
  REQUIRE(!campaign.list.empty());
  constexpr float UNITS = 1.f / 25.f;
  Judge(campaign.list.back() == Row{0.f, 0.f, 20.f * UNITS, UNITS}, Text("20 m at .04 units a metre: the last row %g %g", campaign.list.back()[2], campaign.list.back()[3]));
}

// ---- 8, 9, 10 ---------------------------------------------------------------------------------------------------------

static void TestRest() {
  std::printf("8. The range\n");
  const Bound none = Every(0.);
  const Bound ranged = Every(1., 20.);
  for (const double distance : {25., 15.}) {
    const Frame frame = MakeFrame({.distance = distance, .pitch = 30., .crates = {MAN}});
    const Rect rect = frame.Middle(3.);
    const Torch torch = Around(frame, 0., 1.5, 2.);
    const auto open = Draw("own_0", frame, torch, &none, rect);
    const size_t apart = Apart(open, Draw("own_0", frame, torch, &ranged, rect));
    Judge((apart != 0) == (distance < 20.), Text("a torch %.0f m away, the range 20 m: %zu pixels changed", distance, apart));
    if (distance > 20.) {
      const size_t fault = Apart(open, Draw("J_0", frame, torch, &ranged, rect));
      Judge(fault > 0, Text("fault J (the range left out) breaks it: %zu pixels", fault));
    }
  }
  std::printf("9. Skin turned from the torch\n");
  const Bound every = Every(1.);
  {
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .crates = {MAN}});
    const Rect rect = frame.Middle(3.);
    const Torch torch = Around(frame, 0., 1.5, 2.);
    const auto draw = [&](const std::string& shader, const Bound& bound) { return Draw(shader, frame, torch, &bound, rect, -.2f, bench.white); };
    for (const std::string& shader : {std::string("1"), std::string("3"), std::string("5"), std::string("7")}) {
      const auto open = draw("own_" + shader, none);
      const size_t apart = Apart(open, draw("own_" + shader, every));
      Judge(apart == 0 && Lit(open) > 10000, Text("skin shader %s: %zu pixels changed (%zu lit)", shader.c_str(), apart, Lit(open)));
    }
    const size_t fault = Apart(draw("K_1", none), draw("K_1", every));
    Judge(fault > 0, Text("fault K (its side left out) breaks it: %zu pixels", fault));
  }
  std::printf("10. A torch before a crate\n");
  for (const double side : {1., -1.}) {  // the crate behind the torch from the camera, or before it
    const Frame frame = MakeFrame({.distance = 10., .pitch = 30., .crates = {{.away = .33 * side, .half_width = .3, .half_depth = .3, .height = .6}}});
    const Rect rect = frame.Middle(1.8);
    const Torch torch = MakeTorch(frame, frame.Place(0., 0., .15));
    const auto count = [&](const std::string& shader, size_t* judged) {
      const auto left = Left(shader, frame, torch, rect);
      size_t dark = 0;
      *judged = 0;
      for (size_t pixel = 0; pixel < left.size(); ++pixel) {
        const Vector way = frame.Way(rect.left + static_cast<int>(pixel % rect.Width()), rect.top + static_cast<int>(pixel / rect.Width()));
        const Vector from_middle = Add(Scaled(way, Seen(frame, way)), frame.centre, -1.);
        const double away = Dot(from_middle, frame.away);
        const bool ground = -Dot(from_middle, frame.down) < .004 && (away * side) < .02 && std::hypot(from_middle[0], away) < 1.6;
        if (!ground || left[pixel] < 0.f) continue;
        ++*judged;
        dark += (left[pixel] < 1.f) ? 1 : 0;
      }
      return dark;
    };
    size_t judged = 0;
    const size_t dark = count("own_0", &judged);
    const char* const where = (side > 0.) ? "behind" : "before";
    if (side < 0. && judged < 1000) {
      std::printf("  told  the crate %s the torch hides the ground (%zu pixels seen)\n", where, judged);
      continue;
    }
    Judge(dark == 0 && judged > 1000, Text("the crate %s the torch: %zu of %zu ground pixels dark", where, dark, judged));
    size_t fault_judged = 0;
    const size_t fault = count("L_0", &fault_judged);
    Judge(fault > 0, Text("fault L (the march past the torch) breaks it: %.0f %%", 100. * static_cast<double>(fault) / static_cast<double>(fault_judged)));
  }
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("usage: tests.exe <folder of the shaders>\n");
    return 2;
  }
  MakeBench(argv[1]);
  TestOff();
  TestGround();
  TestMan();
  TestEdges();
  TestLists(argv[1]);
  TestRest();
  sss::internal::runtime.objects = {};
  std::printf(failures == 0 ? "TW TORCH MARCH: PASS\n" : "TW TORCH MARCH: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
