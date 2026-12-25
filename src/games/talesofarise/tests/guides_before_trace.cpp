/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The guides before the helper's trace (R-3049; ray_tracing.hpp Trace at the sun shadow mask, Reflections at the first lighting draw) on the
 * GPU, over frames of two G-buffers, another depth and another size. Bars, before the first run (12-25): drawn into the same textures for
 * two frames, the guides are whole and this frame's at the trace and not written again at the lighting; in the first two frames, with
 * another depth or size, and after a frame without a lighting draw: not at the trace, right at the lighting. A G-buffer that changes after steady
 * frames: the last frame's are at the trace (the game draws no hint of it before), this frame's at the lighting; the next frame has none
 * at its trace.
 * Run by test/tw_tales_unit (after the talesofarise target): -Tests guides_before_trace.
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <d3d11_4.h>
#include <wrl/client.h>

#include "../ray_tracing.hpp"
#include "./warp.hpp"

// utils/settings.hpp (through ray_tracing.hpp) names the add-on.
extern "C" __declspec(dllexport) const char* const NAME = "Tales guides_before_trace test";
// Reflections logs once when the G-buffer's textures changed after the trace; the log's functions are looked for in this exe.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::cout << "  log: " << message << "\n"; }

namespace {

using warp::Check;
using warp::ComPtr;
using Texel = std::array<float, 4>;
namespace rays = talesofarise::dlss::ray_tracing;
constexpr UINT WIDTH = 1280;
constexpr UINT HEIGHT = 720;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::mt19937 random_numbers(20261225);

struct Made {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
};

Made MakeTexture(DXGI_FORMAT format, UINT width, UINT height, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = pitch};
  Made made;
  Check(device->CreateTexture2D(&desc, (data != nullptr) ? &init : nullptr, made.texture.GetAddressOf()));
  Check(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf()));
  return made;
}

twattila::dlaa_bridge::Texture SharedTexture(DXGI_FORMAT format, UINT width = WIDTH, UINT height = HEIGHT) {
  const Made made = MakeTexture(format, width, height, D3D11_BIND_UNORDERED_ACCESS);
  twattila::dlaa_bridge::Texture shared;
  shared.texture = made.texture;
  shared.srv = made.srv;
  Check(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, shared.uav.GetAddressOf()));
  return shared;
}

std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// A constant buffer and its rows as constant_mirror.hpp kept them from the game's upload.
ComPtr<ID3D11Buffer> Constants(const std::vector<Texel>& rows) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size() * sizeof(Texel)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = rows.data()};
  ComPtr<ID3D11Buffer> buffer;
  Check(device->CreateBuffer(&desc, &init, buffer.GetAddressOf()));
  const auto bytes = std::as_bytes(std::span(rows));
  talesofarise::dlss::constants::internal::buffers[buffer.Get()] = {.bytes = {bytes.begin(), bytes.end()}, .valid_end = desc.ByteWidth};
  return buffer;
}

// A G-buffer of random normals and what its guides are.
struct GBuffer {
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
  std::vector<Texel> guides;
};

constexpr Texel MARKER = {9.f, 9.f, 9.f, 9.f};

}  // namespace

