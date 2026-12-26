/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The grey picture behind an open menu (Troy, Pharaoh; fade fs_grey, 8CA9434B: the game's code): the finished frame is drawn grey
 * into a full-size R10G10B10A2 picture and back. Included behind a game's addon.cpp by tests/menu_grey.cpp.
 *  records   the add-on's rules (ConfigureAddon) and its list entry, on resource records as utils leaves them, no device: at the
 *            game's draw the 10-bit picture is switched to its 16-bit clone. CONTROLS: a draw of a shader in no list leaves it 10-bit;
 *            planted: with the 10-bit rules left out it stays 10-bit.
 *  card      the game's own bytes on the graphics card, grey into the format that `records` found and back: a light of 4.0 comes back
 *            as 4.0 x the game's grey. Planted: in the 10-bit picture (the rule left out) it stops at 1.
 * Arguments: <source folder> [--records]: without the card's part. Exit code 0 when every check holds.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../../../../test/no_dialogs.hpp"
#include "../../../../test/tw_device.hpp"
#include "../../expeditionsrome/tests/reshade_mocks.hpp"

// The ReShade exports the utilities call (no ReShade in this process; ReShadeGetConfigValue is reshade_mocks.hpp's).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace menu_grey_test {

using namespace reshade::api;  // NOLINT(google-build-using-namespace)
using Microsoft::WRL::ComPtr;
namespace res = renodx::utils::resource;

constexpr uint32_t FS_GREY = 0x8CA9434Bu;
constexpr uint32_t WIDTH = 3840u;
constexpr uint32_t HEIGHT = 2160u;
constexpr uint64_t CLONE = 0x1000u;  // a clone's handle: the original's + CLONE
constexpr uint64_t VIEW = 0x100u;    // a target's view: its handle + VIEW

struct Device : mock::Device {
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { *data = 0u; }
  resource get_resource_from_view(resource_view view) const override { return {view.handle - VIEW}; }
};

// Keeps utils' data; records the targets utils binds in place of the game's; any other call throws.
struct CommandList : mock::CommandList {
  std::map<std::array<uint8_t, 16>, uint64_t> kept;
  std::vector<uint64_t> bound;
  static std::array<uint8_t, 16> Key(const uint8_t guid[16]) {
    std::array<uint8_t, 16> key;
    std::copy_n(guid, key.size(), key.begin());
    return key;
  }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    const auto found = kept.find(Key(guid));
    *data = (found != kept.end()) ? found->second : 0u;
  }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { kept[Key(guid)] = data; }
  void bind_render_targets_and_depth_stencil(uint32_t count, const resource_view* rtvs, resource_view) override {
    bound.clear();
    for (uint32_t i = 0; i < count; ++i) bound.push_back(rtvs[i].handle);
  }
};

