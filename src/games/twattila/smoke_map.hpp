/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"
#include "./rt_scene.hpp"
#include "./screen_space_shadows.hpp"
#include "./smoke_map_splat_gs.h"

// Smoke shadows without rays (any GPU, no helper): last frame's lit particles (rt_core.hpp CaptureParticles; they are drawn
// after the sun draws) in NVIDIA's Particle Shadow Mapping [NVIDIA: Bavoil and Jansen, GDC 2013], in the nested maps of
// NVIDIA's Donut [NVIDIA: Donut CascadedShadowMap.cpp:152-226 SetupForPlanarViewStable: 4 maps, each a quarter of the next
// one's reach]. At the frame's first sun draw, in a context state of its own: the maps' views (smoke_map_setup), the
// puffs (smoke_map_list), each one's share of light multiplied into the slices of each map it goes through (smoke_map_splat), the light
// carried down through the slices (smoke_map_carry), then the sun's occlusion at t49 with the smoke's dimming multiplied
// in (smoke_map_apply). A puff is the game's own card with its picture where the particles' stream has them (SetCardShaders,
// rt_core.hpp ParticleCards; smoke_cards_*), else round (smoke_map_list, smoke_map_splat*). The patched sun shaders multiply their shadow by 1 - that: the sun's light alone, with the game's
// shadows, Bend's or the rays'. D3D11.
// The ray-traced fog's smoke is a second set of these maps, made at the trace into the bridge's shared texture (MakeForFog):
// one read at each of the helper's points in the air in place of a ray through every puff [NVIDIA: the same slides, "Per-Voxel
// Shadows"].
// Where the slides and Donut say nothing or something else:
// - 16 bits a slice, two slices a texel [OURS OP-172: the slides' 8 bits stall in dark smoke (blotches up to 1.6 % of the
//   lit ground); the same memory at half their slices].
// - The maps' radius and start on whole steps [OURS OP-173: they come out of a float matrix and are cut into slices, both
//   moved a little each frame]; fitted to the view without the upscaler's jitter, as Donut's (View.cpp:83).
// - Faded at the end nearest the sun too [OURS OP-172: Donut's far fade (shadows.hlsli:61-62) mirrored, these maps end there].
// - A slice's light is read at its far edge (smoke_map_read.hlsli SmokeSliceLight), as in the slides' parent [NVIDIA: GPU
//   Gems 2, chapter 23].
namespace twattila::smoke_map {

using Microsoft::WRL::ComPtr;

// As the addon's sliders hold them.
struct Sliders {
  float strength = 0.f;  // 0: off
  float quality = 0.f;   // 0 Auto, 1 Low, 2 High, 3 Ultra
};

// How puffs get into the maps: their list, and its draw.
struct SplatShaders {
  std::span<const uint8_t> list;
  std::span<const uint8_t> vertex;
  std::span<const uint8_t> geometry;
  std::span<const uint8_t> pixel;
};

namespace internal {

// SetCardShaders' (empty: round puffs alone).
static SplatShaders card_shaders;
// SetShareShader's (empty: no sun out of the torches' memory in this game).
static std::span<const uint8_t> share_shader;

constexpr UINT MAPS = 4;      // smoke_map_read.hlsli SMOKE_MAPS
constexpr UINT MAP_TILE = 8;  // smoke_map.hlsli SMOKE_MAP_TILE
constexpr UINT MAX_SPLATS = 1u << 18;  // the game's whole pool of particles: none is ever left out, nothing to count

struct Quality {
  UINT size = 0;    // texels across a map
  UINT slices = 0;  // of a map

