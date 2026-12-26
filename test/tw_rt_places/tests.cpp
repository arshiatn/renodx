/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the rays start: the places rt_positions makes from the scene's 24-bit depth at 3840 x 2160, through the add-on's own way
// (the game's camera upload through JitterCamera, TW_HOST's camera, rt_core's Trace, the shader on the card), for five of
// Attila's battle cameras (cameras.hpp), each without a jitter and with two.
// The right place: the same depth value through the inverse, in doubles, of the rows JitterCamera uploaded (the ones the frame is
// drawn with), the camera's place taken off after it: the shader's places are from the camera. Every 7th pixel of both ways; distances from 2 m to 8 km.
// P1 across the view: 99.9 % of the places from 20 m on within 0.01 pixels (nearer, a float32 place at the map's coordinates holds
//    no more: S).
// P2 along the view: 99.9 % within one step of the 24-bit depth and four roundings of the place.
// P3 the whole frame's common shift (each axis' median error) within two roundings of the map's coordinates.
// S  every place, the near ones too, within float32's own roundings: 2^-24 x (the camera's distance from the origin + 21 x the
//    pixel's), counted from the arithmetic: the uploaded rows' own 1; the three dots, a product and three sums of terms up to 1.73
//    x the result, 6.9; the matrix's rounding 1.7; the pixel's clip place 5.3; clip w 3; its reciprocal and the product 3.
// Z  the sky (depth 1) and an empty texel (0) are 0; w is the distance; the sun texture's texel 1 the camera, 0.
// C  the constants the game's shaders read: without a jitter not one byte is changed; with one, both inverses are the doubles'
//    to the last place.
// Each edited line (run.ps1's mutants) has to fail every gate it names.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "./cameras.hpp"
#include "src/games/twattila/rt_scene.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace aa = twattila::anti_aliasing::internal;
namespace bridge_api = twattila::dlaa_bridge;
namespace history = twattila::frame_history;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "ray start places test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT STRIDE = 7;
constexpr double DEPTH_STEPS = 16777215.;
constexpr double ROUNDING = 1. / 16777216.;  // half a float32 step of a number, over the number
constexpr std::array<std::array<float, 2>, 3> JITTERS = {{{0.f, 0.f}, {-0.4296875f, -0.4012345679f}, {0.3125f, 0.1296296296f}}};

using Matrix = std::array<double, 16>;

// Gauss-Jordan with partial pivoting (the add-on's are cofactors).
Matrix InverseOf(const Matrix& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (size_t row = 0; row < 4; ++row) {
    std::copy_n(matrix.begin() + (row * 4), 4, rows[row].begin());
    rows[row][4 + row] = 1.;
  }
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column + 1; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
    }
    std::swap(rows[pivot], rows[column]);
    const double scale = 1. / rows[column][column];
    for (double& value : rows[column]) value *= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = rows[row][column];
      for (size_t index = 0; index < 8; ++index) rows[row][index] -= factor * rows[column][index];
    }
  }
  Matrix inverse;
  for (size_t row = 0; row < 4; ++row) std::copy_n(rows[row].begin() + 4, 4, inverse.begin() + (row * 4));
  return inverse;
}

Matrix Doubles(const float* rows) {
  Matrix doubles;
  std::copy_n(rows, doubles.size(), doubles.begin());
  return doubles;
}

double Length(const std::array<double, 3>& a) { return std::sqrt((a[0] * a[0]) + (a[1] * a[1]) + (a[2] * a[2])); }

struct Scene {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Texture2D> places;  // read back
  ComPtr<ID3D11Texture2D> sun;
  ComPtr<ID3D11ShaderResourceView> depth;  // the last Judge's
};

bridge_api::Texture MakeTexture(ID3D11Device* device, DXGI_FORMAT format, UINT width, UINT height) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  bridge_api::Texture made;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &made.texture))) return {};
  device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
  return made;
}

