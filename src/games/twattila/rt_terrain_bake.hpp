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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "./dxbc.hpp"
#include "./output_bindings.hpp"
#include "./rt_rock_key.hpp"

#ifdef TWATTILA_HIT_MATERIALS
#include <atomic>
#include <format>
#include <memory>
#include <shared_mutex>
#include <string>
#include <type_traits>
#include <unordered_map>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/state.hpp"
#include "./anti_aliasing.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./texture_lod_bias.hpp"
#include "./vertex_fetch.hpp"
#endif

// The terrain's material at ray hits (R-2386, W8). The game has no terrain draw that writes a material: layer boxes ADD
// colour, normal and gloss, each times a weight, into three targets on the depth buffer's places, and one full-screen join
// turns the sums into a material. A ray hit has no screen, so the game's own draws are drawn again from straight above into
// square levels round the camera, and a hit reads the sums at its place and runs the join there (dlaa_helper/
// rt_terrain_join.hlsli) [REF: NVIDIA RTX Remix, dxvk-remix rtx_terrain_baker.h:125-147, .cpp:507-590: a top-down cascade map,
// one draw per level inside the game's own draw, with its shaders, textures and blending].
namespace twattila::rt_terrain {

using Microsoft::WRL::ComPtr;

// [REF: rtx_terrain_baker.h:131-140] At most 8 levels of 4096 texels, the first 10 m to each side; as many as reach the terrain's ends
// (BeginFrame), 1000 m to each side where those are not known.
constexpr uint32_t LEVELS = 8;
constexpr uint32_t DEFAULT_SIZE = 4096;
constexpr float FIRST_HALF_WIDTH = 10.f;
constexpr float DEFAULT_HALF_WIDTH = 1000.f;
constexpr uint32_t SUMS = 3;  // colour, normal, gloss; each with its weight
// [REF: rtx_terrain_baker.cpp:1080-1087] How far past the terrain's ends the last level reaches, in metres.
constexpr float MAP_MARGIN = 10.f;
// [REF: rtx_terrain_baker.cpp:1061-1075, :1115-1117] A level's depth spans the terrain's own heights, 1 m and 1 % past them.
constexpr float HEIGHT_MARGIN = 1.f;
constexpr float HEIGHT_MARGIN_SHARE = 0.01f;
// [OURS] So far above and below the eye before those heights are known, and in the last level always. Remix spans 1011 m there (:1064,
// :1069), 505 m over the eye: one tile of the game's mountains alone is 932 m high (hf_height_map.data of its packs). The last level
// keeps it because it finds the heights: it covers the whole map, and ground outside the other levels' range would never show up in them.
constexpr float SEARCH_HEIGHT = 2000.f;
// [OURS] The depths' bits, which Remix's bake has no need of (CreateTargets): 16 up to this range, 32 above it. The limit is measured
// (test/tw_terrain_bake): a custom tile just under the ground shows through where the steps get coarser, 1 in 1000 ground pixels at most.
constexpr float HALF_DEPTH_HEIGHT = 512.f;

// The join's forms, as rt_terrain_join.hlsli's TERRAIN_JOIN_*.
constexpr uint32_t JOIN_FULL = 0;
constexpr uint32_t JOIN_INFIELD = 1;
constexpr uint32_t JOIN_LOW = 2;
constexpr uint32_t JOIN_PAGES = 3;
constexpr uint32_t JOIN_GLOBAL_BLEND = 4;
constexpr uint32_t JOIN_GLOBAL_MESH = 5;
constexpr uint32_t JOIN_RAIN_CONSTANTS = 8;  // the TDD mod's twin of a form
constexpr uint32_t NO_JOIN = UINT32_MAX;

// Whether a form reads the sums. The two that don't have the far maps for all of the ground: nothing to bake.
constexpr bool ReadsSums(uint32_t join) {
  const uint32_t form = join & ~JOIN_RAIN_CONSTANTS;
  return join != NO_JOIN && form != JOIN_LOW && form != JOIN_GLOBAL_MESH;
}

enum class Pass : uint8_t {
  DEPTH,
  LAYER,
  GLOBAL_LAYER,  // under all layers, from the camera's ray: not baked, the hits work it out (AddTerrainGlobalLayer)
  ROCK,
  JOIN,
  SEA,  // the sea's bed: not baked, the hits read its texture's number from its own constants
};

struct Shader {
  uint32_t hash = 0;
  Pass pass = {};
  uint32_t join = 0;
};
// The sea floor's pixel shaders, sorted: ground that no level holds, they write a finished pixel (rt_terrain_join.hlsli ReadTerrainSeaFloor).
constexpr auto SEA_FLOOR = std::to_array<uint32_t>({0x11866356, 0x331434C5});

// By pixel shader; which of its draws are the terrain's on the screen, its vertex shader's constants tell (IsBaked). The
// shadow maps draw the same tiles with other pixel shaders (E03429AE, F6E184C0).
constexpr auto SHADERS = std::to_array<Shader>({
    {.hash = 0xF0B084E0, .pass = Pass::DEPTH},
    {.hash = 0x851BACAC, .pass = Pass::DEPTH},
    {.hash = 0x60A41D54, .pass = Pass::LAYER},  // the layer boxes, near
    {.hash = 0x9AE10D4F, .pass = Pass::LAYER},
    {.hash = 0xF8E3854B, .pass = Pass::LAYER},  // far: into the far maps, unless the game draws it on the screen
    {.hash = 0x932C7489, .pass = Pass::LAYER},
    {.hash = 0x1235D351, .pass = Pass::LAYER},  // into the virtual texture's pages, the same
    {.hash = 0x0C3433AB, .pass = Pass::LAYER},
    {.hash = 0x1C96B68C, .pass = Pass::LAYER},  // tiles that read those pages
    {.hash = 0x5A2A4FCA, .pass = Pass::LAYER},
    {.hash = 0x315E9639, .pass = Pass::LAYER},  // custom tiles
    {.hash = 0xFC1FFD63, .pass = Pass::LAYER},
    {.hash = 0x78D5A2EC, .pass = Pass::GLOBAL_LAYER},  // the TDD mod's, with 7A90748A
    {.hash = 0x17F0F5DC, .pass = Pass::ROCK},
    {.hash = 0x41741DC5, .pass = Pass::ROCK},
    {.hash = 0x4EF8E3EA, .pass = Pass::JOIN, .join = JOIN_FULL},
    {.hash = 0x9F311B72, .pass = Pass::JOIN, .join = JOIN_FULL | JOIN_RAIN_CONSTANTS},
    {.hash = 0x03D1BE47, .pass = Pass::JOIN, .join = JOIN_INFIELD},
    {.hash = 0x0E413749, .pass = Pass::JOIN, .join = JOIN_INFIELD | JOIN_RAIN_CONSTANTS},
    {.hash = 0xC219B2B6, .pass = Pass::JOIN, .join = JOIN_LOW},
    {.hash = 0x3C8F0186, .pass = Pass::JOIN, .join = JOIN_LOW | JOIN_RAIN_CONSTANTS},
    {.hash = 0xF300474D, .pass = Pass::JOIN, .join = JOIN_PAGES},
    {.hash = 0xDB48F972, .pass = Pass::JOIN, .join = JOIN_PAGES | JOIN_RAIN_CONSTANTS},
    {.hash = 0x7A90748A, .pass = Pass::JOIN, .join = JOIN_GLOBAL_BLEND | JOIN_RAIN_CONSTANTS},
    {.hash = 0xC4631712, .pass = Pass::JOIN, .join = JOIN_GLOBAL_MESH},
    {.hash = SEA_FLOOR[0], .pass = Pass::SEA},
    {.hash = SEA_FLOOR[1], .pass = Pass::SEA},
});

// What a hit's join reads of the game's, in the order of rt_terrain_join.hlsli's TERRAIN_CONSTANTS_* and TERRAIN_MAP_*; the maps' names
// without their first two letters (s_ or t_, from shader to shader).
constexpr auto JOIN_CONSTANTS = std::to_array<std::string_view>({
    "camera_VS_PS",
    "weather_shared",
    "vs_height_map_cb",
    "ps_height_map_cb",
    "ps_texture_array_cb",
    "ps_mapping_array",
    "ps_global_blend_mapping_array",
});
constexpr size_t JOIN_TEXTURE_ARRAY = 4;
static_assert(JOIN_CONSTANTS[JOIN_TEXTURE_ARRAY] == "ps_texture_array_cb");
constexpr auto JOIN_MAPS = std::to_array<std::string_view>({
    "far_diffuse_map",
    "far_normal_map",
    "infield_diffuse_map",
    "infield_normal_map",
    "mask_map",
    "mid_distance_detail_map_colour",
    "mid_distance_detail_map_normal",
    "near_distance_detail_map_colour",
    "snow_normals",
    "diffuse_array",
    "normal_array",
    "lf_normal_map",
    "global_blend",
});
// Null: the game's shaders of this frame do not bind it, and that form of the join does not read it.
struct JoinInputs {
  std::array<ComPtr<ID3D11Buffer>, JOIN_CONSTANTS.size()> constants;  // copies of the frame's contents
  std::array<ComPtr<ID3D11ShaderResourceView>, JOIN_MAPS.size()> maps;
};

// Where a shader binds what the bake replaces or reads, by the names in its resource definitions: the slots differ from
// shader to shader.
constexpr uint32_t NO_SLOT = UINT32_MAX;
struct Places {
  uint32_t camera = NO_SLOT;      // camera_VS_PS
  uint32_t height_map = NO_SLOT;  // vs_height_map_cb
  uint32_t shroud = NO_SLOT;      // shroud_PS
  uint32_t depth = NO_SLOT;       // the texture s_depth_map
  bool by_camera = false;         // it reads view_projection: a vertex shader that places its vertices on the screen
  std::array<uint32_t, JOIN_CONSTANTS.size()> join_constants = {};
  std::array<uint32_t, JOIN_MAPS.size()> join_maps = {};
};

inline std::optional<Places> ReadPlaces(std::span<const uint8_t> code) {
  const auto reflection = dxbc::ReadReflection(code);
  if (!reflection) return {};
  const auto slot = [&](std::string_view name, uint32_t kind) {
    const auto* binding = reflection->FindBinding(name, kind);
    return (binding != nullptr ? binding->slot : NO_SLOT);
  };
  Places places = {
      .camera = slot("camera_VS_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .height_map = slot("vs_height_map_cb", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .shroud = slot("shroud_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .depth = slot("s_depth_map", dxbc::Reflection::KIND_TEXTURE),
      .by_camera = std::ranges::any_of(reflection->variables, [](const dxbc::Reflection::Variable& variable) {
        return variable.used && variable.name == "view_projection";
      }),
  };
  std::ranges::transform(JOIN_CONSTANTS, places.join_constants.begin(),
                         [&](std::string_view name) { return slot(name, dxbc::Reflection::KIND_CONSTANT_BUFFER); });
  std::ranges::transform(JOIN_MAPS, places.join_maps.begin(), [&](std::string_view name) {
    const auto binding = std::ranges::find_if(reflection->bindings, [&](const auto& candidate) {
      const std::string_view bound = candidate.name;
      return candidate.kind == dxbc::Reflection::KIND_TEXTURE && bound.size() > 2 && bound.substr(2) == name;
    });
    return (binding != reflection->bindings.end() ? binding->slot : NO_SLOT);
  });
  return places;
}

// Whether the bake draws a DEPTH or LAYER shader's draw again. A vertex shader without the camera writes a map of the game's
// (17EF129B the far maps, E37E887B the pages), which the join reads by itself; one without the height map in the depth
// pass is the rocks' (E03E161C), which bring their own targets to a hit.
constexpr bool IsBaked(Pass pass, const Places& vertex) {
  return vertex.camera != NO_SLOT && vertex.by_camera && (pass == Pass::LAYER || vertex.height_map != NO_SLOT);
}

// A level's square on the ground, as rt_terrain_join.hlsli's TerrainLevel reads it: u = 0.5 + 0.5 (x - centre_x) / half_width,
// v = 0.5 - 0.5 sign (z - centre_z) / half_width. The levels a frame draws with go to its hits with the sums.
struct Level {
  float centre_x = 0.f;
  float centre_z = 0.f;
  float half_width = 0.f;
  float sign = 1.f;  // -1: north down, where the game's own view is mirrored that way (the tiles and boxes cull one side)
};

struct Rock {
  RockKey key;
  uint32_t blend = 0;
};

// How a target's colour or alpha joins the sums, 3 bits each: target 0's colour, its alpha, target 1's colour, ... As
// rt_terrain_join.hlsli's TERRAIN_BLEND_*.
constexpr uint32_t BLEND_NONE = 0;
constexpr uint32_t BLEND_ADD = 1;
constexpr uint32_t BLEND_ALPHA_ADD = 2;
constexpr uint32_t BLEND_ALPHA = 3;
constexpr uint32_t BLEND_UNKNOWN = 4;
constexpr uint32_t BLEND_BITS = 3;
constexpr uint32_t BLENDS_UNKNOWN = 0b100100100100100100;
constexpr uint32_t NO_LAYER = UINT32_MAX;  // the whole-map layer was not drawn

// What a level's depth means: depth 0 at `top`, 1 at `height` metres below it.
struct DepthRange {
  float top = 0.f;
  float height = 0.f;
};

struct Heights {
  float low = 0.f;
  float high = 0.f;
};

struct Bake {
  uint32_t size = 0;
  bool shared = false;       // the sums, with another device
  uint32_t slices = 0;       // the levels that the textures have room for
  bool whole_depth = false;  // 32 bits, not 16
  std::array<ComPtr<ID3D11Texture2D>, SUMS> sums;
  std::array<ComPtr<ID3D11ShaderResourceView>, SUMS> sum_views;
  std::array<std::array<ComPtr<ID3D11RenderTargetView>, SUMS>, LEVELS> targets;
  std::array<ComPtr<ID3D11DepthStencilView>, LEVELS> depth_targets;
  std::array<ComPtr<ID3D11ShaderResourceView>, LEVELS> depth_views;

  uint32_t level_count = 0;          // the last begun frame's
  std::array<Level, LEVELS> levels;  // half width 0: this frame has none
  std::array<DepthRange, LEVELS> ranges;
  bool cleared = false;  // this frame's (at BeginFrame: the last one's): its first draw came

  // The game's camera constants with each level's view, made from `camera`'s contents.
  std::array<ComPtr<ID3D11Buffer>, LEVELS> cameras;
  ComPtr<ID3D11Buffer> camera_runs;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> shroud_off;
  // The game's rasterizer states (none bound: null) and their twins without the depth clip.
  std::vector<std::pair<ComPtr<ID3D11RasterizerState>, ComPtr<ID3D11RasterizerState>>> unclipped;

  // The map's whole width, read back once.
  ComPtr<ID3D11Buffer> map_read;
  std::optional<std::array<std::array<float, 2>, 2>> map;  // x's and z's ends

  // The lowest and highest ground drawn so far, from the last level's depth (rt_terrain_heights.cs_5_0.hlsl), read back frames later.
  ComPtr<ID3D11ComputeShader> heights_shader;  // none: never known
  ComPtr<ID3D11Buffer> heights_found;
  ComPtr<ID3D11UnorderedAccessView> heights_target;
  ComPtr<ID3D11Buffer> heights_read;
  std::optional<DepthRange> heights_asked;  // the range of the depth that is being read
  std::optional<Heights> heights;

  uint32_t draws = 0;  // this frame's, the levels' together
};

// The levels' depths, 32 bits or 16 (the game's own is 24). Textures of their own: the game's shaders read a depth as a Texture2D, never as an array's slice.
inline bool CreateDepths(ID3D11Device* device, bool whole, Bake* bake) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = bake->size,
      .Height = bake->size,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = (whole ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_R16_TYPELESS),
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL,
  };
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {
      .Format = (whole ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_D16_UNORM),
      .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
  };
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
      .Format = (whole ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R16_UNORM),
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  for (uint32_t level = 0; level < bake->slices; ++level) {
    ComPtr<ID3D11Texture2D> depth;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, depth.GetAddressOf()))
        || FAILED(device->CreateDepthStencilView(depth.Get(), &target_desc, bake->depth_targets[level].ReleaseAndGetAddressOf()))
        || FAILED(device->CreateShaderResourceView(depth.Get(), &view_desc, bake->depth_views[level].ReleaseAndGetAddressOf()))) {
      return false;
    }
  }
  bake->whole_depth = whole;
  return true;
}

