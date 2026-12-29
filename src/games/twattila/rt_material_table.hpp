/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <d3d11_1.h>
#include <dxgi.h>
#include <wrl/client.h>

#include "../../utils/log.hpp"
#include "./dlaa_bridge.hpp"
#include "./hit_texture_writes.hpp"
#include "./rt_material.hpp"
#include "./rt_material_forms.h"
#include "./rt_material_inputs.hpp"
#include "./rt_moving_values.hpp"
#include "./rt_rock_key.hpp"
#include "./vertex_fetch.hpp"

// The materials of the draws that ray tracing places (rt_core.hpp Capture), on their way to the helper: one surface a draw [NV:
// dxvk-remix rtx_accel_manager.cpp:1080, :1612] with its material's number, its constants, and in two more stream outputs what each
// corner and each instance hands to the game's pixel shader [NV: KickstartRT docs/SDK_Reference.md:451: the vertex shader streams
// into a buffer both sides share].
//
// How long a material lives: its record stays under its number until the scene is forgotten. Its textures' ids live by use, and a mesh in
// the rays outlives its last draw by thousands of frames. So each known mesh keeps the numbers of every material it was drawn with (one
// drawn with two keeps both), KeepAll holds their ids the moment it gets one, and the walk that holds the masks (rt_core.hpp KeepMasks,
// every 64th frame) holds them after that. An id that is gone makes the mesh unknown: its next draw captures it again.
namespace twattila::rt_material {

using Microsoft::WRL::ComPtr;

// A game vertex shader's capture and rows versions that write a hit's values too (rt_capture_values.hlsli). Empty: none.
struct ValuesShaders {
  uint32_t hash = 0;
  Layout layout = Layout::NONE;
  std::span<const uint8_t> capture;
  std::span<const uint8_t> cut_out;
  std::array<std::span<const uint8_t>, 2> rest;  // a tree's still copy: along the ground, upright
  std::span<const uint8_t> rows;
  std::span<const uint8_t> upright_rows;
  std::span<const uint8_t> drawn;  // what the game may blend, as it draws it, sway and shrink included (see_through_capture.hpp)
  bool is_depth_draw = false;  // the material comes with a later draw of the same thing, whose pixel shader is one of ROCK_MATERIALS
};

// The pixel shaders of a rock's later draw, whose depth draw is the one in the scene (Surfaces::FillRock): two that add to the ground's sums,
// two that write a finished pixel. The second of each: The Dawnless Days'.
constexpr auto ROCK_MATERIALS = std::to_array<uint32_t>({0x17F0F5DC, 0x41741DC5, 0x00A9A07A, 0x4E538ABD});

// The frame's own constants (they change under a placement that stays): their words behind the surfaces' registers.
struct FrameConstant {
  Constant constant = {};
  uint32_t word = 0;
  uint32_t words = 1;
};
constexpr auto FRAME_CONSTANTS = std::to_array<FrameConstant>({
    {Constant::TIME, dlaa_bridge::RT_FRAME_TIME, 1},
    {Constant::WIND, dlaa_bridge::RT_FRAME_WIND, 2},
    {Constant::SNOW, dlaa_bridge::RT_FRAME_SNOW, 1},
    {Constant::WEATHER, dlaa_bridge::RT_FRAME_WEATHER, 1},
    {Constant::RAIN_GLOSS, dlaa_bridge::RT_FRAME_RAIN_GLOSS, 1},
    {Constant::RAIN_SPECULAR, dlaa_bridge::RT_FRAME_RAIN_SPECULAR, 1},
});

class Surfaces {
 public:
  struct Streamed {
    ComPtr<ID3D11VertexShader> shader;
    ComPtr<ID3D11GeometryShader> output;
  };
  struct Shaders {
    Layout layout = Layout::NONE;
    Streamed capture;
    Streamed cut_out;
    std::array<Streamed, 2> rest;
    Streamed rows;
    Streamed upright_rows;
    Streamed instances;  // of what moves: `rows`, but of a layout whose hits need no rows their values alone
    Streamed drawn;      // with Install's `layers` alone, as the next
    Streamed drawn_instances;
    bool is_depth_draw = false;
  };
  struct Writer {
    Map map;
    bool listed = false;
    bool inexact_logged = false;
    uint32_t places_row = 0;
    uint32_t views = 0;     // the pixel shader's first slots that hold all of its roles
    uint32_t samplers = 0;
    ComPtr<ID3D11Buffer> points;  // rt_surface_constants' b8
  };
  // What a draw has bound, all that its surface says but where its values are.
  struct Look {
    const Writer* writer = nullptr;  // null: its pixel shader writes no material the rays know
    Layout layout = Layout::NONE;
    uint32_t material = 0;
    uint32_t registers = 0;  // of its own constants
  };
  // One captured draw's: its surface's number (0: none; past RT_SURFACES a moving draw's), its material.
  struct Draw {
    uint32_t number = 0;
    uint32_t material = 0;
    const Writer* writer = nullptr;
    uint32_t first_instance = dlaa_bridge::RT_NO_VALUES;
    uint32_t first_value = 0;  // a moving draw's first corner in the moving values

    // RtPlacement::surface: a placed draw's.
    [[nodiscard]] uint32_t Word() const { return number != 0 ? (number | (first_instance << dlaa_bridge::RT_VALUES_FIRST_SHIFT)) : 0u; }
  };
  // What a known mesh keeps (rt_core.hpp Runtime::Known).
  struct Held {
    std::vector<uint32_t> materials;
    bool corners = false;  // its corners' values went to the helper with it: without them its draws have no surface
  };

  // The row "Hit Materials".
  float row = 0.f;
  // 1 / Grass Height Distance - 1, every present (0: the game's 100 m).
  std::atomic<float> grass_fade = 0.f;
  // Light Through Leaves, every present: 0 to 1.
  std::atomic<float> leaf_light = 0.f;

  // Before the game makes its shaders. `layers`: the see-through layers are streamed for rays of their own (see_through_capture.hpp).
  void Install(std::span<const ValuesShaders> values, std::span<const uint8_t> constants_shader, bool layers = false) {
    rt_material::Install();
    values_ = values;
    constants_code_ = constants_shader;
    layers_ = layers;
  }

