/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <utility>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "./create_failed.hpp"

// Contact shadows (Experimental): before Ryse's tiled lighting (cs 0x897232B5: t0 linear depth, t4 the shadow mask
// array, t32 its light list, b0 its camera), the sun's shadow mask gets short screen-space shadows toward the sun: which
// slice and channels are the sun's from the light list (0x52C5E001), then a full-screen pass (0x52C5E002 / 0x52C5E003)
// max-blended into slice 0 of the mask (1 = shadow). With ray tracing's sun visibility (ray_tracing.hpp) the same pass
// also writes its shadow, the darker, or alone (Rays Replace Shadow Maps: rt_sun_keep first multiplies the sun's
// channels by 0, the others by 1; the clouds' shadow, which the game draws into the same channel and no ray meets, is
// drawn apart for it as the game draws it: KeepClouds); with its ambient visibility, the lighting's directional occlusion (t5) too: added
// to its amount where ssdo00 left the game's SSDO amount out (the AO method's 2: the rays' in its place, beside the
// terrain's large-scale term), else the darker. In the addon's own context state; the game's is put back after.
namespace rysesonofrome::contact_shadows {

using Microsoft::WRL::ComPtr;

struct Settings {
  float length = 0.5f;     // metres
  float thickness = 0.2f;  // metres
  float strength = 1.f;    // 0: off
  float frame = 0.f;       // the noise's frame
};

namespace internal {

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> find_sun;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11PixelShader> keep_shader;  // rt_sun_keep
  ComPtr<ID3D11Buffer> sun;
  ComPtr<ID3D11UnorderedAccessView> sun_uav;
  ComPtr<ID3D11ShaderResourceView> sun_srv;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11BlendState> max_blend;
  ComPtr<ID3D11BlendState> replacing_blend;  // max_blend with the occlusion's amount added
  ComPtr<ID3D11BlendState> keep_blend;       // the mask times rt_sun_keep's output
  ComPtr<ID3D11RasterizerState> no_cull;
  ComPtr<ID3D11Resource> mask;  // the shadow mask array its slice-0 target is of
  ComPtr<ID3D11RenderTargetView> mask_target;
  ComPtr<ID3D11Resource> occlusion;  // the directional occlusion its target is of
  ComPtr<ID3D11RenderTargetView> occlusion_target;
  // The clouds' shadow alone (KeepClouds; RGBA8, as the game's own mask), and whether the game drew it since the last Apply.
  ComPtr<ID3D11Texture2D> clouds;
  ComPtr<ID3D11RenderTargetView> clouds_target;
  ComPtr<ID3D11ShaderResourceView> clouds_srv;
  bool clouds_drawn = false;
  Settings uploaded = {.strength = -1.f};
  bool failed = false;
};
static Objects objects;

inline bool Create(ID3D11Device* device) {
  if (objects.device.Get() == device) return !objects.failed;
  objects = {};
  objects.device = device;
  const D3D11_BUFFER_DESC sun_desc = {
      .ByteWidth = 8,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  D3D11_UNORDERED_ACCESS_VIEW_DESC sun_uav_desc = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  sun_uav_desc.Buffer.NumElements = 2;
  D3D11_SHADER_RESOURCE_VIEW_DESC sun_srv_desc = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  sun_srv_desc.Buffer.NumElements = 2;
  const D3D11_BUFFER_DESC constants_desc = {
      .ByteWidth = sizeof(Settings),
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
  };
  // The mask's channels, the occlusion's w: the darker (max); replacing_desc adds the occlusion's amount instead.
  D3D11_BLEND_DESC blend_desc = {.IndependentBlendEnable = TRUE};
  blend_desc.RenderTarget[0] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_ONE,
      .DestBlend = D3D11_BLEND_ONE,
      .BlendOp = D3D11_BLEND_OP_MAX,
      .SrcBlendAlpha = D3D11_BLEND_ONE,
      .DestBlendAlpha = D3D11_BLEND_ONE,
      .BlendOpAlpha = D3D11_BLEND_OP_MAX,
      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
  };
  blend_desc.RenderTarget[1] = blend_desc.RenderTarget[0];
  blend_desc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
  D3D11_BLEND_DESC replacing_desc = blend_desc;
  replacing_desc.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  D3D11_BLEND_DESC keep_desc = {};
  keep_desc.RenderTarget[0] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_ZERO,
      .DestBlend = D3D11_BLEND_SRC_COLOR,
      .BlendOp = D3D11_BLEND_OP_ADD,
      .SrcBlendAlpha = D3D11_BLEND_ZERO,
      .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA,
      .BlendOpAlpha = D3D11_BLEND_OP_ADD,
      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
  };
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
  const auto failed = [](HRESULT result, const char* object) { return CreateFailed(result, "Contact Shadows", object); };
  objects.failed =
      failed(talesofarise::dlss::MakeContextState(device, &objects.private_state) ? S_OK : E_FAIL, "private_state")
      || failed(device->CreateComputeShader(__0x52C5E001.data(), __0x52C5E001.size(), nullptr, objects.find_sun.GetAddressOf()), "find_sun")
      || failed(device->CreateVertexShader(__0x52C5E002.data(), __0x52C5E002.size(), nullptr, objects.vertex_shader.GetAddressOf()), "vertex_shader")
      || failed(device->CreatePixelShader(__0x52C5E003.data(), __0x52C5E003.size(), nullptr, objects.pixel_shader.GetAddressOf()), "pixel_shader")
      || failed(device->CreatePixelShader(__rt_sun_keep.data(), __rt_sun_keep.size(), nullptr, objects.keep_shader.GetAddressOf()), "keep_shader")
      || failed(device->CreateBuffer(&sun_desc, nullptr, objects.sun.GetAddressOf()), "sun")
      || failed(device->CreateUnorderedAccessView(objects.sun.Get(), &sun_uav_desc, objects.sun_uav.GetAddressOf()), "sun_uav")
      || failed(device->CreateShaderResourceView(objects.sun.Get(), &sun_srv_desc, objects.sun_srv.GetAddressOf()), "sun_srv")
      || failed(device->CreateBuffer(&constants_desc, nullptr, objects.constants.GetAddressOf()), "constants")
      || failed(device->CreateBlendState(&blend_desc, objects.max_blend.GetAddressOf()), "max_blend")
      || failed(device->CreateBlendState(&replacing_desc, objects.replacing_blend.GetAddressOf()), "replacing_blend")
      || failed(device->CreateBlendState(&keep_desc, objects.keep_blend.GetAddressOf()), "keep_blend")
      || failed(device->CreateRasterizerState(&rasterizer_desc, objects.no_cull.GetAddressOf()), "no_cull");
  return !objects.failed;
}

}  // namespace internal