// The sums' textures and their views, for a `bake` that holds none.
//
// [OURS] The sums are the game's own, before its join, as 16-bit floats in an array's slices; Remix keeps the finished material in 8 bits
// a channel in one atlas. Rocks weigh 10 in them and normals have a sign, and the join needs the hit's own distance and rocks. The
// normal's fourth channel is read by no join; there is no signed target of three.
inline bool CreateSums(ID3D11Device* device, Bake* bake) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = bake->size,
      .Height = bake->size,
      .MipLevels = 1,
      .ArraySize = bake->slices,
      .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
      .MiscFlags = (bake->shared ? static_cast<UINT>(D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED) : 0u),
  };
  for (uint32_t sum = 0; sum < SUMS; ++sum) {
    if (FAILED(device->CreateTexture2D(&desc, nullptr, bake->sums[sum].GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(bake->sums[sum].Get(), nullptr, bake->sum_views[sum].GetAddressOf()))) {
      return false;
    }
    for (uint32_t level = 0; level < bake->slices; ++level) {
      const D3D11_RENDER_TARGET_VIEW_DESC slice = {
          .Format = desc.Format,
          .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
          .Texture2DArray = {.FirstArraySlice = level, .ArraySize = 1},
      };
      if (FAILED(device->CreateRenderTargetView(bake->sums[sum].Get(), &slice, bake->targets[level][sum].GetAddressOf()))) return false;
    }
  }
  return true;
}