ComPtr<ID3D11Texture2D> Staging(ID3D11Device* device, UINT width, UINT height) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, nullptr, &texture);
  return texture;
}

// A pixel's 24-bit depth value: its distance along the view from 2 m to 8 km, evenly over the logarithm; some sky and some empty.
uint32_t DepthOf(UINT x, UINT y, double clip_scale, double clip_offset) {
  uint32_t hash = (x * 73856093u) ^ (y * 19349663u);
  hash = (hash ^ (hash >> 13)) * 1274126177u;
  hash ^= hash >> 16;
  if ((hash & 1023u) == 0u) return 16777215u;
  if ((hash & 1023u) == 1u) return 0u;
  const double distance = 2. * std::exp(static_cast<double>(hash >> 10) / 4194303. * std::log(4000.));
  return static_cast<uint32_t>(std::clamp(std::round((clip_scale + (clip_offset / distance)) * DEPTH_STEPS), 1., DEPTH_STEPS - 1.));
}

struct Verdict {
  bool p1 = false;
  bool p2 = false;
  bool p3 = false;
  bool s = false;
  bool z = false;
  bool c = false;
  std::string text;
};

// A frame of `dumped` with `jitter` (render pixels): its places judged. No verdict: the frame did not run.
std::optional<Verdict> Judge(Scene* scene, const DumpedCamera& dumped, const std::array<float, 2>& jitter) {
  auto* context = scene->context.Get();
  std::array<float, 120> registers;
  std::memcpy(registers.data(), dumped.registers.data(), sizeof(registers));
  const auto game = registers;
  Verdict verdict;
  {
    const std::unique_lock lock(aa::runtime.mutex);
    ++aa::runtime.frame;
    aa::runtime.uploads.clear();
    aa::runtime.jitter = jitter;
  }
  aa::JitterCamera(scene->camera.Get(), reinterpret_cast<std::byte*>(registers.data()));
  const std::span<const float, 3> eye(registers.begin(), 3);
  const Matrix drawn = Doubles(&registers[aa::VIEW_PROJECTION * 4]);
  const Matrix way_back = InverseOf(drawn);

  // C.
  if (jitter[0] == 0.f && jitter[1] == 0.f) {
    verdict.c = std::memcmp(game.data(), registers.data(), sizeof(game)) == 0;
  } else {
    const auto exact = [&](size_t of, size_t inverse_at) {
      const Matrix right = InverseOf(Doubles(&registers[of * 4]));
      for (size_t index = 0; index < right.size(); ++index) {
        const float got = registers[(inverse_at * 4) + index];
        const auto wanted = static_cast<float>(right[index]);
        // The two ways to it differ by some 1e-10 where the right element is 0.
        if (got != wanted && got != std::nextafter(wanted, INFINITY) && got != std::nextafter(wanted, -INFINITY) && std::abs(got - right[index]) > 1e-9) return false;
      }
      return true;
    };
    verdict.c = exact(aa::PROJECTION, aa::INVERSE_PROJECTION) && exact(aa::VIEW_PROJECTION, aa::INVERSE_VIEW_PROJECTION)
                && std::memcmp(&game[aa::VIEW_PROJECTION * 4], &registers[aa::VIEW_PROJECTION * 4], 64) != 0;
  }

  // Clip z = scale x clip w + offset.
  const double* z_row = &drawn[8];
  const double* w_row = &drawn[12];
  const double clip_scale = ((z_row[0] * w_row[0]) + (z_row[1] * w_row[1]) + (z_row[2] * w_row[2])) / ((w_row[0] * w_row[0]) + (w_row[1] * w_row[1]) + (w_row[2] * w_row[2]));
  const double clip_offset = z_row[3] - (clip_scale * w_row[3]);
  std::vector<uint32_t> depths(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) depths[(size_t{y} * WIDTH) + x] = DepthOf(x, y, clip_scale, clip_offset);
  }
  const D3D11_TEXTURE2D_DESC depth_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = depths.data(), .SysMemPitch = WIDTH * 4};
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
  view_desc.Texture2D.MipLevels = 1;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  if (FAILED(scene->device->CreateTexture2D(&depth_desc, &depth_data, &depth)) || FAILED(scene->device->CreateShaderResourceView(depth.Get(), &view_desc, &depth_view))) return std::nullopt;

  scene->depth = depth_view;
  core::Update({.sun_shadows = true});
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::Trace(context, depth_view.Get(), scene->camera.Get());
  }
  auto& bridge = bridge_api::bridge;
  context->CopyResource(scene->places.Get(), bridge.rt_positions.texture.Get());
  context->CopyResource(scene->sun.Get(), bridge.rt_sun.texture.Get());
  D3D11_MAPPED_SUBRESOURCE sun_read = {};
  if (FAILED(context->Map(scene->sun.Get(), 0, D3D11_MAP_READ, 0, &sun_read))) return std::nullopt;
  verdict.z = std::ranges::all_of(std::span(static_cast<const float*>(sun_read.pData) + 4, 3), [](float axis) { return axis == 0.f; });
  context->Unmap(scene->sun.Get(), 0);
  D3D11_MAPPED_SUBRESOURCE read = {};
  if (FAILED(context->Map(scene->places.Get(), 0, D3D11_MAP_READ, 0, &read))) return std::nullopt;

  const double from_origin = std::hypot(double{eye[0]}, double{eye[1]}, double{eye[2]});
  // Pixels at 1 m, a radian: the y row without its part along the view.
  const double* y_row = &drawn[4];
  const double shear = ((y_row[0] * w_row[0]) + (y_row[1] * w_row[1]) + (y_row[2] * w_row[2])) / ((w_row[0] * w_row[0]) + (w_row[1] * w_row[1]) + (w_row[2] * w_row[2]));
  const double pixels = Length({y_row[0] - (shear * w_row[0]), y_row[1] - (shear * w_row[1]), y_row[2] - (shear * w_row[2])}) * HEIGHT / 2.;
  size_t far_places = 0;
  size_t across_in = 0;
  size_t along_in = 0;
  size_t beyond = 0;
  double worst_across = 0.;
  double worst_share = 0.;
  std::array<std::vector<double>, 3> errors;
  std::vector<double> sizes;
  for (UINT y = 3; y < HEIGHT; y += STRIDE) {
    const auto* line = reinterpret_cast<const std::array<float, 4>*>(static_cast<const std::byte*>(read.pData) + (size_t{y} * read.RowPitch));
    for (UINT x = 2; x < WIDTH; x += STRIDE) {
      const auto& got = line[x];
      const uint32_t value = depths[(size_t{y} * WIDTH) + x];
      if (value == 0u || value == 16777215u) {
        verdict.z = verdict.z && got == std::array<float, 4>{};
        continue;
      }
      const std::array<double, 4> clip = {((x + 0.5) / WIDTH * 2.) - 1., 1. - ((y + 0.5) / HEIGHT * 2.), value / DEPTH_STEPS, 1.};
      std::array<double, 4> place = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) place[row] += way_back[(row * 4) + column] * clip[column];
      }
      const std::array<double, 3> right = {(place[0] / place[3]) - double{eye[0]}, (place[1] / place[3]) - double{eye[1]}, (place[2] / place[3]) - double{eye[2]}};
      const double distance = Length(right);
      std::array<double, 3> error;
      double along = 0.;
      for (size_t axis = 0; axis < 3; ++axis) {
        error[axis] = double{got[axis]} - right[axis];
        along += error[axis] * right[axis] / distance;
        errors[axis].push_back(error[axis]);
      }
      const double size = Length(error);
      const double across = std::sqrt(std::max((size * size) - (along * along), 0.)) / distance * pixels;
      const double depth_step = distance * distance / std::abs(clip_offset) * ROUNDING;
      sizes.push_back(size);
      if (distance >= 20.) {
        ++far_places;
        across_in += across <= 0.01 ? 1 : 0;
        worst_across = std::max(worst_across, across);
      }
      along_in += std::abs(along) <= depth_step + (4. * ROUNDING * (from_origin + distance)) ? 1 : 0;
      const double held = ROUNDING * (from_origin + (21. * distance));
      beyond += (size > held || !std::isfinite(size)) ? 1 : 0;
      worst_share = std::max(worst_share, size / held);
      verdict.z = verdict.z && std::abs(got[3] - distance) <= size + (4. * ROUNDING * (from_origin + distance));
    }
  }
  context->Unmap(scene->places.Get(), 0);
  const auto median = [](std::vector<double>* values) {
    std::ranges::nth_element(*values, values->begin() + static_cast<ptrdiff_t>(values->size() / 2));
    return (*values)[values->size() / 2];
  };
  const double common = Length({median(&errors[0]), median(&errors[1]), median(&errors[2])});
  verdict.p1 = static_cast<double>(across_in) >= 0.999 * static_cast<double>(far_places);
  verdict.p2 = static_cast<double>(along_in) >= 0.999 * static_cast<double>(sizes.size());
  verdict.p3 = common <= 2. * ROUNDING * (from_origin + 10.);
  verdict.s = beyond == 0;
  verdict.text = std::format("{}, jitter {:.2f} {:.2f}: {} places, error median {:.3f} mm, common shift {:.3f} mm; across from 20 m on, worst {:.4f} px, {:.2f} % within 0.01; along {:.2f} % within; {} beyond their float32 (worst {:.2f} of it)",
                             dumped.name, jitter[0], jitter[1], sizes.size(), median(&sizes) * 1000., common * 1000., worst_across,
                             100. * static_cast<double>(across_in) / static_cast<double>(far_places), 100. * static_cast<double>(along_in) / static_cast<double>(sizes.size()), beyond, worst_share);
  return verdict;
}

