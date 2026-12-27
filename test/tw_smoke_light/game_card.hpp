/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's own pixel shader of lit particles (0xACE33D5D, out of its file) in Direct3D 11: one card of a picture, without a blend. Its
// normal map, shadow, shine, soft edge, fog and alpha crush are off; the scene's light is the ambient cube and, with a sun, that too, whose
// light a card sends the same way to all sides (1 / (4 pi) of it: thick smoke without a preferred way).
#pragma once

#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

namespace game_card {

using Four = std::array<float, 4>;

struct Card {
  std::array<Four, 4> clip;   // its corners: low left, low right, high right, high left
  std::array<Four, 4> world;
  Four cell;                  // its picture's corner and size
  std::array<float, 2> next_cell;
  float mix = 0.f;
  Four colour;                // w its opacity
  float glow = 0.f;           // ps_lighting_params.y
  float own_light = 0.f;      // ps_lighting_legacy_params.z
  std::array<float, 3> away;  // the camera's axis into the picture
};

class Shader {
 public:
  Shader(const std::string& file, uint32_t width, uint32_t height, const std::vector<Four>& picture, uint32_t picture_width) : width_(width), height_(height) {
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
    const auto adapter = tw_test::Adapter();
    Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, &device_, nullptr, &context_), "Direct3D 11 with its debug layer");
    Check(device_.As(&messages_), "the debug layer's messages");
    std::ifstream stream(file, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (code.empty()) Fail("no " + file);
    Check(device_->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_), "the game's pixel shader");
    constexpr std::string_view CORNERS = R"(
cbuffer Card : register(b0) { float4 clip[4]; float4 world[4]; float4 cell; float4 next; float4 colour; };
struct Out { float4 place : SV_POSITION; float4 colour : COLOR0; nointerpolation uint4 emitter : TEXCOORD0; float2 at : TEXCOORD1; float2 local : LOCAL_POS0; float4 world : TEXCOORD2;
             float4 size : TEXCOORD3; float4 turn : TEXCOORD4; float3 random : TEXCOORD5; float3 next : TEXCOORD6; };
Out main(uint id : SV_VertexID) {
  static const uint ORDER[6] = {0, 1, 2, 0, 2, 3};
  const uint corner = ORDER[id];
  const float2 share = float2(corner == 1 || corner == 2, corner < 2);
  Out o; o.place = clip[corner]; o.colour = colour; o.emitter = 0; o.at = cell.xy + cell.zw * share; o.local = share - 0.5; o.world = world[corner];
  o.size = 1; o.turn = float4(1, 0, 0, 1); o.random = 0; o.next = float3(next.xy + cell.zw * share, next.z); return o; })";
    Microsoft::WRL::ComPtr<ID3DBlob> corners;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(CORNERS.data(), CORNERS.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &corners, &errors))) Fail(static_cast<const char*>(errors->GetBufferPointer()));
    Check(device_->CreateVertexShader(corners->GetBufferPointer(), corners->GetBufferSize(), nullptr, &vertex_), "the corners' shader");

    const D3D11_TEXTURE2D_DESC picture_desc = {.Width = picture_width, .Height = static_cast<UINT>(picture.size() / picture_width), .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA picture_data = {.pSysMem = picture.data(), .SysMemPitch = picture_width * 16};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Check(device_->CreateTexture2D(&picture_desc, &picture_data, &texture), "the picture");
    // The shader takes an array.
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = picture_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {.MipLevels = 1, .ArraySize = 1}};
    Check(device_->CreateShaderResourceView(texture.Get(), &view_desc, &picture_), "the picture's view");
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Check(device_->CreateSamplerState(&sampler_desc, &sampler_), "the sampler");
    // Its shadow map's: the shader compares there even where it takes no shadow, and a sampler that is not bound cannot compare.
    D3D11_SAMPLER_DESC comparison_desc = sampler_desc;
    comparison_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR;
    comparison_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    Check(device_->CreateSamplerState(&comparison_desc, &comparison_), "the shadow map's sampler");
    D3D11_TEXTURE2D_DESC target_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Check(device_->CreateTexture2D(&target_desc, nullptr, &target_), "the target");
    Check(device_->CreateRenderTargetView(target_.Get(), nullptr, &target_view_), "the target's view");
    target_desc.Usage = D3D11_USAGE_STAGING;
    target_desc.BindFlags = 0;
    target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Check(device_->CreateTexture2D(&target_desc, nullptr, &read_), "the read back");
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    Check(device_->CreateRasterizerState(&rasterizer_desc, &rasterizer_), "the rasterizer");
  }

  // The picture with `card` alone, its colour weighed by its opacity already; `cube`: the ambient's six colours (+x, -x, +y, -y, +z, -z).
  std::vector<Four> Draw(const Card& card, const std::array<Four, 6>& cube, const std::array<float, 3>& sun = {}) {
    std::vector<Four> corners(card.clip.begin(), card.clip.end());
    corners.insert(corners.end(), card.world.begin(), card.world.end());
    corners.insert(corners.end(), {card.cell, Four{card.next_cell[0], card.next_cell[1], card.mix, 0.f}, card.colour});
    std::array<std::vector<Four>, 7> constants;
    for (size_t slot = 0; slot < constants.size(); ++slot) constants[slot].resize(ROWS[slot]);
    for (size_t row = 0; row < 4; ++row) constants[0][1 + row][row] = 1.f;  // view
    constants[2][0] = {0.f, 0.f, -1.f, 0.f};                               // sun_direction in yzw
    constants[2][1] = {sun[0], sun[1], sun[2], 0.f};                       // sun_colour
    for (size_t face = 0; face < cube.size(); ++face) constants[2][2 + face] = cube[face];
    constants[2][11][0] = 1.f;  // g_hdr_on
    constants[4] = {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {card.away[0], card.away[1], card.away[2], 0.f}};
    constexpr uint32_t PICTURED = 0x20000u;
    constexpr uint32_t LIT = 0x200000u;
    const uint32_t behaviour = PICTURED | LIT;
    std::memcpy(constants[5][0].data(), &behaviour, sizeof(behaviour));
    constants[6][1536] = {0.f, 0.f, card.own_light, 0.f};
    constants[6][2048] = {1.0e6f, card.glow, 0.f, 1.f};  // so thick that no light goes straight through; the second phase alone, even (legacy w 0)

    constexpr std::array<float, 4> NOTHING = {};
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width_), .Height = static_cast<float>(height_), .MaxDepth = 1.f};
    const auto corner_buffer = Constants(corners);
    context_->ClearRenderTargetView(target_view_.Get(), NOTHING.data());
    context_->OMSetRenderTargets(1, target_view_.GetAddressOf(), nullptr);
    context_->RSSetViewports(1, &viewport);
    context_->RSSetState(rasterizer_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, corner_buffer.GetAddressOf());
    context_->PSSetShader(pixel_.Get(), nullptr, 0);
    for (UINT slot = 0; slot < constants.size(); ++slot) context_->PSSetConstantBuffers(slot, 1, Constants(constants[slot]).GetAddressOf());
    context_->PSSetShaderResources(4, 1, picture_.GetAddressOf());
    for (UINT slot = 0; slot < 6; ++slot) context_->PSSetSamplers(slot, 1, ((slot == 2) ? comparison_ : sampler_).GetAddressOf());
    context_->Draw(6, 0);
    context_->CopyResource(read_.Get(), target_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context_->Map(read_.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<Four> pixels(size_t{width_} * height_);
    for (size_t row = 0; row < height_; ++row) std::memcpy(&pixels[row * width_], static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch), size_t{width_} * sizeof(Four));
    context_->Unmap(read_.Get(), 0);
    return pixels;
  }

  // The debug layer's errors so far, the first ones printed.
  size_t Errors() const {
    size_t errors = 0;
    for (UINT64 index = 0; index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages_->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      if (FAILED(messages_->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
      if (++errors <= 5) std::printf("debug layer: %.300s\n", message->pDescription);
    }
    return errors;
  }

 private:
  // The rows of the shader's constant buffers b0 to b6.
  static constexpr std::array<size_t, 7> ROWS = {36, 45, 12, 3, 3, 512, 3584};

  [[noreturn]] static void Fail(const std::string& what) {
    std::printf("FAIL setup: %s\n", what.c_str());
    std::exit(1);
  }
  static void Check(HRESULT result, const std::string& what) {
    if (FAILED(result)) Fail(what);
  }

  Microsoft::WRL::ComPtr<ID3D11Buffer> Constants(const std::vector<Four>& rows) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size() * sizeof(Four)), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rows.data()};
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    Check(device_->CreateBuffer(&desc, &data, &buffer), "constants");
    return buffer;
  }

  uint32_t width_;
  uint32_t height_;
  Microsoft::WRL::ComPtr<ID3D11Device> device_;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
  Microsoft::WRL::ComPtr<ID3D11InfoQueue> messages_;
  Microsoft::WRL::ComPtr<ID3D11VertexShader> vertex_;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> pixel_;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> picture_;
  Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
  Microsoft::WRL::ComPtr<ID3D11SamplerState> comparison_;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> target_;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_view_;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> read_;
  Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer_;
};

}  // namespace game_card
