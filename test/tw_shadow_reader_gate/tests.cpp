// W7 (d_g1_forward_shadow_1218.md rev 2.1, M-A): rt_scene's shadow reader binds with ReShade's command list mocked
// (bindings only, nothing drawn). Every draw runs the registration InstallShadowReaders made for its pixel shader (its
// draw-indexed callback, invoked as command_action's RunCallbacks invokes one): Attila 64's G1 readers (installed with
// main_view_only by forward_shadows::Install, as addon.cpp does) take t49 / t50 / b9 in the main view alone; a
// registration without the flag (the particles' PARTICLE_SHADOW_READERS, the other add-ons' SHADOW_READER_SHADERS) binds
// as before.
// 0. Which rows have one (R-2041 step 5): the 2 battle waters and the campaign's 9 seas; none of a unit, a leaf, a battle
//    sea, the campaign's lake or a river, nor the two rows that are not sun-lit. RENODX_TW_FORWARD_SHADOWS=all: every
//    sun-lit row of the census; =0: the four of before, 82C6EE8B none. The test runs once for each value (run.ps1). Must
//    fail: a list that holds the unit, one that lacks 370647E9 (run.ps1 -Fault).
// 1. A G1 draw in the main viewport (the render size): t49 the occlusion, t50 the tint, b9 the lights.
// 2. A G1 draw outside it (Particle Resolution Half's viewport; after the tone mapper): t49, t50, b9 null.
//    Must fail: the same draw on a reader registered without the flag (the form before S4) gets the occlusion view.
// 3. A particle reader under Particle Resolution Half (registered without the flag) keeps t49.
//    Must fail: a reader registered with the flag (the gate on a particle) gets t49 null.
// 4. Without the anti-aliasing module (no render size) a G1 draw binds: every draw is the main view's.
// Each draw runs exactly one registration, and none skips the game's draw.
// tests.exe
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string_view>

#include "../tw_device.hpp"
#include "src/games/twattila/forward_shadows.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Shadow reader gate test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// Their hashes here, not from the lists under test.
constexpr uint32_t G1_READER = 0xC9FBACCB;
constexpr std::array<uint32_t, 2> BATTLE_READERS = {0xC9FBACCB, 0x2E9F5935};
constexpr std::array<uint32_t, 9> SEA_READERS = {0x05A111E1, 0x82C6EE8B, 0x875E02F2, 0xA8168F0C, 0xF16834C6,
                                                 0xE928D4B8, 0x370647E9, 0x450F6992, 0xA140EFBA};
// A unit, a leaf (OIT), a battle sea, the campaign's lake and its three rivers.
constexpr std::array<uint32_t, 7> UNBOUND_ROWS = {0x111335DF, 0x6FB93650, 0x2BD86A89, 0x197D701E, 0x179AFACB, 0x1B25BD46, 0x8A7CEE80};
constexpr uint32_t PARTICLE_READER = core::PARTICLE_SHADOW_READERS[0];
// [OURS] The controls' readers, no game's: every registration of a hash runs on its draw (command_action's RunCallbacks),
// so a G1 or particle hash cannot also carry the other form (its draw would run both). One registered without the flag
// (the form before S4, as the other add-ons'), one with it (the gate on a particle): design W7's two must-fails, each on
// its own hash.
constexpr std::array<uint32_t, 1> UNGATED_CONTROL = {0x0C0170A1};
constexpr std::array<uint32_t, 1> GATED_CONTROL = {0x0C0170A2};

