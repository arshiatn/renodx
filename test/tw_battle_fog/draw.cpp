/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The battle fog's numbers at the game's fog draw (R-2417 part B, piece N): rt_scene.hpp's OnFogDraw, installed as addon.cpp
// does, with ReShade's command list mocked. Each step's end tells what it judges:
// 1. Attila, Fog Shadows on, then off: texels 10 to 13 of the sun texture hold the game's numbers (worked out here from the
//    game's two buffers), the other twelve stay; the fog shadows are bound with the row on alone.
// 2. A frame's second fog draw (other buffers) writes nothing; the next frame's first one does.
// 3. What the game had bound for its compute passes (the shader, b0 to b2, t0, t1, u0, u1) and for the draw (b1, b2) is back.
// 4. Nobody reads the numbers (Fog in Reflections off, or the reflections): nothing is written.
// 5. A host without the numbers' code (every other game): all sixteen texels stay.
// Must fail (run_draw.ps1 -Fault): 1 the host's test left out, 2 the lock held over BindFogShadows (the program ends itself
// after 1 second), 3 the game's two buffers in each other's place, 4 every fog draw of a frame writes.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include <embed/rt_fog_numbers.h>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Battle fog numbers test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

namespace {

constexpr UINT SUN_WIDTH = 16;
constexpr UINT FIRST_TEXEL = 10;
constexpr float BEFORE = -7.f;  // every texel before a draw

using Float4 = std::array<float, 4>;
using Row = std::array<Float4, SUN_WIDTH>;

struct Weather {
  std::array<Float4, 12> lighting = {};
  std::array<Float4, 3> fog = {};
};

// rt_fog_numbers.cs_5_0.hlsl's four texels.
std::array<Float4, 4> Numbers(const Weather& weather, float fog_strength) {
  const auto& [lighting, fog] = weather;
  const float sun = 1.5f * std::abs(lighting[0][2]) * ((lighting[11][0] > 0.f) ? 0.004f : 1.f);
  return {{{fog[0][0] * lighting[1][0] * sun, fog[0][1] * lighting[1][1] * sun, fog[0][2] * lighting[1][2] * sun, fog[1][3] - fog[1][2]},
           {fog[2][0], 1.f / std::max(1000.f * (1.f - fog[1][0]), 1e-6f), ((1.f - fog[0][3]) * 8.f) - 4.f, fog[1][1]},
           {1.f / std::max(0.001f, fog[2][2]), fog[2][1], fog_strength, 2.f},
           {fog[0][0], fog[0][1], fog[0][2], 0.f}}};
}

}  // namespace