// The sums and depths at `size` for a `bake` that holds none; `shared`: the sums for another device (NT handles); `heights_code`:
// rt_terrain_heights.cs_5_0.hlsl's (none, or one that can not be made: 32-bit depths). False: out of memory, nothing kept.
//
// Each level keeps a depth of its own: the layers and custom tiles come one at a time after all depth draws and each goes into
// every level, so the depths of all levels live at once. One depth for all would hold every draw back to the join, with copies of the
// constants and instances the game overwrites between them. Remix has no depth at all; here 60A41D54 takes its height from the depth
// buffer and the custom tiles test against it.
inline bool CreateTargets(ID3D11Device* device, uint32_t size, bool shared, std::span<const uint8_t> heights_code, Bake* bake) {
  Bake made = {.size = size, .shared = shared, .slices = LEVELS};
  if (!CreateSums(device, &made)) return false;
  constexpr UINT FOUND_BYTES = 8;
  const D3D11_BUFFER_DESC found_desc = {
      .ByteWidth = FOUND_BYTES,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
  };
  const D3D11_UNORDERED_ACCESS_VIEW_DESC found_view = {
      .Format = DXGI_FORMAT_R32_TYPELESS,
      .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
      .Buffer = {.NumElements = FOUND_BYTES / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
  };
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = FOUND_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  if (FAILED(device->CreateBuffer(&found_desc, nullptr, made.heights_found.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(made.heights_found.Get(), &found_view, made.heights_target.GetAddressOf()))
      || FAILED(device->CreateBuffer(&read_desc, nullptr, made.heights_read.GetAddressOf()))
      || heights_code.empty()
      || FAILED(device->CreateComputeShader(heights_code.data(), heights_code.size(), nullptr, made.heights_shader.GetAddressOf()))) {
    made.heights_shader.Reset();
  }
  if (!CreateDepths(device, !made.heights_shader, &made)) return false;
  *bake = std::move(made);
  return true;
}

// Before a frame's first draw: the levels round the main camera at `eye`. `view_projection`: its rows, as camera_VS_PS holds them.
// False: no memory for the textures that the map's ends or the ground's heights ask for. New sums have another number of `slices`.
[[nodiscard]] inline bool BeginFrame(ID3D11DeviceContext* context, std::span<const float, 3> eye, std::span<const float, 16> view_projection, Bake* bake) {
  const PredicateOff copies_always(context);
  if (bake->map_read && !bake->map) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(bake->map_read.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
      // vs_height_map_cb: the map's width and length at byte 48, the share of it that lies below zero at byte 64.
      std::array<float, 17> constants;
      std::memcpy(constants.data(), mapped.pData, sizeof(constants));
      context->Unmap(bake->map_read.Get(), 0);
      const float offset = constants[16];
      bake->map = {{{-offset * constants[12], (1.f - offset) * constants[12]}, {-offset * constants[13], (1.f - offset) * constants[13]}}};
    }
  }
  if (bake->heights_asked) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(bake->heights_read.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
      std::array<uint32_t, 2> found;
      std::memcpy(found.data(), mapped.pData, sizeof(found));
      context->Unmap(bake->heights_read.Get(), 0);
      const auto [top, height] = *bake->heights_asked;
      bake->heights_asked.reset();
      // Else the start values: no ground in that frame.
      if (const auto [nearest, farthest] = found; farthest != 0) {
        Heights heights = {.low = top - (std::bit_cast<float>(farthest) * height), .high = top - (std::bit_cast<float>(nearest) * height)};
        // The ground drawn so far, not Remix's last frame's box alone: the range, and with it the depths' bits, must not follow each turn.
        if (bake->heights) {
          heights.low = std::min(heights.low, bake->heights->low);
          heights.high = std::max(heights.high, bake->heights->high);
        }
        bake->heights = heights;
      }
    }
  }
  if (!bake->heights_asked && bake->heights_shader && bake->cleared) {
    // The last frame's last level, still whole. The compute stage goes back as it was.
    ComPtr<ID3D11ComputeShader> game_shader;
    ComPtr<ID3D11ShaderResourceView> game_view;
    ComPtr<ID3D11UnorderedAccessView> game_target;
    context->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    context->CSGetShaderResources(0, 1, game_view.GetAddressOf());
    context->CSGetUnorderedAccessViews(0, 1, game_target.GetAddressOf());
    constexpr std::array<uint32_t, 2> START = {UINT32_MAX, 0};
    context->UpdateSubresource(bake->heights_found.Get(), 0, nullptr, START.data(), 0, 0);
    constexpr UINT KEEP_COUNT = UINT_MAX;
    context->CSSetShader(bake->heights_shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, bake->depth_views[bake->level_count - 1].GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, bake->heights_target.GetAddressOf(), &KEEP_COUNT);
    // The shader's groups of 32 x 32 threads, each thread 4 texels from the next.
    const UINT groups = (bake->size + 127) / 128;
    context->Dispatch(groups, groups, 1);
    context->CSSetUnorderedAccessViews(0, 1, game_target.GetAddressOf(), &KEEP_COUNT);
    context->CSSetShaderResources(0, 1, game_view.GetAddressOf());
    context->CSSetShader(game_shader.Get(), nullptr, 0);
    context->CopyResource(bake->heights_read.Get(), bake->heights_found.Get());
    bake->heights_asked = bake->ranges[bake->level_count - 1];
  }
  // [REF: rtx_terrain_baker.cpp:1078-1096, :1128-1132] As many levels as cover the terrain round the camera.
  float half_width = DEFAULT_HALF_WIDTH;
  if (bake->map) {
    const auto& [ends_x, ends_z] = *bake->map;
    half_width = MAP_MARGIN
                 + std::max({std::abs(ends_x[0] - eye[0]), std::abs(ends_x[1] - eye[0]), std::abs(ends_z[0] - eye[2]), std::abs(ends_z[1] - eye[2])});
  }
  bake->level_count = std::min(LEVELS, 1 + static_cast<uint32_t>(std::ceil(std::log2(std::max(1.f, half_width / FIRST_HALF_WIDTH)))));
  // [REF: rtx_terrain_baker.cpp:1138-1139, :716-718] The textures are made anew where Remix's are: its atlas has room for a square of levels,
  // or for one row less.
  const auto columns = static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<float>(bake->level_count))));
  const uint32_t slices = std::min(LEVELS, columns * ((bake->level_count + columns - 1) / columns));
  bake->ranges.fill({.top = eye[1] + SEARCH_HEIGHT, .height = 2.f * SEARCH_HEIGHT});
  bool whole_depth = !bake->heights_shader;
  if (bake->heights) {
    const auto [low, high] = *bake->heights;
    const float margin = HEIGHT_MARGIN + (HEIGHT_MARGIN_SHARE * (high - low));
    const DepthRange range = {.top = high + margin, .height = high - low + (2.f * margin)};
    std::ranges::fill(std::span(bake->ranges).first(bake->level_count - 1), range);
    whole_depth = range.height > HALF_DEPTH_HEIGHT;
  }
  bake->levels = {};
  if (const bool has_new_sums = slices != bake->slices; has_new_sums || whole_depth != bake->whole_depth) {
    ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    // D3D11 gives freed memory back at a flush: the old textures go before the new ones come.
    bake->depth_targets = {};
    bake->depth_views = {};
    if (has_new_sums) {
      bake->targets = {};
      bake->sum_views = {};
      bake->sums = {};
      bake->slices = slices;
    }
    context->Flush();
    if (has_new_sums && !CreateSums(device.Get(), bake)) return false;
    if (!CreateDepths(device.Get(), whole_depth, bake)) return false;
  }
  // The sides that the draws cull must stay the game's: the same handedness as its own view, by the determinant of its
  // rows for x, y and the distance.
  const auto row = [&](size_t index) { return view_projection.subspan(index * 4, 3); };
  const auto x = row(0);
  const auto y = row(1);
  const auto distance = row(3);
  const float determinant = (x[0] * ((y[1] * distance[2]) - (y[2] * distance[1]))) - (x[1] * ((y[0] * distance[2]) - (y[2] * distance[0])))
                            + (x[2] * ((y[0] * distance[1]) - (y[1] * distance[0])));
  for (uint32_t level = 0; level < bake->level_count; ++level) {
    bake->levels[level] = {
        .centre_x = eye[0],
        .centre_z = eye[2],
        .half_width = std::ldexp(FIRST_HALF_WIDTH, static_cast<int>(level)),
        .sign = (determinant < 0.f ? -1.f : 1.f),
    };
  }
  // [REF: rtx_terrain_baker.cpp:1135-1137, :1171-1180] The last one over the whole terrain, where eight are too few.
  float& last_half_width = bake->levels[bake->level_count - 1].half_width;
  last_half_width = std::max(last_half_width, half_width);
  bake->cleared = false;
  bake->camera.Reset();
  bake->draws = 0;
  return true;
}