// The format the shader `hash` writes when the game draws it into a new full-size picture of `format`.
inline format WrittenFormat(uint32_t hash, format picture) {
  static uint64_t next = 0x10000u;
  const uint64_t handle = next;
  next += 0x10000u;
  const auto usage = resource_usage::render_target | resource_usage::shader_resource;
  const resource_desc desc(WIDTH, HEIGHT, 1u, 1u, picture, 1u, memory_heap::gpu_only, usage);
  const resource_desc back_buffer(WIDTH, HEIGHT, 1u, 1u, format::r10g10b10a2_unorm, 1u, memory_heap::gpu_only, usage);
  auto& rules = renodx::mods::swapchain::resource_upgrade_infos;
  const auto rule = std::ranges::find_if(rules, [&](const auto& info) { return info.CheckResourceDesc(desc, back_buffer); });
  res::ResourceUpgradeInfo* clone_target = (rule != rules.end()) ? &*rule : nullptr;
  const format wide = (clone_target != nullptr) ? clone_target->new_format : picture;
  res::UpsertResourceInfo({handle}, [&](res::ResourceInfo* info, bool) {
    *info = {.desc = desc,
             .clone_desc = resource_desc(WIDTH, HEIGHT, 1u, 1u, wide, 1u, memory_heap::gpu_only, usage),
             .resource = {handle},
             .clone = {handle + CLONE},
             .clone_target = clone_target};
    info->resource_view_handles.insert(handle + VIEW);
  });
  res::UpsertResourceViewInfo({handle + VIEW}, [&](res::ResourceViewInfo* info, bool) {
    *info = {.view = {handle + VIEW},
             .clone = {handle + VIEW + CLONE},
             .original_resource = {handle},
             .clone_resource = {handle + CLONE},
             .clone_target = clone_target,
             .usage = resource_usage::render_target};
  });

  Device device;
  CommandList commands;
  commands.owner = &device;
  renodx::utils::data::Create<renodx::utils::swapchain::CommandListData>(&commands);
  const resource_view target = {handle + VIEW};
  renodx::utils::swapchain::internal::OnBindRenderTargetsAndDepthStencil(&commands, 1u, &target, {0u});
  res::upgrade::OnBindRenderTargetsAndDepthStencil(&commands, 1u, &target, {0u});
  const auto entry = custom_shaders.find(hash);
  if (entry != custom_shaders.end() && entry->second.on_draw != nullptr && !entry->second.on_draw(&commands)) {
    throw std::runtime_error("the draw is left out");
  }
  renodx::utils::data::Delete<renodx::utils::swapchain::CommandListData>(&commands);
  return (!commands.bound.empty() && commands.bound[0] == target.handle + CLONE) ? wide : picture;
}

inline void Require(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(what);
}

// The game's bytes on the card: a flat 16-bit frame of `color`, grey into `picture`, back into the 16-bit frame without grey.
inline std::array<float, 4> ThereAndBack(ID3D11Device* device, ID3D11DeviceContext* context, const std::vector<uint8_t>& code, DXGI_FORMAT picture,
                                         const std::array<float, 4>& color) {
  constexpr UINT SIZE = 16;
  const auto texture = [&](DXGI_FORMAT format, UINT bind, D3D11_USAGE usage) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = usage, .BindFlags = bind, .CPUAccessFlags = (usage == D3D11_USAGE_STAGING) ? D3D11_CPU_ACCESS_READ : 0u};
    ComPtr<ID3D11Texture2D> made;
    Require(device->CreateTexture2D(&desc, nullptr, &made), "texture");
    return made;
  };
  constexpr UINT BOTH = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  const ComPtr<ID3D11Texture2D> pictures[3] = {texture(DXGI_FORMAT_R32G32B32A32_FLOAT, BOTH, D3D11_USAGE_DEFAULT),
                                               texture(picture, BOTH, D3D11_USAGE_DEFAULT),
                                               texture(DXGI_FORMAT_R32G32B32A32_FLOAT, BOTH, D3D11_USAGE_DEFAULT)};
  ComPtr<ID3D11PixelShader> pixel_shader;
  Require(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader), "the game's shader");
  const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  for (int pass = 0; pass < 2; ++pass) {
    const char* source =
        "void main(uint id : SV_VertexID, out float4 position : SV_Position, out nointerpolation uint mode : MODE) {"
        "  float2 uv = float2((id << 1) & 2, id & 2);"
        "  position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); mode = GREY; }";
    const D3D_SHADER_MACRO defines[] = {{"GREY", (pass == 0) ? "1" : "0"}, {}};
    ComPtr<ID3DBlob> blob;
    Require(D3DCompile(source, std::strlen(source), "vs", defines, nullptr, "main", "vs_5_0", 0, 0, &blob, nullptr), "vertex shader");
    ComPtr<ID3D11VertexShader> vertex_shader;
    Require(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader), "vertex shader");
    ComPtr<ID3D11ShaderResourceView> from;
    ComPtr<ID3D11RenderTargetView> to;
    Require(device->CreateShaderResourceView(pictures[pass].Get(), nullptr, &from), "view");
    Require(device->CreateRenderTargetView(pictures[pass + 1].Get(), nullptr, &to), "target");
    if (pass == 0) {
      ComPtr<ID3D11RenderTargetView> frame;
      Require(device->CreateRenderTargetView(pictures[0].Get(), nullptr, &frame), "frame");
      context->ClearRenderTargetView(frame.Get(), color.data());
    }
    ID3D11ShaderResourceView* none = nullptr;
    context->PSSetShaderResources(0, 1, &none);
    context->OMSetRenderTargets(1, to.GetAddressOf(), nullptr);
    context->PSSetShaderResources(0, 1, from.GetAddressOf());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->Draw(3, 0);
  }
  const ComPtr<ID3D11Texture2D> staging = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, D3D11_USAGE_STAGING);
  context->CopyResource(staging.Get(), pictures[2].Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read back");
  std::array<float, 4> result;
  std::memcpy(result.data(), static_cast<const uint8_t*>(mapped.pData) + (mapped.RowPitch * (SIZE / 2)) + (16 * (SIZE / 2)), 16);
  context->Unmap(staging.Get(), 0);
  return result;
}