  // Whether this frame's draws carry their materials: `hits`: its request has paths or reflections; `corners`: Smooth Shadow Edges needs the triangles'
  // own normals (without the hits' materials: them alone, no textures); `refused`: the helper takes none (dlaa_bridge.hpp RefusesHitMaterials). What
  // stands in the scene without them stays: each mesh gets its corners' values as it is drawn (rt_core.hpp Capture).
  // `*fresh`: after a pause of the hits' materials by the player, his first asking in the middle of a scene, and with another helper the scene must come
  // in again, as at a new battle's start [OURS OP-570: what is out of view names materials whose textures were let go].
  bool Begin(ID3D11Device* device, bool hits, bool corners, bool refused, bool* fresh) {
    const bool textures = hits && !refused && row != 0.f;
    const bool on = (textures || (corners && !refused)) && !values_.empty() && dlaa_bridge::bridge.material_data != nullptr && Prepare(device);
    const uint32_t helper = dlaa_bridge::bridge.restarts;
    // Off by the helper's own word (its wait, a refusal) it holds none, and what stands gets its values as it is drawn. Off by the player, from the
    // scene's start on too: its cut-outs were built without the flag that lets a fading one leave its micromaps out (rt_d3d12.hpp OmmsOff). With them
    // on from the start nothing comes in twice: without a helper, the only other reason, nothing was traced. Corners alone are off, too: they name no texture.
    stale_ = stale_ || (!(on && textures) && !refused);
    *fresh = on && ((textures && stale_) || helper != helper_);
    stale_ = stale_ && !(on && textures);
    on_ = on;
    corners_alone_ = on && !textures;
    helper_ = helper;
    // Off, whatever the reason (no room in the helper, the row): the buffers go once the helper is done with the last request that named them, for it
    // opens them by their handles [NV: KickstartRT interop_d3d11/src/PersistentWorkingSet.cpp:116-169, :172-203: a D3D11 buffer opened in D3D12 goes
    // when the last task that named it is done; RTXMG rtxmg/cluster_lod/streaming.cpp:911-923: the same by the request]. Not by
    // Shared::rt_device: it counts on before the same request runs again in a new scene.
    const auto& bridge = dlaa_bridge::bridge;
    if (!on && constants_
        && (!bridge.values_frame
            || static_cast<int32_t>(std::atomic_ref(bridge.shared->rt_trace_frame).load(std::memory_order_acquire) - *bridge.values_frame) >= 0)) {
      ForgetValues();
      renodx::utils::log::i(std::format("[Total War] Hit materials: off, the {} MB of buffers shared with the helper are let go.", dlaa_bridge::RT_VALUE_BUFFER_BYTES >> 20));
    }
    return on;
  }
  [[nodiscard]] bool On() const { return on_; }
  [[nodiscard]] bool CornersAlone() const { return corners_alone_; }

  // The side of the ground's levels (rt_terrain_bake.hpp Use), from the budget that the helper has for the hits' textures: the largest that
  // leaves room for a median battle frame's textures whole, never larger again within a scene. 0: this frame's rays ask for no materials, or
  // the helper has not told this scene's budget yet (HitTexturePages ForgetBudget).
  // [OURS OP-458: RTX Remix has 4096 always (a setting) and does not count its levels (rtx_terrain_baker.h:131-144); with their depths they take 3,584 MiB,
  // its whole texture budget for a card of 8 GiB is 1,024 MiB (rtx_texture_manager.cpp:1589-1665). Her 4096 needs a budget of 4,090 MiB with
  // the game's own blocks (a card of 16 GiB at the least), 6,144 MiB where the textures cross
  // decoded: what a card of 24 GiB may have at the most, which leaves them 2,560 of a median frame's 2,694.]
  uint32_t GroundSize() {
    const uint64_t budget = hit_textures::pages.Memory().first;
    const auto* shared = dlaa_bridge::bridge.shared;
    const bool refused = shared != nullptr
                         && std::atomic_ref(const_cast<uint32_t&>(shared->rt_ground_held)).load(std::memory_order_acquire) == dlaa_bridge::RT_GROUND_REFUSED;
    if (!on_ || corners_alone_ || budget == 0 || refused) {
      ground_size_ = 0;
      return 0;
    }
    constexpr uint64_t MIB = 1ull << 20;
    const uint64_t textures = (hit_textures::pages.Route() == hit_textures::ROUTE_DECODED ? 2560 : 506) * MIB;
    const auto fits = [&](uint32_t size) { return dlaa_bridge::GroundLevelBytes(size) + textures <= budget; };
    const uint32_t largest = (fits(4096) ? 4096u : (fits(2048) ? 2048u : dlaa_bridge::RT_GROUND_LEAST_SIZE));
    if (largest < ground_size_) {
      renodx::utils::log::i(std::format("[Total War] Hit materials: the ground's levels go from {} to {} texels a side until the scene ends: the hits' textures have {} MiB.",
                                        ground_size_, largest, budget / MIB));
    }
    ground_size_ = (ground_size_ == 0 ? largest : std::min(ground_size_, largest));
    return ground_size_;
  }

  // The ground's part of this frame's request, right before it: `ground` without its textures, which are `maps` (the game's views in
  // TERRAIN_MAP_* order; null: not bound), and `constants`, copies of the game's in TERRAIN_CONSTANTS_* order (null: not bound). `sea`: the
  // array's constants as the sea bed's own draw had them (null: none was drawn).
  void TakeGround(ID3D11DeviceContext* native, const dlaa_bridge::GroundRequest& ground, std::span<ID3D11Buffer* const> constants, ID3D11Buffer* sea,
                  std::span<ID3D11ShaderResourceView* const> maps) {
    ground_ = {};
    if (!on_ || !constants_ || ground.join == 0) return;
    ground_ = ground;
    for (size_t sum = 0; sum < ground.sums.size(); ++sum) ground_sums_[sum] = ground.sums[sum];
    for (size_t map = 0; map < maps.size(); ++map) {
      if (maps[map] == nullptr) continue;
      // No hit counts what it reads of them. The whole map's blend is read by the texel, at its largest mip, the fog of war at that mip too.
      uint32_t flags = hit_textures::DEFINE_EVERY_MIP;
      if (map == GROUND_MAP_GLOBAL_BLEND) {
        flags = hit_textures::DEFINE_KEEP_TOP;
      } else if (map == GROUND_MAP_SHROUD) {
        flags = hit_textures::DEFINE_KEEP_TOP | hit_textures::DEFINE_ONE_CHANNEL;
      }
      const uint32_t id = hit_textures::pages.Use(maps[map], flags);
      if (id == HIT_TEXTURE_NONE && !std::exchange(ground_map_logged_, true)) {
        renodx::utils::log::w(std::format("[Total War] Hit materials: map {} of the ground's can not cross: {} (said once).", map,
                                          map == GROUND_MAP_SHROUD ? "no hit is in the campaign's fog of war" : "ground that reads it has the colour of a hit without textures"));
      }
      const uint32_t address = (map == GROUND_MAP_SHROUD ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP);
      ground_.maps[map] = PackMaterialTexture(id != HIT_TEXTURE_NONE ? id : MATERIAL_TEXTURE_NUMBER, address, address, LayersOf(maps[map]));
    }
    dlaa_bridge::BeforeSharedWrites(native);
    UINT place = dlaa_bridge::RT_GROUND_CONSTANTS_FIRST;
    for (size_t index = 0; index < constants.size(); ++index) {
      const UINT bytes = GROUND_BUFFER_REGISTERS[index] * 16;
      D3D11_BUFFER_DESC desc = {};
      if (constants[index] != nullptr) {
        constants[index]->GetDesc(&desc);
      }
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = std::min(desc.ByteWidth, bytes), .bottom = 1, .back = 1};
      // What the game does not bind reads 0, not the last map's: once, until it binds it again.
      if (const uint32_t bit = 1u << index; box.right < bytes && (ground_constants_ & bit) != 0) {
        const std::vector<uint8_t> zeros(bytes);
        const D3D11_BOX all = {.left = place, .top = 0, .front = 0, .right = place + bytes, .bottom = 1, .back = 1};
        native->UpdateSubresource(constants_.Get(), 0, &all, zeros.data(), 0, 0);
        ground_constants_ &= ~bit;
      }
      if (box.right != 0) {
        native->CopySubresourceRegion(constants_.Get(), 0, place, 0, 0, constants[index], 0, &box);
        ground_constants_ |= 1u << index;
      }
      place += bytes;
    }
    // g_sea_texture_index: no join reads it, so the join's buffer need not have it. The bed's own draw's; -1 where none was drawn
    // (rt_terrain_join.hlsli ReadTerrainSeaFloor).
    constexpr UINT SEA_REGISTER = GROUND_CONSTANTS_ARRAY - 1;
    constexpr UINT SEA_PLACE =
        dlaa_bridge::RT_GROUND_CONSTANTS_FIRST + ((GROUND_CONSTANTS_CAMERA + GROUND_CONSTANTS_WEATHER + GROUND_CONSTANTS_HEIGHT + GROUND_CONSTANTS_SURFACE + SEA_REGISTER) * 16);
    D3D11_BUFFER_DESC sea_desc = {};
    if (sea != nullptr) {
      sea->GetDesc(&sea_desc);
    }
    if (sea_desc.ByteWidth >= (SEA_REGISTER + 1) * 16) {
      constexpr D3D11_BOX BOX = {.left = SEA_REGISTER * 16, .top = 0, .front = 0, .right = (SEA_REGISTER + 1) * 16, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(constants_.Get(), 0, SEA_PLACE, 0, 0, sea, 0, &BOX);
    } else {
      constexpr std::array<float, 4> NONE = {-1.f, -1.f, 0.f, 0.f};
      constexpr D3D11_BOX BOX = {.left = SEA_PLACE, .top = 0, .front = 0, .right = SEA_PLACE + 16, .bottom = 1, .back = 1};
      native->UpdateSubresource(constants_.Get(), 0, &BOX, NONE.data(), 0, 0);
    }
  }

