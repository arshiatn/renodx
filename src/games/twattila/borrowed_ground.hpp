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
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./borrowed_light.hpp"
#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./material_id.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"
#include "./screen_space_shadows.hpp"
#include "./ssr_nvidia.hpp"

// The ground's light for the half see-through things that borrow it (borrowed_light.hpp, their draws: borrowed_draws.hpp): one pass
// (borrowed_ground.cs_5_0.hlsl) at the frame's first such draw, behind the last of the ground's own light, as RTX Remix lays its see-through things on
// the light of the solid [NV: RTX Remix a437ee8 composite_alpha_blend.comp.slang:49-86]. The game keeps no light but the sum, so the pass reads again
// what the ground's draws read: OnSunDraw keeps the views of the frame's first sun draw, `Host::frame` tells the rest.
namespace twattila::borrowed_ground {

using Microsoft::WRL::ComPtr;

// What the add-on knows of the frame behind the ground's light.
struct Frame {
  // The rays' visibility alone shadows the sun: under the game's own shadow maps the ground has another light than the pass works out.
  bool sun_from_rays = false;
  std::array<UINT, 2> view_size = {};
  // Clip space (its z from the far plane) to a place from the eye; all 0: not known.
  std::array<float, 16> clip_to_eye = {};
  ID3D11ShaderResourceView* places = nullptr;  // rt_positions': from the same eye
  ID3D11ShaderResourceView* faces = nullptr;   // dlaa_bridge.h rt_geo_normal, of the same draws (null: the neighbours' places tell each pixel's side)
  ID3D11ShaderResourceView* sun = nullptr;     // rt_sun.cs_5_0.hlsl's
  light_bounce::FrameBounce bounce;
  ID3D11ShaderResourceView* reflection = nullptr;  // the rays' on the ground (null: none)
  bool reflection_whole = false;                   // at every roughness
  bool reflection_lobe = false;                    // Squared Lobe
  float reflection_occlusion = 1.f;                // shared.h's: how much of the reflection pass's own occlusion counts
  std::array<float, 3> eye = {};                   // the world's place `places` are from
  bool ray_reconstruction = false;                 // cleans the picture: the search takes white noise
  std::array<ID3D11ShaderResourceView*, 2> torches = {};  // the path-traced torches on the ground, matte light and shine (dlaa_bridge.h RT_DI_PARTS; null: none)
  bool torches_shine = false;                             // their shine alone, in the first: the bounce brings the rest (NRD's pair)
};
using Host = Frame (*)();

// What a half see-through draw reads: borrowed_light::VIEWS_SLOT's views and CONSTANTS_SLOT's constants. All null: nothing to borrow in this frame.
struct Loan {
  std::array<ID3D11ShaderResourceView*, borrowed_light::VIEWS> views = {};
  ID3D11Buffer* constants = nullptr;
  std::array<UINT, 2> size = {};  // the view's whose ground it is
};

namespace internal {

// RTX Remix's 64 masks of blue noise [NV: RTX Remix a437ee8 rtx_resources.cpp:854-897], two in a texel of 32 slices (dlaa_helper/blue_noise/LICENSE.md).
constexpr UINT NOISE_SIDE = 128;
constexpr UINT NOISE_SLICES = 32;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
constexpr uint8_t NOISE[] = {
#embed "./dlaa_helper/blue_noise/stbn_128x128x64.bin"
};
#pragma clang diagnostic pop
static_assert(sizeof(NOISE) == size_t{2} * NOISE_SIDE * NOISE_SIDE * NOISE_SLICES);

// borrowed_ground.cs_5_0.hlsl's.
constexpr uint32_t BOUNCE = 1;
constexpr uint32_t REFLECTED_WHOLE = 2;
constexpr uint32_t TORCHES_SHINE = 4;
constexpr uint32_t REFLECTED = 8;
constexpr uint32_t REFLECTED_LOBE = 16;
constexpr uint32_t ENVIRONMENT = 32;
constexpr uint32_t REFLECTION_OCCLUSION = 64;
constexpr uint32_t PLAIN_SKIN = 128;
constexpr uint32_t FILTERED_SKY = 256;
constexpr uint32_t NVIDIA_SHINE = 512;
constexpr UINT ENVIRONMENT_VIEW = 5;       // ssr_environment.hlsli's cube and map, its two buffers
constexpr UINT ENVIRONMENT_CONSTANTS = 2;
constexpr UINT SUN_CONSTANTS = 4;
constexpr UINT FIRST_VIEW = 60;
constexpr UINT VIEW_SLOTS = 73;
constexpr UINT CONSTANTS_SLOT = 13;
constexpr uint64_t UNUSED_FRAMES = 600;  // the pictures go this long after the last draw that asked, as late_light.hpp's

// The ground's depth, normal, diffuse light and shine.
constexpr std::array<DXGI_FORMAT, borrowed_light::GROUND_VIEWS> FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT};

struct Picture {
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> write;
};

struct Objects {
  ComPtr<ID3D11Device> device;
  std::array<UINT, 2> size = {};
  bool made = false;  // all of it for this device and size
  AskAgain again;
  std::array<Picture, borrowed_light::GROUND_VIEWS> pictures;
  ComPtr<ID3D11ShaderResourceView> noise;  // made when the search first asks for it
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11ComputeShader> shader_direct;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11SamplerState> trilinear;
};

// What the ground's sun draw read, until the next present.
struct Ground {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;  // normal, colour, constants, depth
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> sun;      // screen_space_shadows' MASK_SLOT, TINT_SLOT, AMBIENT_SLOT
  // Its ambient occlusion and, one slot behind that in all of the game's builds, its environment.
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> ambient;
  ComPtr<ID3D11Buffer> lighting;  // `sun_constants`; null: not copied
  // light_bounce::SunDraw::shadowless, the skin twin's too: that one samples its occlusion too late for the multi-bounce form
  // (screen_space_shadows::internal::FindMultiBounceInputs).
  bool shadowless = false;
};

// What the game's reflection pass read (shaders/ssr00_0x66006BEA.ps_5_0.hlsl), until the next present.
struct ReflectionPass {
  bool drawn = false;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> environment;  // its cube (`filtered_sky`: ssr_nvidia.hpp's in its place), the map's colours from above
  bool filtered_sky = false;
  ComPtr<ID3D11ShaderResourceView> shine_table;                 // with that sky and NVIDIA's strength (ssr_nvidia.hpp ShineTableOfDraw); null: the game's
  ComPtr<ID3D11ShaderResourceView> occlusion;                   // the environment's own one (rt_reflection.hlsli t46)
};

static Host host = nullptr;
static Objects objects;
static Ground ground;
static ReflectionPass reflection_pass;
// Copies of the sun draw's lighting, and of the reflection pass's lighting and parameters.
static ComPtr<ID3D11Buffer> sun_constants;
static std::array<ComPtr<ID3D11Buffer>, 2> reflection_constants;
static Loan loan;
static bool asked = false;  // in this frame
static uint64_t frame_number = 0;
static uint64_t asked_frame = 0;

// `copy` gets the numbers `games` holds now: the game may write its own again before the first draw that asks. False: it could not be made.
inline bool CopyConstants(ID3D11DeviceContext* native, ID3D11Buffer* games, ComPtr<ID3D11Buffer>* copy) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  D3D11_BUFFER_DESC desc = {};
  games->GetDesc(&desc);
  D3D11_BUFFER_DESC made = {};
  ComPtr<ID3D11Device> made_on;
  if (*copy) {
    (*copy)->GetDesc(&made);
    (*copy)->GetDevice(made_on.GetAddressOf());
  }
  if (made.ByteWidth != desc.ByteWidth || made_on != device) {
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&desc, nullptr, copy->ReleaseAndGetAddressOf()))) return false;
  }
  const PredicateOff predicate_off(native);  // a copy the game's own skips would leave older numbers
  native->CopyResource(copy->Get(), games);
  return true;
}

