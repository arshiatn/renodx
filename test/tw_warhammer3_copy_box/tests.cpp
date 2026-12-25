/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Warhammer III's copy of the finished frame (addon.cpp aa_target::OnCopyTextureRegion) with a source box, on the GPU:
 * the add-on puts its own 16-bit picture into the back buffer instead of the game's 8-bit one.
 *  ReShade 6.9 (d3d11_device_context.cpp CopySubresourceRegion) hands a destination box over with every source box; one
 *  at the origin is still the whole-target copy ("6.9 form": fails when any destination box is refused).
 *  Controls: a destination box elsewhere, a source box smaller than the picture and other subresources stay the game's.
 * Run by run.ps1; exit code 0 when every check holds.
 */

#include <array>
#include <cstdint>
#include <cstdio>

#include "../no_dialogs.hpp"
#include "../tw_device.hpp"

#include "src/games/twwarhammer3/addon.cpp"
#include "../tw_sampler_lifetime/mock_reshade.hpp"

// The ReShade exports the utilities call (no ReShade in this process).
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

int main() {
  using Microsoft::WRL::ComPtr;
  using reshade::api::subresource_box;
  constexpr int32_t WIDTH = 64;
  constexpr int32_t HEIGHT = 48;

  renodx::utils::resource::upgrade::Use(DLL_PROCESS_ATTACH);  // the handler asks its records for a clone of the target
  mock::Device device;
  mock::CommandList commands;
  const auto adapter = tw_test::Adapter();
  if (adapter == nullptr
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0u, nullptr, 0u, D3D11_SDK_VERSION, &device.native, nullptr, &commands.native))) {
    std::printf("FAIL no D3D11 device\n");
    return 1;
  }
  commands.owner = &device;

  D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH,
      .Height = HEIGHT,
      .MipLevels = 1u,
      .ArraySize = 1u,
      .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
      .SampleDesc = {.Count = 1u},
      .BindFlags = D3D11_BIND_RENDER_TARGET,
  };
  ComPtr<ID3D11Texture2D> source;
  ComPtr<ID3D11Texture2D> dest;
  ComPtr<ID3D11Texture2D> read_back;
  ComPtr<ID3D11RenderTargetView> dest_view;
  bool made = SUCCEEDED(device.native->CreateTexture2D(&desc, nullptr, &source));
  desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
  made = made && SUCCEEDED(device.native->CreateTexture2D(&desc, nullptr, &dest));
  made = made && SUCCEEDED(device.native->CreateRenderTargetView(dest.Get(), nullptr, &dest_view));
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0u;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  made = made && SUCCEEDED(device.native->CreateTexture2D(&desc, nullptr, &read_back));
  made = made && aa_target::Ensure(device.native.Get(), WIDTH, HEIGHT);
  if (!made) {
    std::printf("FAIL textures\n");
    return 1;
  }
  constexpr std::array<float, 4> OURS = {1.f, 1.f, 1.f, 1.f};
  constexpr std::array<float, 4> BEFORE = {};
  constexpr uint64_t OURS_TEXEL = 0x3C003C003C003C00u;  // 1.0 four times, half floats
  commands.native->ClearRenderTargetView(aa_target::data.rtv, OURS.data());

  int failures = 0;
  const auto check = [&](const char* label, bool expected, const subresource_box* source_box, const subresource_box* dest_box,
                         uint32_t source_subresource = 0u, uint32_t dest_subresource = 0u) {
    commands.native->ClearRenderTargetView(dest_view.Get(), BEFORE.data());
    aa_target::game_target = reinterpret_cast<uintptr_t>(source.Get());
    aa_target::valid = true;
    const bool replaced = aa_target::OnCopyTextureRegion(
        &commands, {reinterpret_cast<uint64_t>(source.Get())}, source_subresource, source_box, {reinterpret_cast<uint64_t>(dest.Get())},
        dest_subresource, dest_box, reshade::api::filter_mode::min_mag_mip_point);
    commands.native->CopyResource(read_back.Get(), dest.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(commands.native->Map(read_back.Get(), 0u, D3D11_MAP_READ, 0u, &mapped))) {
      std::printf("FAIL %s: map\n", label);
      ++failures;
      return;
    }
    int ours = 0;
    for (int32_t y = 0; y < HEIGHT; ++y) {
      const auto* row = reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch));
      ours += static_cast<int>(std::count(row, row + WIDTH, OURS_TEXEL));
    }
    commands.native->Unmap(read_back.Get(), 0u);
    const bool passed = replaced == expected && ours == (expected ? WIDTH * HEIGHT : 0);
    std::printf("%s %s: %s, %d of %d pixels ours\n", passed ? "PASS" : "FAIL", label, replaced ? "replaced" : "the game's", ours, WIDTH * HEIGHT);
    failures += passed ? 0 : 1;
  };

  const subresource_box whole = {.left = 0, .top = 0, .front = 0, .right = WIDTH, .bottom = HEIGHT, .back = 1};
  const subresource_box moved = {.left = 8, .top = 0, .front = 0, .right = WIDTH + 8, .bottom = HEIGHT, .back = 1};
  const subresource_box lower = {.left = 0, .top = 8, .front = 0, .right = WIDTH, .bottom = HEIGHT + 8, .back = 1};
  const subresource_box half = {.left = 0, .top = 0, .front = 0, .right = WIDTH / 2, .bottom = HEIGHT, .back = 1};
  check("6.9 form: source box and destination box at the origin", true, &whole, &whole);
  check("6.8 form: source box alone", true, &whole, nullptr);
  check("no box", true, nullptr, nullptr);
  check("destination box 8 pixels to the right", false, &whole, &moved);
  check("destination box 8 pixels down", false, &whole, &lower);
  check("half the picture", false, &half, &half);
  check("another source subresource", false, &whole, &whole, 1u, 0u);
  check("another destination subresource", false, &whole, &whole, 0u, 1u);

  {
    const std::scoped_lock lock(aa_target::mutex);
    aa_target::Release();
  }
  std::printf("%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