  // The scene is forgotten: no mesh holds a number any more.
  void ForgetScene() {
    stale_ = false;
    ground_size_ = 0;
    records_.clear();
    numbers_.clear();
    ++material_generation_;
    full_logged_ = false;
    surfaces_full_logged_ = false;
    moving_full_logged_ = false;
    EndFrame();
  }

  // The device is gone, with all that was made on it.
  void ForgetDevice() {
    on_ = false;
    device_.Reset();
    context1_.Reset();
    ForgetValues();
    constants_shader_ = {};
    shaders_.clear();
    writers_.clear();
    place_rows_.clear();
    ForgetScene();
  }

  // After the frame's request.
  void EndFrame() {
    surfaces_.clear();
    moving_surfaces_.clear();
    rocks_.clear();
    capture_surfaces.clear();
    capture_values.clear();
    added_corners.clear();
    corners_ = 0;
    moving_ring_.EndFrame();
    instances_ = 0;
    frame_written_ = 0;
    ground_ = {};
    ground_sums_ = {};
  }

  // At the present: the next draw brings the frame's values (time, wind, weather) again, over those that a draw after the last trace brought.
  void NewFrameValues() { frame_written_ = 0; }

  [[nodiscard]] const Shaders* ShadersOf(uint32_t vertex_shader) const {
    const auto found = shaders_.find(vertex_shader);
    return found != shaders_.end() ? &found->second : nullptr;
  }

  [[nodiscard]] bool CornersFit(uint32_t corners) const { return corners_ + corners <= dlaa_bridge::RT_VERTEX_VALUES; }
  // Whether a mesh that stands may have its values streamed now: a quarter of the frame's list stays free for new ones, which without a place there
  // are missing from the frame [OURS OP-568: a number, MovingFits' share].
  [[nodiscard]] bool AddedFit(uint32_t corners) const {
    return added_corners.size() < dlaa_bridge::RT_CAPTURES && CornersFit(corners) && (corners_ == 0 || corners_ + corners <= dlaa_bridge::RT_VERTEX_VALUES / 4 * 3);
  }
  [[nodiscard]] bool InstancesFit(uint32_t instances) const { return instances_ + instances <= dlaa_bridge::RT_INSTANCE_VALUES; }

  // The first place of `count` more. The caller has asked whether they fit: D3D11 stops every target when one is full.
  uint32_t TakeCorners(uint32_t count) { return std::exchange(corners_, corners_ + count); }
  uint32_t TakeInstances(uint32_t count) { return std::exchange(instances_, instances_ + count); }

  [[nodiscard]] ID3D11Buffer* VertexValues() const { return vertex_values_.Get(); }
  [[nodiscard]] ID3D11Buffer* MovingValues() const { return moving_values_.Get(); }
  [[nodiscard]] ID3D11Buffer* InstanceValues() const { return instance_values_.Get(); }

  // Of the draw whose pixel shader (the game's hash) and state are bound, of a mesh kept in `layout`.
  Look LookOf(ID3D11DeviceContext* native, uint32_t pixel_shader, Layout layout) {
    Writer* const writer = WriterOf(pixel_shader);
    if (writer == nullptr) return {};
    uint32_t form = writer->map.form;
    if ((form & MATERIAL_KIND) != MATERIAL_KIND_FLOOR) {
      ComPtr<ID3D11InputLayout> bound;
      native->IAGetInputLayout(bound.GetAddressOf());
      if (LayoutOf(writer->map.family) != layout || !ExactInputs(vertex_fetch::GameLayout(bound.Get()), layout)) {
        form = MATERIAL_KIND_FLOOR;
        if (!std::exchange(writer->inexact_logged, true)) {
          renodx::utils::log::w(std::format("[Total War] Hit materials: pixel shader 0x{:08X} is drawn with a mesh of another layout or format: the rays take its colour map alone.",
                                            pixel_shader));
        }
      }
    }
    return {.writer = writer,
            .layout = layout,
            .material = MaterialOf(native, *writer, form),
            .registers = (form & MATERIAL_KIND) != MATERIAL_KIND_FLOOR ? writer->map.registers : 0u};
  }

  // The surface of that draw. None: its shader writes no material the rays know, or the frame's list is full.
  Draw Take(ID3D11DeviceContext* native, uint32_t pixel_shader, Layout layout) {
    if (WriterOf(pixel_shader) == nullptr || !SurfaceFits()) return {};
    surfaces_.emplace_back();
    return FillSurface(LookOf(native, pixel_shader, layout), static_cast<uint32_t>(surfaces_.size()));
  }

  // Whether a moving draw may share the surface of the one before it, the last of `captures`: nothing that the surface says differs, and its values
  // follow that one's [NV: a surface's material is one record that its instances share, RTXPT Sample.cpp:1486-1515]. Constants of its own belong to
  // one draw alone, and a rigid object's rows stand behind its corners: the next draw's corners do not follow them.
  [[nodiscard]] bool MovingGoesOn(const Look& look, const Shaders& shaders, uint32_t corners, uint32_t instance_corners, std::span<const dlaa_bridge::RtCapture> captures) const {
    if (moving_surfaces_.empty() || capture_surfaces.size() != captures.size() || capture_surfaces.back() != dlaa_bridge::RT_SURFACES + moving_surfaces_.size()) return false;
    const dlaa_bridge::RtSurface& last = moving_surfaces_.back();
    const uint32_t first_instance = capture_values.back();
    return look.registers == 0 && last.registers == 0 && look.material == last.material && static_cast<uint32_t>(look.layout) == last.layout
           && look.layout != Layout::RIGID && instance_corners == last.instance_corners && moving_ring_.GoesOn(corners)
           && (shaders.instances.output ? (first_instance != dlaa_bridge::RT_NO_CORNERS && first_instance + (captures.back().vertex_count / instance_corners) == instances_)
                                        : first_instance == dlaa_bridge::RT_NO_CORNERS);
  }