// The game wrote into its camera constants: the copies made from them are old.
inline void OnConstantsWritten(const ID3D11Buffer* camera, Bake* bake) {
  if (bake->camera.Get() == camera) {
    bake->camera.Reset();
  }
}

// Right behind a DEPTH or LAYER draw of the game's (IsBaked), with its state still bound: the same draw into every level.
// `draw_again` issues it. What it changes is put back. False: a copy of the game's constants could not be made, and the frame has no
// levels any more (part of the ground would be missing in them).
template <typename DrawAgain>
[[nodiscard]] bool DrawIntoLevels(ID3D11Device* device, ID3D11DeviceContext* context, Pass pass, const Places& vertex, const Places& pixel, Bake* bake,
                                  DrawAgain&& draw_again) {
  // camera_VS_PS's bytes that a level replaces. Its camera_position (byte 0) stays: the shaders fade by the distance to it.
  // So does the texel offset (byte 448), which the design replaces too: nothing where the game's is 0, not looked up in a game frame.
  struct Run {
    UINT offset = 0;
    UINT bytes = 0;
  };
  static constexpr std::array<Run, 4> RUNS = {{{.offset = 144, .bytes = 64},    // view_projection
                                               {.offset = 336, .bytes = 64},    // inv_view_projection
                                               {.offset = 432, .bytes = 16},    // g_screen_size
                                               {.offset = 464, .bytes = 16}}};  // g_viewport_dimensions
  constexpr UINT CAMERA_BYTES = 480;
  constexpr UINT RUN_BYTES = 160;

  // A draw before this one failed.
  if (bake->levels.front().half_width == 0.f) return true;
  // The game's own draw may hang on a predicate, which would skip the copies, clears and redraws too.
  const PredicateOff draws_always(context);
  const auto fail = [&]() {
    bake->levels = {};
    return false;
  };
  ComPtr<ID3D11Buffer> game_vertex_camera;
  context->VSGetConstantBuffers(vertex.camera, 1, game_vertex_camera.GetAddressOf());
  if (!game_vertex_camera) return fail();
  D3D11_BUFFER_DESC camera_desc = {};
  game_vertex_camera->GetDesc(&camera_desc);
  if (camera_desc.ByteWidth < CAMERA_BYTES) return fail();
  if (game_vertex_camera != bake->camera) {
    if (!bake->camera_runs) {
      const D3D11_BUFFER_DESC runs_desc = {.ByteWidth = RUN_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&runs_desc, nullptr, bake->camera_runs.GetAddressOf()))) return fail();
    }
    const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = camera_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const auto size = static_cast<float>(bake->size);
    for (uint32_t index = 0; index < bake->level_count; ++index) {
      const Level& level = bake->levels[index];
      const auto [top, height] = bake->ranges[index];
      const float half = level.half_width;
      const float side = level.sign;
      const std::array<float, RUN_BYTES / 4> runs = {
          // clang-format off
          1.f / half, 0.f, 0.f, -level.centre_x / half,
          0.f, 0.f, side / half, -side * level.centre_z / half,
          0.f, -1.f / height, 0.f, top / height,
          0.f, 0.f, 0.f, 1.f,
          half, 0.f, 0.f, level.centre_x,
          0.f, 0.f, -height, top,
          0.f, side * half, 0.f, level.centre_z,
          0.f, 0.f, 0.f, 1.f,
          size, size, 1.f / size, 1.f / size,
          size, size, 1.f / size, 1.f / size,
          // clang-format on
      };
      auto& camera = bake->cameras[index];
      D3D11_BUFFER_DESC kept_desc = {};
      if (camera) camera->GetDesc(&kept_desc);
      if (kept_desc.ByteWidth != copy_desc.ByteWidth && FAILED(device->CreateBuffer(&copy_desc, nullptr, camera.ReleaseAndGetAddressOf()))) return fail();
      context->UpdateSubresource(bake->camera_runs.Get(), 0, nullptr, runs.data(), 0, 0);
      context->CopyResource(camera.Get(), game_vertex_camera.Get());
      UINT source = 0;
      for (const auto& [offset, bytes] : RUNS) {
        const D3D11_BOX box = {.left = source, .top = 0, .front = 0, .right = source + bytes, .bottom = 1, .back = 1};
        context->CopySubresourceRegion(camera.Get(), 0, offset, 0, 0, bake->camera_runs.Get(), 0, &box);
        source += bytes;
      }
    }
    bake->camera = game_vertex_camera;
  }

  ComPtr<ID3D11Buffer> game_shroud;
  if (pixel.shroud != NO_SLOT) context->PSGetConstantBuffers(pixel.shroud, 1, game_shroud.GetAddressOf());
  if (game_shroud) {
    // The shroud is the player's sight, not the ground's colour: off for a hit (g_shroud_enabled, byte 0, alone in its register).
    D3D11_BUFFER_DESC shroud_desc = {};
    game_shroud->GetDesc(&shroud_desc);
    D3D11_BUFFER_DESC kept_desc = {};
    if (bake->shroud_off) bake->shroud_off->GetDesc(&kept_desc);
    if (kept_desc.ByteWidth != shroud_desc.ByteWidth) {
      const std::vector<uint8_t> zeros(shroud_desc.ByteWidth);
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = zeros.data()};
      const D3D11_BUFFER_DESC off_desc = {.ByteWidth = shroud_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&off_desc, &initial, bake->shroud_off.ReleaseAndGetAddressOf()))) return fail();
    }
  }

  // [OURS] Nothing is cut off at the depth range's ends, which are the ground's: a layer's box reaches over it and shows its top only, and
  // new ground outside the heights known so far stays whole for the frames until they are read. Remix's range has no such ends near.
  ComPtr<ID3D11RasterizerState> game_rasterizer;
  context->RSGetState(game_rasterizer.GetAddressOf());
  auto unclipped = std::ranges::find(bake->unclipped, game_rasterizer, [](const auto& states) { return states.first; });
  if (unclipped == bake->unclipped.end()) {
    // D3D11's state where none is bound.
    D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK};
    if (game_rasterizer) game_rasterizer->GetDesc(&rasterizer_desc);
    rasterizer_desc.DepthClipEnable = FALSE;
    ComPtr<ID3D11RasterizerState> made;
    if (FAILED(device->CreateRasterizerState(&rasterizer_desc, made.GetAddressOf()))) return fail();
    unclipped = bake->unclipped.insert(bake->unclipped.end(), {game_rasterizer, made});
  }

  if (pass == Pass::DEPTH && !bake->map_read) {
    ComPtr<ID3D11Buffer> height_map;
    context->VSGetConstantBuffers(vertex.height_map, 1, height_map.GetAddressOf());
    if (height_map) {
      D3D11_BUFFER_DESC read_desc = {};
      height_map->GetDesc(&read_desc);
      read_desc = {.ByteWidth = read_desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      // At least up to g_lf_uv_offset (byte 64).
      if (read_desc.ByteWidth >= 80 && SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, bake->map_read.GetAddressOf()))) {
        context->CopyResource(bake->map_read.Get(), height_map.Get());
      }
    }
  }

  if (!bake->cleared) {
    // Every frame: the layers add up [Remix leaves this off, rtx_terrain_baker.h:72: its draws replace what is there].
    constexpr std::array<float, 4> ZERO = {};
    for (uint32_t level = 0; level < bake->level_count; ++level) {
      for (const auto& target : bake->targets[level]) context->ClearRenderTargetView(target.Get(), ZERO.data());
      context->ClearDepthStencilView(bake->depth_targets[level].Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    }
    bake->cleared = true;
  }

  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
  auto viewport_count = static_cast<UINT>(game_viewports.size());
  context->RSGetViewports(&viewport_count, game_viewports.data());
  std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_scissors = {};
  auto scissor_count = static_cast<UINT>(game_scissors.size());
  context->RSGetScissorRects(&scissor_count, game_scissors.data());
  ComPtr<ID3D11Buffer> game_pixel_camera;
  if (pixel.camera != NO_SLOT) context->PSGetConstantBuffers(pixel.camera, 1, game_pixel_camera.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> game_depth_view;
  if (pixel.depth != NO_SLOT) context->PSGetShaderResources(pixel.depth, 1, game_depth_view.GetAddressOf());

  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(bake->size), .Height = static_cast<float>(bake->size), .MaxDepth = 1.f};
  const D3D11_RECT scissor = {.right = static_cast<LONG>(bake->size), .bottom = static_cast<LONG>(bake->size)};
  // Unbound first: a level's depth is a target of the draw before and a texture of this one, or the other way round.
  const OutputsOff game_outputs(context);
  context->RSSetViewports(1, &viewport);
  context->RSSetScissorRects(1, &scissor);
  context->RSSetState(unclipped->second.Get());
  if (game_shroud) context->PSSetConstantBuffers(pixel.shroud, 1, bake->shroud_off.GetAddressOf());
  for (uint32_t level = 0; level < bake->level_count; ++level) {
    context->VSSetConstantBuffers(vertex.camera, 1, bake->cameras[level].GetAddressOf());
    if (pixel.camera != NO_SLOT) context->PSSetConstantBuffers(pixel.camera, 1, bake->cameras[level].GetAddressOf());
    if (pass == Pass::DEPTH) {
      context->OMSetRenderTargets(0, nullptr, bake->depth_targets[level].Get());
    } else {
      std::array<ID3D11RenderTargetView*, SUMS> targets;
      std::ranges::transform(bake->targets[level], targets.begin(), [](const auto& target) { return target.Get(); });
      ID3D11DepthStencilView* depth = (pixel.depth == NO_SLOT ? bake->depth_targets[level].Get() : nullptr);
      context->OMSetRenderTargets(SUMS, targets.data(), depth);
      if (pixel.depth != NO_SLOT) context->PSSetShaderResources(pixel.depth, 1, bake->depth_views[level].GetAddressOf());
    }
    draw_again();
    ++bake->draws;
  }

  context->OMSetRenderTargets(0, nullptr, nullptr);
  if (pixel.depth != NO_SLOT) context->PSSetShaderResources(pixel.depth, 1, game_depth_view.GetAddressOf());
  context->RSSetViewports(viewport_count, game_viewports.data());
  context->RSSetScissorRects(scissor_count, game_scissors.data());
  context->RSSetState(game_rasterizer.Get());
  context->VSSetConstantBuffers(vertex.camera, 1, game_vertex_camera.GetAddressOf());
  if (pixel.camera != NO_SLOT) context->PSSetConstantBuffers(pixel.camera, 1, game_pixel_camera.GetAddressOf());
  if (game_shroud) context->PSSetConstantBuffers(pixel.shroud, 1, game_shroud.GetAddressOf());
  return true;
}

