/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The battle fog's numbers at the game's fog draw (R-2417 part B, piece N): rt_scene.hpp's OnFogDraw, installed as addon.cpp
// does, with ReShade's command list mocked. Each step's end tells what it judges:
// 1. Attila, Fog Shadows on, then off: texels 10 to 13 of the sun texture hold the game's numbers (worked out here from the
//    game's two buffers), the other twelve stay; the fog shadows are bound with the row on alone.
// 2. A frame's second fog draw (other buffers) writes nothing; the next frame's first one does.
// 3. What the game had bound for its compute passes (the shader, b0 to b2, t0 to t2, u0 to u2) and for the draw (b1, b2, t1) is back.
// 4. Nobody reads the numbers (the haze's row off, or both the reflections and the Light Bounce): nothing is written.
// 5. A host without the numbers' code (every other game): all sixteen texels stay.
// 6. The cube the fog reads (t1), into slices 6 to 11 of the set's sky at a frame's first fog draw: at the side of that frame's
//    reflections request, at 256 without one, with the reflections off and the Light Bounce on too, there with the numbers; a smaller
//    cube over all of it; none with a side that does not divide (said once), with the row off, without the slices, for another host.
// 7. That cube comes with the sky's own copy (rt_core.hpp CopySkyCube, at the sun's draw): both as they stand then, one count each, in a sky
//    drawn anew too, before that draw or between it and the reflections; the fog's draw behind it copies nothing. A cube met there for the
//    first time, and a frame without that copy: the fog's draw copies. No fog drawn in the last frame, or the row off: the sky's alone.
// Must fail (run_draw.ps1 -Fault): 1 the host's test left out, 2 the lock held over BindFogShadows (the program ends itself
// after 1 second), 3 the game's two buffers in each other's place, 4 every fog draw of a frame writes, 5 real torches do not ask
// for the numbers; of step 6: 6 the Light Bounce does not either, 7 the side of an older frame's reflections, 8 a smaller cube
// refused, 9 the row does not hold the copy back, 10 the reflections' own slices, 11 the copy's code made with the reflections alone; of step 7:
// 12 the cube copied at the fog's draw alone (WIRING: last frame's bare sky beside this frame's sky), 13 there in every frame too, 14 a new
// cube left for the next frame, 15 a fog drawn long ago copied along.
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

