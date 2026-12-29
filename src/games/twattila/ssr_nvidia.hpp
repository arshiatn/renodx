/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <utility>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./battle_fog.hpp"
#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./levelled_texture.hpp"
#include "./pass_dump.hpp"
#include "./pass_timing.hpp"
#include "./sky_filter.hpp"
#include "./ssr_amd.hpp"
#include "./ssr_hiz.hpp"

// NVIDIA's screen-space reflections in place of the game's march (ssr_nvidia.hlsli; Attila 64's Reflection Method "NVIDIA",
// R-2815). On the game's reflection draw (ssr00 / ssr01), once a frame, from the inputs it reads: the depth pyramid
// (ssr_depth, ssr_depth_down), the march (ssr_nvidia) and the chain of blurs (ssr_nvidia_blur). The draw itself then writes
// the environment alone (b10's z) and, at full size, its factor into a third target; the game's two blurs run over that
// environment, and our build of the second lays the chain over it (OnBlurDraw). On land that environment is the sky filtered by
// roughness (sky_filter.hpp), and the blurs take their centre alone, at half size
// the second reads sky and occlusion itself. Every pixel is traced, not only those the
// draw shines on: the blur weighs by confidence, and untraced neighbours would thin out a small shiny thing. Under Ray
// Reconstruction ssr_rr_hits_nvidia makes its specular hit distance from the march's lengths. D3D11, single-sample.
// Shine on Rough Surfaces at NVIDIA: on that land the second blur lays on her strength (SsrNvidiaShine, from the table shine_table.cs makes
// once) in place of the game's factor, and so does the march at a hit.
// The row's other method, AMD's (ssr_amd.hpp), takes the same way: its picture lies in the chain's place, confidence 1 where
// it reflects; the flags' last level 0 tells it from a chain.
namespace twattila::ssr_nvidia {

using Microsoft::WRL::ComPtr;

// reflections_blur_x, _y and _y_half.
inline constexpr std::array<uint32_t, 3> BLUR_SHADERS = {0xAEA114D4, 0xEAF8F13B, 0x81D33CEF};
// The row (ssr_hierarchical).
enum class Method : uint8_t { GAME, NVIDIA, AMD };
// Our builds of them (the add-on's custom shaders', taken out there: the game's own draw in every other frame).
static std::array<std::span<const uint8_t>, BLUR_SHADERS.size()> blur_codes = {};

namespace internal {

constexpr UINT FLAGS_SLOT = 10;         // rt_reflection.hlsli rt_reflection_flags
// The blurs': the rays' light, the material, the chain, the mark (half size: the stencil), the water's lobe, the filtered sky, the map, the
// strength's table.
constexpr UINT FIRST_BLUR_SLOT = 47;
constexpr UINT BLUR_VIEWS = 8;
// The second blur's at half size: the occlusion the draw had, the rays' (rt_reflection.hlsli t_rt_specular_occlusion) and the ambient one
// (t_ssr_ambient), and where the draw had them.
constexpr std::array<UINT, 2> OCCLUSION_SLOTS = {46, 55};
constexpr std::array<UINT, 2> DRAW_OCCLUSION_SLOTS = {46, 7};
constexpr UINT WATER_LOBE_SLOT = 51;    // rt_reflection.hlsli t_water_lobe, the reflection pass's too
constexpr UINT SKY_SLOT = 52;           // ssr_nvidia.hlsli t_filtered_sky, the reflection pass's too
constexpr UINT CHAIN_SAMPLER_SLOT = 8;  // ssr_nvidia.hlsli s_ssr_chain, the reflection pass's too
constexpr UINT LIGHTING_SLOT = 11;      // the half-size blur's: the reflection pass's b1 and b2 (ssr_environment.hlsli)
constexpr float MOST_STEPS = 512.f;     // the march's, at Reflection Quality 1 [NV: RTXPT IntroSample/ReflectionRenderer.cpp RenderSSR]
constexpr uint32_t IDLE_FRAMES = 600;   // without a chain, then its textures go (made again at the next one)
constexpr UINT TOP_LEVEL = 11;          // the march's highest level at most [NV: SSRPasses.hlsl:490]
constexpr UINT MARCH_VIEWS = 11;        // ssr_nvidia.cs's t0 to t10
constexpr UINT SHINE_TABLE_SIDE = 64;   // [NV: RTXPT BRDFLUTGenerator.hlsl:22]
constexpr uint32_t NVIDIA_SHINE = 4;    // rt_reflection.hlsli RtNvidiaShine, beside the rays' form in the flags' y

// ssr_nvidia.cs's ssr_nvidia.
struct MarchSettings {
  std::array<uint32_t, 2> view_size = {};
  std::array<uint32_t, 2> chain_size = {};
  float buffers_scale = 1.f;
  uint32_t frame = 0;
  uint32_t steps = 0;
  int32_t top_level = 0;
  uint32_t nvidia_shine = 0;
  std::array<uint32_t, 3> padding = {};
};
static_assert(sizeof(MarchSettings) == 3 * 16);

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool made = false;  // the shaders, buffers and the sampler
  AskAgain again;     // one of them was refused: neither the pass nor the rays' blurs ask meanwhile
  ComPtr<ID3D11ComputeShader> depth;
  ComPtr<ID3D11ComputeShader> depth_down;
  ComPtr<ID3D11ComputeShader> march;
  ComPtr<ID3D11ComputeShader> blur;
  ComPtr<ID3D11ComputeShader> hit_distance;
  ComPtr<ID3D11ComputeShader> fill_shine_table;
  std::array<ComPtr<ID3D11PixelShader>, BLUR_SHADERS.size()> game_blurs;
  ComPtr<ID3D11Buffer> march_settings;
  ComPtr<ID3D11Buffer> hit_distance_settings;
  ComPtr<ID3D11Buffer> flags;
  ComPtr<ID3D11SamplerState> trilinear_clamp;
  LevelledTexture pyramid;  // the view's size
  LevelledTexture chain;    // the size of the view's part of the reflection target
  LevelledTexture lengths;  // the chain's, one level; under Ray Reconstruction alone
  LevelledTexture shine_table;  // 16 KB, once a device, at the first draw with NVIDIA's strength
  // The full-size draw's third target (reflections_blur_y's t50).
  std::array<UINT, 2> mark_size = {};
  ComPtr<ID3D11RenderTargetView> mark_rtv;
  ComPtr<ID3D11ShaderResourceView> mark_view;
};

struct Runtime {
  std::shared_mutex mutex;
  Method method = Method::GAME;
  ssr_amd::Settings amd;
  bool nvidia_shine = false;  // Shine on Rough Surfaces
  uint32_t steps = 0;
  uint32_t frame = 0;
  uint32_t idle_frames = 0;     // since the last chain
  bool built = false;           // this frame's chain is there, of the depth and into the target below
  ComPtr<ID3D11ShaderResourceView> built_depth;
  ComPtr<ID3D11RenderTargetView> built_target;
  std::array<std::array<UINT, 2>, 2> asked_sizes = {};  // the view's and the chain's
  AskAgain again;               // objects could not be made for them: the game's march meanwhile
  AskAgain lengths_again;       // the lengths' alone: the picture without them
  bool measures = false;        // the lengths of this frame's march are there
  bool half_size = false;
  UINT last_level = 0;          // the full-size chain's; 0: AMD's picture
  std::array<UINT, 2> view_size = {};
  // The method's own, for the blurs and Ray Reconstruction's distance.
  ComPtr<ID3D11ShaderResourceView> chain_view;
  ComPtr<ID3D11ShaderResourceView> lengths_view;
  // The draw between OnReflectionDraw and OnReflectionDrawn: the game's targets while the mark is bound with them.
  bool drawing = false;
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  ComPtr<ID3D11DepthStencilView> game_depth;
  // The reflection pass's, for this frame's blurs: the rays' light (null without), the material and (half size) the stencil.
  ComPtr<ID3D11ShaderResourceView> rays_view;
  ComPtr<ID3D11ShaderResourceView> material_view;
  ComPtr<ID3D11ShaderResourceView> stencil_view;
  ComPtr<ID3D11ShaderResourceView> water_lobe_view;  // HoldRays'
  bool water_lobe_bound = false;                     // in the reflection pass, until OnReflectionDrawn
  // The filtered sky, the pass's map and its lighting and parameters, for the draw and this frame's blurs.
  ComPtr<ID3D11ShaderResourceView> sky_view;
  ComPtr<ID3D11ShaderResourceView> map_view;
  std::array<ComPtr<ID3D11Buffer>, 2> pass_constants;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> occlusion_views;
  // The game's in the draw between the two.
  ComPtr<ID3D11ShaderResourceView> game_sky_slot;
  ComPtr<ID3D11SamplerState> game_sky_sampler;
  ComPtr<ID3D11Buffer> rays_flags;  // the pass's flags with whole ray-traced reflections (HoldRays; null without)
  // The game's bindings a blur draw changed, put back after it.
  struct {
    ComPtr<ID3D11PixelShader> shader;
    std::array<ComPtr<ID3D11ShaderResourceView>, BLUR_VIEWS> views;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> flags;
    std::array<ComPtr<ID3D11Buffer>, 2> pass_constants;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> occlusion_views;
  } game_blur;
  DeviceObjects objects;
};

static Runtime runtime;

// The game's views of the frame: held longer they would keep its textures over a resize.
inline void ReleaseFrame() {
  runtime.built = false;
  runtime.built_depth.Reset();
  runtime.built_target.Reset();
  runtime.drawing = false;
  runtime.game_targets = {};
  runtime.game_depth.Reset();
  runtime.rays_view.Reset();
  runtime.rays_flags.Reset();
  runtime.material_view.Reset();
  runtime.stencil_view.Reset();
  runtime.chain_view.Reset();
  runtime.lengths_view.Reset();
  runtime.water_lobe_view.Reset();
  runtime.sky_view.Reset();
  runtime.map_view.Reset();
  runtime.pass_constants = {};
  runtime.occlusion_views = {};
  runtime.game_sky_slot.Reset();
  runtime.game_sky_sampler.Reset();
}

// The device's shaders, buffers and sampler; false: not all of them.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = runtime.objects;
  if (objects.device.Get() == device && (objects.made || objects.again.Waits(runtime.frame))) return objects.made;
  objects = {.device = device, .again = (objects.device.Get() == device ? objects.again : AskAgain{})};
  const auto compute = [device](std::span<const uint8_t> code, ComPtr<ID3D11ComputeShader>* shader) {
    return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const auto constants = [device](UINT size, ComPtr<ID3D11Buffer>* buffer) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    return SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer->GetAddressOf()));
  };
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
      .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
      .ComparisonFunc = D3D11_COMPARISON_NEVER,
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  objects.made = compute(__ssr_depth, &objects.depth) && compute(__ssr_depth_down, &objects.depth_down)
                 && compute(__ssr_nvidia, &objects.march) && compute(__ssr_nvidia_blur, &objects.blur)
                 && compute(__ssr_rr_hits_nvidia, &objects.hit_distance) && compute(__shine_table, &objects.fill_shine_table)
                 && constants(sizeof(MarchSettings), &objects.march_settings)
                 && constants(sizeof(ssr_hiz::internal::HitDistanceSettings), &objects.hit_distance_settings)
                 && constants(4 * sizeof(uint32_t), &objects.flags)
                 && SUCCEEDED(device->CreateSamplerState(&sampler_desc, objects.trilinear_clamp.GetAddressOf()));
  for (size_t index = 0; index < blur_codes.size(); ++index) {
    objects.made = objects.made
                   && SUCCEEDED(device->CreatePixelShader(blur_codes[index].data(), blur_codes[index].size(), nullptr,
                                                          objects.game_blurs[index].GetAddressOf()));
  }
  if (objects.made) {
    objects.again = {};
  } else {
    objects.again.Failed(runtime.frame);
  }
  return objects.made;
}