// How the bound blend state adds a draw's targets to the sums. At a rock's MATERIAL draw: its depth draw's state says nothing.
inline uint32_t ReadBlends(ID3D11DeviceContext* context) {
  ComPtr<ID3D11BlendState> state;
  std::array<float, 4> factor = {};
  UINT sample_mask = 0;
  context->OMGetBlendState(state.GetAddressOf(), factor.data(), &sample_mask);
  // None bound: D3D11's default, which replaces (every target's code 0).
  if (!state) return 0;
  D3D11_BLEND_DESC desc = {};
  state->GetDesc(&desc);
  const auto code = [](D3D11_BLEND source, D3D11_BLEND destination, D3D11_BLEND_OP operation) {
    if (operation != D3D11_BLEND_OP_ADD) return BLEND_UNKNOWN;
    if (source == D3D11_BLEND_ONE && destination == D3D11_BLEND_ZERO) return BLEND_NONE;
    if (source == D3D11_BLEND_ONE && destination == D3D11_BLEND_ONE) return BLEND_ADD;
    if (source == D3D11_BLEND_SRC_ALPHA && destination == D3D11_BLEND_ONE) return BLEND_ALPHA_ADD;
    if (source == D3D11_BLEND_SRC_ALPHA && destination == D3D11_BLEND_INV_SRC_ALPHA) return BLEND_ALPHA;
    return BLEND_UNKNOWN;
  };
  uint32_t blends = 0;
  for (uint32_t index = 0; index < SUMS; ++index) {
    const auto& target = desc.RenderTarget[desc.IndependentBlendEnable != FALSE ? index : 0];
    uint32_t colour = BLEND_NONE;
    uint32_t alpha = BLEND_NONE;
    if (target.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL) {
      colour = BLEND_UNKNOWN;
      alpha = BLEND_UNKNOWN;
    } else if (target.BlendEnable != FALSE) {
      colour = code(target.SrcBlend, target.DestBlend, target.BlendOp);
      alpha = code(target.SrcBlendAlpha, target.DestBlendAlpha, target.BlendOpAlpha);
    }
    blends |= (colour | (alpha << BLEND_BITS)) << (2 * BLEND_BITS * index);
  }
  return blends;
}