  bool operator==(const Quality&) const = default;
};
constexpr std::array<Quality, 3> QUALITIES = {{{.size = 256, .slices = 128}, {.size = 512, .slices = 128}, {.size = 512, .slices = 256}}};

// smoke_map.hlsli's smoke_map_settings.
struct ShaderSettings {
  float sun_direction = 0.f;
  float strength = 0.f;
  uint32_t map_size = 0;
  uint32_t slices = 0;
  float render_width = 0.f;
  float render_height = 0.f;
  uint32_t particles = 0;
  float sea = 0.f;
  std::array<float, 3> eye = {};
  float least = 0.f;
};

// SplatShaders made, and the list they share (of their own stride).
struct SplatSet {
  ComPtr<ID3D11ComputeShader> list;
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11GeometryShader> geometry;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11ShaderResourceView> srv;
};

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> state;
  ComPtr<ID3D11ComputeShader> setup;
  ComPtr<ID3D11ComputeShader> carry;
  ComPtr<ID3D11ComputeShader> apply;
  ComPtr<ID3D11ComputeShader> apply_ms;
  ComPtr<ID3D11ComputeShader> apply_share;
  SplatSet discs;
  SplatSet cards;  // empty: refused, or no card shaders
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> camera;  // the sun draw's in Attila's layout (frame_history::AttilaCamera)
  ComPtr<ID3D11UnorderedAccessView> view_uav;
  ComPtr<ID3D11ShaderResourceView> view_srv;
  ComPtr<ID3D11Buffer> arguments;  // DrawInstancedIndirect's
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  bool small_memory = false;  // 8 GB of the card's own or less: Auto is Low
  Quality map_quality;        // the map's, made or refused
  AskAgain map_again;
  ComPtr<ID3D11RenderTargetView> map_rtv;
  ComPtr<ID3D11UnorderedAccessView> map_uav;
  ComPtr<ID3D11ShaderResourceView> map_srv;
  ComPtr<ID3D11BlendState> multiply;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11SamplerState> linear_clamp;
  // The sun draws' t49 (the G-buffer's size). 16 bits: under the smoke 8 bits would show as bands in HDR.
  UINT width = 0;
  UINT height = 0;
  std::array<UINT, 2> shade_size = {};  // made or refused
  AskAgain shade_again;
  AskAgain late_again;
  AskAgain share_again;
  ComPtr<ID3D11UnorderedAccessView> dimmed_uav;
  ComPtr<ID3D11ShaderResourceView> dimmed_srv;
  // The same for the draws that take the sun's share out of the torches' memory (rt_scene::Occlusion: 1 - K, below 0 too).
  ComPtr<ID3D11UnorderedAccessView> share_uav;
  ComPtr<ID3D11ShaderResourceView> share_srv;
  // OnSurface's: the sun draws' camera (the game writes its own buffer again within a frame) and its own t49.
  ComPtr<ID3D11Buffer> kept_camera;
  ComPtr<ID3D11UnorderedAccessView> late_uav;
  ComPtr<ID3D11ShaderResourceView> late_srv;
  // The bridge's texture of the fog's maps and its views.
  ComPtr<ID3D11Texture2D> fog_map;
  ComPtr<ID3D11RenderTargetView> fog_rtv;
  ComPtr<ID3D11UnorderedAccessView> fog_uav;
  ComPtr<ID3D11Buffer> fog_camera;
};

struct Runtime {
  std::shared_mutex mutex;
  Sliders sliders = {};
  uint64_t frame = 0;
  uint64_t computed_frame = UINT64_MAX;
  bool dimmed = false;  // this frame's t49 is the map's (computed_frame)
  bool shared = false;  // and `share_srv` is this frame's
  uint32_t forms_told = 0;  // MakeMap's log lines: a bit a kind of puff and of map
  DeviceObjects objects;
};

static Runtime runtime;

// The passes' shaders and buffers on `device`; false: they could not be made (said once).
inline bool MakeObjects(ID3D11Device* device) {
  auto& objects = runtime.objects;
  if (objects.device.Get() == device) return objects.state != nullptr;
  objects = {.device = device};
  ComPtr<ID3D11Device1> device1;
  if (FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))) return false;
  const D3D_FEATURE_LEVEL level = device1->GetFeatureLevel();
  const UINT state_flags = ((device1->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
                                ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
                                : 0);
  const auto compute = [&](std::span<const uint8_t> code, ComPtr<ID3D11ComputeShader>* shader) {
    return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const auto structured = [&](UINT stride, UINT count, ComPtr<ID3D11UnorderedAccessView>* uav, ComPtr<ID3D11ShaderResourceView>* srv) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * count, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
                                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
    const std::vector<uint8_t> zeros(desc.ByteWidth);
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = zeros.data()};
    ComPtr<ID3D11Buffer> buffer;
    return SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), nullptr, uav->GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, srv->GetAddressOf()));
  };
  const auto splat_set = [&](const SplatShaders& shaders, UINT stride, SplatSet* set) {
    return compute(shaders.list, &set->list)
           && SUCCEEDED(device->CreateVertexShader(shaders.vertex.data(), shaders.vertex.size(), nullptr, set->vertex.GetAddressOf()))
           && SUCCEEDED(device->CreateGeometryShader(shaders.geometry.data(), shaders.geometry.size(), nullptr, set->geometry.GetAddressOf()))
           && SUCCEEDED(device->CreatePixelShader(shaders.pixel.data(), shaders.pixel.size(), nullptr, set->pixel.GetAddressOf()))
           && structured(stride, MAX_SPLATS, &set->uav, &set->srv);
  };
  const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                            .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                           .Buffer = {.FirstElement = 0, .NumElements = 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  D3D11_BLEND_DESC multiply_desc = {};
  multiply_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ZERO, .DestBlend = D3D11_BLEND_SRC_COLOR, .BlendOp = D3D11_BLEND_OP_ADD,
                                   .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                   .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  const bool made = SUCCEEDED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr,
                                                                objects.state.GetAddressOf()))
                    && compute(__smoke_map_setup, &objects.setup)
                    && compute(__smoke_map_carry, &objects.carry)
                    && compute(__smoke_map_apply, &objects.apply) && compute(__smoke_map_apply_ms, &objects.apply_ms)
                    && (share_shader.empty() || compute(share_shader, &objects.apply_share))
                    && splat_set({.list = __smoke_map_list, .vertex = __smoke_map_splat_vs, .geometry = __smoke_map_splat_gs, .pixel = __smoke_map_splat},
                                 32, &objects.discs)
                    && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()))
                    && structured(64, MAPS, &objects.view_uav, &objects.view_srv)
                    && SUCCEEDED(device->CreateBuffer(&arguments_desc, nullptr, objects.arguments.GetAddressOf()))
                    && SUCCEEDED(device->CreateUnorderedAccessView(objects.arguments.Get(), &arguments_view, objects.arguments_uav.GetAddressOf()))
                    && SUCCEEDED(device->CreateBlendState(&multiply_desc, objects.multiply.GetAddressOf()))
                    && SUCCEEDED(device->CreateRasterizerState(&rasterizer_desc, objects.rasterizer.GetAddressOf()))
                    && SUCCEEDED(device->CreateSamplerState(&sampler_desc, objects.linear_clamp.GetAddressOf()));
  if (!made) {
    renodx::utils::log::w("[Total War] Smoke shadows: could not create their shaders or textures.");
    objects = {.device = device};
  } else if (!card_shaders.list.empty() && !splat_set(card_shaders, 64, &objects.cards)) {
    renodx::utils::log::w("[Total War] Smoke shadows: could not create the shaders or the list of the game's own cards: round puffs.");
    objects.cards = {};
  }
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  if (DXGI_ADAPTER_DESC description = {}; SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) && SUCCEEDED(dxgi_device->GetAdapter(adapter.GetAddressOf()))
                                          && SUCCEEDED(adapter->GetDesc(&description))) {
    objects.small_memory = static_cast<uint64_t>(description.DedicatedVideoMemory) <= 8ull << 30;  // a 32-bit process reads 4 GB at most
  }
  return objects.state != nullptr;
}