// F: the battle fog's mark (the sun texture's texel 12) after a trace whose last fog draw lies `age` frames back: it stays at 1, it is
// gone from 2 on, also under a predicate of the game's that skips, and it is nobody's without a fog draw ever (Warhammer III's numbers).
// Texels 10, 11 and 13 stay. After a Judge.
// The mark ends before the request goes out: `fog_frame_at_request` is what the helper's side found while the asker waited.
std::atomic<uint64_t> fog_frame_at_request = 0;
std::string FogMark(Scene* scene) {
  auto* context = scene->context.Get();
  auto& runtime = core::internal::runtime;
  auto& sun = bridge_api::bridge.rt_sun;
  const D3D11_QUERY_DESC never_drawn = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
  ComPtr<ID3D11Predicate> skips;
  if (FAILED(scene->device->CreatePredicate(&never_drawn, &skips))) return " no predicate";
  context->Begin(skips.Get());
  context->End(skips.Get());
  constexpr uint64_t NEVER = UINT64_MAX;
  std::string wrong;
  for (const auto& [age, predicated, stays] : {std::tuple{uint64_t{1}, false, true}, {uint64_t{2}, false, false}, {uint64_t{2}, true, false}, {NEVER, false, true}}) {
    std::array<float, 120> registers;
    std::memcpy(registers.data(), CAMERAS[0].registers.data(), sizeof(registers));
    {
      const std::unique_lock lock(aa::runtime.mutex);
      ++aa::runtime.frame;
      aa::runtime.uploads.clear();
      aa::runtime.jitter = {};
    }
    aa::JitterCamera(scene->camera.Get(), reinterpret_cast<std::byte*>(registers.data()));
    const std::array<std::array<float, 4>, 4> planted = {{{1.f, 1.f, 1.f, 2.f}, {1.f, 1.f, 1.f, 2.f}, {1.f, 1.f, 1.f, 2.f}, {1.f, 1.f, 1.f, 2.f}}};
    const D3D11_BOX box = {.left = 10, .top = 0, .front = 0, .right = 14, .bottom = 1, .back = 1};
    context->UpdateSubresource(sun.texture.Get(), 0, &box, planted.data(), sizeof(planted), 0);
    core::Update({.sun_shadows = true});
    bool traced = false;
    bool noted = false;
    {
      const std::unique_lock lock(runtime.mutex);
      const uint64_t drawn = (age == NEVER ? NEVER : runtime.frame - age);
      runtime.fog_numbers_frame = drawn;
      runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
      if (predicated) context->SetPredication(skips.Get(), FALSE);
      core::internal::Trace(context, scene->depth.Get(), scene->camera.Get());
      context->SetPredication(nullptr, FALSE);
      traced = runtime.traced_frame == runtime.frame;
      noted = runtime.fog_numbers_frame == (stays ? drawn : NEVER) && fog_frame_at_request.load() == runtime.fog_numbers_frame;
    }
    context->CopyResource(scene->sun.Get(), sun.texture.Get());
    D3D11_MAPPED_SUBRESOURCE read = {};
    if (FAILED(context->Map(scene->sun.Get(), 0, D3D11_MAP_READ, 0, &read))) return " no read";
    std::array<std::array<float, 4>, 4> got;
    std::memcpy(got.data(), static_cast<const std::byte*>(read.pData) + (10 * 16), sizeof(got));
    context->Unmap(scene->sun.Get(), 0);
    auto wanted = planted;
    if (!stays) wanted[2] = {};
    if (!traced || !noted || got != wanted) wrong += std::format(" age {}{}{}", age == NEVER ? "none" : std::to_string(age), predicated ? " under a predicate" : "", traced ? "" : " (not traced)");
  }
  return wrong;
}

