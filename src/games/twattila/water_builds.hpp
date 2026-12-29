/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_WATER_BUILDS_HPP_
#define SRC_GAMES_TWATTILA_WATER_BUILDS_HPP_

// Far Water From Waves (R-2824): a river's or a plane's draw runs a build of its shader that also writes the mean and the spread of its waves into
// a fifth target (water_effects.hpp PatchWaterWidths, water_lobe.hlsli), which the rays and Ray Reconstruction's guides read in place of the one
// random wave a far pixel shows; with Flatter Waves another build (PatchFlatWaves), one wave of no spread in the same target, no moments. The
// builds come from the shaders' final bytes (caustics and wave normal in them); Waves Around Wading Units takes
// its own from here too (PatchWaterWaves before PatchWaterWidths). The addon sets `host`, registers OnInitWater, and OnWaterBuild for each of
// SHADERS in front of water_effects::OnWaterDraw (finalize runs backwards: these bindings come off last); it forwards OnDestroyDevice.

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>
#include <include/reshade.hpp>
#include <embed/shaders.h>
#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./anti_aliasing.hpp"
#include "./frame_history.hpp"
#include "./rt_scene.hpp"
#include "./surface_targets.hpp"
#include "./water_effects.hpp"

namespace twattila::water_builds {

using Microsoft::WRL::ComPtr;

// The river's three builds, the plane and the placed water: those that take their normal from the river's map.
constexpr std::array<uint32_t, 5> SHADERS = {0x2E9F5935, 0x52228234, 0x5CB9A865, 0xC9FBACCB, 0x2E69BF8E};
constexpr UINT GAME_TARGETS = water_effects::WATER_LOBE_TARGET;
constexpr uint32_t FLAT = 1;  // DrawnWaves: Flatter Waves

struct Frame {
  uint64_t number = 0;
  ID3D11RenderTargetView* lobe_target = nullptr;  // Shared::rt_water_lobe, the G-buffer's size (null: the row is off)
  ID3D11ShaderResourceView* lobe = nullptr;
  ID3D11UnorderedAccessView* lobe_writes = nullptr;
  uint32_t width = 0;
  uint32_t height = 0;
  float mip_bias = 0.f;  // log2(drawn / shown)
  bool flat = false;     // Flatter Waves
};
struct Host {
  Frame (*frame)() = nullptr;
  void (*before_shared_writes)(ID3D11DeviceContext* native) = nullptr;
};
static Host host;

namespace internal {

// A normal map's moments; `views` empty: they could not be made. `game_view` keeps the map's address its own, and is the last to hold it
// once the game let go.
struct Moments {
  ComPtr<ID3D11ShaderResourceView> game_view;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;  // slopes, squares
};
struct Runtime {
  ComPtr<ID3D11Device> device;
  std::array<std::unordered_map<uint32_t, ComPtr<ID3D11PixelShader>>, 2> builds;  // From Waves', Flatter Waves', by the game's hash; null: not as expected
  std::unordered_map<ID3D11Resource*, Moments> moments;               // by the game's map
  ComPtr<ID3D11ComputeShader> make_moments;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11SamplerState> sampler;
  float sampler_bias = 0.f;
  uint64_t moments_frame = UINT64_MAX;  // the last one that made a map's
  uint64_t cleared_frame = UINT64_MAX;  // the last one with a taken draw
  // From the frame's first taken draw to its present: the target's views.
  ComPtr<ID3D11ShaderResourceView> lobe;
  ComPtr<ID3D11UnorderedAccessView> lobe_writes;
  ComPtr<ID3D11ComputeShader> clean;
  bool size_logged = false;
  bool taken_logged = false;
};
static Runtime runtime;
static std::mutex codes_mutex;
// The shaders' bytes by the game's hash, every patch in them but the drawn surface's targets (BuildCode adds them last); under codes_mutex.
static std::unordered_map<uint32_t, std::vector<uint8_t>> codes;

// The build's bytes with the drawn surface's targets, 5 up, as the game's own build has them (surface_targets.hpp). Empty: refused.
inline std::vector<uint8_t> BuildCode(std::span<const uint8_t> code, const water_effects::WaterShader& water, bool flat) {
  const auto patched = (flat ? water_effects::PatchFlatWaves(code, water) : water_effects::PatchWaterWidths(code, water, false));
  return (patched.empty() ? patched : dxbc::AddSurfaceTargets(patched, drawn_surface::Plant(water.hash), drawn_surface::FaceMark(water.hash)));
}

// water_moments.cs_5_0.hlsl over the bound map's first level, then every level from the one above it.
inline Moments MakeMoments(ID3D11DeviceContext* native, ID3D11ShaderResourceView* map, const D3D11_TEXTURE2D_DESC& map_desc) {
  struct Constants {
    std::array<uint32_t, 2> size;
    uint32_t first_level = 0;
    uint32_t padding = 0;
  };
  auto* device = runtime.device.Get();
  if (!runtime.make_moments) {
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateComputeShader(__water_moments.data(), __water_moments.size(), nullptr, runtime.make_moments.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&constants_desc, nullptr, runtime.constants.ReleaseAndGetAddressOf()))) {
      runtime.make_moments.Reset();
      return {};
    }
  }
  Moments made;
  std::array<ComPtr<ID3D11Texture2D>, 2> textures;
  constexpr std::array<DXGI_FORMAT, 2> FORMATS = {DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT};
  const auto levels = static_cast<UINT>(std::bit_width(std::max(map_desc.Width, map_desc.Height)));
  for (size_t index = 0; index < textures.size(); ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = map_desc.Width, .Height = map_desc.Height, .MipLevels = levels, .ArraySize = 1, .Format = FORMATS.at(index),
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    if (FAILED(device->CreateTexture2D(&desc, nullptr, textures.at(index).GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(textures.at(index).Get(), nullptr, made.views.at(index).GetAddressOf()))) {
      return {};
    }
  }
  const rt_scene::internal::ComputeState kept(native);
  native->CSSetShader(runtime.make_moments.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, runtime.constants.GetAddressOf());
  constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_WRITES = {};
  constexpr std::array<ID3D11ShaderResourceView*, 3> NO_READS = {};
  for (UINT level = 0; level < levels; ++level) {
    std::array<ComPtr<ID3D11UnorderedAccessView>, 2> written;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> above;
    for (size_t index = 0; index < textures.size(); ++index) {
      const D3D11_UNORDERED_ACCESS_VIEW_DESC written_desc = {.Format = FORMATS.at(index), .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
      const D3D11_SHADER_RESOURCE_VIEW_DESC above_desc = {.Format = FORMATS.at(index), .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                          .Texture2D = {.MostDetailedMip = std::max(level, 1u) - 1u, .MipLevels = 1}};
      if (FAILED(device->CreateUnorderedAccessView(textures.at(index).Get(), &written_desc, written.at(index).GetAddressOf()))
          || (level != 0 && FAILED(device->CreateShaderResourceView(textures.at(index).Get(), &above_desc, above.at(index).GetAddressOf())))) {
        return {};
      }
    }
    const Constants constants = {.size = {std::max(map_desc.Width >> level, 1u), std::max(map_desc.Height >> level, 1u)}, .first_level = (level == 0 ? 1u : 0u)};
    native->UpdateSubresource(runtime.constants.Get(), 0, nullptr, &constants, 0, 0);
    const std::array<ID3D11ShaderResourceView*, 3> read = {(level == 0 ? map : nullptr), above[0].Get(), above[1].Get()};
    const std::array<ID3D11UnorderedAccessView*, 2> targets = {written[0].Get(), written[1].Get()};
    native->CSSetUnorderedAccessViews(0, 2, NO_WRITES.data(), nullptr);
    native->CSSetShaderResources(0, 3, read.data());
    native->CSSetUnorderedAccessViews(0, 2, targets.data(), nullptr);
    native->Dispatch((constants.size[0] + 7) / 8, (constants.size[1] + 7) / 8, 1);
  }
  native->CSSetUnorderedAccessViews(0, 2, NO_WRITES.data(), nullptr);
  native->CSSetShaderResources(0, 3, NO_READS.data());
  return made;
}

// What a taken draw had, put back behind it.
struct Taken {
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11SamplerState> sampler;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  uint32_t waves = 0;  // DrawnWaves
};
static Taken taken;

// `view` as the fifth target, the others and the depth as they stand (object_motion.hpp may have bound the drawn surface's meanwhile).
inline void BindFifth(ID3D11DeviceContext* native, ID3D11RenderTargetView* view) {
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> held;
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(static_cast<UINT>(held.size()), held[0].GetAddressOf(), depth.GetAddressOf());
  std::array<ID3D11RenderTargetView*, held.size()> bound = {};
  for (size_t index = 0; index < held.size(); ++index) bound.at(index) = held.at(index).Get();
  bound.at(GAME_TARGETS) = view;
  native->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth.Get());
}

// The draw's build, moments, sampler and fifth target bound. False: today's draw.
inline bool TakeDraw(ID3D11DeviceContext* native, uint32_t hash) {
  const Frame frame = host.frame();
  if (frame.lobe_target == nullptr || !frame_history::MainViewport(native)) return false;
  // Four targets of the lobe's size with one sample, the fifth free (above it stand the drawn surface's), no view for writing beside them, no
  // blending (a UINT target can not), red and green written.
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  Taken draw;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets[0].GetAddressOf(), nullptr);
  for (size_t index = 0; index <= GAME_TARGETS; ++index) {
    if ((targets.at(index) != nullptr) != (index < GAME_TARGETS)) return false;
  }
  for (const auto& target : std::span(targets).first(GAME_TARGETS)) {
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    target->GetResource(resource.GetAddressOf());
    if (FAILED(resource.As(&texture))) return false;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1) return false;
    if (desc.Width != frame.width || desc.Height != frame.height) {
      if (!std::exchange(runtime.size_logged, true)) {
        renodx::utils::log::w(std::format("[Total War] Far Water From Waves: the water's targets are {} x {}, not {} x {}: it keeps today's look.",
                                          desc.Width, desc.Height, frame.width, frame.height));
      }
      return false;
    }
  }
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT - GAME_TARGETS> writes;
  native->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, GAME_TARGETS, static_cast<UINT>(writes.size()), writes[0].GetAddressOf());
  if (std::ranges::any_of(writes, [](const auto& view) { return view != nullptr; })) return false;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  if (blend) {
    D3D11_BLEND_DESC desc = {};
    blend->GetDesc(&desc);
    constexpr UINT RED_GREEN = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN;
    const auto& rules = desc.RenderTarget[desc.IndependentBlendEnable != FALSE ? water_effects::WATER_LOBE_TARGET : 0];
    if (rules.BlendEnable != FALSE || (rules.RenderTargetWriteMask & RED_GREEN) != RED_GREEN) return false;
  }

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (runtime.device != device) runtime = {.device = device};
  const auto& water = *std::ranges::find(water_effects::water_shaders, hash, &water_effects::WaterShader::hash);
  const auto [build, added] = runtime.builds.at(frame.flat ? 1 : 0).try_emplace(hash);
  if (added) {
    std::vector<uint8_t> code;
    {
      const std::unique_lock lock(codes_mutex);
      if (const auto found = codes.find(hash); found != codes.end()) {
        code = BuildCode(found->second, water, frame.flat);
      }
    }
    if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, build->second.GetAddressOf()))) {
      build->second.Reset();
      renodx::utils::log::w(std::format("[Total War] Far Water From Waves: water shader {:08X} is not as expected, it keeps today's look.", hash));
    }
  }
  if (!build->second) return false;

  std::array<ID3D11ShaderResourceView*, 2> moment_views = {};  // Flatter Waves reads none, nor their sampler
  if (!frame.flat) {
    // The map's moments: the game's map never changes, at most one a frame.
    ComPtr<ID3D11ShaderResourceView> map;
    native->PSGetShaderResources(water.normal_slot, 1, map.GetAddressOf());
    if (!map) return false;
    ComPtr<ID3D11Resource> map_resource;
    map->GetResource(map_resource.GetAddressOf());
    auto moments = runtime.moments.find(map_resource.Get());
    if (moments == runtime.moments.end()) {
      if (runtime.moments_frame == frame.number) return false;
      runtime.moments_frame = frame.number;
      std::erase_if(runtime.moments, [](const auto& entry) {
        const auto& [resource, kept] = entry;
        kept.game_view->AddRef();
        return kept.game_view->Release() == 1;
      });
      ComPtr<ID3D11Texture2D> texture;
      D3D11_TEXTURE2D_DESC desc = {};
      if (SUCCEEDED(map_resource.As(&texture))) texture->GetDesc(&desc);
      moments = runtime.moments.emplace(map_resource.Get(), (desc.Width != 0 && desc.ArraySize == 1) ? MakeMoments(native, map.Get(), desc) : Moments{}).first;
      moments->second.game_view = map;
      if (!moments->second.views[1]) renodx::utils::log::w("[Total War] Far Water From Waves: no moments of a water normal map, its water keeps today's look.");
    }
    if (!moments->second.views[1]) return false;
    if (!runtime.sampler || runtime.sampler_bias != frame.mip_bias) {
      const D3D11_SAMPLER_DESC desc = water_effects::WaterSampler(frame.mip_bias);
      if (FAILED(device->CreateSamplerState(&desc, runtime.sampler.ReleaseAndGetAddressOf()))) return false;
      runtime.sampler_bias = frame.mip_bias;
    }
    moment_views = {moments->second.views[0].Get(), moments->second.views[1].Get()};
  }

  if (runtime.cleared_frame != frame.number) {
    runtime.cleared_frame = frame.number;
    host.before_shared_writes(native);
    constexpr std::array<float, 4> NONE = {};
    native->ClearRenderTargetView(frame.lobe_target, NONE.data());
    runtime.lobe = frame.lobe;
    runtime.lobe_writes = frame.lobe_writes;
  }
  native->PSGetShader(draw.shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetSamplers(water_effects::WATER_SAMPLER_SLOT, 1, draw.sampler.GetAddressOf());
  native->PSGetShaderResources(water_effects::WATER_SLOPES_SLOT, 2, draw.views[0].GetAddressOf());
  BindFifth(native, frame.lobe_target);
  native->PSSetShader(build->second.Get(), nullptr, 0);
  if (!frame.flat) {
    native->PSSetSamplers(water_effects::WATER_SAMPLER_SLOT, 1, runtime.sampler.GetAddressOf());
    native->PSSetShaderResources(water_effects::WATER_SLOPES_SLOT, 2, moment_views.data());
  }
  draw.waves = (frame.flat ? FLAT : 0u);
  taken = std::move(draw);
  if (!std::exchange(runtime.taken_logged, true)) {
    renodx::utils::log::i(std::format("[Total War] Far Water, {}: water shader {:08X} runs with it.", (frame.flat ? "Flatter Waves" : "From Waves"), hash));
  }
  return true;
}