// The views the passes write a maps' texture through (R16G16_TYPELESS); false: refused. In place [Microsoft: "Unpacking and
// Packing DXGI_FORMAT for In-Place Image Editing"].
inline bool MakeViews(ID3D11Device* device, ID3D11Texture2D* map, UINT layers, ComPtr<ID3D11RenderTargetView>* target,
                      ComPtr<ID3D11UnorderedAccessView>* write) {
  const D3D11_RENDER_TARGET_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_R16G16_UNORM, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
                                                     .Texture2DArray = {.ArraySize = layers}};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC write_desc = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY,
                                                       .Texture2DArray = {.ArraySize = layers}};
  return SUCCEEDED(device->CreateRenderTargetView(map, &target_desc, target->ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateUnorderedAccessView(map, &write_desc, write->ReleaseAndGetAddressOf()));
}

// A t49 with the smoke in it, `width` x `height`, and its views.
inline bool MakeShade(ID3D11Device* device, UINT width, UINT height, ComPtr<ID3D11UnorderedAccessView>* write, ComPtr<ID3D11ShaderResourceView>* read,
                      DXGI_FORMAT format = DXGI_FORMAT_R16_UNORM) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1,
                                     .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> texture;
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
         && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), nullptr, write->ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, read->ReleaseAndGetAddressOf()));
}

// Each pass a Time Each Pass line (`name`: its shader's).
inline void Run(ID3D11DeviceContext* native, const char* name, ID3D11ComputeShader* shader, std::array<ID3D11ShaderResourceView*, 4> views,
                std::array<ID3D11UnorderedAccessView*, 2> uavs, UINT groups_x, UINT groups_y, UINT groups_z) {
  constexpr std::array<UINT, 2> KEEP_COUNTS = {UINT_MAX, UINT_MAX};
  constexpr std::array<ID3D11ShaderResourceView*, 4> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_UAVS = {};
  {
    const pass_timing::OwnPass mark(native, name, pass_timing::Stage::COMPUTE);
    native->CSSetShader(shader, nullptr, 0);
    native->CSSetUnorderedAccessViews(0, 2, uavs.data(), KEEP_COUNTS.data());
    native->CSSetShaderResources(0, 4, views.data());
    native->Dispatch(groups_x, groups_y, groups_z);
  }
  native->CSSetShaderResources(0, 4, NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, 2, NO_UAVS.data(), KEEP_COUNTS.data());
}

// This frame's smoke once more: on the surfaces of `depth`, multiplied into `occlusion` (null: none), into `shade`. The maps, their
// places and the settings are still Occlusion's of this frame (MakeForFog runs at the trace, before it).
inline void ApplyAgain(ID3D11DeviceContext* native, ID3D11DeviceContext1* context1, const char* name, ID3D11ComputeShader* shader,
                       ID3D11ShaderResourceView* depth, ID3D11ShaderResourceView* occlusion, ID3D11UnorderedAccessView* shade) {
  const auto& objects = runtime.objects;
  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.state.Get(), game_state.GetAddressOf());
  const std::array<ID3D11Buffer*, 3> constants = {objects.kept_camera.Get(), nullptr, objects.settings.Get()};
  native->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  native->CSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
  const auto render = frame_history::RenderSize(objects.width, objects.height);  // the view alone: no reader looks past its last group
  Run(native, name, shader, {objects.map_srv.Get(), depth, occlusion, objects.view_srv.Get()}, {shade}, (render[0] + 7) / 8, (render[1] + 7) / 8, 1);
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
}

