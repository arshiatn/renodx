// W7 (d_g1_forward_shadow_1218.md rev 2.1, M-A): rt_scene's shadow reader binds with ReShade's command list mocked, on
// WARP (bindings only). Attila 64's G1 readers (OnMainViewShadowReaderDraw, InstallShadowReaders' main_view_only) take
// t49 / t50 / b9 in the main view alone; every other registration (the particles', the other add-ons') binds as before.
// 1. A G1 draw in the main viewport (the render size): t49 the occlusion, t50 the tint, b9 the lights.
// 2. A G1 draw outside it (Particle Resolution Half's viewport; after the tone mapper): t49, t50, b9 null.
//    Must fail: the same draw through OnShadowReaderDraw (without S4) gets the occlusion view.
// 3. A particle reader under Particle Resolution Half (OnShadowReaderDraw, the registration without the flag) keeps t49.
//    Must fail: the gate applied to it nulls t49.
// 4. Without the anti-aliasing module (no render size) a G1 draw binds: every draw is the main view's.
// tests.exe
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>

#include "../tw_device.hpp"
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
  // WARP: the test reads bindings back, it draws nothing.
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter(true).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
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

  struct Bound {
    ID3D11ShaderResourceView* occlusion = nullptr;
    ID3D11ShaderResourceView* tint = nullptr;
    ID3D11Buffer* lights = nullptr;
  };
  // A draw at `width` x `height` after the game bound its own views and buffer; what the hook left at t49, t50 and b9.
  const auto draw = [&](bool gate, UINT width, UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    immediate->RSSetViewports(1, &viewport);
    ID3D11ShaderResourceView* const views[2] = {game_view.Get(), game_view.Get()};
    immediate->PSSetShaderResources(49, 2, views);
    immediate->PSSetConstantBuffers(9, 1, game_buffer.GetAddressOf());
    action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = {.index_count = 48, .instance_count = 1}};
    const auto result = gate ? core::OnMainViewShadowReaderDraw(command) : core::OnShadowReaderDraw(command);
    (void)result;
    ComPtr<ID3D11ShaderResourceView> at_49;
    ComPtr<ID3D11ShaderResourceView> at_50;
    ComPtr<ID3D11Buffer> at_9;
    immediate->PSGetShaderResources(49, 1, at_49.GetAddressOf());
    immediate->PSGetShaderResources(50, 1, at_50.GetAddressOf());
    immediate->PSGetConstantBuffers(9, 1, at_9.GetAddressOf());
    return Bound{.occlusion = at_49.Get(), .tint = at_50.Get(), .lights = at_9.Get()};
  };

  // 1. The main viewport.
  const Bound main_view = draw(true, WIDTH, HEIGHT);
  CHECK(main_view.occlusion == occlusion.Get() && main_view.tint == tint.Get() && main_view.lights == lights.Get());
  std::printf("1 G1 draw in the main viewport: t49 the occlusion, t50 the tint, b9 the lights\n");

  // 2. Outside it: Particle Resolution Half's viewport, then the main size after the tone mapper.
  const Bound half = draw(true, WIDTH / 2, HEIGHT / 2);
  CHECK(half.occlusion == nullptr && half.tint == nullptr && half.lights == nullptr);
  twattila::frame_history::tonemapped.store(true);
  const Bound after_tonemap = draw(true, WIDTH, HEIGHT);
  twattila::frame_history::tonemapped.store(false);
  CHECK(after_tonemap.occlusion == nullptr && after_tonemap.tint == nullptr && after_tonemap.lights == nullptr);
  // Must fail: without S4 the same draw gets the occlusion view.
  const Bound ungated = draw(false, WIDTH / 2, HEIGHT / 2);
  CHECK(ungated.occlusion == occlusion.Get());
  std::printf("2 G1 draw at half the render size and after the tone mapper: t49, t50, b9 null; CONTROL without S4: the occlusion at t49\n");

  // 3. A particle reader under Particle Resolution Half (registered without the flag) keeps t49; the gate on it nulls it.
  const Bound particle = draw(false, WIDTH / 2, HEIGHT / 2);
  CHECK(particle.occlusion == occlusion.Get() && particle.tint == tint.Get() && particle.lights == lights.Get());
  const Bound particle_gated = draw(true, WIDTH / 2, HEIGHT / 2);
  CHECK(particle_gated.occlusion == nullptr);
  std::printf("3 particle reader at half the render size: t49 kept; CONTROL with the gate: t49 null\n");

  // 4. No render size (the anti-aliasing module off): every draw is the main view's.
  twattila::frame_history::render_width.store(0);
  const Bound no_module = draw(true, WIDTH / 2, HEIGHT / 2);
  CHECK(no_module.occlusion == occlusion.Get());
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