  // The registers of a water's draw that is bound, at `offset` of a buffer of the caller's (rt_water.hpp), its pipeline as for WriteConstants.
  // False: its shader's constants are not known.
  bool WriteWaterConstants(ID3D11DeviceContext* native, uint32_t pixel_shader, ID3D11Buffer* target, UINT offset) {
    const Writer* const writer = WriterOf(pixel_shader);
    if (writer == nullptr || !IsWater(writer->map.form) || writer->map.registers == 0) return false;
    StreamRegisters(native, *writer, target, offset);
    return true;
  }

  // The surface of a sheet of water with `corners` corners, its registers at `offset` of `constants`; 0: no row is left. `real_water`: the game's
  // rivers mirror 2 % as well (River Mirror in Rays).
  uint32_t TakeWater(ID3D11DeviceContext* native, uint32_t pixel_shader, bool real_water, uint32_t corners, ID3D11Buffer* constants, UINT offset) {
    const Writer* const writer = WriterOf(pixel_shader);
    if (writer == nullptr || moving_surfaces_.size() >= dlaa_bridge::RT_MOVING_SURFACES) return 0;
    const uint32_t form = (real_water ? (writer->map.form & ~MATERIAL_WATER_GAME_RIVER) : writer->map.form);
    const Look look = {.writer = writer, .layout = Layout::WATER, .material = MaterialOf(native, *writer, form), .registers = writer->map.registers};
    const Draw draw = TakeMoving(look, 0, corners, false);
    const D3D11_BOX registers = {.left = offset, .top = 0, .front = 0, .right = offset + (look.registers * 16), .bottom = 1, .back = 1};
    native->CopySubresourceRegion(constants_.Get(), 0, SurfaceOf(draw.number).constants_first * 16, 0, 0, constants, 0, &registers);
    return draw.number;
  }

  // Whether the lists have no row for one more surface of what moves, with `captures` in the frame's so far. A quarter of the captures' list stays
  // free: a piece of ground or grass that finds no place there has no shadow.
  [[nodiscard]] bool MovingListsFull(size_t captures) const {
    return captures >= dlaa_bridge::RT_CAPTURES / 4 * 3 || moving_surfaces_.size() >= dlaa_bridge::RT_MOVING_SURFACES;
  }

  // Whether a moving draw with that pixel shader, whose vertex shader has `shaders`, can have a surface: `corners` corners in all; `goes_on`: it needs
  // no row in the lists, only room for its values. Without a surface it is captured as with the row off.
  [[nodiscard]] bool MovingFits(uint32_t pixel_shader, const Shaders& shaders, uint32_t corners, uint32_t instances, size_t captures, bool goes_on) {
    // A rock's material comes with a later draw, which looks for a mesh that stays.
    if (shaders.is_depth_draw || corners % instances != 0 || (corners / instances) % 3 != 0 || WriterOf(pixel_shader) == nullptr) return false;
    if ((goes_on || !MovingListsFull(captures))
        && moving_ring_.Find(corners) && (!shaders.instances.output || InstancesFit(instances))) {
      return true;
    }
    if (!std::exchange(moving_full_logged_, true)) {
      renodx::utils::log::w(std::format("[Total War] Hit materials: no room for more of what moves ({} draws with {} corners, {} captures in the frame): the others have no material (said once a scene).",
                                        moving_surfaces_.size(), moving_ring_.Taken(), captures));
    }
    return false;
  }

  // Whether a mesh that stands without its values may be captured whole for them: one whose words an instance's rows turned, under a pixel shader
  // that writes a material (without a surface in the frame its capture would bring none, and it would be asked for again).
  [[nodiscard]] bool WholeFits(const Shaders& shaders, uint32_t pixel_shader, uint32_t corners, size_t captures) {
    return !OwnCorners(shaders.layout) && captures < dlaa_bridge::RT_CAPTURES / 4 * 3 && AddedFit(corners) && WriterOf(pixel_shader) != nullptr;
  }

  // As Take, of a moving draw that fits: `corners` in the moving values, `instance_corners` of them an instance's. `goes_on`: with the last one's
  // surface, which says where the first of its draws has its values.
  Draw TakeMoving(const Look& look, uint32_t corners, uint32_t instance_corners, bool goes_on) {
    const uint32_t first_value = moving_ring_.Take(corners);
    if (!goes_on) {
      moving_surfaces_.emplace_back();
      FillSurface(look, dlaa_bridge::RT_SURFACES + static_cast<uint32_t>(moving_surfaces_.size()));
      moving_surfaces_.back().first_value = first_value;
      moving_surfaces_.back().instance_corners = instance_corners;
    }
    return {.number = dlaa_bridge::RT_SURFACES + static_cast<uint32_t>(moving_surfaces_.size()),
            .material = look.material,
            .writer = look.writer,
            .first_value = first_value};
  }

  // The surface of a rock's depth draw (`key`), for the captured mesh `mesh`: without a material until FillRock.
  Draw ReserveRock(const rt_terrain::RockKey& key, uint64_t mesh, Layout layout) {
    if (!SurfaceFits()) return {};
    surfaces_.emplace_back();
    const auto number = static_cast<uint32_t>(surfaces_.size());
    rocks_.push_back({.key = key, .mesh = mesh, .layout = layout, .number = number});
    return {.number = number};
  }

  // Whether a rock of that mesh has no material yet.
  [[nodiscard]] bool HasRock(const rt_terrain::RockKey& key) const {
    return std::ranges::any_of(rocks_, [&](const Rock& rock) { return !rock.filled && rock.key.SameMesh(key); });
  }

  // A rock's material draw, its state bound: the material and constants of the first surface reserved for that mesh with as many instances that has
  // none yet [OURS OP-281: a pass's n-th draw of a mesh is the n-th one captured]. Where none has as many, the game shared the mesh's instances out
  // otherwise in its two passes: the draw fills the open ones in their order until its instances are used up. The caller has the pipeline as for
  // WriteConstants. `*material`: theirs. The captured meshes; none: no rock is open, or the shader writes no material that the rays know.
  std::vector<uint64_t> FillRock(ID3D11DeviceContext* native, uint32_t pixel_shader, const rt_terrain::RockKey& key, uint32_t* material) {
    Writer* const writer = WriterOf(pixel_shader);
    if (writer == nullptr) return {};
    const bool joins_ground = (writer->map.form & MATERIAL_KIND) == MATERIAL_KIND_ROCK;
    auto rock = std::ranges::find_if(rocks_, [&](const Rock& open) { return !open.filled && open.key.instances == key.instances && open.key.SameMesh(key); });
    if (rock == rocks_.end()) {
      rock = rocks_.begin();
    }
    std::vector<uint64_t> meshes;
    uint32_t left = key.instances;
    while (rock != rocks_.end() && left != 0) {
      if (rock->filled || !rock->key.SameMesh(key)) {
        ++rock;
        continue;
      }
      const Draw draw = FillSurface(LookOf(native, pixel_shader, rock->layout), rock->number);
      WriteConstants(native, draw);
      *material = draw.material;
      meshes.push_back(rock->mesh);
      rock->filled = true;
      left -= std::min(left, rock->key.instances);
      if (joins_ground) {
        ++rock;
      } else {
        rock = rocks_.erase(rock);  // a finished pixel's: nothing of the ground in it
      }
    }
    return meshes;
  }

