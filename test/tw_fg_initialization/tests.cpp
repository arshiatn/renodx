#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>

#include "../tw_device.hpp"
#include "src/games/twattila/frame_generation.hpp"
// utils/settings.hpp declares the add-on's NAME (addon.cpp defines it): the test exe's own.
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX FG Initialization Test";
static int log_lines = 0;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) { ++log_lines; }
using Microsoft::WRL::ComPtr;
namespace fg = twattila::frame_generation::internal;
// The hook R.U.S.E.'s add-on puts into the same slot before frame generation's.
static fg::PresentFunction below_original = nullptr;
static HRESULT STDMETHODCALLTYPE BelowPresent(IDXGISwapChain* chain, UINT interval, UINT flags) { return below_original(chain, interval, flags); }
#define CHECK(x)                                  \
  do {                                            \
    if (!(x)) {                                   \
      std::printf("FAIL %d: %s\n", __LINE__, #x); \
      std::abort();                               \
    }                                             \
  } while (false)
int main() {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  ComPtr<ID3D11Device1> device1;
  CHECK(SUCCEEDED(device.As(&device1)));
  const char* vs = "float4 main(uint id:SV_VertexID):SV_Position{return float4((id==2?3:-1),(id==1?3:-1),0,1);}";
  // 0.502, not 0.5: 0.5 x 255 = 127.5 is an exact UNORM tie (spec: 127 or 128); off it every device gives 128.
  const char* ps = "float4 main():SV_Target{return float4(0.25,0.502,0.75,1);}";
  ComPtr<ID3DBlob> vertex, pixel;
  CHECK(SUCCEEDED(D3DCompile(vs, strlen(vs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex, nullptr)));
  CHECK(SUCCEEDED(D3DCompile(ps, strlen(ps), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &pixel, nullptr)));
  fg::state.vertex_code = {static_cast<const uint8_t*>(vertex->GetBufferPointer()), vertex->GetBufferSize()};
  fg::state.pixel_code = {static_cast<const uint8_t*>(pixel->GetBufferPointer()), pixel->GetBufferSize()};
  fg::state.hdr10_pixel_code = fg::state.pixel_code;
  std::array<float, 4> constants = {};
  fg::state.injection = constants.data();
  fg::state.injection_bytes = sizeof(constants);
  // 4K, the size every GPU test runs at.
  constexpr UINT WIDTH = 3840, HEIGHT = 2160;
  D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target, output;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)));
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  CHECK(SUCCEEDED(device->CreateRenderTargetView(output.Get(), nullptr, &bridge.fg_hudless_rtv)));
  const auto valid_vertex = fg::state.vertex_code;
  const auto valid_pixel = fg::state.pixel_code;
  const uint8_t invalid = 0;
  for (int failure = 0; failure < 4; ++failure) {
    fg::state.objects = {};
    if (failure == 0) fg::state.vertex_code = {&invalid, 1};
    if (failure == 1) fg::state.pixel_code = {&invalid, 1};
    if (failure == 2) fg::state.hdr10_pixel_code = {&invalid, 1};
    if (failure == 3) fg::state.injection_bytes = 0;
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(!fg::state.objects.Ready() && !fg::state.objects.device);
    CHECK(!fg::state.objects.vertex_shader && !fg::state.objects.context_state && !fg::state.objects.sampler);
    fg::state.vertex_code = valid_vertex;
    fg::state.pixel_code = valid_pixel;
    fg::state.hdr10_pixel_code = valid_pixel;
    fg::state.injection_bytes = sizeof(constants);
    // One warning a failure streak, and no creation while it backs off.
    CHECK(log_lines == failure + 1 && fg::state.setup_failed && fg::state.setup_skips == fg::SETUP_RETRY_CALLS);
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(fg::state.setup_skips == fg::SETUP_RETRY_CALLS - 1 && !fg::state.objects.Ready());
    fg::state.setup_skips = 0;
    fg::state.vertex_code = {&invalid, 1};
    CHECK(!fg::DrawHudless(context.Get(), target.Get()));
    CHECK(log_lines == failure + 1);
    fg::state.vertex_code = valid_vertex;
    fg::state.setup_skips = 0;
    CHECK(fg::DrawHudless(context.Get(), target.Get()));
    CHECK(fg::state.objects.Ready() && fg::state.hudless && !fg::state.setup_failed);
  }
  fg::state.scrgb = true;
  CHECK(fg::DrawHudless(context.Get(), target.Get()));
  CHECK(fg::state.hudless && fg::state.objects.scrgb.texture && fg::state.objects.scrgb.srv);
  D3D11_TEXTURE2D_DESC read_desc = desc;
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> readback;
  CHECK(SUCCEEDED(device->CreateTexture2D(&read_desc, nullptr, &readback)));
  context->CopyResource(readback.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  CHECK(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  const auto* color = static_cast<const uint8_t*>(mapped.pData);
  std::printf("scRGB intermediate's pixel: %d %d %d %d\n", color[0], color[1], color[2], color[3]);
  CHECK(color[0] == 64 && color[1] == 128 && color[2] == 191 && color[3] == 255);
  context->Unmap(readback.Get(), 0);
  context->ClearState();
  context->Flush();
  // A back buffer the game made readable (Troy's and Pharaoh's BufferUsage 0x30) as the HUD-less image's source is read
  // in place and kept: the game's ResizeBuffers fails until the swap chain's destroy drops it.
  fg::state.scrgb = false;
  ComPtr<IDXGIFactory1> factory;
  CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
  HWND window = CreateWindowExW(0, L"STATIC", L"tw_fg", WS_OVERLAPPEDWINDOW, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, nullptr, nullptr);
  DXGI_SWAP_CHAIN_DESC chain_desc = {
      .BufferDesc = {.Width = WIDTH, .Height = HEIGHT, .Format = DXGI_FORMAT_R8G8B8A8_UNORM},
      .SampleDesc = {.Count = 1},
      .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT,
      .BufferCount = 2,
      .OutputWindow = window,
      .Windowed = TRUE,
      .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
  };
  ComPtr<IDXGISwapChain> chain;
  CHECK(SUCCEEDED(factory->CreateSwapChain(device.Get(), &chain_desc, &chain)));
  {
    ComPtr<ID3D11Texture2D> back_buffer;
    CHECK(SUCCEEDED(chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))));
    CHECK(fg::DrawHudless(context.Get(), back_buffer.Get()));
    CHECK(fg::state.hudless && fg::state.objects.target.Get() == back_buffer.Get() && fg::state.objects.target_srv);
  }
  context->ClearState();
  context->Flush();
  CHECK(chain->ResizeBuffers(2, WIDTH, HEIGHT, DXGI_FORMAT_UNKNOWN, 0) == DXGI_ERROR_INVALID_CALL);
  fg::OnDestroySwapchain(nullptr, true);
  CHECK(!fg::state.objects.target && !fg::state.objects.target_srv);
  context->Flush();
  CHECK(SUCCEEDED(chain->ResizeBuffers(2, WIDTH, HEIGHT, DXGI_FORMAT_UNKNOWN, 0)));
  // The game's sync interval, for V-Sync with frame generation (R-2322b S2): noted at its real presents alone, and the
  // slot given back.
  void** const present_address = *reinterpret_cast<void***>(chain.Get()) + fg::PRESENT_SLOT;
  void* const dxgi_present = *present_address;
  fg::HookPresent(chain.Get());
  fg::HookPresent(chain.Get());
  CHECK(*present_address == reinterpret_cast<void*>(&fg::PresentNotingInterval) && fg::sync_interval == 0);
  CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 1);
  CHECK(SUCCEEDED(chain->Present(0, DXGI_PRESENT_TEST)) && fg::sync_interval == 1);
  CHECK(SUCCEEDED(chain->Present(0, 0)) && fg::sync_interval == 0);
  fg::game_chain = nullptr;
  CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 0);
  fg::UnhookPresent();
  CHECK(*present_address == dxgi_present && fg::original_present == nullptr && !fg::present_hook_tried);
  // R.U.S.E.: its own hook in the slot first. It cannot leave while frame generation's lies above it; after
  // UnhookPresent it can, and both go in again (a D3D9 Reset, S05 F1).
  renodx::utils::vtable::Slot<fg::PresentFunction> below = {
      .object = chain.Get(), .index = fg::PRESENT_SLOT, .original = &below_original, .replacement = &BelowPresent};
  for (int reset = 0; reset < 2; ++reset) {
    renodx::utils::vtable::Install(&below);
    fg::HookPresent(chain.Get());
    CHECK(*present_address == reinterpret_cast<void*>(&fg::PresentNotingInterval));
    CHECK(SUCCEEDED(chain->Present(1, 0)) && fg::sync_interval == 1);
    bool refused = false;
    try {
      renodx::utils::vtable::Uninstall(&below);
    } catch (const std::exception&) {
      refused = true;
    }
    CHECK(refused && below.installed_address != nullptr);
    fg::UnhookPresent();
    CHECK(*present_address == reinterpret_cast<void*>(&BelowPresent) && !fg::present_hook_tried);
    renodx::utils::vtable::Uninstall(&below);
    CHECK(*present_address == dxgi_present && below.installed_address == nullptr && below_original == nullptr);
  }
  chain.Reset();
  DestroyWindow(window);
  fg::state.objects = {};
  bridge.fg_hudless_rtv.Reset();
  std::puts("PASS: four real setup failures logged once a streak, backoff, same-device retry, successful HUD-less draw and scRGB intermediate, "
            "a kept back buffer dropped before ResizeBuffers, the game's sync interval noted at its own presents, and a hook below "
            "ours (R.U.S.E.'s) that leaves after UnhookPresent alone");
}