// A captured rock's blending among the frame's material draws. The game fills the instances of its depth and its material pass on their
// own, so the two draws may lie at other places of their buffers: then the same mesh's, which has the same material and state
// (`by_mesh`). BLENDS_UNKNOWN: no material draw of it.
inline uint32_t FindRockBlends(std::span<const Rock> rocks, const RockKey& key, bool* by_mesh) {
  *by_mesh = false;
  if (const auto rock = std::ranges::find(rocks, key, &Rock::key); rock != rocks.end()) return rock->blend;
  const auto rock = std::ranges::find_if(rocks, [&](const Rock& other) { return other.key.SameMesh(key); });
  if (rock == rocks.end()) return BLENDS_UNKNOWN;
  *by_mesh = true;
  return rock->blend;
}

// At a draw of the whole-map layer or the join: what its pixel shader binds of JoinInputs. `copies`: the constants' own buffers, kept from
// frame to frame. False: no memory for one.
[[nodiscard]] inline bool ReadJoinInputs(ID3D11Device* device, ID3D11DeviceContext* context, const Places& pixel,
                                         std::array<ComPtr<ID3D11Buffer>, JOIN_CONSTANTS.size()>* copies, JoinInputs* inputs) {
  const PredicateOff copies_always(context);
  for (size_t index = 0; index < JOIN_CONSTANTS.size(); ++index) {
    if (pixel.join_constants[index] == NO_SLOT) continue;
    ComPtr<ID3D11Buffer> game;
    context->PSGetConstantBuffers(pixel.join_constants[index], 1, game.GetAddressOf());
    if (!game) continue;
    auto& copy = (*copies)[index];
    D3D11_BUFFER_DESC desc = {};
    game->GetDesc(&desc);
    D3D11_BUFFER_DESC kept_desc = {};
    if (copy) copy->GetDesc(&kept_desc);
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (kept_desc.ByteWidth != desc.ByteWidth && FAILED(device->CreateBuffer(&desc, nullptr, copy.ReleaseAndGetAddressOf()))) return false;
    context->CopyResource(copy.Get(), game.Get());
    inputs->constants[index] = copy;
  }
  for (size_t index = 0; index < JOIN_MAPS.size(); ++index) {
    if (pixel.join_maps[index] == NO_SLOT) continue;
    context->PSGetShaderResources(pixel.join_maps[index], 1, inputs->maps[index].ReleaseAndGetAddressOf());
  }
  return true;
}

#ifdef TWATTILA_HIT_MATERIALS

namespace internal {

// What can go wrong or is not known: counted, and written to the log the first time (NoteFault).
enum class Fault : uint8_t {
  MEMORY,
  CONSTANTS,
  SHADER,
  BLEND,
  ROCK_BY_MESH,
  ROCK_ALONE,
  COUNT,
};

// [REF: rtx_terrain_baker.h:247-265, .cpp:866-945] The levels go at the end of the second frame that bakes nothing, the baked one counted.
constexpr uint64_t RETAIN_FRAMES = 2;

// The listed shaders' places by the game's hash. Their own lock, never held across a D3D11 call or one into utils::pipeline:
// OnInitPipeline takes it inside utils::pipeline's map lock (as object_motion.hpp's PixelShaders).
struct ShaderPlaces {
  std::shared_mutex mutex;
  std::unordered_map<uint32_t, Places> vertex;
  std::unordered_map<uint32_t, Places> pixel;
};
static ShaderPlaces shader_places;

struct Runtime {
  std::shared_mutex mutex;
  std::span<const uint8_t> heights_code;  // Install's, kept by the add-on
  uint32_t size = 0;                      // Use's; 0: off
  bool shared = false;
  bool refused = false;                   // no memory: not asked for again before the next Use

  Bake bake;
  ID3D11Device* device = nullptr;  // the bake's; compared only
  uint32_t generation = 0;         // of the bake's textures

  // Frames by the presents, as Remix's by its frame number (rtx_terrain_baker.cpp:1007-1011): one that is never handed over ends too.
  uint64_t frame = 1;
  uint64_t begun_frame = 0;        // that the levels were set in last
  uint64_t handed_over_frame = 0;
  uint32_t held_generation = 0;    // of the textures the last hand-over left the helper with; 0: none
  uint64_t freed_frame = 0;
  std::array<float, 16> view_projection = {};  // the camera that the levels' constants were copied from
  uint32_t join = NO_JOIN;                     // the last join drawn, and its frame
  uint64_t join_frame = 0;
  JoinInputs join_inputs;             // this frame's
  uint32_t global_blends = NO_LAYER;  // this frame's whole-map layer
  std::vector<Rock> rocks;            // this frame's

  std::array<ComPtr<ID3D11Buffer>, JOIN_CONSTANTS.size()> join_copies;  // the constants of `join_inputs`
  // JOIN_TEXTURE_ARRAY's constants as the last draw of the sea's bed had them: kept while the ground is drawn, the bed may be out of the picture.
  ComPtr<ID3D11Buffer> sea;
  uint64_t sea_frame = 0;
  std::array<ComPtr<ID3D11Buffer>, JOIN_CONSTANTS.size()> sea_copies;
  ID3D11Device* join_device = nullptr;  // the copies'; compared only

  std::array<uint32_t, static_cast<size_t>(Fault::COUNT)> faults = {};
};
static Runtime runtime;
// Use's size is not 0, for OnDraw: without a callback behind it the game's draw is neither held back nor looked at.
static std::atomic<bool> is_on = false;

// runtime.mutex held, as in FreeBake.
inline void NoteFault(Fault fault, const std::string& what) {
  if (++runtime.faults[static_cast<size_t>(fault)] == 1) {
    renodx::utils::log::w("[Total War] Terrain at ray hits: ", what);
  }
}

// The levels' memory, and what was read of the map: the next bake may be another map's.
inline void FreeBake() {
  runtime.bake = {};
  runtime.device = nullptr;
  runtime.freed_frame = runtime.frame;
  if (std::ranges::any_of(runtime.faults, [](uint32_t count) { return count > 1; })) {
    const auto& [memory, constants, shader, blend, by_mesh, alone] = runtime.faults;
    renodx::utils::log::w(std::format("[Total War] Terrain at ray hits, until the levels went: {} x no memory, {} x no constants, {} draws of unknown shaders, "
                                      "{} unknown blend states, {} rocks paired by their mesh, {} without a material draw.",
                                      memory, constants, shader, blend, by_mesh, alone));
  }
  runtime.faults = {};
}

// What was taken of the game's join, runtime.mutex held.
inline void FreeJoin() {
  runtime.join_inputs = {};
  runtime.join_copies = {};
  runtime.sea.Reset();
  runtime.sea_copies = {};
  runtime.join_device = nullptr;
}

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects) {
  if (info->device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& details : info->shader_details) {
    if (details.subobject_index >= subobject_count) continue;
    const bool is_vertex = details.stage == reshade::api::pipeline_stage::vertex_shader;
    const bool is_listed = details.stage == reshade::api::pipeline_stage::pixel_shader
                           && std::ranges::find(SHADERS, details.shader_hash, &Shader::hash) != SHADERS.end();
    if (!is_vertex && !is_listed) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[details.subobject_index].data);
    const auto places = ReadPlaces({static_cast<const uint8_t*>(desc->code), desc->code_size});
    if (!places) continue;
    const std::unique_lock lock(shader_places.mutex);
    (is_vertex ? shader_places.vertex : shader_places.pixel).insert_or_assign(details.shader_hash, *places);
  }
}