static ComPtr<ID3D11ShaderResourceView> View(ID3D11Device* device) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) return {};
  return view;
}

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

  const auto occlusion = View(device.Get());
  const auto tint = View(device.Get());
  const auto game_view = View(device.Get());  // the game's at t49 / t50 before the draw
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> lights;
  ComPtr<ID3D11Buffer> game_buffer;
  CHECK(occlusion && tint && game_view && SUCCEEDED(device->CreateBuffer(&buffer_desc, nullptr, &lights))
        && SUCCEEDED(device->CreateBuffer(&buffer_desc, nullptr, &game_buffer)));
  auto& runtime = core::internal::runtime;
  core::internal::active.store(true);
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings.shadows_only = true;
    runtime.settings.coloured_shadows = true;
    runtime.frame = 7;
    runtime.occlusion_frame = 7;
    runtime.traced_frame = 7;
    runtime.lights_traced = true;
    runtime.objects.occlusion_srv = occlusion;
    runtime.objects.light_constants = lights;
  }
  twattila::dlaa_bridge::bridge.rt_tint.srv = tint;
  twattila::frame_history::render_width.store(WIDTH);
  twattila::frame_history::render_height.store(HEIGHT);

  // As addon.cpp installs them (Attila 64), with the two controls.
  twattila::forward_shadows::Install();
  core::InstallShadowReaders(core::PARTICLE_SHADOW_READERS);
  core::InstallShadowReaders(UNGATED_CONTROL);
  core::InstallShadowReaders(GATED_CONTROL, true);
  CHECK(action::internal::shared.data != nullptr);

  struct Bound {
    ID3D11ShaderResourceView* occlusion = nullptr;
    ID3D11ShaderResourceView* tint = nullptr;
    ID3D11Buffer* lights = nullptr;
    uint32_t registrations = 0;  // the draw-indexed registrations run
    bool bypass = false;         // one skipped the game's draw
  };
  // A draw of `shader_hash` at `width` x `height` after the game bound its own views and buffer: its registrations run,
  // then what they left at t49, t50 and b9.
  const auto draw = [&](uint32_t shader_hash, UINT width, UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    immediate->RSSetViewports(1, &viewport);
    ID3D11ShaderResourceView* const views[2] = {game_view.Get(), game_view.Get()};
    immediate->PSSetShaderResources(49, 2, views);
    immediate->PSSetConstantBuffers(9, 1, game_buffer.GetAddressOf());
    action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = {.index_count = 48, .instance_count = 1}};
    Bound bound;
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(shader_hash, [&](const auto& entry) {
      const auto& [hash, registrations] = entry;
      for (const auto& registration : registrations) {
        if ((registration.command_types & action::COMMAND_TYPE_DRAW_INDEXED) == 0u) continue;
        action::CallbackResult<action::CommandContext<action::DrawIndexedArguments>> result = {};
        registration.invoke(&command, registration.callback_data, &result);
        bound.bypass = bound.bypass || result.bypass;
        ++bound.registrations;
      }
    });
    ComPtr<ID3D11ShaderResourceView> at_49;
    ComPtr<ID3D11ShaderResourceView> at_50;
    ComPtr<ID3D11Buffer> at_9;
    immediate->PSGetShaderResources(49, 1, at_49.GetAddressOf());
    immediate->PSGetShaderResources(50, 1, at_50.GetAddressOf());
    immediate->PSGetConstantBuffers(9, 1, at_9.GetAddressOf());
    bound.occlusion = at_49.Get();
    bound.tint = at_50.Get();
    bound.lights = at_9.Get();
    return bound;
  };
  const auto ran_once = [](const Bound& bound) { return bound.registrations == 1 && !bound.bypass; };

  // 0. The rows with a registration, by the switch.
  {
    std::array<char, 8> value = {};
    GetEnvironmentVariableA("RENODX_TW_FORWARD_SHADOWS", value.data(), static_cast<DWORD>(value.size()));
    const std::string_view arm(value.data());
    const auto taken = [&](uint32_t hash) {
      const Bound main_view = draw(hash, WIDTH, HEIGHT);
      const Bound half = draw(hash, WIDTH / 2, HEIGHT / 2);
      twattila::frame_history::tonemapped.store(true);
      const Bound after_tonemap = draw(hash, WIDTH, HEIGHT);
      twattila::frame_history::tonemapped.store(false);
      return ran_once(main_view) && main_view.occlusion == occlusion.Get() && main_view.tint == tint.Get() && ran_once(half)
             && half.occlusion == nullptr && ran_once(after_tonemap) && after_tonemap.occlusion == nullptr;
    };
    const auto untouched = [&](uint32_t hash) {
      const Bound bound = draw(hash, WIDTH, HEIGHT);
      return bound.registrations == 0 && bound.occlusion == game_view.Get();
    };
    for (const uint32_t hash : BATTLE_READERS) CHECK(taken(hash));
    for (const uint32_t hash : SEA_READERS) {
      const bool wanted = arm != "0" || hash == 0x05A111E1 || hash == 0x450F6992;
      if (!(wanted ? taken(hash) : untouched(hash))) {
        std::printf("FAIL: campaign sea %08X is %s\n", hash, wanted ? "not bound in the main view alone" : "bound");
        return 1;
      }
    }
    for (const uint32_t hash : UNBOUND_ROWS) {
      if (!(arm == "all" ? taken(hash) : untouched(hash))) {
        std::printf("FAIL: %08X is %s\n", hash, arm == "all" ? "not bound in the main view alone" : "bound");
        return 1;
      }
    }
    uint32_t bound_rows = 0;
    for (const auto& row : twattila::forward_census::FORWARD_ROWS) bound_rows += untouched(row.hash) ? 0 : 1;
    CHECK(bound_rows == (arm == "all" ? 2039u : arm == "0" ? 4u : 11u));
    std::printf("0 switch '%s': %u rows of the census take t49, in the main view alone\n", value.data(), bound_rows);
  }

  // 1. The main viewport.
  const Bound main_view = draw(G1_READER, WIDTH, HEIGHT);
  CHECK(ran_once(main_view) && main_view.occlusion == occlusion.Get() && main_view.tint == tint.Get() && main_view.lights == lights.Get());
  std::printf("1 G1 draw in the main viewport: t49 the occlusion, t50 the tint, b9 the lights\n");

  // 2. Outside it: Particle Resolution Half's viewport, then the main size after the tone mapper.
  const Bound half = draw(G1_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(half) && half.occlusion == nullptr && half.tint == nullptr && half.lights == nullptr);
  twattila::frame_history::tonemapped.store(true);
  const Bound after_tonemap = draw(G1_READER, WIDTH, HEIGHT);
  twattila::frame_history::tonemapped.store(false);
  CHECK(ran_once(after_tonemap) && after_tonemap.occlusion == nullptr && after_tonemap.tint == nullptr && after_tonemap.lights == nullptr);
  // Must fail: registered without the flag (before S4), the same draw gets the occlusion view.
  const Bound ungated = draw(UNGATED_CONTROL[0], WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(ungated) && ungated.occlusion == occlusion.Get());
  std::printf("2 G1 draw at half the render size and after the tone mapper: t49, t50, b9 null; CONTROL registered without the flag: the occlusion at t49\n");

  // 3. A particle reader under Particle Resolution Half (registered without the flag) keeps t49; with the flag, null.
  const Bound particle = draw(PARTICLE_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(particle) && particle.occlusion == occlusion.Get() && particle.tint == tint.Get() && particle.lights == lights.Get());
  const Bound particle_gated = draw(GATED_CONTROL[0], WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(particle_gated) && particle_gated.occlusion == nullptr);
  std::printf("3 particle reader at half the render size: t49 kept; CONTROL registered with the flag: t49 null\n");

  // 4. No render size (the anti-aliasing module off): every draw is the main view's.
  twattila::frame_history::render_width.store(0);
  const Bound no_module = draw(G1_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(no_module) && no_module.occlusion == occlusion.Get());
  std::printf("4 G1 draw without the anti-aliasing module: t49 the occlusion\n");

  {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects.occlusion_srv.Reset();
    runtime.objects.light_constants.Reset();
  }
  twattila::dlaa_bridge::bridge.rt_tint.srv.Reset();
  std::printf("PASS\n");
  return 0;
}