  // This frame's rocks whose targets join the ground's sums, or that no material draw came for, in the order of SetRockBlends.
  [[nodiscard]] std::vector<rt_terrain::RockKey> RockKeys() const {
    std::vector<rt_terrain::RockKey> keys;
    keys.reserve(rocks_.size());
    for (const Rock& rock : rocks_) keys.push_back(rock.key);
    return keys;
  }
  void SetRockBlends(std::span<const uint32_t> blends) {
    for (size_t rock = 0; rock < blends.size(); ++rock) surfaces_[rocks_[rock].number - 1].rock_blends = blends[rock];
  }

  // `held` drawn with `material` now: false, one of its textures is gone already.
  [[nodiscard]] bool Hold(Held* held, uint32_t material) const {
    if (std::ranges::find(held->materials, material) != held->materials.end()) return true;
    held->materials.push_back(material);
    return KeepAll(material);
  }

  [[nodiscard]] uint32_t MaterialOfWord(uint32_t word) const { return surfaces_[(word & dlaa_bridge::RT_SURFACE_NUMBER) - 1].material; }

  // Holds the material's textures: false, one of them is gone.
  [[nodiscard]] bool KeepAll(uint32_t material) const {
    if (material >= records_.size()) return true;
    bool kept = true;
    for (const uint32_t texture : records_[material].textures) {
      if (const uint32_t id = texture & MATERIAL_TEXTURE_NUMBER; id != HIT_TEXTURE_NONE && id != MATERIAL_TEXTURE_NUMBER) {
        kept = hit_textures::pages.Keep(id) && kept;
      }
    }
    return kept;
  }

  // Of a see-through layer's draw, the `number`th of its frame: its corners' values start at `first_value`, `instance_corners` an instance.
  [[nodiscard]] static dlaa_bridge::RtSurface LayerSurface(const Look& look, uint32_t number, uint32_t first_value, uint32_t instance_corners) {
    return {.material = look.material,
            .constants_first = (dlaa_bridge::RT_LAYER_CONSTANTS_FIRST / 16) + (number * dlaa_bridge::RT_SURFACE_REGISTERS),
            .registers = look.registers,
            .places_row = look.writer->places_row,
            .layout = static_cast<uint32_t>(look.layout),
            .first_value = first_value,
            .instance_corners = instance_corners};
  }

  // Streams the draw's constants out, and copies those of the frame that no draw of it has brought yet. The game's topology is a point
  // list already, no pixel shader is bound; the shaders and the stream output are left to the caller to put back.
  void WriteConstants(ID3D11DeviceContext* native, const Draw& draw) {
    if (draw.writer != nullptr) WriteConstants(native, *draw.writer, SurfaceOf(draw.number));  // null: none, or a rock's until its material draw
  }
  void WriteConstants(ID3D11DeviceContext* native, const Writer& writer, const dlaa_bridge::RtSurface& surface) {
    const Map& map = writer.map;
    if (surface.registers != 0) {
      StreamRegisters(native, writer, constants_.Get(), surface.constants_first * 16);
    }
    if ((frame_written_ & OWN_VALUES_WRITTEN) == 0) {
      frame_written_ |= OWN_VALUES_WRITTEN;
      // From the rows themselves, once every frame, also where one is 0: the buffer that grass_fade.hpp binds keeps the last other value while the row
      // stands at 100 %.
      const std::array<float, 2> own = {grass_fade.load(std::memory_order_relaxed), leaf_light.load(std::memory_order_relaxed)};
      static_assert(dlaa_bridge::RT_FRAME_LEAF_LIGHT == dlaa_bridge::RT_FRAME_GRASS_FADE + 1);
      constexpr UINT LEFT = dlaa_bridge::RT_FRAME_CONSTANTS_FIRST + (dlaa_bridge::RT_FRAME_GRASS_FADE * 4);
      constexpr D3D11_BOX BYTES = {.left = LEFT, .top = 0, .front = 0, .right = LEFT + sizeof(own), .bottom = 1, .back = 1};
      native->SOSetTargets(0, nullptr, nullptr);
      native->UpdateSubresource(constants_.Get(), 0, &BYTES, own.data(), 0, 0);
    }
    if ((frame_written_ & ALL_FRAME_VALUES) == ALL_FRAME_VALUES) return;
    for (size_t index = 0; index < FRAME_CONSTANTS.size(); ++index) {
      const auto& [constant, word, words] = FRAME_CONSTANTS[index];
      const auto& [slot, offset] = map.constants[static_cast<size_t>(constant)];
      if ((frame_written_ & (1u << index)) != 0 || slot == NO_SLOT) continue;
      BoundConstants<1> from;
      if (context1_) {
        context1_->PSGetConstantBuffers1(slot, 1, from.buffers.data(), from.first.data(), from.count.data());
      } else {
        native->PSGetConstantBuffers(slot, 1, from.buffers.data());
      }
      if (from.buffers[0] == nullptr) continue;
      D3D11_BUFFER_DESC desc = {};
      from.buffers[0]->GetDesc(&desc);
      const UINT left = (from.first[0] * 16) + offset;
      if (left + (words * 4) > desc.ByteWidth) continue;
      native->SOSetTargets(0, nullptr, nullptr);
      const D3D11_BOX bytes = {.left = left, .top = 0, .front = 0, .right = left + (words * 4), .bottom = 1, .back = 1};
      native->CopySubresourceRegion(constants_.Get(), 0, dlaa_bridge::RT_FRAME_CONSTANTS_FIRST + (word * 4), 0, 0, from.buffers[0], 0, &bytes);
      frame_written_ |= 1u << index;
    }
  }

  [[nodiscard]] dlaa_bridge::MaterialRequest Request() const {
    if (!on_) return {};
    // Nothing placed or moving this frame: the number alone says that the row is on.
    if (surfaces_.empty() && moving_surfaces_.empty()) return {.values_generation = values_generation_, .ground = ground_};
    return {.vertex_values = handles_[0],
            .instance_values = handles_[1],
            .constants = handles_[2],
            .values_generation = values_generation_,
            .material_generation = material_generation_,
            .materials = records_,
            .places = place_rows_,
            .surfaces = surfaces_,
            .moving_values = handles_[3],
            .moving_surfaces = moving_surfaces_,
            .capture_surfaces = capture_surfaces,
            .capture_values = capture_values,
            .added_corners = added_corners,
            .ground = ground_};
  }

  // Beside a late request, for the see-through layers' surfaces: the lists alone, the buffers are those of the frame's trace.
  [[nodiscard]] dlaa_bridge::MaterialRequest LayerRequest() const {
    return {.values_generation = values_generation_, .material_generation = material_generation_, .materials = records_, .places = place_rows_};
  }

  // As the frame's captures (Shared::rt_capture_surfaces, rt_capture_values).
  std::vector<uint32_t> capture_surfaces;
  std::vector<uint32_t> capture_values;
  // The meshes that stand and got their values beside a draw of this frame.
  std::vector<dlaa_bridge::RtAddedCorners> added_corners;

 private:
  struct Rock {
    rt_terrain::RockKey key;
    uint64_t mesh = 0;  // rt_core.hpp Runtime::known's key
    Layout layout = Layout::NONE;
    uint32_t number = 0;  // its surface's
    bool filled = false;
  };
  template <size_t N>
  struct BoundConstants {
    std::array<ID3D11Buffer*, N> buffers = {};
    std::array<UINT, N> first = {};
    std::array<UINT, N> count = {};

