/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

#include "../../utils/log.hpp"

// D5 (d_f16_audit_1212 rev 4, section 4): an apply of ours that adds light into an R11G11B10F target (ONE / ONE) rounds
// its sum to nearest on that grid (light_bounce_apply.hlsli; Divinity's rt_bounce applies). The choice per apply: its
// target's format, its allow-list entry and the test switch; and Q6's census line. Shared by every host's apply.
namespace twattila::apply_rounding {

// The test switch RENODX_TW_ROUND_APPLY (read every present or frame, as RENODX_TW_BOUNCE_DIFFUSE): "all" every apply of
// ours into an R11G11B10F target rounds (B5-c checks each draw kind before the allow-list takes it), "raw" none
// (CONTROL_APPLY_RAW, the raw arm); unset: the allow-list's.
enum class Switch : uint8_t { LISTED, ALL, RAW };

inline Switch ReadSwitch() {
  std::array<char, 8> value = {};
  const DWORD length = GetEnvironmentVariableA("RENODX_TW_ROUND_APPLY", value.data(), static_cast<DWORD>(value.size()));
  const std::string_view text(value.data(), (length < value.size()) ? length : 0);
  if (text == "all") return Switch::ALL;
  if (text == "raw") return Switch::RAW;
  return Switch::LISTED;
}

// Whether an apply into a target of `format` rounds: only R11G11B10F (the blender keeps an RGBA16F sum to nearest, Q1b:
// -0.035% of the bounce is left there), `listed` its allow-list's say.
inline bool On(Switch mode, bool listed, DXGI_FORMAT format) {
  if (format != DXGI_FORMAT_R11G11B10_FLOAT) return false;
  return (mode == Switch::ALL) || (mode == Switch::LISTED && listed);
}

// Q6's census line (d_f16_audit_1212 5): what an apply of ours adds into (`host`: which), once per host.
inline void LogTarget(std::string_view host, DXGI_FORMAT format) {
  renodx::utils::log::i("[Total War] f16 census: ", host, " apply target format ", static_cast<uint32_t>(format),
                        (format == DXGI_FORMAT_R11G11B10_FLOAT) ? " (R11G11B10F: a D5 site)" : "");
}

// The light an apply of ours will find in its target (D5's d), copied right before it (after the target's last write):
// the target's top-left `size` into `copy`'s texture, made again when the target's size or format changes. False: none
// (a multisampled target, or a failed texture: the apply adds as it is).
struct TargetCopy {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
};

inline bool CopyTarget(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, std::array<UINT, 2> size, TargetCopy* copy) {
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return false;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.SampleDesc.Count != 1) return false;
  D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
  target->GetDesc(&target_desc);
  D3D11_TEXTURE2D_DESC copy_desc = {};
  if (copy->texture) copy->texture->GetDesc(&copy_desc);
  if (!copy->texture || copy_desc.Width != desc.Width || copy_desc.Height != desc.Height || copy_desc.Format != desc.Format) {
    *copy = {};
    const D3D11_TEXTURE2D_DESC made = {
        .Width = desc.Width,
        .Height = desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = desc.Format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
    };
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = target_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                  .Texture2D = {.MipLevels = 1}};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    if (FAILED(device->CreateTexture2D(&made, nullptr, copy->texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(copy->texture.Get(), &view, copy->srv.GetAddressOf()))) {
      renodx::utils::log::w("[Total War] apply rounding: could not create the target's copy: the apply adds as it is.");
      *copy = {};
      return false;
    }
  }
  const D3D11_BOX region = {.right = std::min(size[0], desc.Width), .bottom = std::min(size[1], desc.Height), .back = 1};
  context->CopySubresourceRegion(copy->texture.Get(), 0, 0, 0, 0, texture.Get(), target_desc.Texture2D.MipSlice, &region);
  return true;
}

}  // namespace twattila::apply_rounding