// At a sun draw of the main view, its bindings standing on `native`: the frame's first one of the standard model stands for all of the ground. Its
// skin twin reads the same pictures.
inline void KeepGround(ID3D11DeviceContext* native, const light_bounce::SunDraw& sun_draw) {
  if (ground.gbuffer.back()) return;
  if (!sun_draw.standard || sun_draw.mirror_view || sun_draw.ao_slot == UINT_MAX) return;
  static_assert(screen_space_shadows::internal::TINT_SLOT == screen_space_shadows::internal::MASK_SLOT + 1 && screen_space_shadows::internal::AMBIENT_SLOT == screen_space_shadows::internal::MASK_SLOT + 2);
  Ground kept = {.shadowless = sun_draw.shadowless};
  native->PSGetShaderResources(sun_draw.gbuffer_slot, static_cast<UINT>(kept.gbuffer.size()), kept.gbuffer[0].GetAddressOf());
  native->PSGetShaderResources(screen_space_shadows::internal::MASK_SLOT, static_cast<UINT>(kept.sun.size()), kept.sun[0].GetAddressOf());
  native->PSGetShaderResources(sun_draw.ao_slot, static_cast<UINT>(kept.ambient.size()), kept.ambient[0].GetAddressOf());
  // The game's MSAA has no light of the rays.
  if (std::ranges::any_of(kept.gbuffer, [](const auto& view) {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
        if (view) {
          view->GetDesc(&desc);
        }
        return desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D;
      })) {
    return;
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &viewport);
  if (!material_id::Write(native, device.Get(), kept.gbuffer.back().Get(), {static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height)})) return;
  ComPtr<ID3D11Buffer> lighting;
  native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
  if (lighting && CopyConstants(native, lighting.Get(), &sun_constants)) {
    kept.lighting = sun_constants;
  }
  ground = std::move(kept);
}

