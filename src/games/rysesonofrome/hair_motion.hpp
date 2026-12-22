/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

// The motion of the game's blended hair for the upscalers, Ray Reconstruction and frame generation. Hair with a solid core
// writes its own into the G-buffer (0x7579E131, 0x7C093A97); hair that is only blended (0x23B2E4C5, 0x577CDDE1,
// 0x11AA1B93: beards, plumes, hair pieces) is drawn a second time with last frame's bones, but only into the picture of the
// game's motion blur. That draw is repeated here first, with our pixel shader (hair_motion.hlsli), into a motion and a depth
// texture that 0x52594501 puts over the scene's. Only what moves is in it: still hair keeps the camera's motion of what is
// behind it.
namespace rysesonofrome::hair_motion {

using Microsoft::WRL::ComPtr;

// The game's pixel shaders of that pass: hair with the threshold its depth is written at, and hair with an alpha test.
constexpr std::array<uint32_t, 2> SHADERS = {0xCE8ADDAF, 0x27346B2F};
// The pass's third, every other blended object (glass, smoke, glows): not drawn here. NVIDIA's form for those is the motion
// and depth of what is behind (RTX Remix geometry_resolver.slangh walks through a blended surface unless nearly nothing
// shows behind it), and this shader reads no texture: where such an object covers the scene is not known in it.
constexpr uint32_t OTHER_BLENDED_SHADER = 0x657E75D6;
// r_MotionBlur from here on: the game's blur takes the objects' motion too, so these draws are its own as well.
constexpr int MOTION_BLUR_OBJECTS = 2;

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};

struct HairMotion {
  ComPtr<ID3D11Device> device;
  std::array<ComPtr<ID3D11PixelShader>, SHADERS.size()> shaders;
  Target motion;  // uv, previous - current; 32 bits: with Motion Vector Precision 16-bit, 0x52594501 rounds it
  Target depth;   // the depth buffer's value; below 0: no hair
  uint32_t width = 0;
  uint32_t height = 0;
  uint64_t frame = UINT64_MAX;  // the frame drawn into them
  // The pass's depth test without its writes (the game's draw follows), of the game's state last seen.
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  ComPtr<ID3D11DepthStencilState> depth_state;
};

// Repeats the game's hair motion draw (`draw`) for `frame`, `codes` in SHADERS' order and `shader` the bound one's place in
// it; the game's bindings are back afterwards. Empty, or why it was left out.
template <typename Draw>
std::string_view DrawHair(ID3D11DeviceContext* context, HairMotion* hair, const std::array<std::span<const uint8_t>, SHADERS.size()>& codes,
                          size_t shader, uint64_t frame, const Draw& draw) {
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
  ComPtr<ID3D11DepthStencilView> depth_view;
  context->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_view.GetAddressOf());
  for (size_t index = 0; index < targets.size(); ++index) targets[index].Attach(game_targets[index]);
  if (!depth_view) return "no depth buffer bound";
  ComPtr<ID3D11Resource> depth_resource;
  ComPtr<ID3D11Texture2D> depth_texture;
  depth_view->GetResource(depth_resource.GetAddressOf());
  D3D11_TEXTURE2D_DESC desc = {};
  if (FAILED(depth_resource.As(&depth_texture))) return "the depth buffer is no 2D texture";
  depth_texture->GetDesc(&desc);
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  context->RSGetViewports(&viewport_count, &viewport);
  if (desc.SampleDesc.Count != 1 || viewport_count != 1 || viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f
      || viewport.Width != static_cast<float>(desc.Width) || viewport.Height != static_cast<float>(desc.Height)
      || viewport.MinDepth != 0.f || viewport.MaxDepth != 1.f) {
    return "not drawn over the whole depth buffer";
  }
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT stencil_reference = 0;
  context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &stencil_reference);
  // Null is D3D11's default state: tested, written, LESS.
  D3D11_DEPTH_STENCIL_DESC depth_desc = CD3D11_DEPTH_STENCIL_DESC(D3D11_DEFAULT);
  if (game_depth_state) game_depth_state->GetDesc(&depth_desc);
  if (depth_desc.DepthEnable == FALSE) return "drawn without a depth test";

  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (hair->device != device || hair->width != desc.Width || hair->height != desc.Height) {
    HairMotion made = {.device = device, .width = desc.Width, .height = desc.Height};
    const auto make_target = [&](DXGI_FORMAT format, Target* target) {
      const D3D11_TEXTURE2D_DESC target_desc = {
          .Width = desc.Width,
          .Height = desc.Height,
          .MipLevels = 1,
          .ArraySize = 1,
          .Format = format,
          .SampleDesc = {.Count = 1},
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
      };
      return SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, target->texture.GetAddressOf()))
             && SUCCEEDED(device->CreateShaderResourceView(target->texture.Get(), nullptr, target->srv.GetAddressOf()))
             && SUCCEEDED(device->CreateRenderTargetView(target->texture.Get(), nullptr, target->rtv.GetAddressOf()));
    };
    bool created = make_target(DXGI_FORMAT_R32G32_FLOAT, &made.motion) && make_target(DXGI_FORMAT_R32_FLOAT, &made.depth);
    for (size_t index = 0; index < codes.size(); ++index) {
      created = created && SUCCEEDED(device->CreatePixelShader(codes[index].data(), codes[index].size(), nullptr, made.shaders[index].GetAddressOf()));
    }
    if (!created) return "its textures or shaders could not be created";
    *hair = std::move(made);
  }
  if (!hair->depth_state || hair->game_depth_state != game_depth_state) {
    depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth_desc.StencilWriteMask = 0;
    ComPtr<ID3D11DepthStencilState> depth_state;
    if (FAILED(device->CreateDepthStencilState(&depth_desc, depth_state.GetAddressOf()))) return "its depth state could not be created";
    hair->game_depth_state = game_depth_state;
    hair->depth_state = depth_state;
  }

  // CryEngine caches its bindings: each one changed here comes back.
  ComPtr<ID3D11PixelShader> game_shader;
  ComPtr<ID3D11BlendState> game_blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  context->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
  context->OMGetBlendState(game_blend.GetAddressOf(), blend_factor.data(), &sample_mask);

  if (hair->frame != frame) {
    constexpr std::array<float, 4> NO_HAIR = {-1.f, 0.f, 0.f, 0.f};
    context->ClearRenderTargetView(hair->depth.rtv.Get(), NO_HAIR.data());
    hair->frame = frame;
  }
  const std::array<ID3D11RenderTargetView*, 2> ours = {hair->motion.rtv.Get(), hair->depth.rtv.Get()};
  context->OMSetRenderTargets(static_cast<UINT>(ours.size()), ours.data(), depth_view.Get());
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  context->OMSetDepthStencilState(hair->depth_state.Get(), stencil_reference);
  context->PSSetShader(hair->shaders[shader].Get(), nullptr, 0);
  draw();
  context->PSSetShader(game_shader.Get(), nullptr, 0);
  context->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);
  context->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);
  context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_view.Get());
  return {};
}

}  // namespace rysesonofrome::hair_motion
