/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include <embed/shaders.h>

#include "./anti_aliasing.hpp"
#include "./camera_cut.hpp"
#include "./compute_bindings.hpp"
#include "./ffx_sssr/ffx_sssr_blue_noise.h"
#include "./frame_history.hpp"
#include "./levelled_texture.hpp"
#include "./pass_dump.hpp"
#include "./pass_timing.hpp"

// AMD's screen-space reflections (ssr_amd.hlsli; Attila 64's Reflection Method "AMD FidelityFX", R-2815 S2): FidelityFX SSSR
// 1.1.4 and its reflections denoiser, whole, in the SDK's own order of passes [FidelityFX SDK v1.1.4 ffx_sssr.cpp
// sssrDispatch]. ssr_nvidia.hpp calls it at the game's reflection draw and lays the picture over the
// game's environment. Every function here: with that file's lock held.
//
// The ping-pong of a frame `now`, the other one the last frame's: the rays into radiance[now]; the reprojection reads both,
// writes variance, samples and average[now]; the prefilter from [now] into [last]; the temporal pass back into [now]: the
// picture, and next frame's history. The last two read this frame's average light and the temporal pass the last frame's sample
// count, as AMD's 1.3 sample binds them [SSSR.cpp:1143, :1159, :1163]. The SDK's host names both once a frame, so that they read
// the last frame's average: 0 after a camera cut, and the picture black for a frame.
namespace twattila::ssr_amd {

using Microsoft::WRL::ComPtr;

// The march's, at Reflection Quality 1 [AMD's default maxTraversalIntersections].
inline constexpr float MOST_STEPS = 128.f;

// Every present.
struct Settings {
  uint32_t samples_per_quad = 1;  // 1, 2 or 4 of each 2 x 2 pixels [AMD's default 1]
  bool denoise = true;            // off: one frame's rays alone (Ray Reconstruction is the denoiser)
  float units_per_metre = 1.f;
};

// The reflection pass's own, as the draw has them bound.
struct Inputs {
  ID3D11ShaderResourceView* normals = nullptr;
  ID3D11ShaderResourceView* material = nullptr;
  ID3D11ShaderResourceView* depth = nullptr;
  ID3D11ShaderResourceView* cube = nullptr;
  ID3D11ShaderResourceView* map = nullptr;
  ID3D11ShaderResourceView* light = nullptr;
  ID3D11ShaderResourceView* depth_stencil = nullptr;  // for the motion: the water in it
  std::array<ID3D11Buffer*, 3> constants = {};        // the camera, the lighting, the parameters
  ID3D11ShaderResourceView* fog_numbers = nullptr;    // battle_fog.hpp LastFrames
  ID3D11ShaderResourceView* fog_sky = nullptr;
};

struct View {
  std::array<UINT, 2> view_size = {};
  std::array<UINT, 2> size = {};  // the view's part of the reflection target
  float buffers_scale = 1.f;
  uint32_t frame = 0;
  uint32_t steps = 0;
  bool measure = false;  // with the rays' lengths
};

struct Built {
  ID3D11ShaderResourceView* picture = nullptr;  // null: not available
  ID3D11ShaderResourceView* lengths = nullptr;  // null: not measured
};

namespace internal {

// Metres, and 1 % of the ray's length on top (ssr_amd_intersect.cs). [OURS OP-253: AMD's SSSR sample gives 0.015 for a chess
// board, its hybrid sample 0.2 + 1 % of the ray; of 0.015 to 32 this left the least holes and streaks up to 300 m in six made
// views of a battlefield, with the 1 % fewer still (tw_sssr_hits --whole); past that 32 leaves fewer]
constexpr float THICKNESS = 2.f;
constexpr UINT LEVELS = 7;     // the march goes no higher [ffx_sssr_intersect.h SSSR_DEPTH_HIERARCHY_MAX_MIP 6]
constexpr UINT NOISE = 128;    // texels a side
constexpr UINT TILE = 8;       // pixels a side
constexpr UINT VIEWS = 12;
constexpr UINT CONSTANTS = 5;
constexpr UINT UAVS = 4;

// ssr_amd.hlsli's ssr_amd.
struct ShaderSettings {
  std::array<uint32_t, 2> view_size = {};
  std::array<uint32_t, 2> size = {};
  float buffers_scale = 1.f;
  float units_per_metre = 1.f;
  float thickness = THICKNESS;
  uint32_t frame = 0;
  uint32_t steps = 0;
  uint32_t samples_per_quad = 1;
  uint32_t denoise = 0;
  uint32_t has_motion = 0;
  uint32_t from_eye = 0;
  std::array<uint32_t, 3> padding = {};
  std::array<float, 16> previous_view_projection = {};
};
static_assert(sizeof(ShaderSettings) == 8 * 16);

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> noise_shader;
  ComPtr<ID3D11ComputeShader> inputs_shader;
  ComPtr<ID3D11ComputeShader> depth_down_shader;
  ComPtr<ID3D11ComputeShader> classify_shader;
  ComPtr<ID3D11ComputeShader> intersect_shader;
  ComPtr<ID3D11ComputeShader> reproject_shader;
  ComPtr<ID3D11ComputeShader> prefilter_shader;
  ComPtr<ID3D11ComputeShader> temporal_shader;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11SamplerState> trilinear_clamp;
  ComPtr<ID3D11ShaderResourceView> scrambling;
  LevelledTexture noise;
  LevelledTexture rays;
  LevelledTexture tiles;
  LevelledTexture reprojected;
  LevelledTexture motion;   // the view's size
  LevelledTexture lengths;  // under Ray Reconstruction alone
  std::array<LevelledTexture, 2> depth;
  std::array<LevelledTexture, 2> normals;
  std::array<LevelledTexture, 2> roughness;
  std::array<LevelledTexture, 2> radiance;
  std::array<LevelledTexture, 2> variance;
  std::array<LevelledTexture, 2> samples;
  std::array<LevelledTexture, 2> average;
  ComPtr<ID3D11Buffer> last_camera;
};

static struct {
  Objects objects;
  size_t now = 0;
  uint32_t built_frame = UINT32_MAX;
  bool history = false;                       // the frame above left one, of one view alone
  uint32_t eye_frame = UINT32_MAX;            // the last frame whose cameras were known at the pass
} state;

// The device's shaders, buffer, sampler and table; false: not all of them.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = state.objects;
  if (objects.device.Get() == device) return static_cast<bool>(objects.scrambling);
  objects = {};
  objects.device = device;
  const auto compute = [device](std::span<const uint8_t> code, ComPtr<ID3D11ComputeShader>* shader) {
    return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const D3D11_BUFFER_DESC settings_desc = {
      .ByteWidth = sizeof(ShaderSettings), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
      .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
      .ComparisonFunc = D3D11_COMPARISON_NEVER,
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  const D3D11_TEXTURE2D_DESC table_desc = {
      .Width = NOISE,
      .Height = NOISE,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R8G8_UINT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_IMMUTABLE,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
  };
  const D3D11_SUBRESOURCE_DATA table_data = {.pSysMem = std::data(FFX_SSSR_SCRAMBLING_TILE), .SysMemPitch = NOISE * 2};
  ComPtr<ID3D11Texture2D> table;
  return compute(__ssr_amd_noise, &objects.noise_shader) && compute(__ssr_amd_inputs, &objects.inputs_shader)
         && compute(__ssr_depth_down, &objects.depth_down_shader) && compute(__ssr_amd_classify, &objects.classify_shader)
         && compute(__ssr_amd_intersect, &objects.intersect_shader) && compute(__ssr_amd_reproject, &objects.reproject_shader)
         && compute(__ssr_amd_prefilter, &objects.prefilter_shader) && compute(__ssr_amd_temporal, &objects.temporal_shader)
         && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()))
         && SUCCEEDED(device->CreateSamplerState(&sampler_desc, objects.trilinear_clamp.GetAddressOf()))
         && SUCCEEDED(device->CreateTexture2D(&table_desc, &table_data, table.GetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(table.Get(), nullptr, objects.scrambling.GetAddressOf()));
}

// The textures for a view of `view`, the normals' in the game's own `normal_format`; false: not all of them. One frame's rays
// alone have no last frame: the first of each pair, and nothing of the denoiser's.
inline bool PrepareTextures(const View& view, DXGI_FORMAT normal_format, bool denoise) {
  auto& objects = state.objects;
  auto* device = objects.device.Get();
  if (!denoise) {
    objects.reprojected = {};
    objects.motion = {};
    for (auto* pair : {&objects.depth, &objects.normals, &objects.roughness, &objects.radiance}) (*pair)[1] = {};
    for (auto* pair : {&objects.variance, &objects.samples, &objects.average}) *pair = {};
  }
  const std::array<UINT, 2> tiles = {(view.size[0] + TILE - 1) / TILE, (view.size[1] + TILE - 1) / TILE};
  const UINT levels = std::min<UINT>(LEVELS, std::bit_width(std::max(view.size[0], view.size[1])));
  bool made = MakeLevels(device, {NOISE, NOISE}, 1, DXGI_FORMAT_R8G8_UNORM, &objects.noise)
              && MakeLevels(device, view.size, 1, DXGI_FORMAT_R8_UINT, &objects.rays)
              && MakeLevels(device, tiles, 1, DXGI_FORMAT_R8_UINT, &objects.tiles)
              && (!view.measure || MakeLevels(device, view.size, 1, DXGI_FORMAT_R16G16_FLOAT, &objects.lengths))
              && (!denoise
                  || (MakeLevels(device, view.size, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.reprojected)
                      && MakeLevels(device, view.view_size, 1, DXGI_FORMAT_R16G16_FLOAT, &objects.motion)));
  for (size_t index = 0; index < (denoise ? 2 : 1); ++index) {
    made = made && MakeLevels(device, view.size, levels, DXGI_FORMAT_R32_FLOAT, &objects.depth[index])
           && MakeLevels(device, view.size, 1, normal_format, &objects.normals[index])
           && MakeLevels(device, view.size, 1, DXGI_FORMAT_R8_UNORM, &objects.roughness[index])
           && MakeLevels(device, view.size, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.radiance[index])
           && (!denoise
               || (MakeLevels(device, view.size, 1, DXGI_FORMAT_R16_FLOAT, &objects.variance[index])
                   && MakeLevels(device, view.size, 1, DXGI_FORMAT_R16_FLOAT, &objects.samples[index])
                   && MakeLevels(device, tiles, 1, DXGI_FORMAT_R11G11B10_FLOAT, &objects.average[index])));
  }
  return made;
}

}  // namespace internal