// The pass's own for `frame`; false: not made.
inline bool Prepare(ID3D11DeviceContext* native, const Frame& frame) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.device != device || objects.size != frame.view_size) {
    objects = {.device = device, .size = frame.view_size};
  }
  const auto make_noise = [&] {
    if (frame.ray_reconstruction || objects.noise) return true;
    constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = NOISE_SIDE, .Height = NOISE_SIDE, .MipLevels = 1, .ArraySize = NOISE_SLICES, .Format = DXGI_FORMAT_R8G8_UNORM, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    std::array<D3D11_SUBRESOURCE_DATA, NOISE_SLICES> slices = {};
    for (size_t slice = 0; slice < slices.size(); ++slice) {
      slices[slice] = {.pSysMem = NOISE + (slice * 2 * NOISE_SIDE * NOISE_SIDE), .SysMemPitch = 2 * NOISE_SIDE};
    }
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&DESC, slices.data(), texture.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, objects.noise.ReleaseAndGetAddressOf()));
  };
  if (objects.made && make_noise()) return true;
  if (objects.again.Waits(frame_number)) return false;
  const D3D11_BUFFER_DESC constants = {.ByteWidth = sizeof(borrowed_light::Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SAMPLER_DESC trilinear = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  objects.made = SUCCEEDED(device->CreateComputeShader(__borrowed_ground.data(), __borrowed_ground.size(), nullptr, objects.shader.ReleaseAndGetAddressOf()))
                 && SUCCEEDED(device->CreateComputeShader(__borrowed_ground_direct.data(), __borrowed_ground_direct.size(), nullptr, objects.shader_direct.ReleaseAndGetAddressOf()))
                 && SUCCEEDED(device->CreateBuffer(&constants, nullptr, objects.constants.ReleaseAndGetAddressOf()))
                 && SUCCEEDED(device->CreateSamplerState(&trilinear, objects.trilinear.ReleaseAndGetAddressOf())) && make_noise();
  for (size_t picture = 0; objects.made && picture < FORMATS.size(); ++picture) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = frame.view_size[0], .Height = frame.view_size[1], .MipLevels = 1, .ArraySize = 1, .Format = FORMATS[picture], .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> texture;
    auto& made = objects.pictures[picture];
    objects.made = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
                   && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, made.view.ReleaseAndGetAddressOf()))
                   && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), nullptr, made.write.ReleaseAndGetAddressOf()));
  }
  if (!objects.made) {
    objects.pictures = {};
    if (objects.again.Failed(frame_number)) {
      renodx::utils::log::e("[Total War] Borrowed light: the ground's pictures could not be made at ", frame.view_size[0], " x ", frame.view_size[1],
                            ": half see-through things keep the game's light until they can.");
    }
  }
  return objects.made;
}

}  // namespace internal

// At the main view's sun draws, with what the add-on binds for them: registered behind screen_space_shadows::Install and before
// light_bounce::Install, whose callback draws the sun draw itself.
constexpr auto OnSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE && frame_history::MainViewport(native)) {
    internal::KeepGround(native, command.template GetCallbackData<T>());
  }
  return {};
};