// The textures' memory back; the shaders stay (the whole ray-traced reflections' blurs too).
inline void ReleaseTextures() {
  auto& objects = runtime.objects;
  ssr_amd::Release();
  sky_filter::Release();
  objects.pyramid = {};
  objects.chain = {};
  objects.lengths = {};
  objects.mark_size = {};
  objects.mark_rtv.Reset();
  objects.mark_view.Reset();
}

// The full-size draw's third target; false: not available.
inline bool PrepareMark(std::array<UINT, 2> size) {
  auto& objects = runtime.objects;
  if (objects.mark_view && objects.mark_size == size) return true;
  objects.mark_rtv.Reset();
  objects.mark_view.Reset();
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = size[0],
      .Height = size[1],
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R16G16_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
  };
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(objects.device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
      || FAILED(objects.device->CreateRenderTargetView(texture.Get(), nullptr, objects.mark_rtv.GetAddressOf()))
      || FAILED(objects.device->CreateShaderResourceView(texture.Get(), nullptr, objects.mark_view.GetAddressOf()))) {
    objects.mark_view.Reset();
    return false;
  }
  objects.mark_size = size;
  return true;
}

// This frame's pyramid, march and chain, from the draw's own: `game_constants` its camera, lighting and parameters (b0-b2),
// `inputs` its normals, the pyramid's place, its light, material, colours, the filtered sky, its terrain map and stencil, then the fog
// (battle_fog.hpp LastFrames) and the strength's table.
inline void Build(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth_view, const std::array<ID3D11Buffer*, 3>& game_constants,
                  std::array<ID3D11ShaderResourceView*, MARCH_VIEWS> inputs, const MarchSettings& settings, bool measure) {
  auto& objects = runtime.objects;
  // Pass dump (test only): the inputs and the outputs before and after.
  const pass_dump::Pass dump(native, "ssr.nvidia");
  if (pass_dump::Recording()) {
    pass_dump::Resource(native, "ssr.depth", depth_view);
    pass_dump::Resource(native, "ssr.camera", game_constants[0]);
    pass_dump::Resource(native, "ssr.normal", inputs[0]);
    pass_dump::Resource(native, "ssr.light", inputs[2]);
    pass_dump::Resource(native, "ssr.material", inputs[3]);
    pass_dump::Resource(native, "ssr.chain", objects.chain.view.Get());
  }
  native->UpdateSubresource(objects.march_settings.Get(), 0, nullptr, &settings, 0, 0);
  const ComputeBindings<MARCH_VIEWS, 4, 2> game_bindings(native);
  constexpr std::array<ID3D11ShaderResourceView*, MARCH_VIEWS> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_UAVS = {};
  native->CSSetShaderResources(0, MARCH_VIEWS, NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, 2, NO_UAVS.data(), nullptr);
  const std::array<ID3D11Buffer*, 4> constants = {game_constants[0], objects.march_settings.Get(), game_constants[1], game_constants[2]};
  native->CSSetConstantBuffers(0, 4, constants.data());
  native->CSSetSamplers(0, 1, objects.trilinear_clamp.GetAddressOf());
  // The view off before the level is written, the written level bound before it is read.
  const auto fill_level = [native](const LevelledTexture& texture, size_t level, ID3D11ShaderResourceView* source) {
    ID3D11ShaderResourceView* no_view = nullptr;
    native->CSSetShaderResources(0, 1, &no_view);
    native->CSSetUnorderedAccessViews(0, 1, texture.level_uavs[level].GetAddressOf(), nullptr);
    native->CSSetShaderResources(0, 1, &source);
    native->Dispatch((std::max(texture.size[0] >> level, 1u) + 7) / 8, (std::max(texture.size[1] >> level, 1u) + 7) / 8, 1);
  };
  {
    const pass_timing::OwnPass mark(native, "ssr_nv_depth", pass_timing::Stage::COMPUTE);
    native->CSSetShader(objects.depth.Get(), nullptr, 0);
    fill_level(objects.pyramid, 0, depth_view);
    native->CSSetShader(objects.depth_down.Get(), nullptr, 0);
    for (size_t level = 1; level < objects.pyramid.level_uavs.size(); ++level) {
      fill_level(objects.pyramid, level, objects.pyramid.level_views[level - 1].Get());
    }
  }
  {
    const pass_timing::OwnPass mark(native, "ssr_nv_march", pass_timing::Stage::COMPUTE);
    const std::array<ID3D11UnorderedAccessView*, 2> outputs = {objects.chain.level_uavs[0].Get(),
                                                               (measure ? objects.lengths.level_uavs[0].Get() : nullptr)};
    inputs[1] = objects.pyramid.view.Get();
    native->CSSetShader(objects.march.Get(), nullptr, 0);
    native->CSSetShaderResources(0, MARCH_VIEWS, NO_VIEWS.data());
    native->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
    native->CSSetShaderResources(0, MARCH_VIEWS, inputs.data());
    native->Dispatch((settings.chain_size[0] + 7) / 8, (settings.chain_size[1] + 7) / 8, 1);
    native->CSSetUnorderedAccessViews(0, 2, NO_UAVS.data(), nullptr);
  }
  {
    // The march wrote level 0 itself, where hers copies its result there.
    const pass_timing::OwnPass mark(native, "ssr_nv_blur", pass_timing::Stage::COMPUTE);
    native->CSSetShader(objects.blur.Get(), nullptr, 0);
    for (size_t level = 1; level < objects.chain.level_uavs.size(); ++level) {
      fill_level(objects.chain, level, objects.chain.level_views[level - 1].Get());
    }
  }
}