// The frame's end.
inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  if (queue->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(runtime.mutex);
  ++runtime.frame;
  runtime.rocks.clear();
  runtime.global_blends = NO_LAYER;
  runtime.join_inputs = {};  // the game's textures are its own again
  if (runtime.frame >= runtime.join_frame + RETAIN_FRAMES) {
    runtime.sea.Reset();  // no ground in the last frame: the next may be another map's
  }
  if (runtime.bake.size != 0 && runtime.frame >= runtime.begun_frame + RETAIN_FRAMES) {
    FreeBake();
  }
}

// The device is going away: the levels on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(runtime.mutex);
  if (runtime.device == native) {
    FreeBake();
  }
  if (runtime.join_device == native) {
    FreeJoin();
  }
  // Another device may have the memory.
  runtime.refused = false;
}

}  // namespace internal

// After each of SHADERS' draws, with the game's state bound.
template <typename Context>
void AfterDraw(Context& command, const void*) {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    auto* context = frame_trace::internal::NativeContext(command.cmd_list);
    if (context == nullptr || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
    // Before any lock of ours: the first ask after a bind waits for utils::pipeline's map, and a shader being made holds that map
    // while it waits for ours.
    const auto hash_of = [&](reshade::api::pipeline_stage stage) {
      return renodx::utils::state::GetCurrentShaderHash(command.cmd_list, stage, &command.bound_state_cache);
    };
    const uint32_t pixel_hash = hash_of(reshade::api::pipeline_stage::pixel_shader);
    const uint32_t vertex_hash = hash_of(reshade::api::pipeline_stage::vertex_shader);
    const auto game_pixel_shader =
        renodx::utils::state::GetBoundShaderPipeline(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
    const auto shader = std::ranges::find(SHADERS, pixel_hash, &Shader::hash);
    if (shader == SHADERS.end()) return;
    std::optional<Places> vertex;
    std::optional<Places> pixel;
    {
      const auto& places = internal::shader_places;
      const std::shared_lock lock(internal::shader_places.mutex);
      if (const auto found = places.vertex.find(vertex_hash); found != places.vertex.end()) vertex = found->second;
      if (const auto found = places.pixel.find(pixel_hash); found != places.pixel.end()) pixel = found->second;
    }
    // The main view's draws only: a water reflection's or a shadow's camera draws other tiles.
    ComPtr<ID3D11Buffer> camera;
    anti_aliasing::internal::Camera main_camera;
    if (vertex && vertex->camera != NO_SLOT) {
      context->VSGetConstantBuffers(vertex->camera, 1, camera.GetAddressOf());
      if (!camera || !anti_aliasing::MainCamera(camera.Get(), &main_camera)) return;
    }
    // The game's own samplers for a layer drawn again, where the upscaler's texture LOD bias has clones bound: Remix bakes with the
    // game's own too. That bias is for a jittered picture that an upscaler adds up [NV: DLSS Programming Guide 310.9.16 3.5]; a level
    // is neither.
    using texture_lod_bias::internal::SLOTS;
    std::array<ComPtr<ID3D11SamplerState>, SLOTS> game_samplers;
    bool is_biased = false;
    if (shader->pass == Pass::LAYER) {
      std::shared_ptr<texture_lod_bias::internal::Slots> held;
      auto* slots = texture_lod_bias::internal::ImmediateSlots(command.cmd_list, &held);
      if (slots != nullptr && slots->biased.load(std::memory_order_relaxed)) {
        const std::shared_lock lock(slots->mutex);
        is_biased = slots->tracking;
        game_samplers = slots->game;
      }
    }
    ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());

    using internal::Fault;
    auto& runtime = internal::runtime;
    auto& bake = runtime.bake;
    const std::unique_lock lock(runtime.mutex);
    if (runtime.size == 0) return;
    // `only_array`: of the constants JOIN_TEXTURE_ARRAY's alone, and no map.
    const auto read_inputs = [&](bool only_array, std::array<ComPtr<ID3D11Buffer>, JOIN_CONSTANTS.size()>* copies, JoinInputs* inputs) {
      if (!pixel) {
        internal::NoteFault(Fault::SHADER, std::format("the shader {:08X} of the terrain's join or the sea's bed was not seen when it was made: left out.", pixel_hash));
        return false;
      }
      if (runtime.join_device != device.Get()) {
        internal::FreeJoin();
        runtime.join_device = device.Get();
      }
      Places places = *pixel;
      if (only_array) {
        places.join_constants.fill(NO_SLOT);
        places.join_constants[JOIN_TEXTURE_ARRAY] = pixel->join_constants[JOIN_TEXTURE_ARRAY];
        places.join_maps.fill(NO_SLOT);
      }
      if (ReadJoinInputs(device.Get(), context, places, copies, inputs)) return true;
      internal::NoteFault(Fault::CONSTANTS, "a copy of the join's or the sea bed's constants could not be made: no terrain material in that frame.");
      return false;
    };
    switch (shader->pass) {
      case Pass::DEPTH:
      case Pass::LAYER: {
        if (!vertex || !pixel) {
          internal::NoteFault(Fault::SHADER, std::format("the shaders {:08X} and {:08X} of a terrain draw were not seen when they were made: left out.",
                                                         vertex_hash, pixel_hash));
          return;
        }
        if (!IsBaked(shader->pass, *vertex)) return;
        // By the join before: this frame's comes after its layers.
        if (!ReadsSums(runtime.join) || runtime.refused || runtime.handed_over_frame == runtime.frame) return;
        if (runtime.begun_frame != runtime.frame) {
          // From the frame's first terrain draw on, a depth draw, or not at all.
          if (shader->pass != Pass::DEPTH) return;
          if (bake.size != 0 && (bake.size != runtime.size || runtime.device != device.Get())) {
            internal::FreeBake();
          }
          if (bake.size == 0) {
            // The driver gives the old levels' memory back with the present between.
            if (runtime.freed_frame == runtime.frame) return;
            if (!CreateTargets(device.Get(), runtime.size, runtime.shared, runtime.heights_code, &bake)) {
              runtime.refused = true;
              internal::NoteFault(Fault::MEMORY, std::format("no graphics memory for the levels of {} texels: off until the setting changes.", runtime.size));
              return;
            }
            runtime.device = device.Get();
            ++runtime.generation;
          }
          // The helper may still read the last frame's.
          if (runtime.shared) {
            dlaa_bridge::BeforeSharedWrites(context);
          }
          const uint32_t slices_before = bake.slices;
          if (!BeginFrame(context, main_camera.position, main_camera.view_projection, &bake)) {
            runtime.refused = true;
            internal::NoteFault(Fault::MEMORY, std::format("no graphics memory for the changed levels of {} texels: off until the setting changes.", runtime.size));
            internal::FreeBake();
            return;
          }
          if (bake.slices != slices_before) {
            ++runtime.generation;
          }
          runtime.begun_frame = runtime.frame;
        } else if (main_camera.view_projection != runtime.view_projection) {
          OnConstantsWritten(camera.Get(), &bake);
        }
        runtime.view_projection = main_camera.view_projection;
        std::array<ID3D11SamplerState*, SLOTS> bound_samplers = {};
        if (is_biased) {
          std::array<ID3D11SamplerState*, SLOTS> samplers;
          std::ranges::transform(game_samplers, samplers.begin(), [](const auto& sampler) { return sampler.Get(); });
          context->PSGetSamplers(0, SLOTS, bound_samplers.data());
          context->PSSetSamplers(0, SLOTS, samplers.data());
        }
        // The game's own shader too where the add-on draws with one of its own (mods::shader's on_replace: the context has ours, the
        // tracked state the game's) [NV: RTX Remix bakes with the game's shaders, rtx_terrain_baker.cpp:507-590].
        ComPtr<ID3D11PixelShader> bound_pixel_shader;
        context->PSGetShader(bound_pixel_shader.GetAddressOf(), nullptr, nullptr);
        auto* game_shader = reinterpret_cast<ID3D11PixelShader*>(game_pixel_shader.handle);
        const bool is_replaced = shader->pass == Pass::LAYER && game_shader != nullptr && game_shader != bound_pixel_shader.Get();
        if (is_replaced) {
          context->PSSetShader(game_shader, nullptr, 0);
        }
        if (!DrawIntoLevels(device.Get(), context, shader->pass, *vertex, *pixel, &bake, [&]() { frame_history::DrawAgain(context, command.arguments); })) {
          internal::NoteFault(Fault::CONSTANTS, "a copy of the game's constants could not be made: no levels in that frame.");
        }
        if (is_replaced) {
          context->PSSetShader(bound_pixel_shader.Get(), nullptr, 0);
        }
        if (is_biased) {
          context->PSSetSamplers(0, SLOTS, bound_samplers.data());
          for (auto* sampler : bound_samplers) {
            if (sampler != nullptr) sampler->Release();
          }
        }
        return;
      }
      case Pass::GLOBAL_LAYER:
      case Pass::ROCK: {
        if (shader->pass == Pass::GLOBAL_LAYER && !read_inputs(false, &runtime.join_copies, &runtime.join_inputs)) return;
        const uint32_t blends = ReadBlends(context);
        if ((blends & BLENDS_UNKNOWN) != 0) {
          internal::NoteFault(Fault::BLEND, std::format("{:08X}'s blend state is none that we know ({:06o}): its own colour and normal replace the ground's.", pixel_hash, blends));
        }
        if (shader->pass == Pass::GLOBAL_LAYER) {
          runtime.global_blends = blends;
          return;
        }
        RockKey draw = {.first_instance = command.arguments.first_instance, .instances = command.arguments.instance_count};
        if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
          draw.first = command.arguments.first_index;
          draw.count = command.arguments.index_count;
          draw.base_vertex = command.arguments.vertex_offset;
        } else {
          draw.first = command.arguments.first_vertex;
          draw.count = command.arguments.vertex_count;
        }
        runtime.rocks.push_back({.key = ReadRockKey(context, draw), .blend = blends});
        return;
      }
      case Pass::JOIN:
        // After the whole-map layer: what both bind is the join's.
        if (!read_inputs(false, &runtime.join_copies, &runtime.join_inputs)) return;
        runtime.join = shader->join;
        runtime.join_frame = runtime.frame;
        return;
      case Pass::SEA: {
        // The number of its texture: no join reads that field, so the join's buffer need not have it.
        if (runtime.sea_frame == runtime.frame) return;
        JoinInputs inputs;
        if (!read_inputs(true, &runtime.sea_copies, &inputs)) return;
        runtime.sea = inputs.constants[JOIN_TEXTURE_ARRAY];
        runtime.sea_frame = runtime.frame;
        return;
      }
    }
  }
}