struct Mutant {
  int number;
  const char* gates;     // each letter one gate: 1 2 3 S Z C, or F alone
  bool jittered_only;    // its fault shows only with a jitter
  const char* what;
};

}  // namespace

int main() {
  Scene scene;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &scene.device, nullptr, &scene.context)));
  auto* device = scene.device.Get();
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 576, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  CHECK(SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, &scene.camera)));
  scene.places = Staging(device, WIDTH, HEIGHT);
  scene.sun = Staging(device, 256, 64);
  auto& bridge = bridge_api::bridge;
  const auto shared = std::make_unique<bridge_api::Shared>();
  shared->ready = 1;
  bridge.shared = shared.get();
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  bridge.open_latch = true;  // a loaded PC: the stand-in's answer waited for
  bridge.rt_positions = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT);
  bridge.rt_sun = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT, 256, 64);
  bridge.rt_vertices = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT, 256, 64);
  bridge.rt_visibility = MakeTexture(device, DXGI_FORMAT_R32_FLOAT, 256, 64);
  bridge.rt_ambient = MakeTexture(device, DXGI_FORMAT_R32_FLOAT, 256, 64);
  bridge.rt_light_mask = MakeTexture(device, DXGI_FORMAT_R32_UINT, 256, 96);
  bridge.rt_light = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT, 256, 64);
  bridge.rt_bounce = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT, 256, 64);
  CHECK(scene.places && scene.sun && bridge.rt_positions.uav && bridge.rt_sun.uav && bridge.rt_vertices.uav && bridge.rt_visibility.srv && bridge.rt_ambient.srv
        && bridge.rt_light_mask.srv && bridge.rt_light.srv && bridge.rt_bounce.srv);
  ComPtr<ID3D11Device5> device5;
  CHECK(SUCCEEDED(scene.device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  aa::runtime.render_width = WIDTH;
  aa::runtime.render_height = HEIGHT;
  aa::runtime.display_width = WIDTH;
  aa::runtime.display_height = HEIGHT;
  aa::camera_watched.store(true);
  history::render_width.store(WIDTH);
  history::render_height.store(HEIGHT);
  core::internal::host = core::TW_HOST;
  core::internal::host.guides_written = [] { return false; };
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    CHECK(core::internal::PrepareDevice(device));
  }
  std::atomic_bool helper_stop = false;
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
      fog_frame_at_request.store(core::internal::runtime.fog_numbers_frame);  // the asker waits
      shared->evaluated = 1;
      shared->done_value = shared->value;
      SetEvent(bridge.done);
    }
  });

  const auto gate = [](const Verdict& verdict, char name) {
    switch (name) {
      case '1': return verdict.p1;
      case '2': return verdict.p2;
      case '3': return verdict.p3;
      case 'S': return verdict.s;
      case 'Z': return verdict.z;
      default:  return verdict.c;
    }
  };
  constexpr std::string_view GATES = "123SZC";
  uint32_t failed = 0;
  for (const DumpedCamera& camera : CAMERAS) {
    for (const auto& jitter : JITTERS) {
      const auto verdict = Judge(&scene, camera, jitter);
      std::string bad;
      for (const char name : GATES) {
        if (!verdict || !gate(*verdict, name)) bad += name;
      }
      std::printf("%s%s %s\n", bad.empty() ? "PASS" : "FAIL ", bad.c_str(), verdict ? verdict->text.c_str() : "the frame did not run");
      failed += bad.empty() ? 0 : 1;
    }
  }
  const std::string fog_wrong = FogMark(&scene);
  std::printf("%s F the fog's mark ends one frame after its last draw, before the request%s%s\n", fog_wrong.empty() ? "PASS" : "FAIL", fog_wrong.empty() ? "" : "; wrong:", fog_wrong.c_str());
  failed += fog_wrong.empty() ? 0 : 1;
