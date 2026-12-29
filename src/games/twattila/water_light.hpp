/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics from the waves of the game's own battle waters (water_light.hlsli: the method and its sources). The addon sets
// water_effects::light_from_waves before the game makes its shaders, registers OnWaterLightDraw at the battle waters behind
// water_effects::OnWaterDraw and OnSunDraw at the main view's standard sun draws behind screen_space_shadows::Install (the bed's shade), and
// forwards OnPresent and OnDestroyDevice; the row is water_effects::water_caustics. Each water draw is drawn again from
// straight above into the maps of the waves; a frame's first one makes the light of the last frame's maps (all water is needed for it)
// and lays it on this frame's bed, which every water draw then reads at t51 (water_effects::PatchWaterLight).
#ifndef SRC_GAMES_TWATTILA_WATER_LIGHT_HPP_
#define SRC_GAMES_TWATTILA_WATER_LIGHT_HPP_

#include <d3d11_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "./anti_aliasing.hpp"
#include "./bound_slots.hpp"
#include "./compute_bindings.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"
#include "./rt_scene.hpp"
#include "./screen_space_shadows.hpp"
#include "./water_effects.hpp"

namespace twattila::water_light {

using Microsoft::WRL::ComPtr;

namespace internal {

// water_light.hlsli's.
constexpr UINT MAX_LEVELS = 4;
constexpr UINT POINTS = 512;
constexpr UINT TEXELS = 1024;
constexpr UINT SLICES = 8;
constexpr UINT TILES = 64;
constexpr UINT MOST_FOOTPRINTS = SLICES * POINTS * POINTS;
constexpr UINT POINT_MIPS = 10;
constexpr UINT TEXEL_MIPS = 11;
constexpr std::array<float, SLICES> DEPTHS = {0.25f, 0.5f, 1.f, 1.5f, 2.f, 3.f, 4.f, 6.f};
constexpr double HEIGHTS = 2000.;
// The levels' sides, metres. The first alone for the river strips: their waves' texture repeats every 11 m along the river (read in a
// recorded battle), the other waters' every 50 m.
constexpr std::array<double, MAX_LEVELS> SIDES = {15., 30., 60., 120.};
constexpr std::array<uint32_t, 3> RIVER_STRIPS = {0x2E9F5935, 0x52228234, 0x5CB9A865};

struct Constants {
  std::array<float, 16> clip_to_eye = {};
  std::array<std::array<float, 4>, MAX_LEVELS> levels = {};
  std::array<float, SLICES> depths = DEPTHS;
  std::array<float, 2> view_texels = {};
  std::array<float, 2> inverse_bed_size = {};
  std::array<float, 3> eye = {};
  float height_base = 0.f;
  float strength = 0.f;
  uint32_t light_level = 0;
  uint32_t light_slice = 0;
  uint32_t sun_visibility = 0;
};
static_assert(sizeof(Constants) == 208 && offsetof(Constants, view_texels) == 160);

// What shaded the bed at this frame's sun draw: the game's map with its constants, and the mask at t49 (contact shadows, smoke).
struct SunShade {
  uint64_t frame = UINT64_MAX;
  ComPtr<ID3D11ShaderResourceView> map;  // null: the game drew no shadow
  ComPtr<ID3D11ShaderResourceView> mask;
  ComPtr<ID3D11Buffer> constants;  // a copy: the game may write its own again before the water
};

// A level's map: the square it was drawn over and the eye it was drawn from.
struct Level {
  double side = 0.;
  std::array<double, 2> corner = {};  // the lowest world x and z
  double eye_height = 0.;
  uint64_t frame = UINT64_MAX;  // its last
};

struct Objects {
  ComPtr<ID3D11Device> device;
  UINT refused = 0;      // the fewest levels `device` refused, not asked again; 0: none
  UINT level_count = 0;  // 0: not made
  bool slices_at_once = false;
  ComPtr<ID3D11ComputeShader> bend;
  ComPtr<ID3D11ComputeShader> marks;
  ComPtr<ID3D11ComputeShader> list;
  ComPtr<ID3D11ComputeShader> bed;
  ComPtr<ID3D11VertexShader> footprint;
  ComPtr<ID3D11PixelShader> footprint_light;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11DepthStencilState> highest;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11SamplerState> anisotropic_clamp;
  ComPtr<ID3D11SamplerState> compare;  // the sun draw's map is read with it
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> rows;  // the levels' view_projection
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_write;
  ComPtr<ID3D11ShaderResourceView> tiles;  // the slices' tiles this frame's bed reads
  ComPtr<ID3D11UnorderedAccessView> tiles_write;
  ComPtr<ID3D11ShaderResourceView> footprints;  // the drawn ones of a level, one level after the other
  ComPtr<ID3D11UnorderedAccessView> footprints_write;
  ComPtr<ID3D11ShaderResourceView> waves;
  ComPtr<ID3D11ShaderResourceView> heights;
  ComPtr<ID3D11ShaderResourceView> bends;
  ComPtr<ID3D11UnorderedAccessView> bends_write;
  ComPtr<ID3D11ShaderResourceView> light;
  std::array<ComPtr<ID3D11RenderTargetView>, MAX_LEVELS> waves_target;
  std::array<ComPtr<ID3D11DepthStencilView>, MAX_LEVELS> heights_target;
  std::array<ComPtr<ID3D11ShaderResourceView>, MAX_LEVELS> level_light;  // its slices, for their mips
  std::array<ComPtr<ID3D11RenderTargetView>, MAX_LEVELS> level_target;
  std::array<std::array<ComPtr<ID3D11RenderTargetView>, SLICES>, MAX_LEVELS> slice_target;  // without slices_at_once
  std::array<ComPtr<ID3D11Buffer>, MAX_LEVELS> cameras;
  // Of the picture of the bed's size.
  std::array<UINT, 2> bed_size = {};
  ComPtr<ID3D11ShaderResourceView> bed_light;
  ComPtr<ID3D11UnorderedAccessView> bed_light_write;
  // The G-buffer's normal; under the game's MSAA a copy of it with one sample a pixel.
  ComPtr<ID3D11Resource> normal_source;
  ComPtr<ID3D11Texture2D> normal_resolved;
  ComPtr<ID3D11ShaderResourceView> normal;
  std::unordered_map<uint32_t, ComPtr<ID3D11PixelShader>> wave_shaders;  // null: none for that water
};

struct Runtime {
  Objects objects;
  SunShade sun;
  std::array<Level, MAX_LEVELS> levels;  // this frame's, or the last's before its first water draw
  UINT level_count = 0;                  // of them
  uint64_t frame = UINT64_MAX;           // the last with a water draw
  uint64_t strip_frame = UINT64_MAX;     // the last with a river strip
  bool camera = false;                   // `frame` has its cameras
  bool lit = false;                      // `frame` has its light on the bed
  bool logged = false;
};
static Runtime runtime;

// What a water draw has bound and the passes here change, put back when this ends.
class DrawBindings {
 public:
  explicit DrawBindings(ID3D11DeviceContext* native) : native_(native), compute_(native) {
    native->CSGetUnorderedAccessViews(1, 1, uav_.GetAddressOf());
    native->CSGetSamplers(1, 1, sampler_.GetAddressOf());
    native->OMGetBlendState(blend_.GetAddressOf(), blend_factor_.data(), &sample_mask_);
    native->OMGetDepthStencilState(depth_state_.GetAddressOf(), &stencil_reference_);
    native->RSGetState(rasterizer_.GetAddressOf());
    native->RSGetViewports(&viewport_count_, viewports_.data());
    native->VSGetShader(vertex_shader_.GetAddressOf(), nullptr, nullptr);
    native->VSGetConstantBuffers(0, 1, camera.GetAddressOf());
    for (UINT slot = 0; slot < vertex_views_.size(); ++slot) native->VSGetShaderResources(slot, 1, vertex_views_[slot].GetAddressOf());
    native->GSGetShader(geometry_shader_.GetAddressOf(), nullptr, nullptr);
    native->PSGetShader(pixel_shader_.GetAddressOf(), nullptr, nullptr);
    native->IAGetInputLayout(layout_.GetAddressOf());
    native->IAGetPrimitiveTopology(&topology_);
  }
  ~DrawBindings() {
    constexpr UINT KEEP_COUNT = UINT_MAX;
    native_->CSSetUnorderedAccessViews(1, 1, uav_.GetAddressOf(), &KEEP_COUNT);
    native_->CSSetSamplers(1, 1, sampler_.GetAddressOf());
    native_->OMSetBlendState(blend_.Get(), blend_factor_.data(), sample_mask_);
    native_->OMSetDepthStencilState(depth_state_.Get(), stencil_reference_);
    native_->RSSetState(rasterizer_.Get());
    native_->RSSetViewports(viewport_count_, viewports_.data());
    native_->GSSetShader(geometry_shader_.Get(), nullptr, 0);
    native_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    DrawFromHere();
  }
  DrawBindings(const DrawBindings&) = delete;
  DrawBindings& operator=(const DrawBindings&) = delete;