int main() {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> immediate;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                                    nullptr, &immediate)));
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = immediate;

  const auto constants = [&](UINT bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, nullptr, &buffer);
    return buffer;
  };
  const auto texture = [&](UINT width, DXGI_FORMAT format) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    twattila::dlaa_bridge::Texture made;
    if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture))) {
      device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
      device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
    }
    return made;
  };
  const auto lighting = constants(sizeof(Weather::lighting));
  const auto fog = constants(sizeof(Weather::fog));
  const std::array<ComPtr<ID3D11Buffer>, 3> game_buffers = {constants(16), constants(16), constants(16)};
  const std::array<twattila::dlaa_bridge::Texture, 4> game_textures = {texture(4, DXGI_FORMAT_R8G8B8A8_UNORM), texture(4, DXGI_FORMAT_R8G8B8A8_UNORM),
                                                                       texture(4, DXGI_FORMAT_R8G8B8A8_UNORM), texture(4, DXGI_FORMAT_R8G8B8A8_UNORM)};
  ComPtr<ID3D11ComputeShader> game_shader;
  CHECK(SUCCEEDED(device->CreateComputeShader(__rt_fog_numbers.data(), __rt_fog_numbers.size(), nullptr, &game_shader)));
  CHECK(lighting && fog && std::ranges::all_of(game_buffers, [](const auto& buffer) { return buffer != nullptr; })
        && std::ranges::all_of(game_textures, [](const auto& made) { return made.srv && made.uav; }));

  auto& runtime = core::internal::runtime;
  auto& bridge = twattila::dlaa_bridge::bridge;
  float fog_strength = 0.75f;
  bridge.ray_tracing = true;
  bridge.rt_sun = texture(SUN_WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_fog = texture(4, DXGI_FORMAT_R8G8B8A8_UNORM);
  bridge.rt_positions = texture(4, DXGI_FORMAT_R8G8B8A8_UNORM);
  CHECK(bridge.rt_sun.uav && bridge.rt_fog.srv && bridge.rt_positions.srv);
  runtime.objects.constants = constants(96);
  CHECK(runtime.objects.constants);
  runtime.settings.reflections = true;
  runtime.settings.reflection_fog = true;
  core::internal::host.fog_numbers = __rt_fog_numbers;
  core::internal::host.fog_strength = &fog_strength;
  core::internal::active.store(true);
  core::InstallFogShadows(core::FOG_SHADERS);
  CHECK(action::internal::shared.data != nullptr);

  // A draw that hangs in its callback ends the program: another thread holds no lock and can.
  static std::atomic<ULONGLONG> draw_began = 0;  // outlives main's return: the thread reads it until the end
  std::thread([] {
    while (true) {
      Sleep(50);
      if (const ULONGLONG began = draw_began.load(); began != 0 && GetTickCount64() - began > 1000) {
        std::puts("FAIL: the fog draw's callback did not come back in 1 second");
        std::fflush(stdout);
        TerminateProcess(GetCurrentProcess(), 3);
      }
    }
  }).detach();

  struct Drawn {
    Row texels = {};
    bool fog_bound = false;
    bool kept = true;  // the game's own bindings are back
    uint32_t registrations = 0;
  };
  // A fog draw in frame `frame` with `weather` in the game's buffers.
  const auto draw = [&](uint64_t frame, const Weather& weather, bool fresh = true) {
    if (fresh) {
      const Float4 before = {BEFORE, BEFORE, BEFORE, BEFORE};
      immediate->ClearUnorderedAccessViewFloat(bridge.rt_sun.uav.Get(), before.data());
    }
    immediate->UpdateSubresource(lighting.Get(), 0, nullptr, weather.lighting.data(), 0, 0);
    immediate->UpdateSubresource(fog.Get(), 0, nullptr, weather.fog.data(), 0, 0);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.frame = frame;
      runtime.traced_frame = frame;
    }
    const std::array<ID3D11Buffer*, 3> pixel_buffers = {game_buffers[0].Get(), lighting.Get(), fog.Get()};
    const std::array<ID3D11Buffer*, 3> compute_buffers = {game_buffers[0].Get(), game_buffers[1].Get(), game_buffers[2].Get()};
    const std::array<ID3D11ShaderResourceView*, 2> views = {game_textures[0].srv.Get(), game_textures[1].srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 2> uavs = {game_textures[2].uav.Get(), game_textures[3].uav.Get()};
    const std::array<ID3D11ShaderResourceView*, 3> no_views = {};
    immediate->PSSetShaderResources(43, 3, no_views.data());
    immediate->PSSetConstantBuffers(0, 3, pixel_buffers.data());
    immediate->CSSetConstantBuffers(0, 3, compute_buffers.data());
    immediate->CSSetShaderResources(0, 2, views.data());
    immediate->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
    immediate->CSSetShader(game_shader.Get(), nullptr, 0);

    action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
    Drawn drawn;
    draw_began.store(GetTickCount64());
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(core::FOG_SHADERS[0], [&](const auto& entry) {
      const auto& [hash, registrations] = entry;
      for (const auto& registration : registrations) {
        if ((registration.command_types & action::COMMAND_TYPE_DRAW) == 0u) continue;
        action::CallbackResult<action::CommandContext<action::DrawArguments>> result = {};
        registration.invoke(&command, registration.callback_data, &result);
        ++drawn.registrations;
      }
    });
    draw_began.store(0);

    ComPtr<ID3D11ShaderResourceView> fog_view;
    immediate->PSGetShaderResources(43, 1, &fog_view);
    drawn.fog_bound = fog_view == bridge.rt_fog.srv;
    ComPtr<ID3D11ComputeShader> shader;
    immediate->CSGetShader(&shader, nullptr, nullptr);
    drawn.kept = shader == game_shader;
    for (UINT slot = 0; slot < 3; ++slot) {
      ComPtr<ID3D11Buffer> pixel_buffer;
      ComPtr<ID3D11Buffer> compute_buffer;
      immediate->PSGetConstantBuffers(slot, 1, &pixel_buffer);
      immediate->CSGetConstantBuffers(slot, 1, &compute_buffer);
      drawn.kept = drawn.kept && pixel_buffer.Get() == pixel_buffers[slot] && compute_buffer.Get() == compute_buffers[slot];
    }
    for (UINT slot = 0; slot < 2; ++slot) {
      ComPtr<ID3D11ShaderResourceView> view;
      ComPtr<ID3D11UnorderedAccessView> uav;
      immediate->CSGetShaderResources(slot, 1, &view);
      immediate->CSGetUnorderedAccessViews(slot, 1, &uav);
      drawn.kept = drawn.kept && view.Get() == views[slot] && uav.Get() == uavs[slot];
    }

    D3D11_TEXTURE2D_DESC desc = {};
    bridge.rt_sun.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging))) {
      immediate->CopyResource(staging.Get(), bridge.rt_sun.texture.Get());
      if (SUCCEEDED(immediate->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        std::memcpy(drawn.texels.data(), mapped.pData, sizeof(drawn.texels));
        immediate->Unmap(staging.Get(), 0);
      }
    }
    return drawn;
  };
  // Texels 10 to 13 hold `weather`'s numbers, the others what stood there before.
  const auto holds = [&](const Drawn& drawn, const Weather& weather) {
    const auto wanted = Numbers(weather, fog_strength);
    for (UINT texel = 0; texel < SUN_WIDTH; ++texel) {
      const bool number = texel >= FIRST_TEXEL && texel < FIRST_TEXEL + wanted.size();
      for (size_t channel = 0; channel < 4; ++channel) {
        const float want = (number ? wanted[texel - FIRST_TEXEL][channel] : BEFORE);
        if (!(std::abs(drawn.texels[texel][channel] - want) <= std::abs(want) * 1e-5f)) {
          std::printf("texel %u channel %zu: %g, wanted %g\n", texel, channel, drawn.texels[texel][channel], want);
          return false;
        }
      }
    }
    return true;
  };
  const auto untouched = [&](const Drawn& drawn) {
    return std::ranges::all_of(drawn.texels, [](const Float4& texel) { return std::ranges::all_of(texel, [](float value) { return value == BEFORE; }); });
  };

  Weather misty;
  misty.lighting[0] = {1.f, 0.6f, -0.5f, 0.62f};
  misty.lighting[1] = {310.f, 270.f, 205.f, 0.f};
  misty.lighting[11] = {1.f, 0.f, 0.f, 0.f};
  misty.fog = {{{0.61f, 0.68f, 0.79f, 0.31f}, {0.82f, 640.f, 3.f, 145.f}, {0.37f, 0.44f, 25.f, 0.f}}};
  Weather clear = misty;
  clear.lighting[11] = {};
  clear.fog = {{{0.35f, 0.42f, 0.5f, 0.12f}, {0.2f, 2900.f, 0.f, 60.f}, {0.05f, 0.9f, 400.f, 0.f}}};

  runtime.settings.fog_shadows = true;
  const Drawn shadowed = draw(7, misty);
  CHECK(shadowed.registrations == 1 && holds(shadowed, misty) && shadowed.fog_bound && shadowed.kept);
  runtime.settings.fog_shadows = false;
  const Drawn plain = draw(8, clear);
  CHECK(holds(plain, clear) && !plain.fog_bound && plain.kept);
  std::puts("1, 3 the game's numbers with Fog Shadows on and off; the game's bindings are back");

  const Drawn second = draw(8, misty, false);
  CHECK(holds(second, clear) && second.kept);
  CHECK(holds(draw(9, misty, false), misty));
  std::puts("2 a frame's first fog draw writes, its second does not");

  runtime.settings.reflection_fog = false;
  CHECK(untouched(draw(10, misty)));
  runtime.settings.reflection_fog = true;
  runtime.settings.reflections = false;
  CHECK(untouched(draw(11, misty)));
  core::internal::torch_real_wanted.store(true);
  bridge.reconstructing = true;
  bridge.options.torch_di = true;
  const Drawn for_torches = draw(12, misty);
  CHECK(holds(for_torches, misty) && for_torches.kept);
  bridge.options.torch_di = false;
  CHECK(untouched(draw(13, misty)));
  core::internal::torch_real_wanted.store(false);
  bridge.reconstructing = false;
  runtime.settings.reflections = true;
  std::puts("4 real torches alone ask for the numbers; nothing is written while nobody reads it");

  // The shader made above stays: only the host's test keeps another game's texels.
  core::internal::host.fog_numbers = {};
  runtime.settings.fog_shadows = true;
  const Drawn other_host = draw(14, misty);
  CHECK(untouched(other_host) && other_host.fog_bound && other_host.kept);
  std::puts("5 a host without the numbers' code: all sixteen texels stay");
  std::puts("PASS");
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), 0);  // the module's statics outlive the mocks: no teardown
}