// A map's passes' names, as Time Each Pass shows them.
struct PassNames {
  const char* setup = nullptr;
  const char* list = nullptr;
  const char* splat = nullptr;
  const char* carry = nullptr;
};

// The opacity over area under which a particle shows no shadow, in the game's units (rt_core.hpp SMOKE_LEAST; the campaign map's
// unit is Host::campaign_metre).
inline float Least() {
  const float scale = rt_scene::internal::RangeScale();
  return rt_scene::internal::SMOKE_LEAST * scale * scale;
}

// The nested maps of `settings.particles` particles into `target`, whose `write` is the same texture, in `objects.state` (the caller
// put it on). `constants`: the camera, the game's lighting, `objects.settings`, the behaviours. `cards`: what `objects.cards` draws
// the particles with (null: round puffs). `rays_sun` and `sent`: MakeForFog's.
inline void MakeMap(ID3D11DeviceContext* native, const PassNames& names, const ShaderSettings& settings, const std::array<ID3D11Buffer*, 4>& constants,
                    ID3D11ShaderResourceView* particles, const rt_scene::internal::ParticleCards* cards, ID3D11ShaderResourceView* rays_sun,
                    ID3D11UnorderedAccessView* sent, ID3D11RenderTargetView* target, ID3D11UnorderedAccessView* write) {
  auto& objects = runtime.objects;
  native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);
  // A vertex a splat, none yet (smoke_map_list counts them).
  constexpr std::array<UINT, 4> NO_SPLATS = {0, 1, 0, 0};
  native->UpdateSubresource(objects.arguments.Get(), 0, nullptr, NO_SPLATS.data(), 0, 0);
  native->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  native->CSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
  const SplatSet& set = (cards != nullptr ? objects.cards : objects.discs);
  // Once each: which of the two a player's frames take shows nowhere else.
  if (const uint32_t form = 1u << ((cards != nullptr ? 1u : 0u) + (sent != nullptr ? 2u : 0u)); (runtime.forms_told & form) == 0) {
    runtime.forms_told |= form;
    renodx::utils::log::i(std::format("[Total War] {}: the smoke's maps are drawn with {}.", (sent != nullptr ? "Fog Shadows" : "Smoke Shadows"),
                                      (cards != nullptr ? "the game's own cards" : "round puffs")));
  }
  ID3D11ShaderResourceView* card_particles = nullptr;
  ID3D11ShaderResourceView* pictures = nullptr;
  if (cards != nullptr) {
    const std::array<ID3D11Buffer*, 3> emitters = {cards->translation.Get(), cards->legacy.Get(), cards->lighting.Get()};
    native->CSSetConstantBuffers(4, static_cast<UINT>(emitters.size()), emitters.data());
    card_particles = cards->srv.Get();
    pictures = cards->pictures.Get();
  }
  Run(native, names.setup, objects.setup.Get(), {rays_sun}, {objects.view_uav.Get(), sent}, 1, 1, 1);
  Run(native, names.list, set.list.Get(), {particles, objects.view_srv.Get(), card_particles}, {set.uav.Get(), objects.arguments_uav.Get()},
      (settings.particles + 63) / 64, 1, 1);

  constexpr std::array<FLOAT, 4> NO_SMOKE = {1.f, 1.f, 1.f, 1.f};
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(settings.map_size), .Height = static_cast<float>(settings.map_size), .MaxDepth = 1.f};
  // The round puffs' vertex shader reads the list, the cards' geometry shader.
  const std::array<ID3D11ShaderResourceView*, 2> list_views = {set.srv.Get(), objects.view_srv.Get()};
  constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
  {
    const pass_timing::OwnPass mark(native, names.splat, pass_timing::Stage::PIXEL);
    native->ClearRenderTargetView(target, NO_SMOKE.data());
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    native->VSSetShader(set.vertex.Get(), nullptr, 0);
    native->VSSetShaderResources(0, 1, list_views.data());
    native->GSSetShader(set.geometry.Get(), nullptr, 0);
    native->GSSetConstantBuffers(2, 1, objects.settings.GetAddressOf());
    native->GSSetShaderResources(0, static_cast<UINT>(list_views.size()), list_views.data());
    native->PSSetShader(set.pixel.Get(), nullptr, 0);
    native->PSSetShaderResources(0, 1, &pictures);
    native->PSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
    native->RSSetState(objects.rasterizer.Get());
    native->RSSetViewports(1, &viewport);
    native->OMSetBlendState(objects.multiply.Get(), nullptr, 0xFFFFFFFF);
    native->OMSetRenderTargets(1, &target, nullptr);
    native->DrawInstancedIndirect(objects.arguments.Get(), 0);
  }
  native->OMSetRenderTargets(0, nullptr, nullptr);
  native->VSSetShaderResources(0, 1, NO_VIEWS.data());
  native->GSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  native->PSSetShaderResources(0, 1, NO_VIEWS.data());
  Run(native, names.carry, objects.carry.Get(), {}, {write}, settings.map_size / MAP_TILE, settings.map_size / MAP_TILE, MAPS);
}

}  // namespace internal

