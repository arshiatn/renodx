/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <windows.h>

#include <shlobj_core.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#pragma comment(lib, "shell32.lib")

// The in-game Shadows and SSAO switches of Divinity: Original Sin EE and of Divinity: Original Sin 2 DE, for the rays' own
// shadows and AO: with one off the game draws no mask or AO, and a switch in its lighting pass's b0 (shaderProperties) leaves
// the texture unread, so the rays' result would never be seen. Shadows off is asked of the game's settings file: a level
// whose sun casts no shadow draws no mask either, and there the game's look stays while in-game Shadows is on. With it off
// nothing tells such a level apart (Divinity: Original Sin EE's w is both, EoCApp.exe 0x14081B6E0): the rays' shadows then.
// SSAO off the same, for a level without AO of its own.
namespace divinity::game_switches {

using Microsoft::WRL::ComPtr;

// How often a changed settings file is looked for.
constexpr ULONGLONG CHECK_MILLISECONDS = 1000;

struct State {
  std::filesystem::path file;  // graphicSettings.lsx (empty: not yet looked for)
  std::filesystem::file_time_type written = {};
  ULONGLONG checked = 0;
  bool shadows_off = false;
  bool occlusion_off = false;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Buffer> ones;       // 16 bytes of 1.f
  ComPtr<ID3D11Buffer> composed;   // the pass's constants with the ones laid over them
  ComPtr<ID3D11Buffer> constants;  // the same as a constant buffer
};
static State state;  // the game's drawing thread's

// `key` stands in graphicSettings.lsx (`text`) with the value 0; false where it isn't found.
inline bool IsOff(std::string_view text, std::string_view key) {
  constexpr std::string_view VALUE = "id=\"Value\" value=\"";
  const size_t entry = text.find("\"MapKey\" value=\"" + std::string(key) + "\"");
  if (entry == std::string_view::npos) return false;
  const size_t value = text.find(VALUE, entry);
  return value != std::string_view::npos && value < text.find("\"MapKey\"", entry + 1) && text.substr(value + VALUE.size(), 2) == "0\"";
}

// In-game Shadows are off by the settings file in Documents\Larian Studios\`folder`, read again when it was written.
inline bool ShadowsOff(const wchar_t* folder) {
  const ULONGLONG now = GetTickCount64();
  if (state.checked != 0 && now - state.checked < CHECK_MILLISECONDS) return state.shadows_off;
  state.checked = now;
  if (state.file.empty()) {
    std::array<wchar_t, MAX_PATH> documents = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents.data()))) return false;
    state.file = std::filesystem::path(documents.data()) / L"Larian Studios" / folder / L"graphicSettings.lsx";
  }
  std::error_code error;
  const auto written = std::filesystem::last_write_time(state.file, error);
  if (error || written == state.written) return state.shadows_off;
  std::ifstream file(state.file, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  // Empty: the game is writing it; the next look.
  if (text.empty()) return state.shadows_off;
  // Written this moment: the game may still be at it and the file's clock is coarse, so the next look reads it again.
  state.written = std::filesystem::file_time_type::clock::now() - written < std::chrono::seconds(1) ? std::filesystem::file_time_type{} : written;
  state.shadows_off = IsOff(text, "ShadowsEnabled");
  state.occlusion_off = IsOff(text, "SSAOEnabled");
  return state.shadows_off;
}

// The same of in-game SSAO: a level without AO of its own keeps its look too.
inline bool OcclusionOff(const wchar_t* folder) {
  ShadowsOff(folder);
  return state.occlusion_off;
}

// A pass's constants (`own`) with 1.f in each of `ranges` (first byte, bytes; at most 16), the rest the game's; nullptr: none.
inline ID3D11Buffer* WithOnes(ID3D11DeviceContext* context, ID3D11Buffer* own, std::span<const std::array<UINT, 2>> ranges) {
  D3D11_BUFFER_DESC own_desc = {};
  own->GetDesc(&own_desc);
  D3D11_BUFFER_DESC desc = {};
  if (state.constants) state.constants->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (state.device != device || desc.ByteWidth != own_desc.ByteWidth) {
    state.device = device;
    state.constants.Reset();
    constexpr std::array<float, 4> ONES = {1.f, 1.f, 1.f, 1.f};
    const D3D11_SUBRESOURCE_DATA ones_data = {.pSysMem = ONES.data()};
    // Constant buffers take whole copies only: the parts go into a plain buffer first.
    const D3D11_BUFFER_DESC ones_desc = {.ByteWidth = sizeof(ONES), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_BUFFER_DESC composed_desc = {.ByteWidth = own_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = own_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&ones_desc, &ones_data, state.ones.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&composed_desc, nullptr, state.composed.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&constants_desc, nullptr, state.constants.ReleaseAndGetAddressOf()))) {
      return nullptr;
    }
  }
  context->CopyResource(state.composed.Get(), own);
  for (const auto& [first, bytes] : ranges) {
    const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(state.composed.Get(), 0, first, 0, 0, state.ones.Get(), 0, &box);
  }
  context->CopyResource(state.constants.Get(), state.composed.Get());
  return state.constants.Get();
}

// The game's device is going away: the buffers on it with it.
inline void OnDestroyDevice() {
  state.device.Reset();
  state.ones.Reset();
  state.composed.Reset();
  state.constants.Reset();
}

}  // namespace divinity::game_switches
