/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The scene's middle grey, for the helper's firefly filter (rt_neeat_host.hpp NeeatView::middle_grey) and the limit of
// Ray Reconstruction's picture (anti_aliasing.hpp RECONSTRUCTION_BRIGHTEST_GREYS): the light the game's tone mapper shows
// as 0.18, black + 0.18 x (white - black) of its two points [NV: RTXPT 303b408 Sample.cpp:2266-2267, ToneMappingPasses.cpp:459
// GetPreExposedGray, 0.18 / the exposure of a tone mapper without a black point]. They are on the card, so they are read a
// few frames late, without waiting [NV: ToneMappingPasses.h:97-99 cReadbackLag, ToneMappingPasses.cpp:418-430].

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <DirectXPackedVector.h>
// DirectXMath takes in clang's <cpuid.h>, a macro of the same name as intrin.h's function (cpu_isa.hpp calls that one).
#undef __cpuid

namespace twattila::middle_grey {

using Microsoft::WRL::ComPtr;

class Readback {
 public:
  // Once a frame, on the immediate context: takes the points copied three frames ago, copies this frame's. `points`: the tone
  // mapper's 1x1 texture (black, white in xy) or the constant buffer that starts with them; null: none are known, the grey is
  // forgotten. The grey, 0 while there is none (the filter is then off): no points, a value that is no light, an unread format.
  float Update(ID3D11DeviceContext* context, ID3D11Resource* points) {
    if (points == nullptr) {
      *this = {};
      return 0.f;
    }
    Slot& slot = slots_[next_];
    if (slot.written) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      // Still drawing: this frame's copy is left out and the slot asked again in the next one.
      if (context->Map(slot.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) == DXGI_ERROR_WAS_STILL_DRAWING) return grey_;
      grey_ = 0.f;
      if (mapped.pData != nullptr) {
        // The black and the white point: a texel's first two channels.
        std::array<float, 2> black_white = {};
        switch (slot.format) {
          case DXGI_FORMAT_UNKNOWN:  // the constant buffer
          case DXGI_FORMAT_R32G32_FLOAT:
          case DXGI_FORMAT_R32G32B32A32_FLOAT:
            std::memcpy(black_white.data(), mapped.pData, sizeof(black_white));
            break;
          case DXGI_FORMAT_R16G16_FLOAT:
          case DXGI_FORMAT_R16G16B16A16_FLOAT: {
            std::array<DirectX::PackedVector::HALF, 2> halves;
            std::memcpy(halves.data(), mapped.pData, sizeof(halves));
            black_white = {DirectX::PackedVector::XMConvertHalfToFloat(halves[0]), DirectX::PackedVector::XMConvertHalfToFloat(halves[1])};
            break;
          }
          default:
            break;
        }
        // The light the game's tone mapper shows as 0.18 (tone_mapper.hlsli: (light - black) / (white - black)).
        const float grey = black_white[0] + (0.18f * (black_white[1] - black_white[0]));
        if (std::isfinite(grey) && grey > 0.f && black_white[1] > black_white[0]) {
          grey_ = grey;
        }
        context->Unmap(slot.staging.Get(), 0);
      }
      slot.written = false;
    }

    ComPtr<ID3D11Texture2D> texture;
    points->QueryInterface(IID_PPV_ARGS(&texture));
    D3D11_TEXTURE2D_DESC desc = {};
    if (texture) texture->GetDesc(&desc);
    if (!slot.staging || slot.format != desc.Format) {
      ComPtr<ID3D11Device> device;
      context->GetDevice(&device);
      slot = {.staging = nullptr, .format = desc.Format};
      if (texture) {
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        device->CreateTexture2D(&desc, nullptr, &staging);
        slot.staging = staging;
      } else {
        const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .BindFlags = 0, .CPUAccessFlags = D3D11_CPU_ACCESS_READ, .MiscFlags = 0, .StructureByteStride = 0};
        ComPtr<ID3D11Buffer> staging;
        device->CreateBuffer(&buffer_desc, nullptr, &staging);
        slot.staging = staging;
      }
      if (!slot.staging) return grey_;
    }
    if (texture) {
      context->CopyResource(slot.staging.Get(), points);
    } else {
      const D3D11_BOX first_two = {.left = 0, .top = 0, .front = 0, .right = 16, .bottom = 1, .back = 1};
      context->CopySubresourceRegion(slot.staging.Get(), 0, 0, 0, 0, points, 0, &first_two);
    }
    slot.written = true;
    next_ = (next_ + 1) % slots_.size();
    return grey_;
  }

 private:
  struct Slot {
    ComPtr<ID3D11Resource> staging;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;  // of a constant buffer too
    bool written = false;
  };
  std::array<Slot, 3> slots_;
  size_t next_ = 0;
  float grey_ = 0.f;
};

// The frame's grey, from the anti-aliasing's reading of the points to the trace (each has a lock of its own).
inline std::atomic<float> latest = 0.f;

}  // namespace twattila::middle_grey