    BoundConstants() = default;
    BoundConstants(const BoundConstants&) = delete;
    BoundConstants& operator=(const BoundConstants&) = delete;
    ~BoundConstants() {
      for (ID3D11Buffer* buffer : buffers) {
        if (buffer != nullptr) {
          buffer->Release();
        }
      }
    }
  };
  struct RecordHash {
    size_t operator()(const dlaa_bridge::RtMaterial& record) const {
      std::array<uint64_t, sizeof(record) / 8> words;
      std::memcpy(words.data(), &record, sizeof(record));
      uint64_t hash = 0;
      for (const uint64_t word : words) {
        hash = (hash ^ word) * 0x9E3779B97F4A7C15ull;
        hash ^= hash >> 32;
      }
      return static_cast<size_t>(hash);
    }
  };
  struct RecordEqual {
    bool operator()(const dlaa_bridge::RtMaterial& a, const dlaa_bridge::RtMaterial& b) const { return std::memcmp(&a, &b, sizeof(a)) == 0; }
  };
  static constexpr uint32_t ALL_FRAME_VALUES = (1u << FRAME_CONSTANTS.size()) - 1u;
  static constexpr uint32_t OWN_VALUES_WRITTEN = 1u << 31;  // in frame_written_ beside them
  // MATERIAL_MAP_*: the first 34 roles, then these.
  static constexpr std::array<Role, 4> LAST_MAPS = {Role::TERRAIN_MIDDLE_COLOUR, Role::TERRAIN_MIDDLE_NORMAL, Role::TERRAIN_NEAR_COLOUR, Role::TERRAIN_FAR_DIFFUSE};

  static constexpr Role RoleOf(size_t map) { return map < MATERIAL_MAP_MIDDLE_COLOUR ? static_cast<Role>(map) : LAST_MAPS[map - MATERIAL_MAP_MIDDLE_COLOUR]; }

  // PackMaterialTexture's: 0 for a view that is no array's.
  static uint32_t LayersOf(ID3D11ShaderResourceView* view) {
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
    view->GetDesc(&desc);
    if (desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2DARRAY) return 0;
    // To the texture's end where the view says "all" (-1).
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    view->GetResource(resource.GetAddressOf());
    if (FAILED(resource.As(&texture))) return 0;
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture->GetDesc(&texture_desc);
    return std::min(desc.Texture2DArray.ArraySize, texture_desc.ArraySize - desc.Texture2DArray.FirstArraySlice);
  }

  void GetVertexConstants(ID3D11DeviceContext* native, BoundConstants<9>* bound) const {
    if (context1_) {
      context1_->VSGetConstantBuffers1(0, 9, bound->buffers.data(), bound->first.data(), bound->count.data());
    } else {
      native->VSGetConstantBuffers(0, 9, bound->buffers.data());
    }
  }

  // Whole buffers, as this game binds them, through the call that does not need the offsets.
  template <size_t N>
  void SetVertexConstants(ID3D11DeviceContext* native, UINT slot, const BoundConstants<N>& bound) const {
    if (context1_ && std::ranges::any_of(bound.first, [](UINT first) { return first != 0; })) {
      context1_->VSSetConstantBuffers1(slot, N, bound.buffers.data(), bound.first.data(), bound.count.data());
    } else {
      native->VSSetConstantBuffers(slot, N, bound.buffers.data());
    }
  }

  static bool IsWater(uint32_t form) { return (form & MATERIAL_KIND) == MATERIAL_KIND_WATER; }

  // [OURS OP-288: D3D11 keeps a draw's constants on the card, and a copy out of them stands between two draws: 140 such copies took
  // 1.24 ms. Remix has D3D9's in its own memory (dxvk-remix d3d9_state.h:289).]
  void StreamRegisters(ID3D11DeviceContext* native, const Writer& writer, ID3D11Buffer* target, UINT offset) {
    const Map& map = writer.map;
    BoundConstants<9> game;
    GetVertexConstants(native, &game);
    for (uint32_t index = 0; index < map.range_count; ++index) {
      BoundConstants<1> range;
      if (context1_) {
        context1_->PSGetConstantBuffers1(map.ranges[index].slot, 1, range.buffers.data(), range.first.data(), range.count.data());
      } else {
        native->PSGetConstantBuffers(map.ranges[index].slot, 1, range.buffers.data());
      }
      SetVertexConstants(native, index, range);
    }
    native->VSSetConstantBuffers(8, 1, writer.points.GetAddressOf());
    native->VSSetShader(constants_shader_.shader.Get(), nullptr, 0);
    native->GSSetShader(constants_shader_.output.Get(), nullptr, 0);
    native->SOSetTargets(1, &target, &offset);
    native->Draw(map.registers, 0);
    SetVertexConstants(native, 0, game);
  }

  // The four shared buffers.
  void ForgetValues() {
    vertex_values_.Reset();
    instance_values_.Reset();
    constants_.Reset();
    moving_values_.Reset();
    ground_constants_ = ~0u;  // the next buffer's bytes are not known
  }