inline void Release() {
  internal::state = {};
}

// This frame's picture of the view.
inline Built Build(ID3D11DeviceContext* native, ID3D11Device* device, const Inputs& inputs, const View& view, const Settings& asked) {
  auto& state = internal::state;
  auto& objects = state.objects;
  D3D11_SHADER_RESOURCE_VIEW_DESC normal_desc = {};
  inputs.normals->GetDesc(&normal_desc);
  const bool same_textures = objects.device.Get() == device && objects.radiance[0].size == view.size;
  if (!internal::PrepareDevice(device) || !internal::PrepareTextures(view, normal_desc.Format, asked.denoise)) return {};

  // Pass dump (test only): the inputs and the outputs before and after.
  const pass_dump::Pass dump(native, "ssr.amd");
  if (pass_dump::Recording()) {
    pass_dump::Resource(native, "ssr.depth", inputs.depth);
    pass_dump::Resource(native, "ssr.camera", inputs.constants[0]);
    pass_dump::Resource(native, "ssr.normal", inputs.normals);
    pass_dump::Resource(native, "ssr.light", inputs.light);
    pass_dump::Resource(native, "ssr.material", inputs.material);
    pass_dump::Resource(native, "ssr.picture", objects.radiance[state.now ^ 1].view.Get());
  }

  // The histories start again [AMD clears them in its first frame] after a frame without, at another size, at a camera cut, and
  // where a frame has two views: one's history is not the other's. The surfaces' too, empty in AMD's first frame: found again, the old
  // place would give its black light for 30 % of the average.
  const bool second_view = state.built_frame == view.frame;
  const bool joined = asked.denoise && same_textures && state.history && state.built_frame + 1 == view.frame
                      && !camera_cut::frame_cut.load(std::memory_order_relaxed);
  const auto cameras = anti_aliasing::HistoryCamerasNow(inputs.constants[0]).cameras;
  const bool from_eye = joined && cameras && state.eye_frame + 1 == view.frame;
  if (cameras) state.eye_frame = view.frame;
  state.built_frame = view.frame;
  state.history = asked.denoise && !second_view;
  state.now = asked.denoise ? (state.now ^ 1) : 0;
  const size_t now = state.now;
  const size_t last = now ^ 1;
  if (asked.denoise && !joined) {
    constexpr std::array<FLOAT, 4> NONE = {};
    for (const auto* pair : {&objects.radiance, &objects.variance, &objects.samples, &objects.average, &objects.depth, &objects.normals, &objects.roughness}) {
      for (const auto& texture : *pair) native->ClearUnorderedAccessViewFloat(texture.level_uavs[0].Get(), NONE.data());
    }
    native->ClearUnorderedAccessViewFloat(objects.reprojected.level_uavs[0].Get(), NONE.data());
    frame_history::KeepCamera(device, native, inputs.constants[0], std::addressof(objects.last_camera));
  }
  bool has_motion = false;
  if (asked.denoise) {
    const pass_timing::OwnPass mark(native, "ssr_amd_motion", pass_timing::Stage::COMPUTE);
    has_motion = anti_aliasing::WriteReflectionMotion(native, inputs.depth_stencil, objects.motion.level_uavs[0].Get());
  }
  internal::ShaderSettings settings = {
      .view_size = view.view_size,
      .size = view.size,
      .buffers_scale = view.buffers_scale,
      .units_per_metre = asked.units_per_metre,
      .frame = view.frame,
      .steps = view.steps,
      .samples_per_quad = asked.samples_per_quad,
      .denoise = (asked.denoise ? 1u : 0u),
      .has_motion = (has_motion ? 1u : 0u),
      .from_eye = (from_eye ? 1u : 0u),
  };
  if (from_eye) {
    settings.previous_view_projection = cameras->previous_uploaded;
  }
  native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);

  {
    using Views = std::array<ID3D11ShaderResourceView*, internal::VIEWS>;
    using Uavs = std::array<ID3D11UnorderedAccessView*, internal::UAVS>;
    const ComputeBindings<internal::VIEWS, internal::CONSTANTS, internal::UAVS> game_bindings(native);
    // The outputs off before what they wrote is read.
    const auto pass = [native](const ComPtr<ID3D11ComputeShader>& shader, std::array<UINT, 2> size, const Views& views, const Uavs& uavs) {
      constexpr Views NO_VIEWS = {};
      native->CSSetShader(shader.Get(), nullptr, 0);
      native->CSSetShaderResources(0, internal::VIEWS, NO_VIEWS.data());
      native->CSSetUnorderedAccessViews(0, internal::UAVS, uavs.data(), nullptr);
      native->CSSetShaderResources(0, internal::VIEWS, views.data());
      native->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
    };
    const auto read = [](const LevelledTexture& texture) { return texture.view.Get(); };
    const auto write = [](const LevelledTexture& texture) { return texture.level_uavs[0].Get(); };
    const std::array<ID3D11Buffer*, internal::CONSTANTS> constants = {inputs.constants[0], objects.settings.Get(), inputs.constants[1],
                                                                      inputs.constants[2], objects.last_camera.Get()};
    native->CSSetConstantBuffers(0, internal::CONSTANTS, constants.data());
    native->CSSetSamplers(0, 1, objects.trilinear_clamp.GetAddressOf());
    auto& depth = objects.depth[now];
    {
      const pass_timing::OwnPass mark(native, "ssr_amd_inputs", pass_timing::Stage::COMPUTE);
      pass(objects.noise_shader, objects.noise.size, {objects.scrambling.Get()}, {write(objects.noise)});
      pass(objects.inputs_shader, view.size, {inputs.normals, inputs.material, inputs.depth},
           {write(depth), write(objects.normals[now]), write(objects.roughness[now])});
      for (size_t level = 1; level < depth.level_uavs.size(); ++level) {
        pass(objects.depth_down_shader, {std::max(view.size[0] >> level, 1u), std::max(view.size[1] >> level, 1u)},
             {depth.level_views[level - 1].Get()}, {depth.level_uavs[level].Get()});
      }
    }
    {
      const pass_timing::OwnPass mark(native, "ssr_amd_classify", pass_timing::Stage::COMPUTE);
      pass(objects.classify_shader, view.size,
           {read(objects.roughness[now]), read(depth), read(objects.normals[now]), read(objects.variance[last]), nullptr, inputs.cube, inputs.map},
           {write(objects.radiance[now]), write(objects.rays), write(objects.tiles)});
    }
    {
      const pass_timing::OwnPass mark(native, "ssr_amd_march", pass_timing::Stage::COMPUTE);
      pass(objects.intersect_shader, view.size,
           {read(objects.roughness[now]), read(depth), read(objects.normals[now]), read(objects.noise), inputs.light, inputs.cube, inputs.map,
            read(objects.rays), inputs.fog_numbers, inputs.fog_sky},
           {write(objects.radiance[now]), (view.measure ? write(objects.lengths) : nullptr)});
    }
    if (asked.denoise) {
      {
        const pass_timing::OwnPass mark(native, "ssr_amd_reproject", pass_timing::Stage::COMPUTE);
        pass(objects.reproject_shader, view.size,
             {read(objects.roughness[now]), read(objects.tiles), read(depth), read(objects.normals[now]), read(objects.roughness[last]),
              read(objects.depth[last]), read(objects.normals[last]), read(objects.radiance[now]), read(objects.radiance[last]),
              read(objects.variance[last]), read(objects.samples[last]), read(objects.motion)},
             {write(objects.reprojected), write(objects.average[now]), write(objects.variance[now]), write(objects.samples[now])});
      }
      {
        const pass_timing::OwnPass mark(native, "ssr_amd_prefilter", pass_timing::Stage::COMPUTE);
        pass(objects.prefilter_shader, view.size,
             {read(objects.roughness[now]), read(objects.tiles), read(depth), read(objects.normals[now]), read(objects.radiance[now]),
              read(objects.variance[now]), read(objects.average[now])},
             {write(objects.radiance[last]), write(objects.variance[last])});
      }
      {
        const pass_timing::OwnPass mark(native, "ssr_amd_temporal", pass_timing::Stage::COMPUTE);
        pass(objects.temporal_shader, view.size,
             {read(objects.roughness[now]), read(objects.tiles), read(objects.radiance[last]), read(objects.reprojected),
              read(objects.variance[last]), read(objects.samples[last]), read(objects.average[now])},
             {write(objects.radiance[now]), write(objects.variance[now])});
      }
    }
  }
  if (asked.denoise) {
    frame_history::KeepCamera(device, native, inputs.constants[0], std::addressof(objects.last_camera));
  }
  return {.picture = objects.radiance[now].view.Get(), .lengths = (view.measure ? objects.lengths.view.Get() : nullptr)};
}

}  // namespace twattila::ssr_amd
