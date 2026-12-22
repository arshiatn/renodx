/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "./dxbc.hpp"

#ifdef TWATTILA_HIT_MATERIALS
#include <format>
#include <shared_mutex>
#include <type_traits>
#include <unordered_map>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/state.hpp"
#include "./anti_aliasing.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#endif

// The terrain's material at ray hits (R-2386, W8). The game has no terrain draw that writes a material: layer boxes ADD
// colour, normal and gloss, each times a weight, into three targets on the depth buffer's places, and one full-screen join
// turns the sums into a material. A ray hit has no screen, so the game's own draws are drawn again from straight above into
// square levels round the camera, and a hit reads the sums at its place and runs the join there (dlaa_helper/
// rt_terrain_join.hlsli) [REF: NVIDIA RTX Remix, dxvk-remix rtx_terrain_baker.h:125-147, .cpp:507-590: a top-down cascade map,
// one draw per level inside the game's own draw, with its shaders, textures and blending].
namespace twattila::rt_terrain {

using Microsoft::WRL::ComPtr;

// [REF: rtx_terrain_baker.h:131-140] 8 levels of 4096 texels, the first 10 m to each side, the default height 1000 m.
constexpr uint32_t LEVELS = 8;
constexpr uint32_t DEFAULT_SIZE = 4096;
constexpr float FIRST_HALF_WIDTH = 10.f;
constexpr float HEIGHT_RANGE = 1000.f;
constexpr uint32_t SUMS = 3;  // colour, normal, gloss; each with its weight

// The join's forms, as rt_terrain_join.hlsli's TERRAIN_JOIN_*.
constexpr uint32_t JOIN_FULL = 0;
constexpr uint32_t JOIN_INFIELD = 1;
constexpr uint32_t JOIN_LOW = 2;
constexpr uint32_t JOIN_PAGES = 3;
constexpr uint32_t JOIN_GLOBAL_BLEND = 4;
constexpr uint32_t JOIN_GLOBAL_MESH = 5;
constexpr uint32_t JOIN_RAIN_CONSTANTS = 8;  // the TDD mod's twin of a form: its rain comes from the weather's constants

enum class Pass : uint8_t {
  DEPTH,
  LAYER,
  ROCK,
  JOIN,
};

struct Shader {
  uint32_t hash = 0;
  Pass pass = {};
  uint32_t join = 0;
};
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
});

// Where a shader binds what the bake replaces or reads, by the names in its resource definitions: the slots differ from
// shader to shader.
constexpr uint32_t NO_SLOT = UINT32_MAX;
struct Places {
  uint32_t camera = NO_SLOT;      // camera_VS_PS
  uint32_t height_map = NO_SLOT;  // vs_height_map_cb
  uint32_t shroud = NO_SLOT;      // shroud_PS
  uint32_t depth = NO_SLOT;       // the texture s_depth_map
  bool by_camera = false;         // it reads view_projection: a vertex shader that places its vertices on the screen
};