// What a half see-through draw of the main view borrows: the first one of a frame runs the pass, and so does the first one behind OnGroundLight.
inline Loan Lend(ID3D11DeviceContext* native) {
  using internal::ground;
  using internal::objects;
  if (internal::asked) return internal::loan;
  if (!ground.gbuffer.back()) return {};
  internal::asked = true;
  const Frame frame = internal::host();
  ID3D11ShaderResourceView* const material = material_id::View();
  if (!frame.sun_from_rays || frame.places == nullptr || frame.sun == nullptr || material == nullptr || ground.sun[0] == nullptr) return {};
  const std::span<const float, 4> depth_row(frame.clip_to_eye.data() + 12, 4);
  if (depth_row[2] == 0.f) return {};
  if (!internal::Prepare(native, frame)) return {};
  internal::asked_frame = internal::frame_number;

  borrowed_light::Constants constants = {
      // 1 over the view depth is the last row's z x (depth - 1) + its w.
      .view_depth = {-1.f / depth_row[2], 1.f - (depth_row[3] / depth_row[2])},
      .view_size = {frame.view_size[0], frame.view_size[1]},
      .frame = static_cast<uint32_t>(internal::frame_number),
      .ground_flags = (frame.bounce.constants != nullptr ? internal::BOUNCE : 0u) | (frame.reflection_whole ? internal::REFLECTED_WHOLE : 0u)
                      | (frame.torches_shine ? internal::TORCHES_SHINE : 0u) | (frame.reflection != nullptr ? internal::REFLECTED : 0u)
                      | (frame.reflection_lobe ? internal::REFLECTED_LOBE : 0u) | (internal::reflection_pass.drawn ? internal::ENVIRONMENT : 0u)
                      | (internal::reflection_pass.occlusion ? internal::REFLECTION_OCCLUSION : 0u) | (ground.shadowless ? internal::PLAIN_SKIN : 0u)
                      | (internal::reflection_pass.filtered_sky ? internal::FILTERED_SKY : 0u)
                      | (internal::reflection_pass.shine_table ? internal::NVIDIA_SHINE : 0u),
      .asks_blue_noise = (frame.ray_reconstruction ? 0u : 1u),
      .reflection_occlusion = frame.reflection_occlusion,
      .eye = {frame.eye[0], frame.eye[1], frame.eye[2], 1.f},
  };
  for (size_t axis = 0; axis < constants.pixel_ways.size(); ++axis) {
    const std::span<const float, 4> way(frame.clip_to_eye.data() + (4 * axis), 4);
    constants.pixel_ways[axis] = {way[0] * 2.f / static_cast<float>(frame.view_size[0]), way[1] * -2.f / static_cast<float>(frame.view_size[1]), way[3] - way[0] + way[1], 0.f};
  }
  namespace apply = light_bounce::internal;
  std::array<ID3D11ShaderResourceView*, internal::VIEW_SLOTS> views = {};
  views[apply::VIEWS_SLOT + apply::HISTORY_VIEW] = frame.bounce.shown.bounce;
  std::ranges::transform(ground.gbuffer, views.begin() + apply::VIEWS_SLOT + apply::GBUFFER_VIEW, &ComPtr<ID3D11ShaderResourceView>::Get);
  views[apply::VIEWS_SLOT + apply::PREPARED_VIEW + 1] = frame.bounce.shown.geometry;
  std::ranges::copy(frame.bounce.shown.sh, views.begin() + apply::SH_VIEWS_SLOT);
  const auto& pass = internal::reflection_pass;
  views[internal::ENVIRONMENT_VIEW] = (pass.drawn ? pass.environment[0] : ground.ambient[1]).Get();
  views[internal::ENVIRONMENT_VIEW + 1] = pass.environment[1].Get();
  std::ranges::copy(std::array{frame.places, frame.sun, ground.sun[0].Get(), ground.sun[1].Get(), ground.sun[2].Get(), ground.ambient[0].Get(), pass.occlusion.Get(), frame.reflection,
                               frame.torches[0], frame.torches[1], material, frame.faces, pass.shine_table.Get()},
                    views.begin() + internal::FIRST_VIEW);
  std::array<ID3D11UnorderedAccessView*, borrowed_light::GROUND_VIEWS> writes = {};
  std::ranges::transform(objects.pictures, writes.begin(), [](const auto& picture) { return picture.write.Get(); });

  {
    const PredicateOff predicate_off(native);
    const OutputsOff outputs_off(native);  // the depth is among the views
    const ComputeBindings<internal::VIEW_SLOTS, internal::CONSTANTS_SLOT + 1, borrowed_light::GROUND_VIEWS> game(native);
    native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &constants, 0, 0);
    constexpr std::array<ID3D11UnorderedAccessView*, borrowed_light::GROUND_VIEWS> NO_WRITES = {};
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_WRITES.size()), NO_WRITES.data(), nullptr);
    native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    native->CSSetConstantBuffers(apply::CONSTANTS_SLOT + apply::CAMERA_CONSTANTS, 1, &frame.bounce.camera);
    native->CSSetConstantBuffers(apply::CONSTANTS_SLOT + apply::CAMERA_CONSTANTS + 1, 1, &frame.bounce.constants);
    native->CSSetConstantBuffers(internal::ENVIRONMENT_CONSTANTS, static_cast<UINT>(internal::reflection_constants.size()), internal::reflection_constants[0].GetAddressOf());
    native->CSSetConstantBuffers(internal::SUN_CONSTANTS, 1, ground.lighting.GetAddressOf());
    native->CSSetConstantBuffers(internal::CONSTANTS_SLOT, 1, objects.constants.GetAddressOf());
    native->CSSetSamplers(0, 1, objects.trilinear.GetAddressOf());
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
    native->CSSetShader((frame.bounce.shown.direct ? objects.shader_direct : objects.shader).Get(), nullptr, 0);
    const pass_timing::OwnPass mark(native, "borrowed_ground", pass_timing::Stage::COMPUTE);
    native->Dispatch((frame.view_size[0] + 7) / 8, (frame.view_size[1] + 7) / 8, 1);
  }
  std::ranges::transform(objects.pictures, internal::loan.views.begin(), [](const auto& picture) { return picture.view.Get(); });
  internal::loan.views[borrowed_light::GROUND_VIEWS] = objects.noise.Get();
  internal::loan.constants = objects.constants.Get();
  internal::loan.size = frame.view_size;
  return internal::loan;
}