int main() {
  const auto helper = std::filesystem::path(twattila::dlaa_bridge::internal::HelperPath());
  const bool stand_in = !std::filesystem::exists(helper);  // PrepareBridge asks whether a helper lies there; none is started
  int failures = 0;
  try {
    if (stand_in) std::ofstream(helper).flush();
    device = warp::Device(&context);
    auto& state = rays::internal::state;
    auto& bridge = twattila::dlaa_bridge::bridge;
    ComPtr<ID3D11DeviceContext1> context1;
    Check(context.As(&context1));
    // The set that PrepareBridge asks for is there already: it starts and makes nothing.
    talesofarise::upscaling::SetUse({.ray_tracing = true, .guides = true, .upscaler = twattila::dlaa_bridge::UPSCALER_DLSS + 1, .width = WIDTH, .height = HEIGHT});
    Check(device.As(&bridge.device));
    bridge.started = true;
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.input_width = WIDTH;
    bridge.input_height = HEIGHT;
    bridge.guides = true;
    bridge.ray_tracing = true;
    bridge.upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;
    bridge.fg_backend = twattila::dlaa_bridge::FG_BACKEND_DLSS;
    bridge.rt_sun = SharedTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 1);
    bridge.diffuse_albedo = SharedTexture(DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.specular_albedo = SharedTexture(DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.normals = SharedTexture(DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.roughness = SharedTexture(DXGI_FORMAT_R8_UNORM);
    if (!talesofarise::upscaling::PrepareBridge(device.Get())) throw std::runtime_error("the bridge's set is not the one asked for");
    state.settings = {.sun_shadows = true, .nrd = true};
    if (!twattila::rt_scene::internal::TraceTakesGuides(state.settings, twattila::rt_scene::internal::NrdAsked(state.settings), twattila::rt_scene::internal::ReconstructionExpected(state.settings))) {
      throw std::runtime_error("the trace asks for no guides");
    }

    const auto view_of = [](UINT width, UINT height) {
      std::vector<Texel> view(rays::internal::VIEW_ROWS + 1);
      for (size_t row = 0; row < 3; ++row) {
        view[rays::internal::VIEW_TRANSLATED_WORLD_TO_VIEW + row][row] = 1.f;
        view[rays::internal::VIEW_SCREEN_TO_WORLD + row][row] = 1.f;
      }
      view[0][0] = view[1][1] = view[2][3] = view[3][2] = 1.f;
      view[rays::internal::VIEW_VIEW_TO_CLIP][0] = 1.f;
      view[rays::internal::VIEW_VIEW_TO_CLIP + 1][1] = 1.7777f;
      view[rays::internal::VIEW_SIZE] = {static_cast<float>(width), static_cast<float>(height), 1.f / static_cast<float>(width), 1.f / static_cast<float>(height)};
      return view;
    };
    std::vector<Texel> shadow_rows(rays::internal::SCREEN_TO_SHADOW + 4);
    for (size_t row = 0; row < 3; ++row) shadow_rows[rays::internal::SCREEN_TO_SHADOW + row][row] = 1.f;
    const auto shadow_constants = Constants(shadow_rows);
    struct View {
      std::vector<Texel> rows;
      ComPtr<ID3D11Buffer> constants;
    };
    const auto make_view = [&](UINT width, UINT height) {
      const auto rows = view_of(width, height);
      return View{rows, Constants(rows)};
    };
    const View whole = make_view(WIDTH, HEIGHT);
    const View quarter = make_view(WIDTH / 2, HEIGHT / 2);
    const Made depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT, 0);
    const Made other_depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT, 0);
    const auto clear = [&] { context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), MARKER.data()); };
    // The normals in the guides, and whether anything wrote them since the marker.
    const auto written = [&](std::vector<Texel>* texels) {
      *texels = Read(bridge.normals.texture.Get());
      return std::ranges::any_of(*texels, [](const Texel& texel) { return texel != MARKER; });
    };
    const auto make_gbuffer = [&](const View& view, UINT width, UINT height) {
      GBuffer made;
      std::uniform_real_distribution<float> unit(0.f, 1.f);
      for (auto& texture : made.views) {
        std::vector<Texel> texels(size_t{WIDTH} * HEIGHT);
        for (Texel& texel : texels) texel = {unit(random_numbers), unit(random_numbers), unit(random_numbers), unit(random_numbers)};
        texture = MakeTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, 0, texels.data(), WIDTH * sizeof(Texel)).srv;
      }
      clear();
      state.render_size = {width, height};
      if (!rays::internal::WriteRayGuides(context1.Get(), made.views, view.rows, 0) || !written(&made.guides)) throw std::runtime_error("no guides written");
      return made;
    };
    const GBuffer a = make_gbuffer(whole, WIDTH, HEIGHT);
    const GBuffer b = make_gbuffer(whole, WIDTH, HEIGHT);
    const GBuffer small_view = make_gbuffer(quarter, WIDTH / 2, HEIGHT / 2);
    if (a.guides == b.guides) throw std::runtime_error("both G-buffers have the same guides");
    state.render_size = {};
    state.guides_frame = UINT64_MAX;

    struct Result {
      bool at_trace;
      bool right_at_trace;
      bool at_lighting;
      bool right_at_end;
    };
    const auto frame = [&](const char* name, const GBuffer& drawn, const View& view, const Made& depth, bool lit = true) {
      ++state.frame;
      context->ClearState();
      clear();
      context->CSSetShaderResources(0, 1, depth.srv.GetAddressOf());
      const std::array<ID3D11Buffer*, 2> constants = {shadow_constants.Get(), view.constants.Get()};
      context->CSSetConstantBuffers(0, 2, constants.data());
      rays::Trace(context.Get());
      if (state.scene_depth != static_cast<ID3D11Resource*>(depth.texture.Get())) throw std::runtime_error("Trace left before the guides");
      state.traced_frame = state.frame;  // rt_core has no scene here, the helper's answer is not this test's
      std::vector<Texel> traced;
      std::vector<Texel> after;
      Result result = {.at_trace = written(&traced)};
      result.right_at_trace = traced == drawn.guides;
      if (lit) {
        clear();
        const std::array<ID3D11ShaderResourceView*, 3> read = {drawn.views[0].Get(), drawn.views[1].Get(), drawn.views[2].Get()};
        context->PSSetShaderResources(1, static_cast<UINT>(read.size()), read.data());
        context->PSSetConstantBuffers(1, 1, view.constants.GetAddressOf());
        rays::Reflections(context.Get());
        result.at_lighting = written(&after);
        result.right_at_end = (result.at_lighting ? after : traced) == drawn.guides;
      }
      std::cout << name << ": at the trace " << result.at_trace << " (this frame's " << result.right_at_trace << "), at the lighting " << result.at_lighting
                << ", this frame's at the end " << result.right_at_end << '\n';
      return result;
    };
    const auto say = [&](bool holds) {
      std::cout << (holds ? "  PASS\n" : "  FAIL\n");
      failures += holds ? 0 : 1;
    };
    const auto early = [&](const Result& result) { say(result.at_trace && result.right_at_trace && !result.at_lighting && result.right_at_end); };
    const auto late = [&](const Result& result) { say(!result.at_trace && result.at_lighting && result.right_at_end); };
    late(frame("the first frame", a, whole, depth));
    late(frame("the second", a, whole, depth));
    early(frame("the third, the same textures", a, whole, depth));
    const Result changed = frame("PLANTED FAULT other textures after steady frames", b, whole, depth);
    say(changed.at_trace && !changed.right_at_trace && changed.at_lighting && changed.right_at_end);
    late(frame("the frame after them", b, whole, depth));
    early(frame("those textures again", b, whole, depth));
    late(frame("another depth", b, whole, other_depth));
    early(frame("that depth again", b, whole, other_depth));
    late(frame("another size", small_view, quarter, other_depth));
    late(frame("that size again", small_view, quarter, other_depth));
    early(frame("and again", small_view, quarter, other_depth));
    const Result unlit = frame("no lighting draw", small_view, quarter, other_depth, false);
    say(unlit.at_trace && unlit.right_at_trace);
    late(frame("after a frame without a lighting draw", small_view, quarter, other_depth));
    bridge.started = false;
  } catch (const std::exception& error) {
    std::cerr << "FAIL guides_before_trace: " << error.what() << '\n';
    failures = 1;
  }
  std::error_code ignored;
  if (stand_in) std::filesystem::remove(helper, ignored);
  std::cout << ((failures == 0) ? "PASS guides_before_trace\n" : "FAIL guides_before_trace\n");
  return (failures == 0) ? 0 : 1;
}