// One of the game's reflection blurs in a frame with the chain or whole ray-traced reflections: our build of it, with the rays' light,
// the chain, the mark and the flags.
constexpr auto OnBlurDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.built && !runtime.rays_flags) return {};
  auto* native = ssr_hiz::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  auto& objects = runtime.objects;
  auto& game = runtime.game_blur;
  native->PSGetShader(game.shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  for (UINT index = 0; index < game.views.size(); ++index) {
    native->PSGetShaderResources(FIRST_BLUR_SLOT + index, 1, game.views[index].ReleaseAndGetAddressOf());
  }
  native->PSGetSamplers(CHAIN_SAMPLER_SLOT, 1, game.sampler.ReleaseAndGetAddressOf());
  native->PSGetConstantBuffers(FLAGS_SLOT, 1, game.flags.ReleaseAndGetAddressOf());
  for (UINT index = 0; index < game.pass_constants.size(); ++index) {
    native->PSGetConstantBuffers(LIGHTING_SLOT + index, 1, game.pass_constants[index].ReleaseAndGetAddressOf());
    native->PSSetConstantBuffers(LIGHTING_SLOT + index, 1, runtime.pass_constants[index].GetAddressOf());
  }
  for (size_t index = 0; index < OCCLUSION_SLOTS.size(); ++index) {
    native->PSGetShaderResources(OCCLUSION_SLOTS[index], 1, game.occlusion_views[index].ReleaseAndGetAddressOf());
    native->PSSetShaderResources(OCCLUSION_SLOTS[index], 1, runtime.occlusion_views[index].GetAddressOf());
  }
  const auto shader = std::ranges::find(BLUR_SHADERS, command.matched_shader_hash) - BLUR_SHADERS.begin();
  const std::array<ID3D11ShaderResourceView*, BLUR_VIEWS> views = {runtime.rays_view.Get(), runtime.material_view.Get(),
                                                                   runtime.chain_view.Get(),
                                                                   (runtime.half_size ? runtime.stencil_view : objects.mark_view).Get(),
                                                                   runtime.water_lobe_view.Get(), runtime.sky_view.Get(), runtime.map_view.Get(),
                                                                   objects.shine_table.view.Get()};
  native->PSSetShader(objects.game_blurs[shader].Get(), nullptr, 0);
  native->PSSetShaderResources(FIRST_BLUR_SLOT, static_cast<UINT>(views.size()), views.data());
  native->PSSetSamplers(CHAIN_SAMPLER_SLOT, 1, objects.trilinear_clamp.GetAddressOf());
  const auto& flags = (runtime.built ? objects.flags : runtime.rays_flags);
  native->PSSetConstantBuffers(FLAGS_SLOT, 1, flags.GetAddressOf());
  // In finalize: a later callback's bypass skips post callbacks.
  return {.finalize_callback = [](Context& drawn, const void*) {
    const std::unique_lock drawn_lock(runtime.mutex);
    auto* drawn_native = ssr_hiz::internal::ImmediateContext(drawn.cmd_list);
    auto& kept = runtime.game_blur;
    if (drawn_native != nullptr) {
      drawn_native->PSSetShader(kept.shader.Get(), nullptr, 0);
      for (UINT index = 0; index < kept.views.size(); ++index) {
        drawn_native->PSSetShaderResources(FIRST_BLUR_SLOT + index, 1, kept.views[index].GetAddressOf());
      }
      drawn_native->PSSetSamplers(CHAIN_SAMPLER_SLOT, 1, kept.sampler.GetAddressOf());
      drawn_native->PSSetConstantBuffers(FLAGS_SLOT, 1, kept.flags.GetAddressOf());
      for (UINT index = 0; index < kept.pass_constants.size(); ++index) {
        drawn_native->PSSetConstantBuffers(LIGHTING_SLOT + index, 1, kept.pass_constants[index].GetAddressOf());
      }
      for (size_t index = 0; index < OCCLUSION_SLOTS.size(); ++index) {
        drawn_native->PSSetShaderResources(OCCLUSION_SLOTS[index], 1, kept.occlusion_views[index].GetAddressOf());
      }
    }
    kept = {};
  }};
};

}  // namespace internal