  // The game's vertices, its camera with them.
  void DrawFromHere() {
    native_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    native_->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
    for (UINT slot = 0; slot < vertex_views_.size(); ++slot) native_->VSSetShaderResources(slot, 1, vertex_views_[slot].GetAddressOf());
    native_->IASetInputLayout(layout_.Get());
    native_->IASetPrimitiveTopology(topology_);
  }

  ComPtr<ID3D11Buffer> camera;  // the game's, VS b0

 private:
  ID3D11DeviceContext* native_;
  OutputsOff outputs_{native_};
  PredicateOff predicate_{native_};
  ComputeBindings<7, 3> compute_;
  ComPtr<ID3D11UnorderedAccessView> uav_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11BlendState> blend_;
  std::array<FLOAT, 4> blend_factor_ = {};
  UINT sample_mask_ = 0;
  ComPtr<ID3D11DepthStencilState> depth_state_;
  UINT stencil_reference_ = 0;
  ComPtr<ID3D11RasterizerState> rasterizer_;
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports_ = {};
  UINT viewport_count_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
  ComPtr<ID3D11VertexShader> vertex_shader_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> vertex_views_;
  ComPtr<ID3D11GeometryShader> geometry_shader_;
  ComPtr<ID3D11PixelShader> pixel_shader_;
  ComPtr<ID3D11InputLayout> layout_;
  D3D11_PRIMITIVE_TOPOLOGY topology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
};

// The objects of `level_count` levels on `device`; false: it refused them, or as many or fewer before.
inline bool MakeObjects(ID3D11Device* device, UINT level_count) {
  auto& objects = runtime.objects;
  const bool same_device = objects.device.Get() == device;
  if (same_device && objects.level_count >= level_count) return true;
  const UINT refused = (same_device ? objects.refused : 0u);
  if (refused != 0 && refused <= level_count) return false;
  objects = {.device = device, .refused = refused};
  for (Level& level : runtime.levels) level.frame = UINT64_MAX;
  D3D11_FEATURE_DATA_D3D11_OPTIONS3 options = {};
  objects.slices_at_once = SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS3, &options, sizeof(options)))
                           && options.VPAndRTArrayIndexFromAnyShaderFeedingRasterizer;
  HRESULT made = S_OK;
  const auto make = [&made](auto create) {
    if (SUCCEEDED(made)) {
      made = create();
    }
  };
  const auto& footprint = (objects.slices_at_once ? __water_light_footprint : __water_light_footprint_slice);
  make([&] { return device->CreateComputeShader(__water_light_bend.data(), __water_light_bend.size(), nullptr, objects.bend.GetAddressOf()); });
  make([&] { return device->CreateComputeShader(__water_light_marks.data(), __water_light_marks.size(), nullptr, objects.marks.GetAddressOf()); });
  make([&] { return device->CreateComputeShader(__water_light_list.data(), __water_light_list.size(), nullptr, objects.list.GetAddressOf()); });
  make([&] { return device->CreateComputeShader(__water_light_bed.data(), __water_light_bed.size(), nullptr, objects.bed.GetAddressOf()); });
  make([&] { return device->CreateVertexShader(footprint.data(), footprint.size(), nullptr, objects.footprint.GetAddressOf()); });
  make([&] { return device->CreatePixelShader(__water_light_footprint_light.data(), __water_light_footprint_light.size(), nullptr, objects.footprint_light.GetAddressOf()); });
  constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  constexpr D3D11_DEPTH_STENCIL_DESC NO_DEPTH = {.DepthEnable = FALSE, .DepthFunc = D3D11_COMPARISON_ALWAYS};
  constexpr D3D11_DEPTH_STENCIL_DESC HIGHEST = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_GREATER};
  constexpr D3D11_BLEND_DESC ADD = {.RenderTarget = {{.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE,
                                                      .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE,
                                                      .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  constexpr D3D11_SAMPLER_DESC ANISOTROPIC = {.Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 16,
                                              .MaxLOD = D3D11_FLOAT32_MAX};
  make([&] { return device->CreateRasterizerState(&RASTERIZER, objects.rasterizer.GetAddressOf()); });
  make([&] { return device->CreateDepthStencilState(&NO_DEPTH, objects.no_depth.GetAddressOf()); });
  make([&] { return device->CreateDepthStencilState(&HIGHEST, objects.highest.GetAddressOf()); });
  make([&] { return device->CreateBlendState(&ADD, objects.add.GetAddressOf()); });
  constexpr D3D11_SAMPLER_DESC COMPARE = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL};
  make([&] { return device->CreateSamplerState(&ANISOTROPIC, objects.anisotropic_clamp.GetAddressOf()); });
  make([&] { return device->CreateSamplerState(&COMPARE, objects.compare.GetAddressOf()); });
  constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  constexpr D3D11_BUFFER_DESC ROWS = {.ByteWidth = 64 * MAX_LEVELS, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  constexpr D3D11_BUFFER_DESC ARGUMENTS = {.ByteWidth = 16 * MAX_LEVELS, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                           .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC RAW = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                    .Buffer = {.NumElements = 4 * MAX_LEVELS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  make([&] { return device->CreateBuffer(&CONSTANTS, nullptr, objects.constants.GetAddressOf()); });
  make([&] { return device->CreateBuffer(&ROWS, nullptr, objects.rows.GetAddressOf()); });
  make([&] { return device->CreateBuffer(&ARGUMENTS, nullptr, objects.arguments.GetAddressOf()); });
  make([&] { return device->CreateUnorderedAccessView(objects.arguments.Get(), &RAW, objects.arguments_write.GetAddressOf()); });
  constexpr D3D11_BUFFER_DESC FOOTPRINTS = {.ByteWidth = 4 * MOST_FOOTPRINTS, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC FOOTPRINTS_READ = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                               .BufferEx = {.NumElements = MOST_FOOTPRINTS, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
  constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC FOOTPRINTS_WRITE = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                                 .Buffer = {.NumElements = MOST_FOOTPRINTS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11Buffer> footprints;
  make([&] { return device->CreateBuffer(&FOOTPRINTS, nullptr, footprints.GetAddressOf()); });
  make([&] { return device->CreateShaderResourceView(footprints.Get(), &FOOTPRINTS_READ, objects.footprints.GetAddressOf()); });
  make([&] { return device->CreateUnorderedAccessView(footprints.Get(), &FOOTPRINTS_WRITE, objects.footprints_write.GetAddressOf()); });

  ComPtr<ID3D11Texture2D> waves;
  ComPtr<ID3D11Texture2D> heights;
  ComPtr<ID3D11Texture2D> bends;
  ComPtr<ID3D11Texture2D> light;
  ComPtr<ID3D11Texture2D> tiles;
  D3D11_TEXTURE2D_DESC desc = {.Width = POINTS, .Height = POINTS, .MipLevels = POINT_MIPS, .ArraySize = level_count, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
                               .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS};
  make([&] { return device->CreateTexture2D(&desc, nullptr, waves.GetAddressOf()); });
  desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
  make([&] { return device->CreateTexture2D(&desc, nullptr, bends.GetAddressOf()); });
  desc = {.Width = TEXELS, .Height = TEXELS, .MipLevels = TEXEL_MIPS, .ArraySize = level_count * SLICES, .Format = DXGI_FORMAT_R16_FLOAT,
          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
          .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS};
  make([&] { return device->CreateTexture2D(&desc, nullptr, light.GetAddressOf()); });
  desc = {.Width = POINTS, .Height = POINTS, .MipLevels = 1, .ArraySize = level_count, .Format = DXGI_FORMAT_R32_TYPELESS,
          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL};
  make([&] { return device->CreateTexture2D(&desc, nullptr, heights.GetAddressOf()); });
  desc = {.Width = TILES, .Height = TILES, .MipLevels = 1, .ArraySize = level_count * SLICES, .Format = DXGI_FORMAT_R8_UINT,
          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  make([&] { return device->CreateTexture2D(&desc, nullptr, tiles.GetAddressOf()); });
  // Arrays whatever their count: a level alone would be no Texture2DArray by a null description.
  const auto view_of = [](DXGI_FORMAT format, UINT mips, UINT first, UINT count) {
    return D3D11_SHADER_RESOURCE_VIEW_DESC{.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                           .Texture2DArray = {.MipLevels = mips, .FirstArraySlice = first, .ArraySize = count}};
  };
  const auto target_of = [](DXGI_FORMAT format, UINT first, UINT count) {
    return D3D11_RENDER_TARGET_VIEW_DESC{.Format = format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
                                         .Texture2DArray = {.FirstArraySlice = first, .ArraySize = count}};
  };
  const auto waves_view = view_of(DXGI_FORMAT_R16G16B16A16_FLOAT, POINT_MIPS, 0, level_count);
  const auto heights_view = view_of(DXGI_FORMAT_R32_FLOAT, 1, 0, level_count);
  const auto light_view = view_of(DXGI_FORMAT_R16_FLOAT, TEXEL_MIPS, 0, level_count * SLICES);
  const auto tiles_view = view_of(DXGI_FORMAT_R8_UINT, 1, 0, level_count * SLICES);
  const D3D11_UNORDERED_ACCESS_VIEW_DESC bends_write = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY,
                                                        .Texture2DArray = {.ArraySize = level_count}};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC tiles_write = {.Format = DXGI_FORMAT_R8_UINT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY,
                                                        .Texture2DArray = {.ArraySize = level_count * SLICES}};
  make([&] { return device->CreateShaderResourceView(waves.Get(), &waves_view, objects.waves.GetAddressOf()); });
  make([&] { return device->CreateShaderResourceView(heights.Get(), &heights_view, objects.heights.GetAddressOf()); });
  make([&] { return device->CreateShaderResourceView(bends.Get(), &waves_view, objects.bends.GetAddressOf()); });
  make([&] { return device->CreateUnorderedAccessView(bends.Get(), &bends_write, objects.bends_write.GetAddressOf()); });
  make([&] { return device->CreateShaderResourceView(light.Get(), &light_view, objects.light.GetAddressOf()); });
  make([&] { return device->CreateShaderResourceView(tiles.Get(), &tiles_view, objects.tiles.GetAddressOf()); });
  make([&] { return device->CreateUnorderedAccessView(tiles.Get(), &tiles_write, objects.tiles_write.GetAddressOf()); });
  for (UINT level = 0; level < level_count; ++level) {
    const auto waves_target = target_of(DXGI_FORMAT_R16G16B16A16_FLOAT, level, 1);
    const D3D11_DEPTH_STENCIL_VIEW_DESC heights_target = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY,
                                                          .Texture2DArray = {.FirstArraySlice = level, .ArraySize = 1}};
    const auto level_view = view_of(DXGI_FORMAT_R16_FLOAT, TEXEL_MIPS, level * SLICES, SLICES);
    const auto level_target = target_of(DXGI_FORMAT_R16_FLOAT, level * SLICES, SLICES);
    make([&] { return device->CreateRenderTargetView(waves.Get(), &waves_target, objects.waves_target[level].GetAddressOf()); });
    make([&] { return device->CreateDepthStencilView(heights.Get(), &heights_target, objects.heights_target[level].GetAddressOf()); });
    make([&] { return device->CreateShaderResourceView(light.Get(), &level_view, objects.level_light[level].GetAddressOf()); });
    make([&] { return device->CreateRenderTargetView(light.Get(), &level_target, objects.level_target[level].GetAddressOf()); });
    for (UINT slice = 0; slice < SLICES && !objects.slices_at_once; ++slice) {
      const auto slice_target = target_of(DXGI_FORMAT_R16_FLOAT, level * SLICES + slice, 1);
      make([&] { return device->CreateRenderTargetView(light.Get(), &slice_target, objects.slice_target[level][slice].GetAddressOf()); });
    }
  }
  if (FAILED(made)) {
    renodx::utils::log::w(std::format("[Total War] Water Caustics: the graphics card refused the textures of {} maps (0x{:08X}).", level_count, static_cast<uint32_t>(made)));
    objects = {.device = device, .refused = level_count};
    return false;
  }
  objects.level_count = level_count;
  runtime.logged = false;
  return true;
}

}  // namespace internal

// Before a battle water draw of the main view (`arguments`: the draw's), its bindings on `native` as the game made them: the waves drawn
// into this frame's maps; at the frame's first, before them, the light of the last frame's on this frame's bed. Null: none for this draw.
template <typename Arguments>
inline ID3D11ShaderResourceView* DrawWaves(ID3D11DeviceContext* native, const water_effects::WaterShader& water, const Arguments& arguments,
                                           ID3D11ShaderResourceView* sun_occlusion) {
  using namespace internal;
  ComPtr<ID3D11Buffer> bound_camera;
  native->VSGetConstantBuffers(0, 1, bound_camera.GetAddressOf());
  if (!bound_camera) return nullptr;
  const auto [frame, camera] = anti_aliasing::CameraOf(bound_camera.Get());
  const bool first = runtime.frame != frame;
  if (first && !camera) return nullptr;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const bool strips = runtime.strip_frame != UINT64_MAX && runtime.strip_frame + 1 >= frame;
  if (std::ranges::find(RIVER_STRIPS, water.hash) != RIVER_STRIPS.end()) runtime.strip_frame = frame;
  // A device's first frame with water only notes whether it holds river strips: else a river's battle makes 99 MB for three levels and
  // throws them away a frame later for four.
  if (first && runtime.objects.device != device) {
    runtime.objects = {.device = device};
    runtime.frame = frame;
    return nullptr;
  }
  // Four maps refused: three, without the finest.
  if (first && !MakeObjects(device.Get(), strips ? MAX_LEVELS : MAX_LEVELS - 1) && !MakeObjects(device.Get(), MAX_LEVELS - 1)) return nullptr;
  auto& objects = runtime.objects;
  if (objects.level_count == 0) return nullptr;

  // What the first draw's passes read of the game's, before anything is taken off.
  ComPtr<ID3D11ShaderResourceView> bed_depth;
  ComPtr<ID3D11ShaderResourceView> refraction;
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11RenderTargetView> normal_target;
  if (first) {
    native->PSGetShaderResources(water.bed_depth_slot, 1, bed_depth.GetAddressOf());
    native->PSGetShaderResources(water.refraction_slot, 1, refraction.GetAddressOf());
    native->PSGetConstantBuffers(water.lighting_slot, 1, lighting.GetAddressOf());
    native->OMGetRenderTargets(1, normal_target.GetAddressOf(), nullptr);
  }
  DrawBindings kept(native);
  native->RSSetState(objects.rasterizer.Get());
  native->GSSetShader(nullptr, nullptr, 0);

  if (first) {
    const uint64_t last = std::exchange(runtime.frame, frame);
    runtime.lit = false;
    const std::array<double, 3> eye = {camera->position[0], camera->position[1], camera->position[2]};
    Constants constants = {.eye = camera->position, .strength = water_effects::water_caustics};
    bool waves = false;
    for (UINT index = 0; index < runtime.level_count; ++index) {
      const Level& level = runtime.levels[index];
      if (level.frame != last || last + 1 != frame) continue;
      constants.levels[index] = {static_cast<float>(level.corner[0] - eye[0]), static_cast<float>(level.corner[1] - eye[2]), static_cast<float>(level.side), 1.f};
      constants.height_base = static_cast<float>(level.eye_height - eye[1]);
      waves = true;
    }
    const auto clip_to_eye = frame_history::Inverse(frame_history::UploadedRowsFromEye(*camera));
    if (waves && clip_to_eye && bed_depth && refraction && lighting && normal_target) {
      constants.clip_to_eye = frame_history::Stored(*clip_to_eye);
      const auto texture_of = [](ID3D11View* view) {
        ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        ComPtr<ID3D11Texture2D> texture;
        resource.As(&texture);
        return texture;
      };
      D3D11_TEXTURE2D_DESC bed_desc = {};
      if (const auto texture = texture_of(refraction.Get())) texture->GetDesc(&bed_desc);
      D3D11_TEXTURE2D_DESC depth_desc = {};
      if (const auto texture = texture_of(bed_depth.Get())) texture->GetDesc(&depth_desc);
      if (objects.bed_size != std::array<UINT, 2>{bed_desc.Width, bed_desc.Height} && bed_desc.Width != 0) {
        objects.bed_light.Reset();
        objects.bed_light_write.Reset();
        const D3D11_TEXTURE2D_DESC desc = {.Width = bed_desc.Width, .Height = bed_desc.Height, .MipLevels = 1, .ArraySize = 1,
                                           .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
        ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
            && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, objects.bed_light.GetAddressOf()))) {
          device->CreateUnorderedAccessView(texture.Get(), nullptr, objects.bed_light_write.GetAddressOf());
        }
        objects.bed_size = {bed_desc.Width, bed_desc.Height};
      }
      const auto normal_texture = texture_of(normal_target.Get());
      D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
      normal_target->GetDesc(&target_desc);
      if (objects.normal_source != normal_texture) {
        objects.normal_source = normal_texture;
        objects.normal_resolved.Reset();
        objects.normal.Reset();
        ComPtr<ID3D11Texture2D> read = normal_texture;
        D3D11_TEXTURE2D_DESC normal_desc = {};
        if (normal_texture) {
          normal_texture->GetDesc(&normal_desc);
        }
        if (normal_desc.SampleDesc.Count > 1) {
          const D3D11_TEXTURE2D_DESC resolved_desc = {.Width = normal_desc.Width, .Height = normal_desc.Height, .MipLevels = 1, .ArraySize = 1,
                                                      .Format = target_desc.Format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                                      .BindFlags = D3D11_BIND_SHADER_RESOURCE};
          device->CreateTexture2D(&resolved_desc, nullptr, objects.normal_resolved.GetAddressOf());
          read = objects.normal_resolved;
        }
        if (read) {
          const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = target_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
          device->CreateShaderResourceView(read.Get(), &desc, objects.normal.GetAddressOf());
        }
      }
      if (objects.normal_resolved) {
        native->ResolveSubresource(objects.normal_resolved.Get(), 0, normal_texture.Get(), 0, target_desc.Format);
      }
      if (objects.bed_light_write && objects.normal) {
        const SunShade& sun = runtime.sun;
        const bool from_sun_draw = sun_occlusion == nullptr && sun.frame == frame;
        auto* mask = (from_sun_draw ? sun.mask.Get() : sun_occlusion);
        auto* game_map = ((from_sun_draw && sun.constants) ? sun.map.Get() : nullptr);
        constants.sun_visibility = ((mask != nullptr) ? 1u : 0u) | ((game_map != nullptr) ? 2u : 0u);
        const auto view_size = frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
        constants.view_texels = {static_cast<float>(view_size[0]), static_cast<float>(view_size[1])};
        constants.inverse_bed_size = {1.f / static_cast<float>(bed_desc.Width), 1.f / static_cast<float>(bed_desc.Height)};
        const auto upload = [&] { native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &constants, 0, 0); };
        const auto write_into = [&](const std::array<ID3D11UnorderedAccessView*, 2>& outputs) {
          native->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), KEEP_COUNTS.data());
        };
        const std::array<ID3D11Buffer*, 3> buffers = {objects.constants.Get(), lighting.Get(), sun.constants.Get()};
        native->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
        {
          const pass_timing::OwnPass mark(native, "water_light_bend", pass_timing::Stage::COMPUTE);
          native->GenerateMips(objects.waves.Get());
          native->CSSetShader(objects.bend.Get(), nullptr, 0);
          native->CSSetShaderResources(0, 1, objects.waves.GetAddressOf());
          write_into({objects.bends_write.Get(), objects.arguments_write.Get()});
          for (UINT index = 0; index < runtime.level_count; ++index) {
            if (constants.levels[index][3] == 0.f) continue;
            constants.light_level = index;
            upload();
            native->Dispatch(POINTS / 8, POINTS / 8, 1);
          }
          write_into({});
          native->GenerateMips(objects.bends.Get());
        }
        // What the bed pass reads, for the marks too: the light is drawn between the two.
        std::array<ID3D11ShaderResourceView*, 7> views = {bed_depth.Get(), objects.normal.Get(), objects.waves.Get(), objects.heights.Get(),
                                                          nullptr,         mask,                 game_map};
        {
          const pass_timing::OwnPass mark(native, "water_light_marks", pass_timing::Stage::COMPUTE);
          constexpr std::array<UINT, 4> UNREAD = {};
          native->ClearUnorderedAccessViewUint(objects.tiles_write.Get(), UNREAD.data());
          native->CSSetShader(objects.marks.Get(), nullptr, 0);
          native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
          write_into({objects.tiles_write.Get(), nullptr});
          native->Dispatch((bed_desc.Width + 7) / 8, (bed_desc.Height + 7) / 8, 1);
          write_into({});
        }
        {
          const pass_timing::OwnPass mark(native, "water_light_footprints", pass_timing::Stage::PIXEL);
          constexpr D3D11_VIEWPORT SLICE = {.Width = TEXELS, .Height = TEXELS, .MaxDepth = 1.f};
          constexpr std::array<FLOAT, 4> DARK = {};
          const std::array<ID3D11ShaderResourceView*, 2> listed_from = {objects.bends.Get(), objects.tiles.Get()};
          native->CSSetShader(objects.list.Get(), nullptr, 0);
          native->CSSetShaderResources(0, static_cast<UINT>(listed_from.size()), listed_from.data());
          native->IASetInputLayout(nullptr);
          native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          native->VSSetShader(objects.footprint.Get(), nullptr, 0);
          native->VSSetConstantBuffers(0, 1, objects.constants.GetAddressOf());
          native->PSSetShader(objects.footprint_light.Get(), nullptr, 0);
          native->RSSetViewports(1, &SLICE);
          native->OMSetBlendState(objects.add.Get(), nullptr, 0xFFFFFFFF);
          native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
          for (UINT index = 0; index < runtime.level_count; ++index) {
            if (constants.levels[index][3] == 0.f) continue;
            constants.light_level = index;
            upload();
            std::array<ID3D11ShaderResourceView*, 2> drawn_from = {objects.bends.Get(), nullptr};
            native->VSSetShaderResources(0, static_cast<UINT>(drawn_from.size()), drawn_from.data());
            write_into({objects.arguments_write.Get(), objects.footprints_write.Get()});
            native->Dispatch(POINTS / 8, POINTS / 8, 1);
            write_into({});
            drawn_from[1] = objects.footprints.Get();
            native->VSSetShaderResources(0, static_cast<UINT>(drawn_from.size()), drawn_from.data());
            native->ClearRenderTargetView(objects.level_target[index].Get(), DARK.data());
            if (objects.slices_at_once) {
              native->OMSetRenderTargets(1, objects.level_target[index].GetAddressOf(), nullptr);
              native->DrawInstancedIndirect(objects.arguments.Get(), 16 * index);
            } else {
              for (UINT slice = 0; slice < SLICES; ++slice) {
                constants.light_slice = slice;
                upload();
                native->OMSetRenderTargets(1, objects.slice_target[index][slice].GetAddressOf(), nullptr);
                native->DrawInstancedIndirect(objects.arguments.Get(), 16 * index);
              }
            }
            native->OMSetRenderTargets(0, nullptr, nullptr);
            native->GenerateMips(objects.level_light[index].Get());
          }
          kept.DrawFromHere();
        }
        {
          const pass_timing::OwnPass mark(native, "water_light_bed", pass_timing::Stage::COMPUTE);
          const std::array<ID3D11SamplerState*, 2> samplers = {objects.anisotropic_clamp.Get(), objects.compare.Get()};
          views[4] = objects.light.Get();
          native->CSSetShader(objects.bed.Get(), nullptr, 0);
          native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
          native->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
          write_into({objects.bed_light_write.Get(), nullptr});
          native->Dispatch((bed_desc.Width + 7) / 8, (bed_desc.Height + 7) / 8, 1);
          write_into({});
          constexpr std::array<ID3D11ShaderResourceView*, 7> NO_VIEWS = {};
          native->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
        }
        runtime.lit = true;
        if (!std::exchange(runtime.logged, true)) {
          const auto chain = [](double side, double texel_bytes) { return side * side * texel_bytes * 4. / 3.; };
          const double bytes = (objects.level_count * ((SLICES * chain(TEXELS, 2.)) + (2. * chain(POINTS, 8.)) + (POINTS * POINTS * 4.)))
                               + (static_cast<double>(bed_desc.Width) * bed_desc.Height * 8.) + (4. * MOST_FOOTPRINTS);
          renodx::utils::log::i(std::format("[Total War] Water Caustics: {} maps of the waves, {:.0f} MB of video memory.", objects.level_count, bytes / 1048576.));
        }
      }
    }

    // This frame's maps: empty, their squares ahead of the eye (clip w's row: the view's direction), on whole cells or the light swims.
    runtime.level_count = std::min(strips ? MAX_LEVELS : MAX_LEVELS - 1, objects.level_count);
    std::array<std::array<float, 16>, MAX_LEVELS> rows = {};
    D3D11_BUFFER_DESC camera_desc = {};
    kept.camera->GetDesc(&camera_desc);
    runtime.camera = true;
    const double length = std::hypot(double{camera->view_projection[12]}, double{camera->view_projection[13]}, double{camera->view_projection[14]});
    for (UINT index = 0; index < runtime.level_count; ++index) {
      const double side = SIDES[SIDES.size() - runtime.level_count + index];
      const double cell = side / POINTS;
      const auto corner = [&](double place, float look) { return std::floor((place + (0.45 * side * look / length) - (0.5 * side)) / cell) * cell; };
      Level& level = runtime.levels[index];
      level = {.side = side, .corner = {corner(eye[0], camera->view_projection[12]), corner(eye[2], camera->view_projection[14])}, .eye_height = eye[1], .frame = frame};
      rows[index] = frame_history::Stored({2. / side, 0., 0., (-2. * level.corner[0] / side) - 1.,
                                           0., 0., -2. / side, (2. * level.corner[1] / side) + 1.,
                                           0., 1. / HEIGHTS, 0., 0.5 - (eye[1] / HEIGHTS),
                                           0., 0., 0., 1.});
      constexpr std::array<FLOAT, 4> NONE = {};
      native->ClearRenderTargetView(objects.waves_target[index].Get(), NONE.data());
      native->ClearDepthStencilView(objects.heights_target[index].Get(), D3D11_CLEAR_DEPTH, 0.f, 0);
    }
    native->UpdateSubresource(objects.rows.Get(), 0, nullptr, rows.data(), 0, 0);
    for (UINT index = 0; index < runtime.level_count; ++index) {
      auto& level_camera = objects.cameras[index];
      frame_history::KeepCamera(device.Get(), native, kept.camera.Get(), std::addressof(level_camera));
      if (!level_camera) {
        runtime.camera = false;
        break;
      }
      const D3D11_BOX box = {.left = 64 * index, .right = 64 * (index + 1), .bottom = 1, .back = 1};
      constexpr UINT VIEW_PROJECTION_BYTE = 144;
      native->CopySubresourceRegion(level_camera.Get(), 0, VIEW_PROJECTION_BYTE, 0, 0, objects.rows.Get(), 0, &box);
    }
  }

  // This water from above.
  auto [shader, added] = objects.wave_shaders.try_emplace(water.hash);
  if (added) {
    const std::unique_lock lock(water_effects::water_mutex);
    if (const auto code = water_effects::wave_map_shaders.find(water.hash); code != water_effects::wave_map_shaders.end() && !code->second.empty()) {
      device->CreatePixelShader(code->second.data(), code->second.size(), nullptr, shader->second.GetAddressOf());
    }
  }
  if (shader->second && runtime.camera) {
    const pass_timing::OwnPass mark(native, "water_light_waves", pass_timing::Stage::PIXEL);
    constexpr D3D11_VIEWPORT MAP = {.Width = POINTS, .Height = POINTS, .MaxDepth = 1.f};
    native->PSSetShader(shader->second.Get(), nullptr, 0);
    native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    native->OMSetDepthStencilState(objects.highest.Get(), 0);
    native->RSSetViewports(1, &MAP);
    for (UINT index = 0; index < runtime.level_count; ++index) {
      native->OMSetRenderTargets(1, objects.waves_target[index].GetAddressOf(), objects.heights_target[index].Get());
      native->VSSetConstantBuffers(0, 1, objects.cameras[index].GetAddressOf());
      frame_history::DrawAgain(native, arguments);
    }
    native->OMSetRenderTargets(0, nullptr, nullptr);
  }
  return (runtime.lit ? objects.bed_light.Get() : nullptr);
}

