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
// B5-c (the game-batch identity check that lets a draw kind into an allow-list) has side draws only on the shared Attila
// path (light_bounce.hpp's OnSunDraw) and only without MSAA: an MSAA draw kind and the other hosts (Divinity 1 / 2, Ryse,
// the Unreal path) stay unlisted until a B5-c exists for them (d_f16_audit_1212 amendment 12-12 14:4x).
namespace twattila::apply_rounding {

// The test switch RENODX_TW_ROUND_APPLY (read every present or frame, as RENODX_TW_BOUNCE_DIFFUSE): "all" every apply of
// ours into an R11G11B10F target rounds (B5-c checks each draw kind before the allow-list takes it), "raw" none
// (CONTROL_APPLY_RAW, the raw arm); unset or anything else (the match is exact and case sensitive, 7 characters at
// most): the allow-list's.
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

// Q6's census line (d_f16_audit_1212 5): what an apply of ours adds into (`host`: which), once per `logged`.
inline void LogTarget(std::string_view host, DXGI_FORMAT format, bool* logged) {
  if (*logged) return;
  *logged = true;
  renodx::utils::log::i("[Total War] f16 census: ", host, " apply target format ", static_cast<uint32_t>(format),
                        (format == DXGI_FORMAT_R11G11B10_FLOAT) ? " (R11G11B10F: a D5 site)" : "");
}

// A host's D5 state for one apply (Divinity 1 / 2's rt_bounce_apply, the Unreal path): the light the apply will find in
// its target (D5's d), copied right before it (after the target's last write); the target it was made for (held, so a
// new view is never taken for the old one) and that target's texture; Q6's line logged.
struct TargetCopy {
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> source;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> source_texture;
  UINT source_slice = 0;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
  bool failed = false;  // no copy for `source` (a multisampled target or a failed texture): the apply adds as it is
  bool logged = false;
};

// Whether this apply into `target` rounds (On), with the target's top-left `size` copied into `copy` right before it.
// The target's texture is looked up and the copy made once per target; a target it failed for adds as it is (logged
// once, not retried until the host's target changes).
inline bool RoundApply(std::string_view host, bool listed, ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                       std::array<UINT, 2> size, TargetCopy* copy) {
  D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
  target->GetDesc(&target_desc);
  LogTarget(host, target_desc.Format, &copy->logged);
  if (!On(ReadSwitch(), listed, target_desc.Format)) return false;
  if (copy->source.Get() != target) {
    copy->source = target;
    copy->source_texture.Reset();
    copy->source_slice = target_desc.Texture2D.MipSlice;
    copy->failed = true;
    Microsoft::WRL::ComPtr<ID3D11Resource> resource;
    target->GetResource(resource.GetAddressOf());
    D3D11_TEXTURE2D_DESC desc = {};
    if (SUCCEEDED(resource.As(&copy->source_texture))) {
      copy->source_texture->GetDesc(&desc);
    }
    D3D11_TEXTURE2D_DESC copy_desc = {};
    if (copy->texture) {
      copy->texture->GetDesc(&copy_desc);
    }
    if (!copy->source_texture || desc.SampleDesc.Count != 1) {
      renodx::utils::log::w("[Total War] apply rounding: ", host, "'s target is not a single-sample 2D texture: its apply adds as it is.");
      return false;
    }
    if (!copy->texture || copy_desc.Width != desc.Width || copy_desc.Height != desc.Height || copy_desc.Format != desc.Format) {
      copy->texture.Reset();
      copy->srv.Reset();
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
      const D3D11_SHADER_RESOURCE_VIEW_DESC made_view = {
          .Format = target_desc.Format,
          .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
          .Texture2D = {.MipLevels = 1},
      };
      Microsoft::WRL::ComPtr<ID3D11Device> device;
      context->GetDevice(device.GetAddressOf());
      if (FAILED(device->CreateTexture2D(&made, nullptr, copy->texture.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(copy->texture.Get(), &made_view, copy->srv.GetAddressOf()))) {
        renodx::utils::log::w("[Total War] apply rounding: could not create ", host, "'s target copy: its apply adds as it is.");
        copy->texture.Reset();
        copy->srv.Reset();
        return false;
      }
    }
    copy->failed = false;
  }
  if (copy->failed) return false;
  D3D11_TEXTURE2D_DESC copy_desc = {};
  copy->texture->GetDesc(&copy_desc);
  const D3D11_BOX region = {.right = std::min(size[0], copy_desc.Width), .bottom = std::min(size[1], copy_desc.Height), .back = 1};
  context->CopySubresourceRegion(copy->texture.Get(), 0, 0, 0, 0, copy->source_texture.Get(), copy->source_slice, &region);
  return true;
}

}  // namespace twattila::apply_rounding