#define PLACES_MUTANT(number, gates, jittered_only, what) {number, gates, jittered_only, what},
  static constexpr Mutant MUTANTS[] = {PLACES_MUTANTS(PLACES_MUTANT)};
  // Three of the cameras (the last, near the map's origin, hardly shows them): a mutant has to fail all its gates at each.
  for (const Mutant& mutant : MUTANTS) {
    uint32_t caught = 0;
    uint32_t asked = 0;
    std::string text;
    tw_places_mutant = mutant.number;
    if (std::string_view(mutant.gates) == "F") {
      const std::string wrong = FogMark(&scene);
      tw_places_mutant = 0;
      std::printf("CONTROL %d %s: %s;%s\n", mutant.number, mutant.what, wrong.empty() ? "WRONG, not seen" : "fails F as it must", wrong.c_str());
      failed += wrong.empty() ? 1 : 0;
      continue;
    }
    for (size_t camera = 0; camera < 3; ++camera) {
      for (const auto& jitter : JITTERS) {
        if (mutant.jittered_only && jitter == JITTERS[0]) continue;
        const auto verdict = Judge(&scene, CAMERAS[camera], jitter);
        ++asked;
        caught += (verdict && std::ranges::none_of(std::string_view(mutant.gates), [&](char name) { return gate(*verdict, name); })) ? 1 : 0;
        if (verdict) text = verdict->text;
      }
    }
    tw_places_mutant = 0;
    std::printf("CONTROL %d %s: fails %s in %u of %u (%s); last: %s\n", mutant.number, mutant.what, mutant.gates, caught, asked, caught == asked ? "as it must" : "WRONG", text.c_str());
    failed += caught == asked ? 0 : 1;
  }
  helper_stop.store(true);
  SetEvent(bridge.request);
  helper.join();
  std::printf("%s: %u failed\n", (failed == 0) ? "ALL OK" : "NOT OK", failed);
  // The modules' statics hold objects of this device: let go before it.
  bridge.shared = nullptr;
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), (failed == 0) ? 0u : 1u);
}
