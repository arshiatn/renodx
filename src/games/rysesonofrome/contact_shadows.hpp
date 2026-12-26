/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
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
// array, t32 its light list, b0 its camera), the sun's shadow mask gets Bend Studio's screen-space shadows toward the sun
// (Apache 2.0, Copyright 2023 Sony Interactive Entertainment; the Total War games' twattila/sss_bend.cs_5_0.hlsl, its core
// twattila/bend_sss_gpu.hlsli; in talesofarise_dlss/ue_screen_space_shadows.hpp's order: the depth it takes, contact_depth;
// its dispatch list on the GPU as the game's camera is, contact_setup; its dispatches): which slice and channels are the
// sun's from the light list (0x52C5E001), then a full-screen pass (0x52C5E002 / 0x52C5E003) max-blended into slice 0 of the
// mask (1 = shadow). With ray tracing's sun visibility (ray_tracing.hpp) the same pass
// also writes its shadow, the darker, or alone (Rays Replace Shadow Maps: rt_sun_keep first multiplies the sun's
// channels by 0, the others by 1; the clouds' shadow, which the game draws into the same channel and no ray meets, is
// drawn apart for it as the game draws it: KeepClouds); with its ambient visibility, the lighting's directional occlusion (t5) too: added
// to its amount where ssdo00 left the game's SSDO amount out (the AO method's 2: the rays' in its place, beside the
// terrain's large-scale term), else the darker. Where the sun only shines through a surface from behind (ears, noses, leaves;
// the G-buffer at t1-t3), the contact shadows stay out and the rays do on skin: the game's own shadow is kept there
// (sun_through.hlsli). In the addon's own context state; the game's is put back after.
namespace rysesonofrome::contact_shadows {

using Microsoft::WRL::ComPtr;

struct Settings {
  float samples = 240.f;       // the shadow's length in output pixels
  float thickness = 0.005f;    // Bend's SurfaceThickness: a share of the depth left to the far plane
  float strength = 1.f;        // 0: off
  uint32_t output_width = 0u;  // the upscaler's output (0: the lighting's own size)
  float keeps_maps = 1.f;      // under the rays the game's own shadow of light through skin stays: 0 no (its maps are empty), 1 yes
};

namespace internal {

constexpr UINT DISPATCH_COUNT = 8;  // Bend's BuildDispatchList's most

// twattila/sss.hlsli's sss_settings.
struct BendSettings {
  float width = 0.f;
  float height = 0.f;
  float inverse_width = 0.f;
  float inverse_height = 0.f;
  float thickness = 0.f;
  float samples = 0.f;
  float contrast = 4.f;  // from here to along_ray Bend's own starting values (bend_sss_gpu.hlsli SetDefaults)
  float edge_threshold = 0.02f;
  float hard_samples = 4.f;
  float fade_samples = 8.f;
  float ignore_edges = 0.f;
  float precision_offset = 0.f;
  float along_ray = 0.f;
  float softness = 0.f;
  float debug_view = 0.f;
  float mirror_edges = 0.f;
  float sun_direction = 0.f;
  float render_width = 0.f;
  float render_height = 0.f;
  std::array<float, 5> not_read = {};  // the foliage's, the debug view's
};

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
  std::array<float, 4> uploaded = {-1.f};  // `constants`: the strength, where the game's shadow stays
  // Bend's: its depth, its shadow and their size, its list of dispatches.
  ComPtr<ID3D11ComputeShader> bend_depth_shader;
  ComPtr<ID3D11ComputeShader> bend_setup;
  ComPtr<ID3D11ComputeShader> bend;
  ComPtr<ID3D11SamplerState> border;
  ComPtr<ID3D11Buffer> bend_settings;
  BendSettings uploaded_bend = {};
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  ComPtr<ID3D11Buffer> parameters;
  ComPtr<ID3D11UnorderedAccessView> parameters_uav;
  ComPtr<ID3D11ShaderResourceView> parameters_srv;
  std::array<ComPtr<ID3D11Buffer>, DISPATCH_COUNT> dispatch_indexes;
  UINT width = 0;
  UINT height = 0;
  ComPtr<ID3D11UnorderedAccessView> bend_depth_uav;
  ComPtr<ID3D11ShaderResourceView> bend_depth_srv;
  ComPtr<ID3D11UnorderedAccessView> contact_uav;
  ComPtr<ID3D11ShaderResourceView> contact_srv;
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
      .ByteWidth = sizeof(objects.uploaded),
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
  const D3D11_BUFFER_DESC bend_settings_desc = {
      .ByteWidth = sizeof(BendSettings),
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
  };
  const D3D11_BUFFER_DESC arguments_desc = {
      .ByteWidth = DISPATCH_COUNT * 12,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
      .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
  };
  const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_uav_desc = {
      .Format = DXGI_FORMAT_R32_TYPELESS,
      .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
      .Buffer = {.FirstElement = 0, .NumElements = DISPATCH_COUNT * 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
  };
  // The light's place, then each dispatch's offset.
  const D3D11_BUFFER_DESC parameters_desc = {
      .ByteWidth = (1 + DISPATCH_COUNT) * 16,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
      .StructureByteStride = 16,
  };
  // Off screen: the far depth (Bend reads past the edges on purpose).
  const D3D11_SAMPLER_DESC border_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
      .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
      .AddressV = D3D11_TEXTURE_ADDRESS_BORDER,
      .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
      .ComparisonFunc = D3D11_COMPARISON_NEVER,
      .BorderColor = {1.f, 1.f, 1.f, 1.f},
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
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
      || failed(device->CreateRasterizerState(&rasterizer_desc, objects.no_cull.GetAddressOf()), "no_cull")
      || failed(device->CreateComputeShader(__contact_depth.data(), __contact_depth.size(), nullptr, objects.bend_depth_shader.GetAddressOf()), "bend_depth_shader")
      || failed(device->CreateComputeShader(__contact_setup.data(), __contact_setup.size(), nullptr, objects.bend_setup.GetAddressOf()), "bend_setup")
      || failed(device->CreateComputeShader(__sss_bend_noskip.data(), __sss_bend_noskip.size(), nullptr, objects.bend.GetAddressOf()), "bend")
      || failed(device->CreateSamplerState(&border_desc, objects.border.GetAddressOf()), "border")
      || failed(device->CreateBuffer(&bend_settings_desc, nullptr, objects.bend_settings.GetAddressOf()), "bend_settings")
      || failed(device->CreateBuffer(&arguments_desc, nullptr, objects.arguments.GetAddressOf()), "arguments")
      || failed(device->CreateUnorderedAccessView(objects.arguments.Get(), &arguments_uav_desc, objects.arguments_uav.GetAddressOf()), "arguments_uav")
      || failed(device->CreateBuffer(&parameters_desc, nullptr, objects.parameters.GetAddressOf()), "parameters")
      || failed(device->CreateUnorderedAccessView(objects.parameters.Get(), nullptr, objects.parameters_uav.GetAddressOf()), "parameters_uav")
      || failed(device->CreateShaderResourceView(objects.parameters.Get(), nullptr, objects.parameters_srv.GetAddressOf()), "parameters_srv");
  // sss_bend's b3: which of the list's dispatches it is.
  for (UINT index = 0; !objects.failed && index < DISPATCH_COUNT; ++index) {
    const std::array<UINT, 4> value = {index, 0, 0, 0};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(value), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = value.data()};
    objects.failed = failed(device->CreateBuffer(&desc, &data, objects.dispatch_indexes[index].GetAddressOf()), "dispatch_indexes");
  }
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
  if (settings.strength <= 0.f && objects.width != 0) {
    // Off: their textures of the render size go.
    objects.bend_depth_uav.Reset();
    objects.bend_depth_srv.Reset();
    objects.contact_uav.Reset();
    objects.contact_srv.Reset();
    objects.width = 0;
    objects.height = 0;
  }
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
  // The G-buffer: normals (and how much light comes through), specular (its colour), colour (the skin mark). One missing: none.
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> surface;
  for (UINT index = 0; index < surface.size(); ++index) context->CSGetShaderResources(1 + index, 1, surface[index].GetAddressOf());
  if (!surface[0] || !surface[1] || !surface[2]) {
    surface = {};
  }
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
  // Under the traced sun (its visibility given) Bend's shadows step aside: the rays have the contact detail.
  bool marches = settings.strength > 0.f && sun_visibility == nullptr;
  if (marches && (objects.width != mask_desc.Width || objects.height != mask_desc.Height)) {
    const auto make = [&](DXGI_FORMAT format, ComPtr<ID3D11UnorderedAccessView>* uav, ComPtr<ID3D11ShaderResourceView>* srv) {
      const D3D11_TEXTURE2D_DESC desc = {
          .Width = mask_desc.Width,
          .Height = mask_desc.Height,
          .MipLevels = 1,
          .ArraySize = 1,
          .Format = format,
          .SampleDesc = {.Count = 1},
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
      };
      ComPtr<ID3D11Texture2D> texture;
      return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
             && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), nullptr, uav->ReleaseAndGetAddressOf()))
             && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, srv->ReleaseAndGetAddressOf()));
    };
    objects.width = mask_desc.Width;
    objects.height = mask_desc.Height;
    if (!make(DXGI_FORMAT_R32_FLOAT, &objects.bend_depth_uav, &objects.bend_depth_srv)
        || !make(DXGI_FORMAT_R8_UNORM, &objects.contact_uav, &objects.contact_srv)) {
      objects.contact_srv.Reset();
      renodx::utils::log::e("[Ryse] Contact Shadows: no textures of ", mask_desc.Width, "x", mask_desc.Height, ", off.");
    }
  }
  marches = marches && objects.contact_srv != nullptr;
  const std::array<float, 4> constants_data = {(marches ? settings.strength : 0.f), settings.keeps_maps};
  if (constants_data != objects.uploaded) {
    context->UpdateSubresource(objects.constants.Get(), 0, nullptr, constants_data.data(), 0, 0);
    objects.uploaded = constants_data;
  }
  if (marches) {
    // Below 100 % render scale the same length on screen: fewer render pixels, one sample each, Bend's own (not that host's
    // screen pixel steps: sss_bend takes their size from a picture smaller than its depth texture, Ryse's fills it); the edge
    // threshold tells neighboring render pixels apart, whose depths differ more (as talesofarise_dlss/ue_screen_space_shadows.hpp's).
    const float share = (settings.output_width > mask_desc.Width)
                            ? static_cast<float>(mask_desc.Width) / static_cast<float>(settings.output_width)
                            : 1.f;
    internal::BendSettings bend_settings = {
        .width = static_cast<float>(mask_desc.Width),
        .height = static_cast<float>(mask_desc.Height),
        .inverse_width = 1.f / static_cast<float>(mask_desc.Width),
        .inverse_height = 1.f / static_cast<float>(mask_desc.Height),
        .thickness = settings.thickness,
        .samples = std::max(std::round(settings.samples * share), 12.f),  // Bend's hard and fade-out samples at least
        .render_width = static_cast<float>(mask_desc.Width),
        .render_height = static_cast<float>(mask_desc.Height),
    };
    bend_settings.edge_threshold /= share;
    if (std::memcmp(&bend_settings, &objects.uploaded_bend, sizeof(bend_settings)) != 0) {
      context->UpdateSubresource(objects.bend_settings.Get(), 0, nullptr, &bend_settings, 0, 0);
      objects.uploaded_bend = bend_settings;
    }
  }

  const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
  ID3D11ShaderResourceView* light_list = lights.Get();
  ID3D11UnorderedAccessView* sun_output = objects.sun_uav.Get();
  context->CSSetShader(objects.find_sun.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, &light_list);
  context->CSSetUnorderedAccessViews(0, 1, &sun_output, nullptr);
  context->Dispatch(1, 1, 1);
  constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_OUTPUTS = {};
  if (marches) {
    context->CSSetShader(objects.bend_depth_shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, depth.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, objects.bend_depth_uav.GetAddressOf(), nullptr);
    context->Dispatch((mask_desc.Width + 7) / 8, (mask_desc.Height + 7) / 8, 1);
    const std::array<ID3D11UnorderedAccessView*, 2> list = {objects.arguments_uav.Get(), objects.parameters_uav.Get()};
    context->CSSetShader(objects.bend_setup.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 2, list.data(), nullptr);
    context->CSSetShaderResources(0, 1, objects.sun_srv.GetAddressOf());
    context->Dispatch(1, 1, 1);
    // The outputs unbound before they are read; the shadow cleared (Bend leaves the pixels it skips as they were).
    constexpr std::array<FLOAT, 4> ZEROS = {};
    context->ClearUnorderedAccessViewFloat(objects.contact_uav.Get(), ZEROS.data());
    const std::array<ID3D11UnorderedAccessView*, 2> bend_outputs = {objects.contact_uav.Get(), nullptr};
    const std::array<ID3D11ShaderResourceView*, 2> bend_inputs = {objects.bend_depth_srv.Get(), objects.parameters_srv.Get()};
    context->CSSetUnorderedAccessViews(0, 2, bend_outputs.data(), nullptr);
    context->CSSetShaderResources(0, 2, bend_inputs.data());
    context->CSSetSamplers(0, 1, objects.border.GetAddressOf());
    context->CSSetConstantBuffers(2, 1, objects.bend_settings.GetAddressOf());
    context->CSSetShader(objects.bend.Get(), nullptr, 0);
    for (UINT index = 0; index < internal::DISPATCH_COUNT; ++index) {
      context->CSSetConstantBuffers(3, 1, objects.dispatch_indexes[index].GetAddressOf());
      context->DispatchIndirect(objects.arguments.Get(), index * 12);
    }
  }
  context->CSSetUnorderedAccessViews(0, 2, NO_OUTPUTS.data(), nullptr);

  const D3D11_VIEWPORT viewport = {
      .Width = static_cast<float>(mask_desc.Width),
      .Height = static_cast<float>(mask_desc.Height),
      .MaxDepth = 1.f,
  };
  ID3D11ShaderResourceView* inputs[] = {depth.Get(), objects.sun_srv.Get(), sun_visibility, occlusion ? ambient_visibility : nullptr,
                                        (clouds_drawn && sun_visibility != nullptr && replaces_sun) ? objects.clouds_srv.Get() : nullptr,
                                        marches ? objects.contact_srv.Get() : nullptr, surface[0].Get(), surface[1].Get(), surface[2].Get()};
  ID3D11Buffer* constants[] = {camera.Get(), objects.constants.Get()};
  ID3D11RenderTargetView* targets[] = {objects.mask_target.Get(), occlusion ? objects.occlusion_target.Get() : nullptr};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(objects.vertex_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 9, inputs);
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