// Behind the draw of the game's reflection pass, its bindings standing on `native`: the last light the ground gets (in each of 480 recorded frames all
// sun and point light draws stand before it). What a draw before it borrowed had no reflection yet, the next one gets the whole light.
inline void OnGroundLight(ID3D11DeviceContext* native) {
  internal::loan = {};
  internal::asked = false;
  auto& pass = internal::reflection_pass;
  if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !frame_history::MainOrHalfViewport(native)) return;
  internal::ReflectionPass read = {.drawn = true};
  native->PSGetShaderResources(4, static_cast<UINT>(read.environment.size()), read.environment[0].GetAddressOf());
  native->PSGetShaderResources(46, 1, read.occlusion.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> rays;
  native->PSGetShaderResources(47, 1, rays.GetAddressOf());
  if (ID3D11ShaderResourceView* const sky = ssr_nvidia::SkyOfDraw(); sky != nullptr && !rays) {  // rt_reflection.hlsli RtFilteredSky
    read.environment[0] = sky;
    read.filtered_sky = true;
    read.shine_table = ssr_nvidia::ShineTableOfDraw();
  }
  std::array<ComPtr<ID3D11Buffer>, 2> games;  // lighting_VS_PS, parameters
  native->PSGetConstantBuffers(1, static_cast<UINT>(games.size()), games[0].GetAddressOf());
  for (size_t index = 0; index < games.size(); ++index) {
    if (!games[index] || !internal::CopyConstants(native, games[index].Get(), &internal::reflection_constants[index])) return;
  }
  pass = std::move(read);
}

// Every present: nothing of the game's is held longer.
inline void OnPresent() {
  internal::ground = {};
  internal::reflection_pass = {};
  internal::loan = {};
  internal::asked = false;
  ++internal::frame_number;
  if (internal::objects.device && internal::asked_frame + internal::UNUSED_FRAMES < internal::frame_number) {
    internal::objects = {};
  }
}

inline void Release() {
  internal::ground = {};
  internal::reflection_pass = {};
  internal::sun_constants.Reset();
  internal::reflection_constants = {};
  internal::loan = {};
  internal::objects = {};
}

// The game's device is going away: the pass's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  bool holds = internal::objects.device.Get() == native;
  for (const auto& copy : {internal::sun_constants, internal::reflection_constants[0]}) {
    ComPtr<ID3D11Device> copied_on;
    if (copy) {
      copy->GetDevice(copied_on.GetAddressOf());
    }
    holds = holds || copied_on.Get() == native;
  }
  if (holds) {
    Release();
  }
}

inline void Install(std::span<const light_bounce::SunDraw> sun_draws, Host host) {
  internal::host = host;
  for (const auto& draw : sun_draws) {
    if (draw.standard && !draw.mirror_view) {
      renodx::utils::command_action::Register(OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
    }
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnSunDraw);
  Release();
}

}  // namespace twattila::borrowed_ground