// The shaders of the puffs as the game's own cards, of an add-on whose particles are streamed with them (SmokeVertexShader::cards):
// before the first sun draw. An add-on without them never makes their list.
inline void SetCardShaders(const SplatShaders& shaders) {
  internal::card_shaders = shaders;
}

// smoke_map_apply_share, of an add-on whose sun can be in the torches' memory (rt_scene::Host::sun_share_code): before the first sun draw.
inline void SetShareShader(std::span<const uint8_t> code) {
  internal::share_shader = code;
}

// A patched sun draw's occlusion (screen_space_shadows::SetSmokeOcclusion): `occlusion` (Bend's or the rays', null: none)
// with the smoke in it, or null (off, or no particles last frame: `occlusion` as it is). `depth`: the G-buffer's depth
// channel, the draw's own. The sun's share out of the torches' memory (rt_scene::Occlusion) gets the smoke in a texture of its own:
// a fixed factor at the lit surface, after the pick [NVIDIA: the same slides, "Step 4: Sample from PSM"]; everything else, whichever
// draw comes first, reads the exact ray's with the smoke (Dimmed).
inline ID3D11ShaderResourceView* Occlusion(ID3D11DeviceContext* native, ID3D11ShaderResourceView* occlusion, const light_bounce::SunDraw& draw,
                                           ID3D11ShaderResourceView* depth) {
  // rt_scene's lock before this module's own, as at the trace (MakeForFog).
  ComPtr<ID3D11ShaderResourceView> particles;
  ComPtr<ID3D11Buffer> behaviours;
  rt_scene::internal::ParticleCards cards;
  UINT particle_count = 0;
  ComPtr<ID3D11ShaderResourceView> exact;  // the exact ray's occlusion, where `occlusion` is the share
  {
    auto& scene = rt_scene::internal::runtime;
    const std::shared_lock scene_lock(scene.mutex);
    if (scene.particles_frame + 1 >= scene.frame) {
      particles = scene.particle_stream.srv;
      behaviours = scene.particle_stream.behaviours;
      cards = scene.particle_stream.cards;
      particle_count = scene.particles;
    }
    if (occlusion != nullptr && occlusion == scene.objects.sun_occlusion_srv.Get()) exact = scene.objects.occlusion_srv;
  }
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  if (runtime.sliders.strength <= 0.f) return nullptr;
  // The share with this frame's smoke in it; null (the share as it is) where that can't be made.
  const auto dimmed_share = [&]() -> ID3D11ShaderResourceView* {
    if (runtime.shared) return objects.share_srv.Get();
    ComPtr<ID3D11DeviceContext1> share_context;
    if (!objects.apply_share || !objects.kept_camera || FAILED(native->QueryInterface(IID_PPV_ARGS(share_context.GetAddressOf())))) return nullptr;
    if (!objects.share_srv) {
      if (objects.share_again.Waits(runtime.frame)) return nullptr;
      if (!internal::MakeShade(objects.device.Get(), objects.width, objects.height, std::addressof(objects.share_uav), std::addressof(objects.share_srv),
                                DXGI_FORMAT_R16_FLOAT)) {
        if (objects.share_again.Failed(runtime.frame)) {
          renodx::utils::log::w("[Total War] Smoke shadows: could not create the sun's share through them; none on it until it can.");
        }
        return nullptr;
      }
      objects.share_again = {};
    }
    // Not bound for the pixel shaders while written.
    ID3D11ShaderResourceView* none = nullptr;
    native->PSSetShaderResources(screen_space_shadows::internal::MASK_SLOT, 1, &none);
    internal::ApplyAgain(native, share_context.Get(), "smoke_map_apply_share", objects.apply_share.Get(), depth, occlusion, objects.share_uav.Get());
    runtime.shared = true;
    return objects.share_srv.Get();
  };
  if (runtime.computed_frame == runtime.frame) {
    if (!runtime.dimmed) return nullptr;
    if (exact) return dimmed_share();
    return objects.dimmed_srv.Get();
  }
  runtime.computed_frame = runtime.frame;
  runtime.dimmed = false;
  runtime.shared = false;

  ComPtr<ID3D11Buffer> game_camera;
  ComPtr<ID3D11Buffer> lighting;
  native->PSGetConstantBuffers(draw.camera_slot, 1, game_camera.GetAddressOf());
  native->PSGetConstantBuffers(draw.lighting_slot, 1, lighting.GetAddressOf());
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> context1;
  if (depth == nullptr || !particles || particle_count == 0 || !game_camera || !lighting
      || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
    return nullptr;
  }

  if (!internal::MakeObjects(device.Get())) return nullptr;
  const auto step = static_cast<size_t>(std::clamp(runtime.sliders.quality, 0.f, 3.f));
  const internal::Quality quality = internal::QUALITIES[(step == 0) ? (objects.small_memory ? 0 : 1) : (step - 1)];
  if (objects.map_quality != quality) {
    objects.map_quality = quality;
    objects.map_srv.Reset();
    objects.map_again = {};
  }
  if (!objects.map_srv) {
    if (objects.map_again.Waits(runtime.frame)) return nullptr;
    objects.map_rtv.Reset();
    objects.map_uav.Reset();
    // One layer for the columns that hold smoke, then each map's slices, two a layer.
    const D3D11_TEXTURE2D_DESC map_desc = {.Width = quality.size, .Height = quality.size, .MipLevels = 1,
                                           .ArraySize = 1 + (internal::MAPS * quality.slices / 2), .Format = DXGI_FORMAT_R16G16_TYPELESS,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    const D3D11_SHADER_RESOURCE_VIEW_DESC read_desc = {.Format = DXGI_FORMAT_R16G16_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                       .Texture2DArray = {.MipLevels = 1, .ArraySize = map_desc.ArraySize}};
    ComPtr<ID3D11Texture2D> map;
    if (FAILED(device->CreateTexture2D(&map_desc, nullptr, map.GetAddressOf()))
        || !internal::MakeViews(device.Get(), map.Get(), map_desc.ArraySize, &objects.map_rtv, &objects.map_uav)
        || FAILED(device->CreateShaderResourceView(map.Get(), &read_desc, objects.map_srv.GetAddressOf()))) {
      objects.map_srv.Reset();
      if (objects.map_again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Smoke shadows: could not create their map; none until it can.");
      }
      return nullptr;
    }
  }

  D3D11_SHADER_RESOURCE_VIEW_DESC depth_view = {};
  depth->GetDesc(&depth_view);
  ComPtr<ID3D11Resource> depth_resource;
  depth->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(depth_resource.As(&depth_texture))) return nullptr;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  depth_texture->GetDesc(&depth_desc);
  if (objects.width != depth_desc.Width || objects.height != depth_desc.Height) {
    const std::array<UINT, 2> size = {depth_desc.Width, depth_desc.Height};
    if (std::exchange(objects.shade_size, size) != size) {
      objects.shade_again = {};
      objects.late_again = {};
      objects.share_again = {};
    }
    if (objects.shade_again.Waits(runtime.frame)) return nullptr;
    objects.width = 0;
    objects.dimmed_uav.Reset();
    objects.dimmed_srv.Reset();
    objects.share_uav.Reset();
    objects.share_srv.Reset();
    objects.late_uav.Reset();
    objects.late_srv.Reset();
    if (!internal::MakeShade(device.Get(), depth_desc.Width, depth_desc.Height, std::addressof(objects.dimmed_uav),
                             std::addressof(objects.dimmed_srv))) {
      if (objects.shade_again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Smoke shadows: could not create the sun's light through them; none until it can.");
      }
      return nullptr;
    }
    objects.shade_again = {};
    objects.width = depth_desc.Width;
    objects.height = depth_desc.Height;
  }

  ID3D11ShaderResourceView* const plain = (exact ? exact.Get() : occlusion);
  const bool pictured = cards.ready && objects.cards.list;
  // Pass dump (test only): the inputs and the outputs before (and after). Its list's order differs run to run
  // (InterlockedAdd): the replay takes its result as an input.
  const pass_dump::Pass dump(native, "smoke.map");
  if (pass_dump::Recording()) {
    pass_dump::Value("smoke.particle_count", particle_count);
    pass_dump::Resource(native, "smoke.particles", particles.Get());
    pass_dump::Resource(native, "smoke.behaviours", behaviours.Get());
    if (pictured) {
      pass_dump::Resource(native, "smoke.cards", cards.srv.Get());
      pass_dump::Resource(native, "smoke.translation", cards.translation.Get());
      pass_dump::Resource(native, "smoke.legacy", cards.legacy.Get());
      pass_dump::Resource(native, "smoke.lighting_params", cards.lighting.Get());
      pass_dump::Resource(native, "smoke.pictures", cards.pictures.Get());
    }
    pass_dump::Resource(native, "smoke.camera", game_camera.Get());
    pass_dump::Resource(native, "smoke.lighting", lighting.Get());
    pass_dump::Resource(native, "smoke.depth", depth);
    pass_dump::Resource(native, "smoke.occlusion", plain);
    pass_dump::Resource(native, "smoke.view", objects.view_srv.Get());
    pass_dump::Resource(native, "smoke.splats", (pictured ? objects.cards : objects.discs).srv.Get());
    pass_dump::Resource(native, "smoke.arguments", objects.arguments.Get());
    pass_dump::Resource(native, "smoke.dimmed", objects.dimmed_srv.Get());
  }
  const auto render = frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
  const internal::ShaderSettings settings = {
      .sun_direction = static_cast<float>(draw.sun_direction),
      .strength = runtime.sliders.strength,
      .map_size = quality.size,
      .slices = quality.slices,
      .render_width = static_cast<float>(render[0]),
      .render_height = static_cast<float>(render[1]),
      .particles = particle_count,
      .sea = ((frame_history::campaign_frames.load(std::memory_order_relaxed) != 0 && rt_scene::internal::host.campaign_sea_level) ? 1.f : 0.f),
      .least = internal::Least(),
  };
  if (!pass_dump::Bytes("smoke.settings", &settings, sizeof(settings))) return nullptr;
  ID3D11Buffer* camera = frame_history::AttilaCamera(device.Get(), native, game_camera.Get(), draw.camera_layout, std::addressof(objects.camera));
  frame_history::KeepCamera(device.Get(), native, camera, std::addressof(objects.kept_camera));
  // Not bound for the pixel shaders while written.
  ID3D11ShaderResourceView* no_view = nullptr;
  native->PSSetShaderResources(screen_space_shadows::internal::MASK_SLOT, 1, &no_view);

  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.state.Get(), game_state.GetAddressOf());
  internal::MakeMap(native, {"smoke_map_setup", "smoke_map_list", "smoke_map_splat", "smoke_map_carry"}, settings,
                    {camera, lighting.Get(), objects.settings.Get(), behaviours.Get()}, particles.Get(), (pictured ? &cards : nullptr), nullptr, nullptr,
                    objects.map_rtv.Get(), objects.map_uav.Get());

  const char* apply_name = "smoke_map_apply";
  ID3D11ComputeShader* apply = objects.apply.Get();
  if (depth_view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMS) {
    apply_name = "smoke_map_apply_ms";
    apply = objects.apply_ms.Get();
  }
  internal::Run(native, apply_name, apply,
      {objects.map_srv.Get(), depth, plain, objects.view_srv.Get()}, {objects.dimmed_uav.Get()},
      (render[0] + 7) / 8, (render[1] + 7) / 8, 1);  // the view alone: no reader looks past its last group
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
  runtime.dimmed = true;
  if (exact) return dimmed_share();
  return objects.dimmed_srv.Get();
}