// Whether the blurs' shaders stand on the game's device: the whole ray-traced reflections need all three (rt_core.hpp Host::whole_blurs).
inline bool PrepareBlurs(ID3D11DeviceContext* native) {
  const std::unique_lock lock(internal::runtime.mutex);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  return internal::PrepareDevice(device.Get());
}

// The game's reflection draw with whole ray-traced reflections bound: their light, their flags and the draw's material, for this
// frame's blurs, which leave them alone but on water (rt_reflection_blur.hlsli). `water_lobe`: the rivers' waves (Far Water From Waves), whose
// amount of reflection the draw and the half-size blur take together (rt_reflection.hlsli RtWaterAmount), and whose likeness says how much of
// the second blur stays (RtRiverLight); null: none.
inline void HoldRays(reshade::api::command_list* cmd_list, ID3D11ShaderResourceView* water_lobe = nullptr) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto* native = ssr_hiz::internal::ImmediateContext(cmd_list);
  if (native == nullptr) return;
  native->PSGetShaderResources(internal::FIRST_BLUR_SLOT, 1, runtime.rays_view.ReleaseAndGetAddressOf());
  native->PSGetShaderResources(2, 1, runtime.material_view.ReleaseAndGetAddressOf());
  native->PSGetConstantBuffers(internal::FLAGS_SLOT, 1, runtime.rays_flags.ReleaseAndGetAddressOf());
  native->PSSetShaderResources(internal::WATER_LOBE_SLOT, 1, &water_lobe);
  runtime.water_lobe_view = water_lobe;
  runtime.water_lobe_bound = true;
}