// Before the game's draw of the clouds' shadow into the sun's shadow mask (ps 0xD4E2987B or 0x9B730E59, a full-screen quad
// between the cascades' draws and the characters' own map's), while the rays replace the sun's maps (`wanted`): the same draw
// into a texture of its own, cleared, with the game's state (its blend, its stencil, the one mask channel it writes). Apply
// puts it beside the rays' shadow. Not wanted: its texture given back.
inline void KeepClouds(ID3D11DeviceContext* context, bool wanted) {
  auto& objects = internal::objects;
  if (!wanted) {
    objects.clouds.Reset();
    objects.clouds_target.Reset();
    objects.clouds_srv.Reset();
    objects.clouds_drawn = false;
    return;
  }
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
  if (!target) return;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (!internal::Create(device.Get())) return;
  ComPtr<ID3D11Resource> mask;
  target->GetResource(mask.GetAddressOf());
  ComPtr<ID3D11Texture2D> mask_texture;
  if (FAILED(mask.As(&mask_texture))) return;
  D3D11_TEXTURE2D_DESC mask_desc = {};
  mask_texture->GetDesc(&mask_desc);
  D3D11_TEXTURE2D_DESC clouds_desc = {};
  if (objects.clouds) objects.clouds->GetDesc(&clouds_desc);
  if (clouds_desc.Width != mask_desc.Width || clouds_desc.Height != mask_desc.Height) {
    objects.clouds.Reset();
    objects.clouds_target.Reset();
    objects.clouds_srv.Reset();
    clouds_desc = {
        .Width = mask_desc.Width,
        .Height = mask_desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
    };
    // Of the kind the game's own target is beside its depth (one slice of the mask's array).
    D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
    target->GetDesc(&target_desc);
    const bool array = target_desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
    target_desc = {.Format = clouds_desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    if (array) {
      target_desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
      target_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
    }
    if (CreateFailed(device->CreateTexture2D(&clouds_desc, nullptr, objects.clouds.GetAddressOf()), "Rays Replace Shadow Maps", "clouds")
        || CreateFailed(device->CreateRenderTargetView(objects.clouds.Get(), &target_desc, objects.clouds_target.GetAddressOf()), "Rays Replace Shadow Maps",
                        "clouds_target")
        || CreateFailed(device->CreateShaderResourceView(objects.clouds.Get(), nullptr, objects.clouds_srv.GetAddressOf()), "Rays Replace Shadow Maps",
                        "clouds_srv")) {
      objects.clouds_target.Reset();
      return;
    }
    // Once a texture: how the game puts them together (its own code: the darker of the two, as Apply does).
    ComPtr<ID3D11BlendState> blend_state;
    std::array<float, 4> blend_factor = {};
    UINT sample_mask = 0;
    context->OMGetBlendState(blend_state.GetAddressOf(), blend_factor.data(), &sample_mask);
    D3D11_BLEND_DESC blend_desc = {};
    if (blend_state) blend_state->GetDesc(&blend_desc);
    const auto& blend = blend_desc.RenderTarget[0];
    renodx::utils::log::i(std::format("[Ryse] Rays Replace Shadow Maps: the clouds' shadow kept (the game's blend {}: {} x {}, operation {}, channels {:X}).",
                                      blend.BlendEnable ? "on" : "off", static_cast<int>(blend.SrcBlend), static_cast<int>(blend.DestBlend),
                                      static_cast<int>(blend.BlendOp), blend.RenderTargetWriteMask));
  }
  if (!objects.clouds_target || !objects.clouds_srv) return;
  // More than one such draw before the lighting: all of them.
  if (!objects.clouds_drawn) {
    constexpr std::array<float, 4> NONE = {};
    context->ClearRenderTargetView(objects.clouds_target.Get(), NONE.data());
  }
  context->OMSetRenderTargets(1, objects.clouds_target.GetAddressOf(), depth.Get());
  context->Draw(4, 0);  // the game's: 4 vertices from 0 in every trace
  context->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
  objects.clouds_drawn = true;
}

// What Apply put in besides the contact shadows.
struct Applied {
  bool sun = false;      // the ray-traced sun's visibility, into the sun's shadow mask
  bool ambient = false;  // the ray-traced ambient visibility, into the directional occlusion
};

// Before the tiled lighting's dispatch (its bindings set): the contact shadows (and the ray-traced sun's,
// `sun_visibility`: 1 lit, at the depth's size; null: none) into the sun's shadow mask, the ray-traced ambient
// (`ambient_visibility`: 1 open; null: none) into its directional occlusion, added to its amount when ssdo00 left the
// game's SSDO amount out this frame (`replaces_ambient`), else the darker of the two. The traced sun's shadow alone in the
// sun's channels with `replaces_sun` (the game's cascades' there dropped; the clouds' kept: KeepClouds), else the darker of the
// two.
inline Applied Apply(ID3D11DeviceContext* context, const Settings& settings, ID3D11ShaderResourceView* sun_visibility,
                     ID3D11ShaderResourceView* ambient_visibility, bool replaces_ambient, bool replaces_sun) {
  using internal::objects;
  const bool clouds_drawn = std::exchange(objects.clouds_drawn, false);
  if (settings.strength <= 0.f && sun_visibility == nullptr && ambient_visibility == nullptr) {
    // Nothing to put in: the game's mask and occlusion are not held.
    objects.mask.Reset();
    objects.mask_target.Reset();
    objects.occlusion.Reset();
    objects.occlusion_target.Reset();
    return {};
  }
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return {};
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11ShaderResourceView> mask_view;
  ComPtr<ID3D11ShaderResourceView> occlusion_view;
  ComPtr<ID3D11ShaderResourceView> lights;
  ComPtr<ID3D11Buffer> camera;
  context->CSGetShaderResources(0, 1, depth.GetAddressOf());
  context->CSGetShaderResources(4, 1, mask_view.GetAddressOf());
  if (ambient_visibility != nullptr) context->CSGetShaderResources(5, 1, occlusion_view.GetAddressOf());
  context->CSGetShaderResources(32, 1, lights.GetAddressOf());
  context->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
  if (!depth || !mask_view || !lights || !camera) return {};
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (!internal::Create(device.Get())) return {};

  // The mask's slice 0 as a target (made again when the game's mask changes).
  ComPtr<ID3D11Resource> mask;
  mask_view->GetResource(mask.GetAddressOf());
  ComPtr<ID3D11Texture2D> mask_texture;
  if (FAILED(mask.As(&mask_texture))) return {};
  D3D11_TEXTURE2D_DESC mask_desc = {};
  mask_texture->GetDesc(&mask_desc);
  if ((mask_desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) return {};
  if (objects.mask != mask) {
    D3D11_SHADER_RESOURCE_VIEW_DESC mask_view_desc = {};
    mask_view->GetDesc(&mask_view_desc);
    D3D11_RENDER_TARGET_VIEW_DESC target_desc = {
        .Format = mask_view_desc.Format,
        .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
    };
    target_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
    objects.mask_target.Reset();
    if (FAILED(device->CreateRenderTargetView(mask.Get(), &target_desc, objects.mask_target.GetAddressOf()))) return {};
    objects.mask = mask;
  }
  // The directional occlusion as a target, at the mask's size (made again when it changes).
  ComPtr<ID3D11Resource> occlusion;
  if (occlusion_view) occlusion_view->GetResource(occlusion.GetAddressOf());
  ComPtr<ID3D11Texture2D> occlusion_texture;
  D3D11_TEXTURE2D_DESC occlusion_desc = {};
  if (occlusion && SUCCEEDED(occlusion.As(&occlusion_texture))) occlusion_texture->GetDesc(&occlusion_desc);
  if ((occlusion_desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0 || occlusion_desc.Width != mask_desc.Width
      || occlusion_desc.Height != mask_desc.Height) {
    occlusion.Reset();
  } else if (objects.occlusion != occlusion) {
    // An array view as the mask's (render targets of one kind).
    D3D11_SHADER_RESOURCE_VIEW_DESC occlusion_view_desc = {};
    occlusion_view->GetDesc(&occlusion_view_desc);
    D3D11_RENDER_TARGET_VIEW_DESC target_desc = {
        .Format = occlusion_view_desc.Format,
        .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
    };
    target_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
    objects.occlusion.Reset();
    objects.occlusion_target.Reset();
    if (SUCCEEDED(device->CreateRenderTargetView(occlusion.Get(), &target_desc, objects.occlusion_target.GetAddressOf()))) {
      objects.occlusion = occlusion;
    } else {
      occlusion.Reset();
    }
  }
  // Under the traced sun (its visibility given) the march steps aside: the rays have the contact detail.
  Settings used = settings;
  if (sun_visibility != nullptr) used.strength = 0.f;
  if (std::memcmp(&used, &objects.uploaded, sizeof(Settings)) != 0) {
    context->UpdateSubresource(objects.constants.Get(), 0, nullptr, &used, 0, 0);
    objects.uploaded = used;
  }

  const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
  ID3D11ShaderResourceView* light_list = lights.Get();
  ID3D11UnorderedAccessView* sun_output = objects.sun_uav.Get();
  context->CSSetShader(objects.find_sun.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, &light_list);
  context->CSSetUnorderedAccessViews(0, 1, &sun_output, nullptr);
  context->Dispatch(1, 1, 1);
  ID3D11UnorderedAccessView* no_output = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);

  const D3D11_VIEWPORT viewport = {
      .Width = static_cast<float>(mask_desc.Width),
      .Height = static_cast<float>(mask_desc.Height),
      .MaxDepth = 1.f,
  };
  ID3D11ShaderResourceView* inputs[] = {depth.Get(), objects.sun_srv.Get(), sun_visibility, occlusion ? ambient_visibility : nullptr,
                                        (clouds_drawn && sun_visibility != nullptr && replaces_sun) ? objects.clouds_srv.Get() : nullptr};
  ID3D11Buffer* constants[] = {camera.Get(), objects.constants.Get()};
  ID3D11RenderTargetView* targets[] = {objects.mask_target.Get(), occlusion ? objects.occlusion_target.Get() : nullptr};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(objects.vertex_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 5, inputs);
  context->PSSetConstantBuffers(0, 2, constants);
  context->RSSetState(objects.no_cull.Get());
  context->RSSetViewports(1, &viewport);
  // Rays Replace Shadow Maps: the sun's channels to 0 first (the others x 1), so the max below writes the rays'.
  if (sun_visibility != nullptr && replaces_sun) {
    context->PSSetShader(objects.keep_shader.Get(), nullptr, 0);
    context->OMSetBlendState(objects.keep_blend.Get(), nullptr, 0xFFFFFFFF);
    context->OMSetRenderTargets(1, targets, nullptr);
    context->Draw(3, 0);
  }
  context->PSSetShader(objects.pixel_shader.Get(), nullptr, 0);
  context->OMSetBlendState((replaces_ambient ? objects.replacing_blend.Get() : objects.max_blend.Get()), nullptr, 0xFFFFFFFF);
  context->OMSetRenderTargets(2, targets, nullptr);
  context->Draw(3, 0);
  return {.sun = sun_visibility != nullptr, .ambient = occlusion && ambient_visibility != nullptr};
}

// The same on ReShade's command list.
inline Applied Apply(reshade::api::command_list* cmd_list, const Settings& settings, ID3D11ShaderResourceView* sun_visibility = nullptr,
                     ID3D11ShaderResourceView* ambient_visibility = nullptr, bool replaces_ambient = false, bool replaces_sun = false) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr) return {};
  return Apply(context, settings, sun_visibility, ambient_visibility, replaces_ambient, replaces_sun);
}

// The game's device is going away: the addon's objects on it with it.
inline void Release() {
  internal::objects = {};
}

}  // namespace rysesonofrome::contact_shadows