// This frame's occlusion with the smoke in it, for the forward passes that read the rays' own at t49 (rt_scene::SetSmokeDimmed);
// null: none.
inline ID3D11ShaderResourceView* Dimmed() {
  const std::shared_lock lock(internal::runtime.mutex);
  return (internal::runtime.dimmed && internal::runtime.computed_frame == internal::runtime.frame) ? internal::runtime.objects.dimmed_srv.Get() : nullptr;
}

// The smoke on a surface the game draws after the sun draws (late light's battle water and ropes): `depth`, its own, of their size.
// 1 - what this frame's map lets through to it, for its light after the rays' denoiser as the ground's [NVIDIA: the same slides,
// "Step 4: Sample from PSM", at the surface that is lit]. Null as Dimmed: the rays bring the smoke, or there is none.
inline ID3D11ShaderResourceView* OnSurface(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  ComPtr<ID3D11DeviceContext1> context1;
  if (!runtime.dimmed || runtime.computed_frame != runtime.frame || !objects.kept_camera
      || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
    return nullptr;
  }
  if (!objects.late_srv) {
    if (objects.late_again.Waits(runtime.frame)) return nullptr;
    if (!internal::MakeShade(objects.device.Get(), objects.width, objects.height, std::addressof(objects.late_uav), std::addressof(objects.late_srv))) {
      if (objects.late_again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Smoke shadows: could not create the light for water and ropes; none there until it can.");
      }
      return nullptr;
    }
    objects.late_again = {};
  }
  // Not bound for the skin draws while written (SkinSun).
  ID3D11ShaderResourceView* none = nullptr;
  native->PSSetShaderResources(screen_space_shadows::internal::SKIN_SLOT + 1, 1, &none);
  internal::ApplyAgain(native, context1.Get(), "smoke_map_apply_late", objects.apply.Get(), depth, nullptr, objects.late_uav.Get());
  return objects.late_srv.Get();
}