// On SHADERS, as the add-on registers it (addon.cpp).
constexpr auto OnDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!internal::is_on.load(std::memory_order_relaxed)) return {};
  return {.post_callback = &AfterDraw<Context>, .post_data = &internal::runtime};
};

// What a frame's hits read. The textures are only for the helper to open where `send_sums` says so: kept, they would hold the
// levels' memory.
struct FrameOutput {
  std::array<ComPtr<ID3D11Texture2D>, SUMS> sums;  // arrays of 1 to LEVELS slices, one a level
  uint32_t generation = 0;
  // The helper holds none of `sums`: their handles go with this frame. Not `generation` alone: it closes its own after a frame
  // without a size or without an output, and the next one can have the same textures again.
  bool send_sums = false;
  uint32_t size = 0;
  std::array<Level, LEVELS> levels;  // half width 0: not there; the first: nothing baked, every hit takes the join's form for a place without layers
  uint32_t join = NO_JOIN;
  JoinInputs inputs;  // of the join, and of the whole-map layer where `global_blends` is one
  ComPtr<ID3D11Buffer> sea;  // JOIN_TEXTURE_ARRAY's constants, the sea bed's own; null: not drawn since the ground came
  uint32_t global_blends = NO_LAYER;
  std::vector<uint32_t> rock_blends;  // of each of `captured_rocks`
};

// The frame goes to the helper, after its join: nothing more is baked in it. `captured_rocks`: ray tracing's, by their depth draws.
// None: the game drew no terrain join, so there is no terrain material for the hits. `last_was_read`: the helper
// that runs now took the last frame's (its request was answered, and no new helper was started and no new set of textures
// published since); else it may hold none of it.
inline std::optional<FrameOutput> EndFrame(std::span<const RockKey> captured_rocks, bool last_was_read) {
  using internal::Fault;
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.handed_over_frame = runtime.frame;
  const std::vector<Rock> rocks = std::exchange(runtime.rocks, {});
  const uint32_t global_blends = std::exchange(runtime.global_blends, NO_LAYER);
  JoinInputs inputs = std::exchange(runtime.join_inputs, {});
  const uint32_t held_generation = std::exchange(runtime.held_generation, 0);
  if (runtime.size == 0 || runtime.join_frame != runtime.frame) return {};
  FrameOutput output = {.join = runtime.join, .inputs = std::move(inputs), .sea = runtime.sea, .global_blends = global_blends};
  if (runtime.bake.size != 0 && runtime.begun_frame == runtime.frame) {
    output.sums = runtime.bake.sums;
    output.generation = runtime.generation;
    output.send_sums = !last_was_read || held_generation != runtime.generation;
    runtime.held_generation = runtime.generation;
    output.size = runtime.bake.size;
    output.levels = runtime.bake.levels;
  }
  for (const auto& key : captured_rocks) {
    bool by_mesh = false;
    output.rock_blends.push_back(FindRockBlends(rocks, key, &by_mesh));
    if (by_mesh) {
      internal::NoteFault(Fault::ROCK_BY_MESH, "a rock's depth and material draws have other instances: paired by the mesh.");
    } else if (output.rock_blends.back() == BLENDS_UNKNOWN) {
      internal::NoteFault(Fault::ROCK_ALONE, "a rock without a material draw that we know: the rays give it the ground's material.");
    }
  }
  return output;
}

// The setting: levels of `size` texels, `shared` with the helper's device; 0: off, and the memory goes.
inline void Use(uint32_t size, bool shared) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.size == size && runtime.shared == shared) return;
  runtime.size = size;
  runtime.shared = shared;
  runtime.refused = false;
  internal::is_on.store(size != 0, std::memory_order_relaxed);
  if (runtime.bake.size != 0) {
    internal::FreeBake();
  }
  if (size == 0) {
    internal::FreeJoin();
  }
}

// Before the game makes its shaders. `heights_code`: rt_terrain_heights.cs_5_0.hlsl's, as long as the add-on lives.
inline void Install(std::span<const uint8_t> heights_code) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.heights_code = heights_code;
  }
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
  Use(0, false);
  const std::unique_lock lock(internal::shader_places.mutex);
  internal::shader_places.vertex.clear();
  internal::shader_places.pixel.clear();
}

#endif

}  // namespace twattila::rt_terrain