// The game's reflection draw (ssr00, ssr01: the Shader Model 5 builds), after the rays' bindings (rt_scene.hpp
// BindReflections) and where something is left to march: this frame's chain (once), and the draw's flags and third target.
// `measure`: with the lengths Ray Reconstruction's hit distance is made from. `form`: the rays' (rt_core.hpp ReflectionForm). False: the row is off or something is not
// available, nothing is bound and the draw marches as it did.
inline bool OnReflectionDraw(reshade::api::command_list* cmd_list, bool measure, uint32_t form = 0u) {
  auto& runtime = internal::runtime;
  auto& objects = runtime.objects;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.method == Method::GAME) return false;
  auto* native = ssr_hiz::internal::ImmediateContext(cmd_list);
  if (native == nullptr) return false;
  // The pass's normals and gloss, colour, material and depth, its environment and terrain map, its light, its stencil.
  std::array<ComPtr<ID3D11ShaderResourceView>, 9> views;
  for (UINT slot = 0; slot < views.size(); ++slot) native->PSGetShaderResources(slot, 1, views[slot].GetAddressOf());
  std::array<ComPtr<ID3D11Buffer>, 3> constants;
  for (UINT slot = 0; slot < constants.size(); ++slot) native->PSGetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ComPtr<ID3D11DepthStencilView> depth_stencil;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_stencil.GetAddressOf());
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
  for (size_t index = 0; index < targets.size(); ++index) game_targets[index].Attach(targets[index]);
  if (!views[0] || !views[2] || !views[3] || !views[6] || !views[8] || !constants[0] || !game_targets[0]) return false;
  const auto texture_desc = [](ID3D11View* view) {
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc = {};
    if (SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
    return desc;
  };
  const auto depth_desc = texture_desc(views[3].Get());
  const auto target_desc = texture_desc(game_targets[0].Get());
  if (depth_desc.SampleDesc.Count != 1 || target_desc.SampleDesc.Count != 1) return false;

  // Another view's pass in one frame has its own depth or target: its own chain.
  if (!runtime.built || runtime.built_depth != views[3] || runtime.built_target != game_targets[0]) {
    const auto view_size = frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
    // The view's part of the target (DLSS below 100%: its top-left).
    const std::array<UINT, 2> chain_size = {((target_desc.Width * view_size[0]) + depth_desc.Width - 1) / depth_desc.Width,
                                            ((target_desc.Height * view_size[1]) + depth_desc.Height - 1) / depth_desc.Height};
    const std::array<std::array<UINT, 2>, 2> sizes = {view_size, chain_size};
    if (std::exchange(runtime.asked_sizes, sizes) != sizes) {
      runtime.again = {};
      runtime.lengths_again = {};
    }
    if (runtime.again.Waits(runtime.frame)) return false;
    const auto levels = [](std::array<UINT, 2> size) { return static_cast<UINT>(std::bit_width(std::max(size[0], size[1]))); };
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    runtime.half_size = target_desc.Width < depth_desc.Width;
    const bool amd = runtime.method == Method::AMD;
    const auto fog = battle_fog::LastFrames();
    const float buffers_scale = runtime.half_size ? 0.5f : 1.f;
    bool made = internal::PrepareDevice(device.Get())
                && (runtime.half_size || internal::PrepareMark({target_desc.Width, target_desc.Height}));
    runtime.sky_view = made ? sky_filter::Ready(native, device.Get(), views[4].Get(), objects.trilinear_clamp.Get()) : nullptr;
    made = runtime.sky_view != nullptr;
    if (made && runtime.nvidia_shine && !objects.shine_table.view) {
      constexpr UINT SIDE = internal::SHINE_TABLE_SIDE;
      made = MakeLevels(device.Get(), {SIDE, SIDE}, 1, DXGI_FORMAT_R16G16_FLOAT, &objects.shine_table);
      if (made) {
        const ComputeBindings<1, 0> game_bindings(native);
        const pass_timing::OwnPass mark(native, "shine_table", pass_timing::Stage::COMPUTE);
        native->CSSetShader(objects.fill_shine_table.Get(), nullptr, 0);
        native->CSSetUnorderedAccessViews(0, 1, objects.shine_table.level_uavs[0].GetAddressOf(), nullptr);
        native->Dispatch(SIDE / 8, SIDE / 8, 1);
      }
    }
    if (amd) {
      const auto built = made ? ssr_amd::Build(native, device.Get(),
                                               {.normals = views[0].Get(),
                                                .material = views[2].Get(),
                                                .depth = views[3].Get(),
                                                .cube = runtime.sky_view.Get(),
                                                .map = views[5].Get(),
                                                .light = views[6].Get(),
                                                .depth_stencil = views[8].Get(),
                                                .constants = {constants[0].Get(), constants[1].Get(), constants[2].Get()},
                                                .fog_numbers = fog.numbers.Get(),
                                                .fog_sky = fog.sky.Get()},
                                               {.view_size = view_size,
                                                .size = chain_size,
                                                .buffers_scale = buffers_scale,
                                                .frame = runtime.frame,
                                                .steps = runtime.steps,
                                                .measure = measure},
                                               runtime.amd)
                              : ssr_amd::Built{};
      made = built.picture != nullptr;
      runtime.measures = built.lengths != nullptr;
      runtime.last_level = 0;
      runtime.chain_view = built.picture;
      runtime.lengths_view = built.lengths;
    } else {
      made = made && MakeLevels(device.Get(), view_size, levels(view_size), DXGI_FORMAT_R32_FLOAT, &objects.pyramid)
             && MakeLevels(device.Get(), chain_size, levels(chain_size), DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.chain);
      runtime.measures = false;
      if (made && measure && !runtime.lengths_again.Waits(runtime.frame)) {
        runtime.measures = MakeLevels(device.Get(), chain_size, 1, DXGI_FORMAT_R16G16_FLOAT, &objects.lengths);
        if (runtime.measures) {
          runtime.lengths_again = {};
        } else if (runtime.lengths_again.Failed(runtime.frame)) {
          renodx::utils::log::w("[Total War] Reflections: the lengths of their rays could not be made: without them until they can.");
        }
      }
    }
    if (!made) {
      internal::ReleaseTextures();
      runtime.sky_view.Reset();
      runtime.built = false;  // an earlier view's of this frame: its textures are gone
      if (runtime.again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Reflections: ", (amd ? "AMD's" : "NVIDIA's"), " could not be made (", view_size[0], " x ",
                              view_size[1], "): the game's march until they can.");
      }
      return false;
    }
    runtime.again = {};
    runtime.view_size = view_size;
    if (!amd) {
      internal::Build(native, views[3].Get(), {constants[0].Get(), constants[1].Get(), constants[2].Get()},
                      {views[0].Get(), nullptr, views[6].Get(), views[2].Get(), views[1].Get(), runtime.sky_view.Get(), views[5].Get(),
                       views[8].Get(), fog.numbers.Get(), fog.sky.Get(), objects.shine_table.view.Get()},
                      {.view_size = view_size,
                       .chain_size = chain_size,
                       .buffers_scale = buffers_scale,
                       .frame = runtime.frame,
                       .steps = runtime.steps,
                       .top_level = static_cast<int32_t>(std::min(internal::TOP_LEVEL, levels(view_size))),
                       .nvidia_shine = (runtime.nvidia_shine ? 1u : 0u)},
                      runtime.measures);
      runtime.last_level = levels(view_size) - 1;
      runtime.chain_view = objects.chain.view;
      runtime.lengths_view = objects.lengths.view;
    }
    // x stays 0: with the water traced nothing is left to march.
    const std::array<uint32_t, 4> flags = {0u, form | (runtime.nvidia_shine ? internal::NVIDIA_SHINE : 0u), 1u, runtime.last_level};
    native->UpdateSubresource(objects.flags.Get(), 0, nullptr, flags.data(), 0, 0);
    if (!runtime.half_size) {
      constexpr FLOAT NOT_DRAWN[4] = {};
      native->ClearRenderTargetView(objects.mark_rtv.Get(), NOT_DRAWN);
    }
    runtime.material_view = views[2];
    runtime.stencil_view = views[8];
    runtime.map_view = views[5];
    runtime.pass_constants = {constants[1], constants[2]};
    native->PSGetShaderResources(internal::FIRST_BLUR_SLOT, 1, runtime.rays_view.ReleaseAndGetAddressOf());
    runtime.built = true;
    runtime.built_depth = views[3];
    runtime.built_target = game_targets[0];
  }
  native->PSSetConstantBuffers(internal::FLAGS_SLOT, 1, objects.flags.GetAddressOf());
  native->PSGetShaderResources(internal::SKY_SLOT, 1, runtime.game_sky_slot.ReleaseAndGetAddressOf());
  native->PSGetSamplers(internal::CHAIN_SAMPLER_SLOT, 1, runtime.game_sky_sampler.ReleaseAndGetAddressOf());
  native->PSSetShaderResources(internal::SKY_SLOT, 1, runtime.sky_view.GetAddressOf());
  native->PSSetSamplers(internal::CHAIN_SAMPLER_SLOT, 1, objects.trilinear_clamp.GetAddressOf());
  if (!runtime.half_size) {
    const std::array<ID3D11RenderTargetView*, 3> bound = {game_targets[0].Get(), game_targets[1].Get(), objects.mark_rtv.Get()};
    native->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth_stencil.Get());
  }
  runtime.game_targets = std::move(game_targets);
  runtime.game_depth = depth_stencil;
  runtime.drawing = true;
  return true;
}