  // The shaders once a device, the shared buffers again after Begin let them go. False: one could not be made, said once, the rays go on without
  // materials.
  bool Prepare(ID3D11Device* device) {
    const bool has_shaders = device_.Get() == device;
    if (has_shaders && (constants_ || !constants_shader_.output)) return static_cast<bool>(constants_shader_.output);
    if (!has_shaders) {
      ForgetDevice();
      device_ = device;
      ComPtr<ID3D11DeviceContext> context;
      device->GetImmediateContext(context.GetAddressOf());
      context.As(&context1_);
    }
    HRESULT failure = S_OK;
    const auto share = [&](UINT bytes, ComPtr<ID3D11Buffer>* buffer, uint64_t* shared) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE,
                                      .MiscFlags = D3D11_RESOURCE_MISC_SHARED};
      ComPtr<IDXGIResource> resource;
      HANDLE handle = nullptr;
      if (SUCCEEDED(failure)) failure = device->CreateBuffer(&desc, nullptr, buffer->GetAddressOf());
      if (SUCCEEDED(failure)) failure = buffer->As(&resource);
      if (SUCCEEDED(failure)) failure = resource->GetSharedHandle(&handle);
      *shared = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
    };
    const auto stream = [&](std::span<const uint8_t> code, std::span<const D3D11_SO_DECLARATION_ENTRY> entries, std::span<const UINT> strides, Streamed* made) {
      if (code.empty()) return;
      if (SUCCEEDED(failure)) failure = device->CreateVertexShader(code.data(), code.size(), nullptr, made->shader.GetAddressOf());
      if (SUCCEEDED(failure)) {
        failure = device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), static_cast<UINT>(entries.size()), strides.data(),
                                                               static_cast<UINT>(strides.size()), D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made->output.GetAddressOf());
      }
    };
    share(dlaa_bridge::RT_VERTEX_VALUES * dlaa_bridge::RT_VERTEX_VALUE_BYTES, &vertex_values_, &handles_[0]);
    share(dlaa_bridge::RT_INSTANCE_VALUES * dlaa_bridge::RT_INSTANCE_VALUE_BYTES, &instance_values_, &handles_[1]);
    share(dlaa_bridge::RT_MATERIAL_CONSTANT_BYTES + (layers_ ? dlaa_bridge::RT_LAYER_DRAWS * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES : 0u), &constants_, &handles_[2]);
    share(dlaa_bridge::RT_MOVING_VALUES * dlaa_bridge::RT_VERTEX_VALUE_BYTES, &moving_values_, &handles_[3]);
    ++values_generation_;
    if (has_shaders && SUCCEEDED(failure)) return true;
    // Each version's first output is what the one without the values writes (rt_core.hpp PrepareDevice).
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 3> CORNER = {{
        {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 0, .ComponentCount = 4, .OutputSlot = 1},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 1, .ComponentCount = 4, .OutputSlot = 1},
    }};
    constexpr std::array<UINT, 2> CORNER_STRIDES = {16, dlaa_bridge::RT_VERTEX_VALUE_BYTES};
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 8> ROWS = {{
        {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 4},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 4},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 0, .ComponentCount = 4, .OutputSlot = 1},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 1, .ComponentCount = 4, .OutputSlot = 1},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 2, .ComponentCount = 4, .OutputSlot = 1},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 3, .ComponentCount = 4, .OutputSlot = 1},
    }};
    constexpr std::array<UINT, 2> ROWS_STRIDES = {64, dlaa_bridge::RT_INSTANCE_VALUE_BYTES};
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 4> INSTANCE = {{
        {.SemanticName = "RT_VALUES", .SemanticIndex = 0, .ComponentCount = 4},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 1, .ComponentCount = 4},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 2, .ComponentCount = 4},
        {.SemanticName = "RT_VALUES", .SemanticIndex = 3, .ComponentCount = 4},
    }};
    constexpr std::array<UINT, 1> INSTANCE_STRIDE = {dlaa_bridge::RT_INSTANCE_VALUE_BYTES};
    for (const ValuesShaders& values : values_) {
      Shaders& made = shaders_[values.hash];
      made.layout = values.layout;
      made.is_depth_draw = values.is_depth_draw;
      stream(values.capture, CORNER, CORNER_STRIDES, &made.capture);
      stream(values.cut_out, CORNER, CORNER_STRIDES, &made.cut_out);
      stream(values.rest[0], CORNER, CORNER_STRIDES, &made.rest[0]);
      stream(values.rest[1], CORNER, CORNER_STRIDES, &made.rest[1]);
      stream(values.rows, ROWS, ROWS_STRIDES, &made.rows);
      stream(values.upright_rows, ROWS, ROWS_STRIDES, &made.upright_rows);
      if (layers_ && !values.drawn.empty()) {
        stream(values.drawn, CORNER, CORNER_STRIDES, &made.drawn);
        stream(values.rows, INSTANCE, INSTANCE_STRIDE, &made.drawn_instances);
      }
      if (values.layout == Layout::RIGID) {
        made.instances = made.rows;
      } else if (!values.capture.empty()) {
        stream(values.rows, INSTANCE, INSTANCE_STRIDE, &made.instances);
      }
    }
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 1> REGISTER = {{{.SemanticName = "RT_CONSTANT", .SemanticIndex = 0, .ComponentCount = 4}}};
    constexpr std::array<UINT, 1> REGISTER_STRIDE = {16};
    stream(constants_code_, REGISTER, REGISTER_STRIDE, &constants_shader_);
    if (FAILED(failure)) {
      constants_shader_ = {};
      ForgetValues();
      renodx::utils::log::w(std::format("[Total War] Hit materials: a shared buffer or a stream output could not be made (0x{:08X}): the rays go on without them.",
                                        static_cast<uint32_t>(failure)));
    }
    return SUCCEEDED(failure);
  }

  // The pixel shader's map with its row of places and its points, made at its first draw.
  Writer* WriterOf(uint32_t pixel_shader) {
    const auto [entry, added] = writers_.try_emplace(pixel_shader);
    if (!added) return entry->second.get();
    const auto listed = FindMap(pixel_shader);
    const auto map = listed ? listed : FindUnlistedMap(pixel_shader);
    // Terrain, sky and decals have no material of their own here, nor has a water that is not in the rays' scene (rt_material_form_table.hpp).
    if (!map || (listed && LayoutOf(map->family) == Layout::NONE && !IsWater(map->form))) return nullptr;
    auto writer = std::make_unique<Writer>(Writer{.map = *map, .listed = listed.has_value()});
    std::array<uint8_t, dlaa_bridge::RT_CONSTANT_ROW_BYTES> places;
    places.fill(NO_PLACE);
    std::ranges::copy(map->places, places.begin());
    const auto row = std::ranges::find(place_rows_, places);
    writer->places_row = static_cast<uint32_t>(row - place_rows_.begin());
    if (row == place_rows_.end()) {
      if (place_rows_.size() >= dlaa_bridge::RT_CONSTANT_ROWS) return nullptr;
      place_rows_.push_back(places);
    }
    for (size_t index = 0; index < MATERIAL_MAPS; ++index) {
      const auto role = static_cast<size_t>(RoleOf(index));
      if (map->textures[role] == NO_SLOT) continue;
      writer->views = std::max(writer->views, map->textures[role] + 1u);
      if (map->samplers[role] != NO_SLOT) {
        writer->samplers = std::max(writer->samplers, map->samplers[role] + 1u);
      }
    }
    if (map->registers != 0) {
      std::array<std::array<uint32_t, 4>, dlaa_bridge::RT_SURFACE_REGISTERS> points = {};
      uint32_t point = 0;
      for (uint32_t range = 0; range < map->range_count; ++range) {
        for (uint32_t index = 0; index < map->ranges[range].count; ++index) points[point++] = {range, map->ranges[range].first + index};
      }
      const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(points), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = points.data()};
      if (FAILED(device_->CreateBuffer(&desc, &data, writer->points.GetAddressOf()))) return nullptr;
    }
    entry->second = std::move(writer);
    return entry->second.get();
  }

  [[nodiscard]] bool SurfaceFits() {
    if (surfaces_.size() < dlaa_bridge::RT_SURFACES) return true;
    if (!std::exchange(surfaces_full_logged_, true)) {
      renodx::utils::log::w(std::format("[Total War] Hit materials: more than {} placed draws in one frame: the others have no material this frame.", dlaa_bridge::RT_SURFACES));
    }
    return false;
  }

  [[nodiscard]] dlaa_bridge::RtSurface& SurfaceOf(uint32_t number) {
    return number > dlaa_bridge::RT_SURFACES ? moving_surfaces_[number - dlaa_bridge::RT_SURFACES - 1] : surfaces_[number - 1];
  }

  Draw FillSurface(const Look& look, uint32_t number) {
    SurfaceOf(number) = {.material = look.material,
                         .constants_first = (number - 1) * dlaa_bridge::RT_SURFACE_REGISTERS,
                         .registers = look.registers,
                         .places_row = look.writer->places_row,
                         .layout = static_cast<uint32_t>(look.layout)};
    return {.number = number, .material = look.material, .writer = look.writer};
  }

  // The number of the material that `writer`'s bound textures make under `form`: MATERIAL_KIND_FLOOR has its colour map alone.
  uint32_t MaterialOf(ID3D11DeviceContext* native, const Writer& writer, uint32_t form) {
    if (records_.empty()) {
      records_.reserve(dlaa_bridge::RT_MATERIALS);
      records_.push_back({.textures = {MATERIAL_TEXTURE_NUMBER}});  // 0: a full table's, the floor without a colour map
    }
    std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
    std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
    if (writer.views != 0) native->PSGetShaderResources(0, writer.views, views.data());
    if (writer.samplers != 0) native->PSGetSamplers(0, writer.samplers, samplers.data());
    dlaa_bridge::RtMaterial record = {.form = form};
    const bool floor = (form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR;
    for (size_t index = 0; index < ((corners_alone_ || IsWater(form)) ? 0u : (floor ? 1u : MATERIAL_MAPS)); ++index) {
      const auto role = static_cast<size_t>(RoleOf(index));
      const uint8_t slot = writer.map.textures[role];
      if (slot == NO_SLOT || views[slot] == nullptr) {
        // 0 is an empty slot, which a hit reads as the game does: black. A floor whose shader has no colour map keeps the colour of a hit
        // without textures (rt_material.hlsli MaterialMissing).
        if (floor && slot == NO_SLOT) {
          record.textures[index] = MATERIAL_TEXTURE_NUMBER;
        }
        continue;
      }
      const bool cuts = (form & MATERIAL_CUTS) != 0
                        && (index == MATERIAL_MAP_DIFFUSE || index == MATERIAL_MAP_ALPHA_MASK || index == MATERIAL_MAP_ALPHA || index == MATERIAL_MAP_DISSOLVE
                            || index == MATERIAL_MAP_BURNT);
      const uint32_t id = hit_textures::pages.Use(views[slot], cuts ? hit_textures::DEFINE_KEEP_TOP : 0u);
      if (cuts && index == MATERIAL_MAP_DIFFUSE) {
        D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
        views[slot]->GetDesc(&view_desc);
        if (view_desc.Format == DXGI_FORMAT_BC1_UNORM || view_desc.Format == DXGI_FORMAT_BC1_UNORM_SRGB) record.form |= MATERIAL_BLACK_HOLES;
      }
      D3D11_SAMPLER_DESC sampler = {};
      if (const uint8_t sampler_slot = writer.map.samplers[role]; sampler_slot != NO_SLOT && samplers[sampler_slot] != nullptr) {
        samplers[sampler_slot]->GetDesc(&sampler);
        if ((sampler.AddressU == D3D11_TEXTURE_ADDRESS_BORDER) != (sampler.AddressV == D3D11_TEXTURE_ADDRESS_BORDER) && !std::exchange(border_logged_, true)) {
          renodx::utils::log::w(std::format("[Total War] Hit materials: map {} of a material (form 0x{:X}) has a border on one axis alone: the rays clamp it there (said once).",
                                            index, form));
        }
      }
      const uint32_t layers = (index == MATERIAL_MAP_DECAL_DIFFUSES || index == MATERIAL_MAP_DECAL_NORMALS) ? LayersOf(views[slot]) : 0u;
      record.textures[index] = PackMaterialTexture(id != HIT_TEXTURE_NONE ? id : MATERIAL_TEXTURE_NUMBER, static_cast<uint32_t>(sampler.AddressU),
                                                   static_cast<uint32_t>(sampler.AddressV), layers);
    }
    for (auto* view : views) {
      if (view != nullptr) view->Release();
    }
    for (auto* sampler : samplers) {
      if (sampler != nullptr) sampler->Release();
    }
    if (const auto known = numbers_.find(record); known != numbers_.end()) return known->second;
    if (records_.size() >= dlaa_bridge::RT_MATERIALS) {
      if (!std::exchange(full_logged_, true)) {
        renodx::utils::log::w(std::format("[Total War] Hit materials: more than {} materials in one scene: the others have the colour of a hit without textures.", dlaa_bridge::RT_MATERIALS));
      }
      return 0;
    }
    // What a material reads together rises together [NV: dxvk-remix rtx_texture_manager.cpp:1103-1108]: with its colour map; a blend of
    // textures has none, there with its first layer.
    const auto number_of = [&record](size_t map) { return record.textures[map] & MATERIAL_TEXTURE_NUMBER; };
    const auto there = [&](size_t map) { return number_of(map) != HIT_TEXTURE_NONE && number_of(map) != MATERIAL_TEXTURE_NUMBER; };
    size_t lead = MATERIAL_MAP_DIFFUSE;
    if ((form & MATERIAL_KIND) == MATERIAL_KIND_BLEND) {
      lead = MATERIAL_MAP_BLEND_0;
      while (lead < MATERIAL_MAP_BLEND_0 + 7 && !there(lead)) {
        ++lead;
      }
    }
    for (size_t index = 0; index < MATERIAL_MAPS && there(lead); ++index) {
      if (index != lead && there(index)) {
        hit_textures::pages.Relate(number_of(lead), number_of(index));
      }
    }
    const auto number = static_cast<uint32_t>(records_.size());
    records_.push_back(record);
    numbers_.emplace(record, number);
    return number;
  }

  std::span<const ValuesShaders> values_;
  std::span<const uint8_t> constants_code_;
  bool layers_ = false;
  bool on_ = false;
  bool stale_ = false;  // off by the player in this scene: it comes in anew with the materials (Begin)
  uint32_t helper_ = 0;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext1> context1_;
  ComPtr<ID3D11Buffer> vertex_values_;    // RT_VERTEX_VALUES corners of a frame's new meshes
  ComPtr<ID3D11Buffer> instance_values_;  // RT_INSTANCE_VALUES instances of a frame's draws
  ComPtr<ID3D11Buffer> constants_;        // a surface's registers each, then RT_FRAME_*
  ComPtr<ID3D11Buffer> moving_values_;    // RT_MOVING_VALUES corners of a frame's moving draws
  std::array<uint64_t, 4> handles_ = {};
  uint32_t values_generation_ = 0;
  bool corners_alone_ = false;  // Begin
  Streamed constants_shader_;
  std::unordered_map<uint32_t, Shaders> shaders_;  // by the game's vertex shader
  std::unordered_map<uint32_t, std::unique_ptr<Writer>> writers_;  // by the game's pixel shader; null: it has no material
  std::vector<std::array<uint8_t, dlaa_bridge::RT_CONSTANT_ROW_BYTES>> place_rows_;
  std::vector<dlaa_bridge::RtMaterial> records_;
  std::unordered_map<dlaa_bridge::RtMaterial, uint32_t, RecordHash, RecordEqual> numbers_;
  uint32_t material_generation_ = 1;
  bool full_logged_ = false;
  bool border_logged_ = false;
  bool ground_map_logged_ = false;
  bool surfaces_full_logged_ = false;
  bool moving_full_logged_ = false;
  std::vector<dlaa_bridge::RtSurface> surfaces_;
  std::vector<dlaa_bridge::RtSurface> moving_surfaces_;
  std::vector<Rock> rocks_;  // this frame's, by their depth draws
  uint32_t corners_ = 0;
  MovingValueRing moving_ring_;
  uint32_t instances_ = 0;
  uint32_t frame_written_ = 0;
  dlaa_bridge::GroundRequest ground_;  // this frame's
  std::array<ComPtr<ID3D11Texture2D>, dlaa_bridge::RT_GROUND_SUMS> ground_sums_;  // its textures until the request is through
  uint32_t ground_size_ = 0;
  uint32_t ground_constants_ = ~0u;  // which of the ground's buffers stand in constants_ (a bit each), or may
};

// rt_core.hpp's runtime.mutex held for every call but Install and Uninstall.
static Surfaces surfaces;

}  // namespace twattila::rt_material