inline std::optional<Places> ReadPlaces(std::span<const uint8_t> code) {
  const auto reflection = dxbc::ReadReflection(code);
  if (!reflection) return {};
  const auto slot = [&](std::string_view name, uint32_t kind) {
    const auto* binding = reflection->FindBinding(name, kind);
    return (binding != nullptr ? binding->slot : NO_SLOT);
  };
  return Places{
      .camera = slot("camera_VS_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .height_map = slot("vs_height_map_cb", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .shroud = slot("shroud_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER),
      .depth = slot("s_depth_map", dxbc::Reflection::KIND_TEXTURE),
      .by_camera = std::ranges::any_of(reflection->variables, [](const dxbc::Reflection::Variable& variable) {
        return variable.used && variable.name == "view_projection";
      }),
  };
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

// A rock's draw, the same in the depth pass (which ray tracing's capture sees) and in the pass that has its material and blend state.
struct RockKey {
  std::array<ID3D11Buffer*, 4> vertex_buffers = {};
  std::array<UINT, 4> offsets = {};
  ID3D11Buffer* index_buffer = nullptr;
  UINT index_offset = 0;
  UINT first = 0;
  UINT count = 0;
  INT base_vertex = 0;
  UINT first_instance = 0;
  UINT instances = 0;

  bool operator==(const RockKey&) const = default;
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

struct Bake {
  uint32_t size = 0;
  std::array<ComPtr<ID3D11Texture2D>, SUMS> sums;
  std::array<ComPtr<ID3D11ShaderResourceView>, SUMS> sum_views;
  std::array<std::array<ComPtr<ID3D11RenderTargetView>, SUMS>, LEVELS> targets;
  std::array<ComPtr<ID3D11DepthStencilView>, LEVELS> depth_targets;
  std::array<ComPtr<ID3D11ShaderResourceView>, LEVELS> depth_views;

  std::array<Level, LEVELS> levels;
  float top = 0.f;
  bool cleared = false;

  // The game's camera constants with each level's view, made from `camera`'s contents.
  std::array<ComPtr<ID3D11Buffer>, LEVELS> cameras;
  ComPtr<ID3D11Buffer> camera_runs;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> shroud;
  ComPtr<ID3D11Buffer> shroud_off;

  // The map's whole width, read back once a scene.
  ComPtr<ID3D11Buffer> map_read;
  std::optional<std::array<std::array<float, 2>, 2>> map;  // x's and z's ends

  std::vector<Rock> rocks;  // this frame's
  uint32_t draws = 0;       // this frame's, the levels' together
};

// The sums and depths at `size`; `shared`: the sums for another device (NT handles). False: out of memory, nothing kept.
//
// Each level keeps a depth of its own: the layers and custom tiles come one at a time after all depth draws and each goes into
// every level, so the depths of all levels live at once. One depth for all would hold every draw back to the join, with copies of the
// constants and instances the game overwrites between them. Remix has no depth at all; here 60A41D54 takes its height from the depth
// buffer and the custom tiles test against it.
// 32 bits, as the game's own depth: with 16 (3 cm a step over 2000 m) a custom tile just under the ground shows through it; in the
// test 1 ground pixel in 360 then had another colour, by up to 0.13.
inline bool CreateTargets(ID3D11Device* device, uint32_t size, bool shared, Bake* bake) {
  Bake made = {.size = size};
  const D3D11_TEXTURE2D_DESC sums_desc = {
      .Width = size,
      .Height = size,
      .MipLevels = 1,
      .ArraySize = LEVELS,
      .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
      .MiscFlags = (shared ? static_cast<UINT>(D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED) : 0u),
  };
  for (uint32_t sum = 0; sum < SUMS; ++sum) {
    if (FAILED(device->CreateTexture2D(&sums_desc, nullptr, made.sums[sum].GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(made.sums[sum].Get(), nullptr, made.sum_views[sum].GetAddressOf()))) {
      return false;
    }
    for (uint32_t level = 0; level < LEVELS; ++level) {
      const D3D11_RENDER_TARGET_VIEW_DESC slice = {
          .Format = sums_desc.Format,
          .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
          .Texture2DArray = {.FirstArraySlice = level, .ArraySize = 1},
      };
      if (FAILED(device->CreateRenderTargetView(made.sums[sum].Get(), &slice, made.targets[level][sum].GetAddressOf()))) return false;
    }
  }
  // Textures of their own: the game's shaders read a depth as a Texture2D, never as an array's slice.
  D3D11_TEXTURE2D_DESC depth_desc = sums_desc;
  depth_desc.ArraySize = 1;
  depth_desc.Format = DXGI_FORMAT_R32_TYPELESS;
  depth_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
  depth_desc.MiscFlags = 0;
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
      .Format = DXGI_FORMAT_R32_FLOAT,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  for (uint32_t level = 0; level < LEVELS; ++level) {
    ComPtr<ID3D11Texture2D> depth;
    if (FAILED(device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf()))
        || FAILED(device->CreateDepthStencilView(depth.Get(), &target_desc, made.depth_targets[level].GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(depth.Get(), &view_desc, made.depth_views[level].GetAddressOf()))) {
      return false;
    }
  }
  *bake = std::move(made);
  return true;
}

// Before a frame's first draw: the levels round the main camera at `eye`. `view_projection`: its rows, as camera_VS_PS holds them.
inline void BeginFrame(ID3D11DeviceContext* context, std::span<const float, 3> eye, std::span<const float, 16> view_projection, Bake* bake) {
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
  // The sides that the draws cull must stay the game's: the same handedness as its own view, by the determinant of its
  // rows for x, y and the distance.
  const auto row = [&](size_t index) { return view_projection.subspan(index * 4, 3); };
  const auto x = row(0);
  const auto y = row(1);
  const auto distance = row(3);
  const float determinant = (x[0] * ((y[1] * distance[2]) - (y[2] * distance[1]))) - (x[1] * ((y[0] * distance[2]) - (y[2] * distance[0])))
                            + (x[2] * ((y[0] * distance[1]) - (y[1] * distance[0])));
  for (uint32_t level = 0; level < LEVELS; ++level) {
    bake->levels[level] = {
        .centre_x = eye[0],
        .centre_z = eye[2],
        .half_width = std::ldexp(FIRST_HALF_WIDTH, static_cast<int>(level)),
        .sign = (determinant < 0.f ? -1.f : 1.f),
    };
  }
  if (bake->map) {
    // [REF: rtx_terrain_baker.cpp:1090-1094, :1171-1180] the last one over the whole terrain.
    const auto& [ends_x, ends_z] = *bake->map;
    float& half_width = bake->levels.back().half_width;
    for (const float end : ends_x) half_width = std::max(half_width, std::abs(end - eye[0]));
    for (const float end : ends_z) half_width = std::max(half_width, std::abs(end - eye[2]));
  }
  bake->top = eye[1] + HEIGHT_RANGE;
  bake->cleared = false;
  bake->camera.Reset();
  bake->shroud.Reset();
  bake->rocks.clear();
  bake->draws = 0;
}

// The game wrote into its camera constants: the copies made from them are old.
inline void OnConstantsWritten(const ID3D11Buffer* camera, Bake* bake) {
  if (bake->camera.Get() == camera) {
    bake->camera.Reset();
  }
}

// A new scene: another map.
inline void ResetMap(Bake* bake) {
  bake->map_read.Reset();
  bake->map.reset();
}

// Right behind a DEPTH or LAYER draw of the game's (IsBaked), with its state still bound: the same draw into every level.
// `draw_again` issues it. What it changes is put back.
template <typename DrawAgain>
void DrawIntoLevels(ID3D11Device* device, ID3D11DeviceContext* context, Pass pass, const Places& vertex, const Places& pixel, Bake* bake,
                    DrawAgain&& draw_again) {
  // camera_VS_PS's bytes that a level replaces. Its camera_position (byte 0) stays: the shaders fade by the distance to it.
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

  ComPtr<ID3D11Buffer> game_vertex_camera;
  context->VSGetConstantBuffers(vertex.camera, 1, game_vertex_camera.GetAddressOf());
  if (!game_vertex_camera) return;
  D3D11_BUFFER_DESC camera_desc = {};
  game_vertex_camera->GetDesc(&camera_desc);
  if (camera_desc.ByteWidth < CAMERA_BYTES) return;
  if (game_vertex_camera != bake->camera) {
    if (!bake->camera_runs) {
      const D3D11_BUFFER_DESC runs_desc = {.ByteWidth = RUN_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&runs_desc, nullptr, bake->camera_runs.GetAddressOf()))) return;
    }
    const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = camera_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    constexpr float RANGE = 2.f * HEIGHT_RANGE;
    const auto size = static_cast<float>(bake->size);
    for (uint32_t index = 0; index < LEVELS; ++index) {
      const Level& level = bake->levels[index];
      const float half = level.half_width;
      const float side = level.sign;
      const std::array<float, RUN_BYTES / 4> runs = {
          // clang-format off
          1.f / half, 0.f, 0.f, -level.centre_x / half,
          0.f, 0.f, side / half, -side * level.centre_z / half,
          0.f, -1.f / RANGE, 0.f, bake->top / RANGE,
          0.f, 0.f, 0.f, 1.f,
          half, 0.f, 0.f, level.centre_x,
          0.f, 0.f, -RANGE, bake->top,
          0.f, side * half, 0.f, level.centre_z,
          0.f, 0.f, 0.f, 1.f,
          size, size, 1.f / size, 1.f / size,
          size, size, 1.f / size, 1.f / size,
          // clang-format on
      };
      auto& camera = bake->cameras[index];
      D3D11_BUFFER_DESC kept_desc = {};
      if (camera) camera->GetDesc(&kept_desc);
      if (kept_desc.ByteWidth != copy_desc.ByteWidth && FAILED(device->CreateBuffer(&copy_desc, nullptr, camera.ReleaseAndGetAddressOf()))) return;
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
  if (game_shroud && game_shroud != bake->shroud) {
    // The shroud is the player's sight, not the ground's colour: off for a hit (g_shroud_enabled, byte 0, alone in its register).
    D3D11_BUFFER_DESC shroud_desc = {};
    game_shroud->GetDesc(&shroud_desc);
    const std::vector<uint8_t> zeros(shroud_desc.ByteWidth);
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = zeros.data()};
    const D3D11_BUFFER_DESC off_desc = {.ByteWidth = shroud_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&off_desc, &initial, bake->shroud_off.ReleaseAndGetAddressOf()))) return;
    bake->shroud = game_shroud;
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
    // Every frame: the layers add up [Remix leaves this off, rtx_terrain_baker.h:68: its draws replace what is there].
    constexpr std::array<float, 4> ZERO = {};
    for (uint32_t level = 0; level < LEVELS; ++level) {
      for (const auto& target : bake->targets[level]) context->ClearRenderTargetView(target.Get(), ZERO.data());
      context->ClearDepthStencilView(bake->depth_targets[level].Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    }
    bake->cleared = true;
  }

  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
  ComPtr<ID3D11DepthStencilView> game_depth_target;
  context->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.GetAddressOf());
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
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->RSSetViewports(1, &viewport);
  context->RSSetScissorRects(1, &scissor);
  if (game_shroud) context->PSSetConstantBuffers(pixel.shroud, 1, bake->shroud_off.GetAddressOf());
  for (uint32_t level = 0; level < LEVELS; ++level) {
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
  context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.Get());
  for (auto* target : game_targets) {
    if (target != nullptr) target->Release();
  }
  context->RSSetViewports(viewport_count, game_viewports.data());
  context->RSSetScissorRects(scissor_count, game_scissors.data());
  context->VSSetConstantBuffers(vertex.camera, 1, game_vertex_camera.GetAddressOf());
  if (pixel.camera != NO_SLOT) context->PSSetConstantBuffers(pixel.camera, 1, game_pixel_camera.GetAddressOf());
  if (game_shroud) context->PSSetConstantBuffers(pixel.shroud, 1, game_shroud.GetAddressOf());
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

// `first`, `count`, `base_vertex`, `first_instance`, `instances`: the draw's; what is bound completes it.
inline RockKey ReadRockKey(ID3D11DeviceContext* context, RockKey draw) {
  std::array<ComPtr<ID3D11Buffer>, 4> vertex_buffers;
  std::array<UINT, 4> strides = {};
  std::array<ID3D11Buffer*, 4> bound = {};
  context->IAGetVertexBuffers(0, static_cast<UINT>(bound.size()), bound.data(), strides.data(), draw.offsets.data());
  ComPtr<ID3D11Buffer> index_buffer;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  context->IAGetIndexBuffer(index_buffer.GetAddressOf(), &format, &draw.index_offset);
  // Compared within the frame only, never followed: the references go back.
  for (size_t slot = 0; slot < bound.size(); ++slot) {
    draw.vertex_buffers[slot] = bound[slot];
    vertex_buffers[slot].Attach(bound[slot]);
  }
  draw.index_buffer = index_buffer.Get();
  return draw;
}

// A captured rock's blending, once the frame's material draws are done; none of the frame's: not known.
inline uint32_t FindRockBlends(const Bake& bake, const RockKey& key) {
  const auto rock = std::ranges::find(bake.rocks, key, &Rock::key);
  return (rock != bake.rocks.end() ? rock->blend : BLENDS_UNKNOWN);
}

#ifdef TWATTILA_HIT_MATERIALS

namespace internal {

struct Runtime {
  std::shared_mutex mutex;
  std::unordered_map<uint32_t, Places> vertex_places;  // by the game's hash
  std::unordered_map<uint32_t, Places> pixel_places;
  Bake bake;
  bool begun = false;                          // this frame's levels are set
  std::array<float, 16> view_projection = {};  // the camera that the levels' constants were copied from
  uint32_t join = UINT32_MAX;                  // this frame's join form; UINT32_MAX: none drawn
};
static Runtime runtime;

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
    if (!places || (is_vertex && places->camera == NO_SLOT)) continue;
    const std::unique_lock lock(runtime.mutex);
    (is_vertex ? runtime.vertex_places : runtime.pixel_places).insert_or_assign(details.shader_hash, *places);
  }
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
    const auto hash_of = [&](reshade::api::pipeline_stage stage) {
      return renodx::utils::state::GetCurrentShaderHash(command.cmd_list, stage, &command.bound_state_cache);
    };
    const uint32_t pixel_hash = hash_of(reshade::api::pipeline_stage::pixel_shader);
    const auto shader = std::ranges::find(SHADERS, pixel_hash, &Shader::hash);
    if (shader == SHADERS.end()) return;
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    if (runtime.bake.size == 0) return;
    const auto vertex = runtime.vertex_places.find(hash_of(reshade::api::pipeline_stage::vertex_shader));
    const auto pixel = runtime.pixel_places.find(pixel_hash);
    if (vertex == runtime.vertex_places.end() || pixel == runtime.pixel_places.end()) return;
    switch (shader->pass) {
      case Pass::DEPTH:
      case Pass::LAYER: {
        if (!IsBaked(shader->pass, vertex->second)) return;
        ComPtr<ID3D11Buffer> camera;
        context->VSGetConstantBuffers(vertex->second.camera, 1, camera.GetAddressOf());
        // The main view's draws only: a water reflection's or a shadow's camera draws other tiles.
        anti_aliasing::internal::Camera main_camera;
        if (!camera || !anti_aliasing::MainCamera(camera.Get(), &main_camera)) return;
        if (!runtime.begun) {
          BeginFrame(context, main_camera.position, main_camera.view_projection, &runtime.bake);
          dlaa_bridge::BeforeSharedWrites(context);
          runtime.begun = true;
        } else if (main_camera.view_projection != runtime.view_projection) {
          OnConstantsWritten(camera.Get(), &runtime.bake);
        }
        runtime.view_projection = main_camera.view_projection;
        ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        DrawIntoLevels(device.Get(), context, shader->pass, vertex->second, pixel->second, &runtime.bake,
                       [&]() { frame_history::DrawAgain(context, command.arguments); });
        return;
      }
      case Pass::ROCK: {
        RockKey draw = {.first_instance = command.arguments.first_instance, .instances = command.arguments.instance_count};
        if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
          draw.first = command.arguments.first_index;
          draw.count = command.arguments.index_count;
          draw.base_vertex = command.arguments.vertex_offset;
        } else {
          draw.first = command.arguments.first_vertex;
          draw.count = command.arguments.vertex_count;
        }
        runtime.bake.rocks.push_back({.key = ReadRockKey(context, draw), .blend = ReadBlends(context)});
        return;
      }
      case Pass::JOIN:
        runtime.join = shader->join;
        return;
    }
  }
}

// On SHADERS, as the add-on registers it (addon.cpp).
constexpr auto OnDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  return {.post_callback = &AfterDraw<Context>, .post_data = &internal::runtime};
};

// The frame's sums, levels and rocks have gone to the helper.
inline void EndFrame() {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.begun = false;
  internal::runtime.join = UINT32_MAX;
}

// Before the game makes its shaders.
inline void Install() {
  renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
}

#endif

}  // namespace twattila::rt_terrain