inline void PutBack(ID3D11DeviceContext* native) {
  const Taken draw = std::exchange(taken, {});
  BindFifth(native, nullptr);
  native->PSSetShader(draw.shader.Get(), nullptr, 0);
  native->PSSetSamplers(water_effects::WATER_SAMPLER_SLOT, 1, draw.sampler.GetAddressOf());
  native->PSSetShaderResources(water_effects::WATER_SLOPES_SLOT, 2, draw.views[0].GetAddressOf());
}

}  // namespace internal

// Which other wave normal than the game's the draw that runs now has, for its second draw in full shadow (late_light.hpp): the bed's light there is
// 1 - what the wave mirrors, one normal for both [NV: Godot fork 49a825d brdf_inc.glsl:1002-1004]. From Waves: none (it changes the sun's highlight alone).
[[nodiscard]] inline uint32_t DrawnWaves() { return internal::taken.waves; }
// `code`, the game's or its whole-light build, with those waves; empty: not as expected.
[[nodiscard]] inline std::vector<uint8_t> WithWaves(std::span<const uint8_t> code, uint32_t hash, uint32_t waves) {
  const auto& water = *std::ranges::find(water_effects::water_shaders, hash, &water_effects::WaterShader::hash);
  return ((waves & FLAT) != 0 ? water_effects::PatchFlatWaves(code, water) : std::vector<uint8_t>(code.begin(), code.end()));
}