// What a sun draw of skin reads beside its occlusion (screen_space_shadows::SetSkinSun): the sun on skin in colour, and 1 - what the
// smoke's map lets through to `depth`, the draw's G-buffer depth, for it (null: no smoke there). After Occlusion in the same draw.
inline std::array<ID3D11ShaderResourceView*, 2> SkinSun(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) {
  auto* const skin = rt_scene::SkinSun();
  if (skin == nullptr || Dimmed() == nullptr) return {skin, nullptr};
  auto* const smoke = OnSurface(native, depth);
  if (smoke == nullptr) return {};  // no memory for it: the grey shadow, which has the smoke in it
  return {skin, smoke};
}

// The fog's maps (rt_scene::SetFogSmoke; the helper's rt_smoke_map.hlsli reads them): `frame`'s smoke into the bridge's textures
// before the trace's request is signalled, seen from the rays' own sun (texel 0 of rt_sun), at step Low: the fog's texels are far
// coarser. Without particles only the places go to 0: lit everywhere. The caller holds rt_scene's lock, none of it is taken here.
inline void MakeForFog(ID3D11DeviceContext* native, const rt_scene::internal::FogSmokeFrame& frame) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  auto& bridge = dlaa_bridge::bridge;
  constexpr std::array<FLOAT, 4> NO_VIEWS = {};
  native->ClearUnorderedAccessViewFloat(bridge.rt_smoke_views.uav.Get(), NO_VIEWS.data());
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> context1;
  if (frame.count == 0 || frame.particles == nullptr || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))
      || !internal::MakeObjects(device.Get())) {
    return;
  }
  if (objects.fog_map != bridge.rt_smoke_map.texture) {
    objects.fog_map = bridge.rt_smoke_map.texture;
    if (internal::MakeViews(device.Get(), objects.fog_map.Get(), dlaa_bridge::RT_SMOKE_MAP_LAYERS, &objects.fog_rtv, &objects.fog_uav)) {
      renodx::utils::log::i(std::format("[Total War] Fog Shadows: the smoke's maps, {0} x {0} x {1}, {2} particles.",
                                        dlaa_bridge::RT_SMOKE_MAP_SIZE, internal::QUALITIES[0].slices, frame.count));
    } else {
      objects.fog_rtv.Reset();
      renodx::utils::log::w("[Total War] Fog Shadows: could not write the smoke's maps: no shade of the smoke in the fog.");
    }
  }
  if (!objects.fog_rtv) return;
  // smoke_map_setup's camera: c0 its place, c21 to c24 the rows from the screen to the world.
  std::array<std::array<float, 4>, 30> camera = {};
  camera[0] = frame.camera;
  for (size_t index = 0; index < frame.inverse_view_projection.size(); ++index) {
    camera[21 + (index / 4)][index % 4] = frame.inverse_view_projection[index];
  }
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(camera), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  if (!objects.fog_camera && FAILED(device->CreateBuffer(&camera_desc, nullptr, objects.fog_camera.GetAddressOf()))) return;
  native->UpdateSubresource(objects.fog_camera.Get(), 0, nullptr, camera.data(), 0, 0);
  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.state.Get(), game_state.GetAddressOf());
  internal::MakeMap(native, {"fog_smoke_setup", "fog_smoke_list", "fog_smoke_splat", "fog_smoke_carry"},
                    {.sun_direction = -1.f,
                     .map_size = internal::QUALITIES[0].size,
                     .slices = internal::QUALITIES[0].slices,
                     .particles = frame.count,
                     .eye = {frame.eye[0], frame.eye[1], frame.eye[2]},
                     .least = internal::Least()},
                    {objects.fog_camera.Get(), nullptr, objects.settings.Get(), frame.behaviours}, frame.particles,
                    (objects.cards.list ? frame.cards : nullptr), bridge.rt_sun.srv.Get(), bridge.rt_smoke_views.uav.Get(), objects.fog_rtv.Get(),
                    objects.fog_uav.Get());
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
}