// Before a standard sun draw of the main view, its bindings on `native`: what shades the bed in this frame.
inline void KeepSun(ID3D11DeviceContext* native, const light_bounce::SunDraw& draw) {
  auto& sun = internal::runtime.sun;
  sun.frame = anti_aliasing::CameraOf(nullptr).frame;
  native->PSGetShaderResources(screen_space_shadows::internal::MASK_SLOT, 1, sun.mask.ReleaseAndGetAddressOf());
  sun.map.Reset();
  if (draw.sun_map_slot == UINT_MAX) return;
  ComPtr<ID3D11Buffer> constants;
  native->PSGetConstantBuffers(1, 1, constants.GetAddressOf());
  if (!constants) return;
  native->PSGetShaderResources(draw.sun_map_slot, 1, sun.map.GetAddressOf());
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  frame_history::KeepCamera(device.Get(), native, constants.Get(), std::addressof(sun.constants));
}

// At the standard sun draws, behind screen_space_shadows::OnSunDraw, which binds t49.
constexpr auto OnSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = anti_aliasing::internal::ImmediateContext(command.cmd_list);
  if (native != nullptr && water_effects::water_caustics > 0.f && frame_history::MainViewport(native)) {
    KeepSun(native, command.template GetCallbackData<T>());
  }
  return {};
};