// This frame's water stands in the lobe's target.
[[nodiscard]] inline bool Written(uint64_t frame) { return internal::runtime.cleared_frame == frame; }

// This frame's lobe for the guides; null: no river drawn.
[[nodiscard]] inline ID3D11ShaderResourceView* Lobe() { return internal::runtime.lobe.Get(); }

// Before the guides read it: 0 where the G-buffer (`colour`, `material`) shows no river any more (water_lobe_clean.cs_5_0.hlsl).
inline void Clean(ID3D11DeviceContext* native, ID3D11ShaderResourceView* colour, ID3D11ShaderResourceView* material) {
  auto& runtime = internal::runtime;
  if (!runtime.lobe_writes || colour == nullptr || material == nullptr) return;
  if (!runtime.clean && FAILED(runtime.device->CreateComputeShader(__water_lobe_clean.data(), __water_lobe_clean.size(), nullptr, runtime.clean.GetAddressOf()))) return;
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  runtime.lobe_writes->GetResource(resource.GetAddressOf());
  if (FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const rt_scene::internal::ComputeState kept(native);
  const std::array<ID3D11ShaderResourceView*, 2> read = {colour, material};
  native->CSSetShader(runtime.clean.Get(), nullptr, 0);
  native->CSSetShaderResources(0, static_cast<UINT>(read.size()), read.data());
  native->CSSetUnorderedAccessViews(0, 1, runtime.lobe_writes.GetAddressOf(), nullptr);
  native->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
}

// At each present: the next frame has no lobe before its first river.
inline void OnPresent() {
  internal::runtime.lobe.Reset();
  internal::runtime.lobe_writes.Reset();
}

// The game made a water shader: its bytes with every other patch in them, before the drawn surface's targets went in.
inline void OnInitWater(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  for (const auto& identity : info->shader_details) {
    if (std::ranges::find(SHADERS, identity.shader_hash) == SHADERS.end()) continue;
    for (const auto& subobject : std::span(subobjects, subobject_count)) {
      if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
      const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
      if (desc == nullptr || desc->code == nullptr) continue;
      const auto code = drawn_surface::CodeBefore({static_cast<const uint8_t*>(desc->code), desc->code_size});
      const std::unique_lock lock(internal::codes_mutex);
      internal::codes[identity.shader_hash] = std::vector<uint8_t>(code.begin(), code.end());
    }
  }
}

constexpr auto OnWaterBuild = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr || host.frame == nullptr || !internal::TakeDraw(native, command.matched_shader_hash)) return {};
  return {.finalize_callback = [](Context& post, const void*) {
    internal::PutBack(reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native()));
  }};
};

// The game's device is going away: the objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  if (internal::runtime.device.Get() == reinterpret_cast<ID3D11Device*>(device->get_native())) {
    internal::runtime = {};
  }
}

}  // namespace twattila::water_builds

#endif  // SRC_GAMES_TWATTILA_WATER_BUILDS_HPP_