// Whether a method of these stands in the game's march's place.
inline bool Reflects() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.method != Method::GAME;
}

// Between the two: whether this draw's lengths become Ray Reconstruction's distances (OnReflectionDrawn writes them).
inline bool HitsAsked() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.drawing && internal::runtime.measures;
}

// Between the two: the filtered sky bound for this draw; null: none.
inline ID3D11ShaderResourceView* SkyOfDraw() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.drawing ? internal::runtime.sky_view.Get() : nullptr;
}

// And the table of NVIDIA's strength, where Shine on Rough Surfaces lays that on; null: the game's.
inline ID3D11ShaderResourceView* ShineTableOfDraw() {
  const std::shared_lock lock(internal::runtime.mutex);
  return (internal::runtime.drawing && internal::runtime.nvidia_shine) ? internal::runtime.objects.shine_table.view.Get() : nullptr;
}

// After it (its flags are the rays' unbind's): the rivers' waves off, the game's targets back and, with `hit_distance_target` (R16F, the inputs' size,
// its top-left render size) and Ray Reconstruction's `roughness` guide, its specular hit distance. `keep_rays`: the target
// holds the ray-traced reflections' distances of this frame. True: it was written.
inline bool OnReflectionDrawn(reshade::api::command_list* cmd_list, ID3D11UnorderedAccessView* hit_distance_target,
                              ID3D11ShaderResourceView* roughness, bool keep_rays) {
  auto& runtime = internal::runtime;
  auto& objects = runtime.objects;
  const std::unique_lock lock(runtime.mutex);
  auto* native = ssr_hiz::internal::ImmediateContext(cmd_list);
  if (std::exchange(runtime.water_lobe_bound, false)) {
    constexpr ID3D11ShaderResourceView* NO_VIEW = nullptr;
    native->PSSetShaderResources(internal::WATER_LOBE_SLOT, 1, &NO_VIEW);
  }
  if (!runtime.drawing) return false;
  runtime.drawing = false;
  // Here, not in OnReflectionDraw: ao_readers.hpp puts our ambient occlusion at the draw's t7 behind that, and the game's back behind this.
  for (size_t index = 0; index < internal::DRAW_OCCLUSION_SLOTS.size(); ++index) {
    native->PSGetShaderResources(internal::DRAW_OCCLUSION_SLOTS[index], 1, runtime.occlusion_views[index].ReleaseAndGetAddressOf());
  }
  native->PSSetShaderResources(internal::SKY_SLOT, 1, runtime.game_sky_slot.GetAddressOf());
  native->PSSetSamplers(internal::CHAIN_SAMPLER_SLOT, 1, runtime.game_sky_sampler.GetAddressOf());
  runtime.game_sky_slot.Reset();
  runtime.game_sky_sampler.Reset();
  if (!runtime.half_size) {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    std::ranges::transform(runtime.game_targets, targets.begin(), [](const auto& target) { return target.Get(); });
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), runtime.game_depth.Get());
  }
  runtime.game_targets = {};
  runtime.game_depth.Reset();
  if (!runtime.measures || hit_distance_target == nullptr || roughness == nullptr) return false;
  // The pass's own inputs, still bound: its depth (t3), its stencil (t8), its material (t2), its camera and parameters (b0, b2).
  ComPtr<ID3D11ShaderResourceView> depth;
  native->PSGetShaderResources(3, 1, depth.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> stencil;
  native->PSGetShaderResources(8, 1, stencil.GetAddressOf());
  ComPtr<ID3D11Buffer> camera;
  native->PSGetConstantBuffers(0, 1, camera.GetAddressOf());
  ComPtr<ID3D11Buffer> parameters;
  native->PSGetConstantBuffers(2, 1, parameters.GetAddressOf());
  if (!depth || !stencil || !camera || !parameters) return false;
  const ssr_hiz::internal::HitDistanceSettings settings = {.keep_rays = (keep_rays ? 1u : 0u)};
  native->UpdateSubresource(objects.hit_distance_settings.Get(), 0, nullptr, &settings, 0, 0);
  const std::array<ID3D11ShaderResourceView*, 5> views = {runtime.lengths_view.Get(), depth.Get(), roughness, stencil.Get(),
                                                          runtime.material_view.Get()};
  const std::array<ID3D11Buffer*, 3> constants = {camera.Get(), parameters.Get(), objects.hit_distance_settings.Get()};
  constexpr std::array<ID3D11ShaderResourceView*, 5> NO_VIEWS = {};
  const ComputeBindings<5, 3> game_bindings(native);
  const pass_timing::OwnPass mark(native, "ssr_rr_hits", pass_timing::Stage::COMPUTE);
  native->CSSetShader(objects.hit_distance.Get(), nullptr, 0);
  native->CSSetShaderResources(0, 5, NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, 1, &hit_distance_target, nullptr);
  native->CSSetShaderResources(0, 5, views.data());
  native->CSSetConstantBuffers(0, 3, constants.data());
  native->Dispatch((runtime.view_size[0] + 7) / 8, (runtime.view_size[1] + 7) / 8, 1);
  return true;
}