// Every present: the settings and a new frame. Off: its memory back, but what the fog's maps still need.
inline void Update(const Sliders& sliders) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.sliders = sliders;
  ++runtime.frame;
  auto& objects = runtime.objects;
  const auto& fog_map = dlaa_bridge::bridge.rt_smoke_map.texture;
  if (objects.fog_map != fog_map) {
    objects.fog_map.Reset();
    objects.fog_rtv.Reset();
    objects.fog_uav.Reset();
  }
  if (!dlaa_bridge::bridge.rt_sun_share.texture) {
    objects.share_uav.Reset();
    objects.share_srv.Reset();
  }
  if (sliders.strength > 0.f) return;
  if (fog_map) {
    objects.map_quality = {};
    objects.map_rtv.Reset();
    objects.map_uav.Reset();
    objects.map_srv.Reset();
    objects.width = 0;
    objects.shade_size = {};
    objects.dimmed_uav.Reset();
    objects.dimmed_srv.Reset();
    objects.share_uav.Reset();
    objects.share_srv.Reset();
    objects.late_uav.Reset();
    objects.late_srv.Reset();
  } else {
    objects = {};
  }
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.objects.device.Get() == native) internal::runtime.objects = {};
}

inline void Uninstall() {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.objects = {};
}

}  // namespace twattila::smoke_map
