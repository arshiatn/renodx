/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <utility>

// The sun's shadow in the game's own shaders, what the add-on (addon.cpp) and its test (test/tw_warhammer3_shaders) share.
namespace twwarhammer3::sun_shadows {

// The sun's mask (fx_screen_space_shadows), drawn before the sun: with the cascades, and the build of the in-game shadows off
// (clouds, the terrain's map and the contact march alone). `constants_slot`: its sss constants'.
struct Mask {
  uint32_t shader_hash = 0;
  UINT constants_slot = 0;
};
constexpr std::array<Mask, 2> MASKS = {{
    {.shader_hash = 0xE6BCBA8A, .constants_slot = 3},
    {.shader_hash = 0xF09472EC, .constants_slot = 2},
}};

// The cascades' array, by its description (twattila::rt_scene::Host::cascade_target): 4096 x 4096 [4] R32_TYPELESS at the highest
// Shadows in every recording. The mask compares with four splits but takes their number from its constants (E6BCBA8A: cb1[33].w), so
// a lower Shadows may have fewer maps. The interface's small views, which the same shaders draw, are no arrays.
// [OURS: the game names no rule. The number of splits is in its constants (E6BCBA8A cb1[33].w, 18A84893 cb2[33].w), not in the map.]
constexpr bool CascadeMaps(const D3D11_TEXTURE2D_DESC& desc) {
  return desc.ArraySize >= 2 && desc.ArraySize <= 4 && desc.Width == desc.Height
         && (desc.Format == DXGI_FORMAT_R32_TYPELESS || desc.Format == DXGI_FORMAT_R24G8_TYPELESS || desc.Format == DXGI_FORMAT_R16_TYPELESS);
}

// The mask without its contact march: its sss constants as a copy with sss_screen_space_shadows_enabled (byte 28) 0, the game
// with its in-game screen-space shadows off.
struct MarchOff {
  Microsoft::WRL::ComPtr<ID3D11Buffer> copy;
  Microsoft::WRL::ComPtr<ID3D11Buffer> zeros;
  Microsoft::WRL::ComPtr<ID3D11Buffer> game;
  UINT slot = 0;

  // Whether the copy is bound; PutBack then binds the game's again.
  bool Bind(ID3D11DeviceContext* native, UINT constants_slot) {
    constexpr UINT MARCH_OFFSET = 28;
    slot = constants_slot;
    native->PSGetConstantBuffers(slot, 1, game.ReleaseAndGetAddressOf());
    D3D11_BUFFER_DESC desc = {};
    if (game) {
      game->GetDesc(&desc);
    }
    if (desc.ByteWidth < MARCH_OFFSET + sizeof(uint32_t)) {
      game.Reset();
      return false;
    }
    D3D11_BUFFER_DESC copy_desc = {};
    if (copy) {
      copy->GetDesc(&copy_desc);
    }
    if (copy_desc.ByteWidth != desc.ByteWidth || !zeros) {
      Microsoft::WRL::ComPtr<ID3D11Device> device;
      native->GetDevice(device.GetAddressOf());
      constexpr std::array<uint32_t, 4> ZEROS = {};
      const D3D11_BUFFER_DESC new_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_BUFFER_DESC zeros_desc = {.ByteWidth = sizeof(ZEROS), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA zeros_data = {.pSysMem = ZEROS.data()};
      if (FAILED(device->CreateBuffer(&new_desc, nullptr, copy.ReleaseAndGetAddressOf()))
          || FAILED(device->CreateBuffer(&zeros_desc, &zeros_data, zeros.ReleaseAndGetAddressOf()))) {
        copy.Reset();
        game.Reset();
        return false;
      }
    }
    // A constant buffer takes no update of a part: the game's whole, then the flag from the buffer of zeros.
    native->CopyResource(copy.Get(), game.Get());
    const D3D11_BOX flag = {.left = 0, .top = 0, .front = 0, .right = sizeof(uint32_t), .bottom = 1, .back = 1};
    native->CopySubresourceRegion(copy.Get(), 0, MARCH_OFFSET, 0, 0, zeros.Get(), 0, &flag);
    native->PSSetConstantBuffers(slot, 1, copy.GetAddressOf());
    return true;
  }

  void PutBack(ID3D11DeviceContext* native) {
    native->PSSetConstantBuffers(slot, 1, game.GetAddressOf());
    game.Reset();
  }
};

// F9F8CE80, the sun light shader of 18A84893 (skin on or off) without its cascades: its reads of the sun's colour in code order
// (screen_space_shadows::SunRead). The first and the fourth are the environment light's share in the shadow, which 18A84893
// takes with the whole sun; the others are the light itself.
constexpr std::array<std::pair<uint8_t, float>, 6> F9F8CE80_READS = {{{0, 0.f}, {1, 0.f}, {1, 0.f}, {0, 0.f}, {1, 0.f}, {1, 0.f}}};

}  // namespace twwarhammer3::sun_shadows