// At the battle waters' draws, behind water_effects::OnWaterDraw.
constexpr auto OnWaterLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto* native = anti_aliasing::internal::ImmediateContext(command.cmd_list);
    if (native == nullptr || !water_effects::light_from_waves) return {};
    if (water_effects::water_caustics <= 0.f) {
      if (internal::runtime.objects.device) internal::runtime = {};
      return {};
    }
    if (!frame_history::MainViewport(native)) return {};
    const auto& water = *std::ranges::find(water_effects::water_shaders, command.matched_shader_hash, &water_effects::WaterShader::hash);
    auto* light = DrawWaves(native, water, command.arguments, rt_scene::SunOcclusion());
    if (light == nullptr) return {};
    native->PSSetShaderResources(water_effects::WATER_CAUSTICS_SLOT, 1, &light);
    return {.finalize_callback = [](Context& post, const void*) {
      ID3D11ShaderResourceView* no_view = nullptr;
      reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native())->PSSetShaderResources(water_effects::WATER_CAUSTICS_SLOT, 1, &no_view);
    }};
  }
};

// At each present: the game's sun map and the mask, held from the sun draw to the water, are let go. The maps (107 to 134 MB) and the game's own
// G-buffer normal, held for the light, once no battle water was drawn for 3600 frames: the campaign, a battle on dry land, another size of the
// picture. The next water draw makes them again.
inline void OnPresent() {
  constexpr uint64_t UNUSED_FRAMES = 3600;
  auto& runtime = internal::runtime;
  runtime.sun.map.Reset();
  runtime.sun.mask.Reset();
  if (runtime.objects.level_count != 0 && runtime.frame + UNUSED_FRAMES < anti_aliasing::CameraOf(nullptr).frame) {
    runtime = {};
  }
}

// The game's device is going away: the objects on it with it (the next water draw makes them again).
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  ComPtr<ID3D11Device> sun_device;  // the copy is made in battles without water too
  if (internal::runtime.sun.constants) {
    internal::runtime.sun.constants->GetDevice(sun_device.GetAddressOf());
  }
  if (internal::runtime.objects.device.Get() == native || sun_device.Get() == native) {
    internal::runtime = {};
  }
}

}  // namespace twattila::water_light

#endif  // SRC_GAMES_TWATTILA_WATER_LIGHT_HPP_