inline int Run(int argc, char** argv) try {
  int failures = 0;
  const auto check = [&failures](bool condition, const char* label) {
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", label);
    failures += condition ? 0 : 1;
  };

  res::upgrade::Use(DLL_PROCESS_ATTACH);  // the resource records
  ConfigureAddon();
  const format grey = WrittenFormat(FS_GREY, format::r10g10b10a2_unorm);
  check(grey == format::r16g16b16a16_float, "records: the grey picture is written in 16 bits");
  check(WrittenFormat(FS_GREY, format::r10g10b10a2_typeless) == format::r16g16b16a16_float, "records: a typeless one too");
  check(WrittenFormat(FS_GREY, format::r8g8b8a8_unorm) == format::r16g16b16a16_float, "records: back into the frame in 16 bits");
  check(WrittenFormat(0u, format::r10g10b10a2_unorm) == format::r10g10b10a2_unorm, "CONTROL records: a shader in no list leaves a 10-bit picture");
  std::erase_if(renodx::mods::swapchain::resource_upgrade_infos, [](const auto& info) { return info.old_format != format::r8g8b8a8_unorm; });
  const format without_rule = WrittenFormat(FS_GREY, format::r10g10b10a2_unorm);
  check(without_rule == format::r10g10b10a2_unorm, "planted, records: with the 10-bit rules left out the grey picture stays 10-bit");

  if (argc > 2 && std::strcmp(argv[2], "--records") == 0) {
    std::printf("The card's part left out (--records).\n");
  } else {
    std::ifstream file("D:/Dev/renodx/bin/cmd_Decompiler-1.3.16/dump_shader_twtroy_pack/cso/0x8CA9434B.ps_5_0.cso", std::ios::binary);
    const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (code.empty()) throw std::runtime_error("no game shader 0x8CA9434B.ps_5_0.cso (the shader dumps' folder)");
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context),
            "no device");
    // fs_grey: 70 % of the way to its brightness (0.3, 0.59, 0.11). A negative channel: a wide colour.
    for (const std::array<float, 4>& color : {std::array<float, 4>{4.f, 4.f, 4.f, 1.f}, {4.f, 1.f, 0.25f, 1.f}, {2.f, 0.5f, -0.5f, 1.f}}) {
      const float brightness = (0.3f * color[0]) + (0.59f * color[1]) + (0.11f * color[2]);
      const auto off = [&](const std::array<float, 4>& back) {
        float largest = 0.f;
        for (int c = 0; c < 3; ++c) largest = (std::max)(largest, std::abs(back[c] - (color[c] + ((brightness - color[c]) * 0.7f))));
        return largest;
      };
      // reshade::api::format's values are DXGI's.
      const float ours = off(ThereAndBack(device.Get(), context.Get(), code, static_cast<DXGI_FORMAT>(grey), color));
      const float planted = off(ThereAndBack(device.Get(), context.Get(), code, static_cast<DXGI_FORMAT>(without_rule), color));
      std::printf("  (%g, %g, %g): %g off the game's grey, %g with the rule left out\n", color[0], color[1], color[2], ours, planted);
      check(ours <= 4e-3f, "card: the light comes back as itself x the game's grey");
      check(planted > 0.1f, "planted, card: with the rule left out it does not");
    }
  }
  std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAILED: %s\n", error.what());
  return 1;
}

}  // namespace menu_grey_test