// Every present: the row, its Quality (x the most steps), AMD's own settings, Shine on Rough Surfaces, a new frame. Another method: the memory back; no
// pass for long (the game's reflections off, or the rays reflect everything): the textures'.
inline void Update(Method method, float quality, const ssr_amd::Settings& amd = {}, bool nvidia_shine = false) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (method != runtime.method) {
    runtime.method = method;
    runtime.again = {};
    runtime.lengths_again = {};
    runtime.objects = {};
    ssr_amd::Release();
    sky_filter::Release();
  }
  runtime.amd = amd;
  runtime.nvidia_shine = nvidia_shine;
  runtime.steps = static_cast<uint32_t>(std::max((method == Method::AMD ? ssr_amd::MOST_STEPS : internal::MOST_STEPS) * quality, 1.f));
  runtime.idle_frames = runtime.built ? 0u : (runtime.idle_frames + 1u);
  if (runtime.idle_frames == internal::IDLE_FRAMES) {
    internal::ReleaseTextures();
  }
  internal::ReleaseFrame();
  ++runtime.frame;
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.again = {};  // also without objects: they were refused on it
  runtime.lengths_again = {};
  if (runtime.objects.device.Get() != native) return;
  runtime.objects = {};
  ssr_amd::Release();
  sky_filter::Release();
  internal::ReleaseFrame();
  runtime.game_blur = {};
}

// The blurs' hooks. `blur_codes` first: one of them missing and the row stays the game's march (PrepareDevice).
inline void Install() {
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  sky_filter::Install();
  for (const uint32_t hash : BLUR_SHADERS) {
    renodx::utils::command_action::Register(
        internal::OnBlurDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnBlurDraw);
  sky_filter::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
}

}  // namespace twattila::ssr_nvidia