#include <embed/rt_environment_copy.h>
#include <embed/rt_fog_numbers.h>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Battle fog numbers test";
static int undivided_logged = 0;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (std::strstr(message, "does not divide into") != nullptr) ++undivided_logged;
}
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
  std::array<twattila::dlaa_bridge::Texture, 6> game_textures;
  for (auto& made : game_textures) made = texture(4, DXGI_FORMAT_R8G8B8A8_UNORM);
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

  ComPtr<ID3D11ShaderResourceView> game_sky;  // the draw's t1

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
    const std::array<ID3D11ShaderResourceView*, 3> views = {game_textures[0].srv.Get(), game_textures[1].srv.Get(), game_textures[2].srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 3> uavs = {game_textures[3].uav.Get(), game_textures[4].uav.Get(), game_textures[5].uav.Get()};
    const std::array<ID3D11ShaderResourceView*, 3> no_views = {};
    immediate->PSSetShaderResources(43, 3, no_views.data());
    immediate->PSSetShaderResources(1, 1, game_sky.GetAddressOf());
    immediate->PSSetConstantBuffers(0, 3, pixel_buffers.data());
    immediate->CSSetConstantBuffers(0, 3, compute_buffers.data());
    immediate->CSSetShaderResources(0, 3, views.data());
    immediate->CSSetUnorderedAccessViews(0, 3, uavs.data(), nullptr);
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
    ComPtr<ID3D11ShaderResourceView> sky;
    immediate->PSGetShaderResources(1, 1, &sky);
    drawn.kept = shader == game_shader && sky == game_sky;
    for (UINT slot = 0; slot < 3; ++slot) {
      ComPtr<ID3D11Buffer> pixel_buffer;
      ComPtr<ID3D11Buffer> compute_buffer;
      immediate->PSGetConstantBuffers(slot, 1, &pixel_buffer);
      immediate->CSGetConstantBuffers(slot, 1, &compute_buffer);
      drawn.kept = drawn.kept && pixel_buffer.Get() == pixel_buffers[slot] && compute_buffer.Get() == compute_buffers[slot];
    }
    for (UINT slot = 0; slot < 3; ++slot) {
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

  // The set's sky: 12 slices, of them 6 to 11 the fog's.
  constexpr UINT WHOLE_SIDE = twattila::dlaa_bridge::RT_ENVIRONMENT_SIZE;
  constexpr UINT FACES = 6;
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WHOLE_SIDE, .Height = WHOLE_SIDE, .MipLevels = 1, .ArraySize = 2 * FACES, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &bridge.rt_environment.texture)));
    CHECK(SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_environment.texture.Get(), nullptr, &bridge.rt_environment.uav)));
  }
  // A cube of one level a face: `level`, twice, ... six times it.
  const auto cube = [&](UINT side, float level) {
    std::array<std::vector<Float4>, FACES> texels;
    std::array<D3D11_SUBRESOURCE_DATA, FACES> initial;
    for (UINT face = 0; face < FACES; ++face) {
      const float of_face = level * static_cast<float>(face + 1);
      texels[face].assign(size_t{side} * side, Float4{of_face, 2.f * of_face, 4.f * of_face, 0.f});
      initial[face] = {.pSysMem = texels[face].data(), .SysMemPitch = side * static_cast<UINT>(sizeof(Float4))};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = FACES, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> made;
    ComPtr<ID3D11ShaderResourceView> view;
    if (SUCCEEDED(device->CreateTexture2D(&desc, initial.data(), &made))) device->CreateShaderResourceView(made.Get(), nullptr, &view);
    return view;
  };
  // Slices 6 to 11 hold `level`'s cube up to `side`, slices 0 to 5 `sky_level`'s; every other texel what stood there before. A side 0: all of its
  // slices do.
  const auto both_hold = [&](UINT sky_side, float sky_level, UINT side, float level) {
    D3D11_TEXTURE2D_DESC desc = {};
    bridge.rt_environment.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return false;
    immediate->CopyResource(staging.Get(), bridge.rt_environment.texture.Get());
    for (UINT slice = 0; slice < 2 * FACES; ++slice) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(immediate->Map(staging.Get(), slice, D3D11_MAP_READ, 0, &mapped))) return false;
      size_t off = 0;
      for (UINT y = 0; y < WHOLE_SIDE; ++y) {
        const auto* row = reinterpret_cast<const Float4*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
        for (UINT x = 0; x < WHOLE_SIDE; ++x) {
          const bool fogs = slice >= FACES;
          const float of_face = (fogs ? level : sky_level) * static_cast<float>((slice % FACES) + 1);
          const UINT held = (fogs ? side : sky_side);
          // a: 1, all of the fog's cube is bare sky; 0, nobody saw the other one's clouds drawn.
          const Float4 want = (x < held && y < held) ? Float4{of_face, 2.f * of_face, 4.f * of_face, fogs ? 1.f : 0.f} : Float4{BEFORE, BEFORE, BEFORE, BEFORE};
          off += (row[x] == want) ? 0 : 1;
        }
      }
      immediate->Unmap(staging.Get(), slice);
      if (off != 0) {
        std::printf("the sky's slice %u: %zu texels off\n", slice, off);
        return false;
      }
    }
    return true;
  };
  const auto sky_holds = [&](UINT side, float level) { return both_hold(0, 0.f, side, level); };
  const auto clear_sky = [&] {
    const Float4 before = {BEFORE, BEFORE, BEFORE, BEFORE};
    immediate->ClearUnorderedAccessViewFloat(bridge.rt_environment.uav.Get(), before.data());
  };
  // The last fog draw that left a cube, for the requests after it.
  const auto left = [&](uint64_t frame, uint32_t side) { return runtime.fog_sky_frame == frame && runtime.fog_sky_size == side; };
  const ComPtr<ID3D11ShaderResourceView> large = cube(512, 0.25f);
  const ComPtr<ID3D11ShaderResourceView> other = cube(512, 0.5f);
  const ComPtr<ID3D11ShaderResourceView> smallest = cube(1, 0.75f);
  const ComPtr<ID3D11ShaderResourceView> undivided = cube(384, 0.125f);
  CHECK(large && other && smallest && undivided);
  core::internal::host.fog_numbers = __rt_fog_numbers;
  core::internal::host.environment_copy = __rt_environment_copy;
  runtime.settings.fog_shadows = false;
  bridge.options.environment = true;
  bridge.options.fog_sky = true;
  constexpr uint32_t REFLECTIONS_SIDE = 128;
  constexpr uint32_t WITHOUT_THEM = 256;
  // This frame's reflection pass read the sky's cube at 128 a side; the frame's second fog draw reads another cube.
  clear_sky();
  runtime.environment_side = REFLECTIONS_SIDE;
  bridge.rt_environment.frame = 20;
  game_sky = large;
  const Drawn beside = draw(20, misty);
  CHECK(holds(beside, misty) && beside.kept && sky_holds(REFLECTIONS_SIDE, 0.25f) && left(20, REFLECTIONS_SIDE));
  game_sky = other;
  CHECK(draw(20, misty, false).kept && sky_holds(REFLECTIONS_SIDE, 0.25f));
  // No reflection pass in this frame (the game's own off).
  clear_sky();
  CHECK(draw(21, misty).kept && sky_holds(WITHOUT_THEM, 0.5f) && left(21, WITHOUT_THEM));
  // The reflections off: the numbers and the cube for the Light Bounce alone; the copy's code made here.
  runtime.settings.reflections = false;
  runtime.settings.light_bounce = true;
  runtime.objects.environment_copy_shader.Reset();
  clear_sky();
  game_sky = large;
  const Drawn alone = draw(22, clear);
  CHECK(holds(alone, clear) && alone.kept && sky_holds(WITHOUT_THEM, 0.25f) && left(22, WITHOUT_THEM));
  clear_sky();
  game_sky = smallest;
  CHECK(draw(23, misty).kept && sky_holds(WITHOUT_THEM, 0.75f) && left(23, WITHOUT_THEM));
  // A side that does not divide: the numbers stand, no cube, the last one's frame stays (it grows old by itself), said once.
  clear_sky();
  game_sky = undivided;
  CHECK(holds(draw(24, misty), misty) && holds(draw(25, clear), clear) && sky_holds(0, 0.f) && left(23, WITHOUT_THEM) && undivided_logged == 1);
  // Without the slices; with the row off, the numbers there for real torches; for a host without the numbers' code.
  game_sky = large;
  bridge.options.fog_sky = false;
  CHECK(holds(draw(26, misty), misty) && sky_holds(0, 0.f));
  bridge.options.fog_sky = true;
  runtime.settings.reflection_fog = false;
  CHECK(untouched(draw(27, misty)) && sky_holds(0, 0.f));
  core::internal::torch_real_wanted.store(true);
  bridge.reconstructing = true;
  bridge.options.torch_di = true;
  CHECK(holds(draw(28, misty), misty) && sky_holds(0, 0.f));
  core::internal::torch_real_wanted.store(false);
  runtime.settings.reflection_fog = true;
  core::internal::host.fog_numbers = {};
  CHECK(untouched(draw(29, misty)) && sky_holds(0, 0.f) && left(23, WITHOUT_THEM));
  std::puts("6 the fog's cube at a frame's first fog draw, at the reflections' side or at 256 without them; none where nobody reads it");

  core::internal::host.fog_numbers = __rt_fog_numbers;
  constexpr UINT SKY_SIDE = 128;
  constexpr UINT FOG_SIDE = 512;
  const ComPtr<ID3D11ShaderResourceView> sky_cube = cube(SKY_SIDE, 0.0625f);
  const ComPtr<ID3D11ShaderResourceView> bare_cube = cube(FOG_SIDE, 0.25f);
  const ComPtr<ID3D11ShaderResourceView> new_bare_cube = cube(FOG_SIDE, 0.375f);
  CHECK(sky_cube && bare_cube && new_bare_cube);
  // The game draws a cube anew.
  const auto redraw = [&](const ComPtr<ID3D11ShaderResourceView>& view, UINT side, float level) {
    ComPtr<ID3D11Resource> drawn;
    view->GetResource(&drawn);
    for (UINT face = 0; face < FACES; ++face) {
      const float of_face = level * static_cast<float>(face + 1);
      const std::vector<Float4> texels(size_t{side} * side, Float4{of_face, 2.f * of_face, 4.f * of_face, 0.f});
      immediate->UpdateSubresource(drawn.Get(), face, nullptr, texels.data(), side * static_cast<UINT>(sizeof(Float4)), 0);
    }
  };
  // The sun's draw of `frame`, or the reflection pass behind it.
  const auto copy_sky = [&](uint64_t frame) {
    const std::unique_lock lock(runtime.mutex);
    runtime.frame = frame;
    return core::internal::CopySkyCube(immediate.Get(), sky_cube.Get()) == SKY_SIDE;
  };
  const auto copies = [&](uint32_t since) { return runtime.environment_count - since; };
  bridge.rt_environment.frame = UINT64_MAX;
  runtime.settings.light_bounce = true;
  game_sky = bare_cube;
  clear_sky();
  uint32_t since = runtime.environment_count;
  CHECK(copy_sky(40) && both_hold(SKY_SIDE, 0.0625f, 0, 0.f) && copies(since) == 1);  // the battle's first frame: no fog draw yet
  CHECK(draw(40, misty).kept && both_hold(SKY_SIDE, 0.0625f, SKY_SIDE, 0.25f) && left(40, SKY_SIDE) && copies(since) == 2);
  // Both cubes drawn anew in front of the next sun draw: both are in its copy, and the fog's draw behind it leaves them.
  redraw(sky_cube, SKY_SIDE, 0.125f);
  redraw(bare_cube, FOG_SIDE, 0.5f);
  clear_sky();
  since = runtime.environment_count;
  CHECK(copy_sky(41) && both_hold(SKY_SIDE, 0.125f, SKY_SIDE, 0.5f) && left(41, SKY_SIDE) && copies(since) == 2);
  clear_sky();
  CHECK(copy_sky(41) && draw(41, misty).kept && sky_holds(0, 0.f) && copies(since) == 2);
  // Between the sun's draw and the reflection pass (rt_scene.hpp OnSkyDomeDraw takes the copy's mark back): that pass copies both again.
  since = runtime.environment_count;
  CHECK(copy_sky(42));
  redraw(sky_cube, SKY_SIDE, 0.75f);
  redraw(bare_cube, FOG_SIDE, 0.875f);
  bridge.rt_environment.frame = UINT64_MAX;
  clear_sky();
  CHECK(copy_sky(42) && draw(42, misty).kept && both_hold(SKY_SIDE, 0.75f, SKY_SIDE, 0.875f) && copies(since) == 4);
  // The fog reads a cube made anew: known from its draw on, copied there, and with the sky's from the next frame on.
  since = runtime.environment_count;
  CHECK(copy_sky(43));
  game_sky = new_bare_cube;
  clear_sky();
  CHECK(draw(43, misty).kept && sky_holds(SKY_SIDE, 0.375f) && left(43, SKY_SIDE) && copies(since) == 3);
  clear_sky();
  since = runtime.environment_count;
  CHECK(copy_sky(44) && draw(44, misty).kept && both_hold(SKY_SIDE, 0.75f, SKY_SIDE, 0.375f) && copies(since) == 2);
  // A frame without a sun draw and without a reflection pass: the fog's own copy, at the battles' side.
  clear_sky();
  since = runtime.environment_count;
  CHECK(draw(45, misty).kept && sky_holds(WITHOUT_THEM, 0.375f) && left(45, WITHOUT_THEM) && copies(since) == 1);
  // No fog drawn in frame 46: its cube comes with that frame's sky, beside the numbers of the frame before, and no longer with the next one's.
  clear_sky();
  CHECK(copy_sky(46) && both_hold(SKY_SIDE, 0.75f, SKY_SIDE, 0.375f));
  clear_sky();
  since = runtime.environment_count;
  CHECK(copy_sky(47) && both_hold(SKY_SIDE, 0.75f, 0, 0.f) && copies(since) == 1);
  // The row turned off behind a fog draw.
  CHECK(draw(47, misty).kept);
  runtime.settings.reflection_fog = false;
  clear_sky();
  CHECK(copy_sky(48) && both_hold(SKY_SIDE, 0.75f, 0, 0.f));
  runtime.settings.reflection_fog = true;
  std::puts("7 the fog's cube and the sky's are of one moment, two copies a frame; a new cube and a frame without the sky's copy get theirs at the fog's draw");
  std::puts("PASS");
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), 0);  // the module's statics outlive the mocks: no teardown
}
