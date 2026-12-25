/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/frame_trace.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/rt_light_match.h"
#include "./constant_mirror.hpp"
#include "./create_failed.hpp"

// Torch and Lamp Shadows (Experimental): the lamps that have a shadow in the game get a ray-traced one. The game gives such
// a lamp squares in a shadow atlas (a point light one a face), and one of eight mask passes writes each square's shadow into
// its slice and channel of the lighting's mask (1 = shadow; the tiled lighting takes the lamp's light times 1 - it). Here:
// - NoteLights reads the lamps out of the light list the game has just built (particle_counts.hpp OnLightList), picks as
//   many as the row says and hands them to the helper (rt_core AddLocalLight: one ray a lamp and pixel [NV: NRD README:944,
//   each light its own visibility; KickstartRT Shadows_rt.hlsli TraceShadowRay]); the next frame's trace takes them;
// - TakeCaster lets the casters of those lamps' squares into the ray scene (ray_tracing.hpp SceneDraw: people and things out
//   of the main view, which no G-buffer draw holds), each once a frame, and notes which squares were drawn whole;
// - Apply writes the rays' answer into each lamp's slice and channel before the lighting (torch_shadows_apply).
// Colour, reach, cone and strength stay the game's, no game shader is replaced, and wherever a rule below does not hold the
// game's own shadow stays: the lamp not traced or moved more than 0.25 m since, a square not drawn whole this frame, a surface
// turned away from the lamp. Only under Ray Reconstruction: the raw bits have no other denoiser yet.
namespace rysesonofrome::torch_shadows {

using Microsoft::WRL::ComPtr;

// A lamp for the helper: its place and reach (world metres), its colour.
struct SentLamp {
  std::array<float, 4> place_reach;
  std::array<float, 4> colour;
};

// What the helper traced this frame, for Apply.
struct Traced {
  ID3D11ShaderResourceView* positions = nullptr;  // where its rays started: world metres, w the distance from the camera
  ID3D11ShaderResourceView* lit_bits = nullptr;   // rt_local_lights.hlsli's t42
  ID3D11Buffer* light_list = nullptr;             // and its b9
  std::vector<std::array<float, 4>> lamps;        // the list's places and reaches, in its order
  std::array<UINT, 2> render_size = {};
};

namespace internal {

// The game's light list entry (cs 0x897232B5's t32; 0x52C5E001.cs_5_0.hlsl).
struct LightEntry {
  uint32_t type;
  uint32_t face;
  uint32_t mask_slice;
  uint32_t padding;
  std::array<float, 4> place_reach;
  float bulb_size;  // where the light starts to fall off
  float attenuation;
  std::array<float, 2> shadow_parameters;
  std::array<std::array<float, 4>, 3> clip_volume;
  std::array<float, 4> colour;
  std::array<std::array<float, 4>, 4> projector;
  std::array<std::array<float, 4>, 4> shadow;  // world to the atlas, 0-1 over all of it
  std::array<float, 4> mask_channel;           // one of them 1
};
static_assert(sizeof(LightEntry) == 256);

constexpr uint32_t PROJECTOR = 6;         // reads the mask while shadow_parameters[0] > 0
constexpr uint32_t POINT_LIGHT_FACE = 7;  // always does: up to six entries make one lamp
constexpr uint32_t FACES = 6;
constexpr uint32_t MAX_SLICES = 8;
constexpr uint32_t MAX_TRACED = 128;  // rt_local_lights.hlsli's list
constexpr uint32_t NO_RECORD = 0xFFFFFFFFu;
constexpr uint32_t FACE_TRACED = 0x80000000u;
constexpr uint32_t NO_PLACE = 0xFFFFFFFFu;

// The eight mask passes of the lamps: each reads the atlas at t1.
constexpr std::array<uint32_t, 8> MASK_PASSES = {0x10C1DA12, 0x1FC92926, 0x2E636F6E, 0x43E7548F, 0x5E520660, 0x810AB502, 0x820430E1, 0xA68CD7A7};
constexpr uint32_t CLEARING_VERTEX_SHADER = 0x79D5C79D;  // a square's first draw: a rectangle at the far depth

// [OURS: rt_core ends at 22.8 million corners a frame for characters and casters (three quarters of its 29 Mi); the lamps'
// casters stop before it, so the sun's still fit.]
constexpr uint64_t MOST_CORNERS = 20'000'000;
// [OURS: the helper takes one size for all lamps; the cap until a recording shows real ones.]
constexpr float LARGEST_LAMP = 0.25f;
// The helper's rays end 2 cm before a lamp (rt_scene.hlsli VisibilityReach, NVIDIA's: RTXDI RAB_VisibilityTest.hlsli:25), so
// what stands near the flame, a fire basket's bars or the arm that holds a torch, casts its shadow as in the game's map.
// [OURS: a chosen lamp stays until another is this much stronger, or the list's last ones swap between ray and map while
// the camera moves.]
constexpr float STAYS = 1.2f;

struct Face {
  uint32_t mask_place = NO_PLACE;       // slice x 4 + channel
  std::array<float, 2> middle = {};     // of its square, 0-1 over the atlas
};

struct Lamp {
  uint32_t type = 0;
  std::array<float, 4> place_reach = {};
  std::array<float, 4> colour = {};
  float bulb_size = 0.f;
  std::array<std::array<float, 4>, 3> clip_volume = {};
  std::array<std::array<float, 4>, 4> projector = {};
  std::array<Face, FACES> faces = {};
};

// torch_shadows_apply's LampRecord.
struct Record {
  std::array<float, 4> place_reach;
  std::array<std::array<float, 4>, 3> clip_rows;
  std::array<std::array<float, 4>, 3> projector_rows;
  uint32_t type;
  uint32_t next;
  std::array<uint32_t, FACES> faces;
};
static_assert(sizeof(Record) == 144);

// torch_shadows_apply's b1.
struct RecordConstants {
  std::array<uint32_t, MAX_TRACED> first_records;
  std::array<uint32_t, 2> render_size;
  std::array<uint32_t, 2> padding;
};

// A viewport the atlas was drawn through this frame.
struct Square {
  uint64_t atlas = 0;
  std::array<float, 2> atlas_size = {};
  std::array<float, 4> rect = {};  // left, top, width, height in texels
  bool wanted = false;             // holds a face of a lamp the last frame chose
  bool whole = true;               // every caster drawn into it is in the ray scene

  // Whether `middle` (0-1 over the atlas) lies in it.
  [[nodiscard]] bool Holds(const std::array<float, 2>& middle) const {
    const float x = (middle[0] * atlas_size[0]) - rect[0];
    const float y = (middle[1] * atlas_size[1]) - rect[1];
    return x >= 0.f && y >= 0.f && x < rect[2] && y < rect[3];
  }
};

// A lamp's face whose map was drawn with every caster in the ray scene.
struct WholeFace {
  std::array<float, 4> place_reach;
  uint32_t type;
  uint32_t face;
};

struct State {
  std::shared_mutex mutex;
  std::vector<Lamp> lamps;                          // this frame's chosen ones
  bool lamps_noted = false;                         // NoteLights ran this frame
  std::vector<std::array<float, 2>> last_middles;   // the last frame's lamps' squares
  std::vector<std::array<float, 4>> last_chosen;    // and their places and reaches
  std::vector<WholeFace> last_whole;                // the last frame's faces the rays held whole
  bool row_takes_all = false;                       // the last list's shadowed lamps all fit the row
  float lamp_size = 0.f;                            // LampSize's last
  size_t shadowed_lamps = 0;                        // the last list's, chosen or not
  size_t most_lamps = 0;                            // logged again above it
  bool past_row_logged = false;
  std::vector<uint64_t> atlases;                    // what the mask passes read this frame
  std::vector<uint64_t> last_atlases;
  std::vector<Square> squares;
  std::unordered_set<uint64_t> taken;               // this frame's casters, by TakeOnce's key
  uint64_t corners = 0;                             // let into the ray scene this frame
  // The caster let in last, until the next draw shows whether rt_core had room for it (Settle).
  struct Asked {
    uint64_t key = 0;  // TakeOnce's (0: none)
    uint64_t corners = 0;
    uint64_t atlas = 0;  // its square (0: a sun map's)
    std::array<float, 4> rect = {};
    uint32_t scene_corners = 0;  // rt_core's count before it
  };
  std::optional<Asked> asked;
  uint32_t scene_corners = 0;  // rt_core's count as Settle last had it
};
static State state;
// The row's lamps while everything it needs runs, else 0 (SetLamps): what is the lamps' returns at once at 0.
static std::atomic_uint32_t wanted_lamps = 0;
// The shadow maps' casters go into the ray scene once a frame (SetLamps); off, the sun's go in once a map.
static std::atomic_bool takes_casters = false;
static std::atomic_bool caster_asked = false;  // State::asked is set

// The draw being captured (OnDraw notes it before rt_core's capture asks SceneDraw, on the same thread).
struct DrawRange {
  uint32_t corners = 0;
  uint32_t instances = 0;
  uint32_t first = 0;
  int32_t vertex_offset = 0;
  uint32_t first_instance = 0;
};
static thread_local std::optional<DrawRange> current_draw;

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11Buffer> records;
  ComPtr<ID3D11ShaderResourceView> records_srv;
  ComPtr<ID3D11Buffer> record_constants;
  std::array<ComPtr<ID3D11Buffer>, 2> pass_constants;  // lit, dark
  std::array<ComPtr<ID3D11BlendState>, 2> blends;      // the mask x (1 - it), the larger of the two
  ComPtr<ID3D11RasterizerState> no_cull;
  ComPtr<ID3D11Resource> mask;  // the shadow mask array the targets are of
  std::array<ComPtr<ID3D11RenderTargetView>, MAX_SLICES> mask_targets;
  bool failed = false;
};
static Objects objects;

inline bool Create(ID3D11Device* device) {
  if (objects.device.Get() == device) return !objects.failed;
  objects = {};
  objects.device = device;
  const D3D11_BUFFER_DESC records_desc = {
      .ByteWidth = MAX_TRACED * sizeof(Record),
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
      .StructureByteStride = sizeof(Record),
  };
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(RecordConstants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC pass_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  constexpr std::array<uint32_t, 4> LIT_PASS = {0};
  constexpr std::array<uint32_t, 4> DARK_PASS = {1};
  const D3D11_SUBRESOURCE_DATA lit_data = {.pSysMem = LIT_PASS.data()};
  const D3D11_SUBRESOURCE_DATA dark_data = {.pSysMem = DARK_PASS.data()};
  D3D11_BLEND_DESC lit_desc = {};
  lit_desc.RenderTarget[0] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_ZERO,
      .DestBlend = D3D11_BLEND_INV_SRC_COLOR,
      .BlendOp = D3D11_BLEND_OP_ADD,
      .SrcBlendAlpha = D3D11_BLEND_ZERO,
      .DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA,
      .BlendOpAlpha = D3D11_BLEND_OP_ADD,
      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
  };
  D3D11_BLEND_DESC dark_desc = {};
  dark_desc.RenderTarget[0] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_ONE,
      .DestBlend = D3D11_BLEND_ONE,
      .BlendOp = D3D11_BLEND_OP_MAX,
      .SrcBlendAlpha = D3D11_BLEND_ONE,
      .DestBlendAlpha = D3D11_BLEND_ONE,
      .BlendOpAlpha = D3D11_BLEND_OP_MAX,
      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
  };
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
  const auto failed = [](HRESULT result, const char* object) { return CreateFailed(result, "Torch and Lamp Shadows", object); };
  objects.failed =
      failed(talesofarise::dlss::MakeContextState(device, &objects.private_state) ? S_OK : E_FAIL, "private_state")
      || failed(device->CreateVertexShader(__0x52C5E002.data(), __0x52C5E002.size(), nullptr, objects.vertex_shader.GetAddressOf()), "vertex_shader")
      || failed(device->CreatePixelShader(__torch_shadows_apply.data(), __torch_shadows_apply.size(), nullptr, objects.pixel_shader.GetAddressOf()), "pixel_shader")
      || failed(device->CreateBuffer(&records_desc, nullptr, objects.records.GetAddressOf()), "records")
      || failed(device->CreateShaderResourceView(objects.records.Get(), nullptr, objects.records_srv.GetAddressOf()), "records_srv")
      || failed(device->CreateBuffer(&constants_desc, nullptr, objects.record_constants.GetAddressOf()), "record_constants")
      || failed(device->CreateBuffer(&pass_desc, &lit_data, objects.pass_constants[0].GetAddressOf()), "lit pass")
      || failed(device->CreateBuffer(&pass_desc, &dark_data, objects.pass_constants[1].GetAddressOf()), "dark pass")
      || failed(device->CreateBlendState(&lit_desc, objects.blends[0].GetAddressOf()), "lit blend")
      || failed(device->CreateBlendState(&dark_desc, objects.blends[1].GetAddressOf()), "dark blend")
      || failed(device->CreateRasterizerState(&rasterizer_desc, objects.no_cull.GetAddressOf()), "no_cull");
  return !objects.failed;
}

// Whether a lamp at `place_reach` stands for one at `other`: rt_local_lights.hlsli's rule (the helper's lamps are the last
// frame's: a torch in someone's hand has moved).
inline bool SameLamp(const std::array<float, 4>& place_reach, const std::array<float, 4>& other) {
  const float x = place_reach[0] - other[0];
  const float y = place_reach[1] - other[1];
  const float z = place_reach[2] - other[2];
  return (x * x) + (y * y) + (z * z) < RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE
         && std::abs(place_reach[3] - other[3]) <= RT_LIGHT_MATCH_REACH * std::max(place_reach[3], other[3]);
}

// Whether the map of the face whose square's middle is `middle` was drawn this frame, with every caster in the ray scene.
inline bool DrawnWhole(const std::vector<Square>& squares, const std::array<float, 2>& middle) {
  bool drawn = false;
  for (const Square& square : squares) {
    if (!square.Holds(middle)) continue;
    if (!square.wanted || !square.whole) return false;
    drawn = true;
  }
  return drawn;
}

// True the first time this frame's `draw` comes: the same mesh with the same matrix (and bones), whatever map it goes into.
// All copies are cut by the same main view, so one is enough. A matrix nobody copied (constant_mirror.hpp) is never the
// same: that caster is taken every time.
inline bool TakeOnce(ID3D11DeviceContext* native, const DrawRange& draw, bool skinned, uint64_t* hash) {
  struct Key {
    std::array<uint64_t, 8> vertex_buffers;
    std::array<UINT, 8> vertex_offsets;
    uint64_t index_buffer;
    uint64_t bones;
    UINT index_offset;
    UINT bones_first;
    DrawRange range;
    std::array<float, 12> world;
    uint32_t padding;
  };
  // The matrices of an instanced draw come with its vertices, which the game may write again into the same place: never the same.
  if (draw.instances > 1) return true;
  static_assert(std::has_unique_object_representations_v<DrawRange>);
  static_assert(sizeof(Key) == (8 * 8) + (8 * 4) + (2 * 8) + (2 * 4) + sizeof(DrawRange) + (12 * 4) + 4);  // no holes: hashed as bytes
  Key key = {.range = draw};
  std::array<ID3D11Buffer*, 8> vertex_buffers = {};
  std::array<UINT, 8> strides = {};
  native->IAGetVertexBuffers(0, static_cast<UINT>(vertex_buffers.size()), vertex_buffers.data(), strides.data(), key.vertex_offsets.data());
  for (size_t slot = 0; slot < vertex_buffers.size(); ++slot) {
    key.vertex_buffers[slot] = reinterpret_cast<uintptr_t>(vertex_buffers[slot]);
    if (vertex_buffers[slot] != nullptr) {
      vertex_buffers[slot]->Release();
    }
  }
  ComPtr<ID3D11Buffer> index_buffer;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  native->IAGetIndexBuffer(index_buffer.GetAddressOf(), &index_format, &key.index_offset);
  key.index_buffer = reinterpret_cast<uintptr_t>(index_buffer.Get());
  ComPtr<ID3D11DeviceContext1> native1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return true;
  UINT constant_count = 0;
  if (skinned) {
    ComPtr<ID3D11Buffer> bones;
    native1->VSGetConstantBuffers1(9, 1, bones.GetAddressOf(), &key.bones_first, &constant_count);
    key.bones = reinterpret_cast<uintptr_t>(bones.Get());
  }
  // PER_INSTANCE (b1): ObjWorldMatrix, its first three rows. Without one the matrix comes with the vertex buffers.
  ComPtr<ID3D11Buffer> per_instance;
  UINT first_constant = 0;
  native1->VSGetConstantBuffers1(1, 1, per_instance.GetAddressOf(), &first_constant, &constant_count);
  if (per_instance) {
    const uint64_t offset = uint64_t{first_constant} * 16;
    dlss::constants::Watch(per_instance.Get(), static_cast<uint32_t>(offset + sizeof(key.world)));
    if (!dlss::constants::Read(per_instance.Get(), offset, std::as_writable_bytes(std::span(key.world)))) return true;
  }
  *hash = std::hash<std::string_view>{}({reinterpret_cast<const char*>(&key), sizeof(key)});
  const std::unique_lock lock(state.mutex);
  return state.taken.insert(*hash).second;
}

// Every draw, before rt_core's capture (registered first): what it draws, for TakeCaster and TakeSunCaster.
constexpr auto OnDraw = []<typename Context>(Context& context) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if (!takes_casters.load(std::memory_order_relaxed)) return {};
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    current_draw = {.corners = context.arguments.index_count, .instances = context.arguments.instance_count, .first = context.arguments.first_index,
                    .vertex_offset = context.arguments.vertex_offset, .first_instance = context.arguments.first_instance};
  } else if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>) {
    current_draw = {.corners = context.arguments.vertex_count, .instances = context.arguments.instance_count, .first = context.arguments.first_vertex,
                    .first_instance = context.arguments.first_instance};
  }
  return {};
};

}  // namespace internal

inline bool Active() {
  return internal::wanted_lamps.load(std::memory_order_relaxed) != 0;
}

inline bool TakesCasters() {
  return internal::takes_casters.load(std::memory_order_relaxed);
}

// Whether the last caster let in waits for Settle.
inline bool CasterAsked() {
  return internal::caster_asked.load(std::memory_order_relaxed);
}

// Every present: the next frame's most lamps, 0 while the row is off or something it needs does not run.
inline void SetLamps(uint32_t lamps) {
  auto& state = internal::state;
  if (lamps == 0 && !TakesCasters()) return;
  const std::unique_lock lock(state.mutex);
  state.last_middles.clear();
  state.last_chosen.clear();
  state.last_whole.clear();
  state.row_takes_all = lamps != 0 && state.lamps_noted && state.shadowed_lamps <= std::min(lamps, internal::MAX_TRACED);
  if (lamps != 0 && state.lamps_noted) {
    for (const internal::Lamp& lamp : state.lamps) {
      state.last_chosen.push_back(lamp.place_reach);
      for (uint32_t index = 0; index < internal::FACES; ++index) {
        const internal::Face& face = lamp.faces[index];
        if (face.mask_place == internal::NO_PLACE) continue;
        state.last_middles.push_back(face.middle);
        if (internal::DrawnWhole(state.squares, face.middle)) {
          state.last_whole.push_back({lamp.place_reach, lamp.type, index});
        }
      }
    }
  }
  state.lamps.clear();
  state.lamps_noted = false;
  state.last_atlases = std::exchange(state.atlases, {});
  state.squares.clear();
  state.taken.clear();
  state.corners = 0;
  state.asked.reset();
  internal::caster_asked.store(false, std::memory_order_relaxed);
  internal::takes_casters.store(lamps != 0, std::memory_order_relaxed);
  internal::wanted_lamps.store(std::min(lamps, internal::MAX_TRACED), std::memory_order_relaxed);
}

// The chosen lamps' median bulb size in whole centimetres, at most 0.25 m, for the helper's one size (0 without lamps); every
// present. It moves by 1 cm at most [OURS: one lamp that comes or goes moves the median, and with it every lamp's shadow edge].
inline float LampSize() {
  const std::unique_lock lock(internal::state.mutex);
  float& size = internal::state.lamp_size;
  std::vector<float> sizes;
  for (const internal::Lamp& lamp : internal::state.lamps) sizes.push_back(lamp.bulb_size);
  if (sizes.empty()) return size = 0.f;
  const auto median = sizes.begin() + static_cast<ptrdiff_t>(sizes.size() / 2);
  std::ranges::nth_element(sizes, median);
  const float wanted = std::clamp(std::round(*median * 100.f) / 100.f, 0.f, internal::LARGEST_LAMP);
  size = (size == 0.f) ? wanted : size + std::clamp(wanted - size, -0.01f, 0.01f);
  return size;
}

// The game's render thread, its light list just built: `cull` (`cull_stride` bytes an entry, the first of them 0 at the end)
// and `shade` (256 bytes an entry), at most `most_entries`; the camera's place and its forward (length 1; all 0: not known, no
// lamp counts as behind it). The lamps to send to the helper.
inline std::vector<SentLamp> NoteLights(const uint8_t* cull, size_t cull_stride, const uint8_t* shade, uint32_t most_entries, const std::array<float, 3>& camera,
                                        const std::array<float, 3>& forward) {
  auto& state = internal::state;
  const size_t wanted = internal::wanted_lamps.load(std::memory_order_relaxed);
  if (wanted == 0) return {};
  std::vector<internal::Lamp> lamps;
  for (uint32_t index = 0; index < most_entries; ++index) {
    uint32_t volume_type = 0;
    std::memcpy(&volume_type, cull + (index * cull_stride), sizeof(volume_type));
    if (volume_type == 0) break;
    internal::LightEntry entry;
    std::memcpy(&entry, shade + (size_t{index} * sizeof(entry)), sizeof(entry));
    const bool point_light = entry.type == internal::POINT_LIGHT_FACE && entry.face < internal::FACES;
    if (!point_light && !(entry.type == internal::PROJECTOR && entry.shadow_parameters[0] > 0.f)) continue;
    if (!(entry.place_reach[3] > 0.f)) continue;
    const uint32_t face_index = (point_light ? entry.face : 0u);
    // A point light's entries: one lamp, whichever of its faces the game listed.
    auto lamp = lamps.end();
    if (point_light) {
      lamp = std::ranges::find_if(lamps, [&](const internal::Lamp& known) {
        return known.type == entry.type && known.place_reach == entry.place_reach && known.clip_volume == entry.clip_volume
               && known.faces[face_index].mask_place == internal::NO_PLACE;
      });
    }
    if (lamp == lamps.end()) {
      lamps.push_back({.type = entry.type, .place_reach = entry.place_reach, .colour = entry.colour, .bulb_size = entry.bulb_size,
                       .clip_volume = entry.clip_volume, .projector = entry.projector});
      lamp = lamps.end() - 1;
    }
    const auto channel = std::ranges::find_if(entry.mask_channel, [](float share) { return share > 0.5f; });
    if (channel == entry.mask_channel.end() || entry.mask_slice >= internal::MAX_SLICES) continue;
    // The middle of the face's view in the atlas: where its axis (the last row) lands.
    const auto along_axis = [&axis = entry.shadow[3]](const std::array<float, 4>& row) { return (row[0] * axis[0]) + (row[1] * axis[1]) + (row[2] * axis[2]); };
    const float axis_squared = along_axis(entry.shadow[3]);
    lamp->faces[face_index] = {
        .mask_place = (entry.mask_slice * 4) + static_cast<uint32_t>(channel - entry.mask_channel.begin()),
        .middle = {along_axis(entry.shadow[0]) / axis_squared, along_axis(entry.shadow[1]) / axis_squared},
    };
  }

  const std::unique_lock lock(state.mutex);
  const size_t found = lamps.size();
  if (found > state.most_lamps) {
    state.most_lamps = found + (found / 4);
    // Two lamps of one channel within reach of each other: at a pixel both light, the nearer one's shadow counts.
    size_t shared_channels = 0;
    for (size_t first = 0; first < lamps.size(); ++first) {
      for (size_t second = first + 1; second < lamps.size(); ++second) {
        const auto& a = lamps[first];
        const auto& b = lamps[second];
        const float distance = std::hypot(a.place_reach[0] - b.place_reach[0], a.place_reach[1] - b.place_reach[1], a.place_reach[2] - b.place_reach[2]);
        if (distance >= a.place_reach[3] + b.place_reach[3]) continue;
        shared_channels += std::ranges::any_of(a.faces, [&b](const internal::Face& face) {
                             return face.mask_place != internal::NO_PLACE && std::ranges::find(b.faces, face.mask_place, &internal::Face::mask_place) != b.faces.end();
                           })
                               ? 1
                               : 0;
      }
    }
    renodx::utils::log::i(std::format("[Ryse] Torch and Lamp Shadows: {} lamps with a shadow in the game; {} pairs in reach of each other share a mask channel.",
                                      found, shared_channels));
  }
  state.shadowed_lamps = found;
  if (found > wanted) {
    // NVIDIA's score, as rt_core's (its pick keeps all it is sent) [NV: her Godot fork 49a825d, render_raytracing.cpp gather_lights
    // :5443-5530]: luminance x reach^2 / distance^2 (0.1 m at least), a lamp behind the camera down to BEHIND_CAMERA_PENALTY of
    // it over BEHIND_CAMERA_BUFFER metres [NV: :5258-5267].
    constexpr float BEHIND_CAMERA_PENALTY = 0.05f;
    constexpr float BEHIND_CAMERA_BUFFER = 20.f;
    std::vector<std::pair<float, uint32_t>> ranks;
    for (uint32_t index = 0; index < found; ++index) {
      const internal::Lamp& lamp = lamps[index];
      const float x = lamp.place_reach[0] - camera[0];
      const float y = lamp.place_reach[1] - camera[1];
      const float z = lamp.place_reach[2] - camera[2];
      const bool chosen_before = std::ranges::any_of(state.last_chosen, [&lamp](const auto& chosen) { return internal::SameLamp(lamp.place_reach, chosen); });
      const float luminance = (lamp.colour[0] * 0.2126f) + (lamp.colour[1] * 0.7152f) + (lamp.colour[2] * 0.0722f);
      const float forward_depth = (x * forward[0]) + (y * forward[1]) + (z * forward[2]);
      const float in_front = std::clamp((forward_depth + BEHIND_CAMERA_BUFFER) / BEHIND_CAMERA_BUFFER, 0.f, 1.f);
      ranks.emplace_back(luminance * lamp.place_reach[3] * lamp.place_reach[3] * std::lerp(BEHIND_CAMERA_PENALTY, 1.f, in_front)
                             / std::max((x * x) + (y * y) + (z * z), 0.01f) * (chosen_before ? internal::STAYS : 1.f),
                         index);
    }
    std::ranges::partial_sort(ranks, ranks.begin() + static_cast<ptrdiff_t>(wanted), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<internal::Lamp> chosen;
    for (const auto& [score, index] : std::span(ranks).first(wanted)) chosen.push_back(lamps[index]);
    lamps = std::move(chosen);
    if (!std::exchange(state.past_row_logged, true)) {
      renodx::utils::log::i(std::format("[Ryse] Torch and Lamp Shadows: {} lamps, the row takes {}: the others keep the game's shadow (said once).", found, wanted));
    }
  }
  state.lamps = std::move(lamps);
  state.lamps_noted = true;
  std::vector<SentLamp> sent;
  for (const internal::Lamp& lamp : state.lamps) sent.push_back({.place_reach = lamp.place_reach, .colour = lamp.colour});
  return sent;
}

// Whether `map` is the lamps' atlas as last frame's mask passes read it (ray_tracing.hpp SceneDraw, a depth-only draw).
inline bool IsAtlas(uint64_t map) {
  if (!Active()) return false;
  const std::shared_lock lock(internal::state.mutex);
  return std::ranges::find(internal::state.last_atlases, map) != internal::state.last_atlases.end();
}

// A dynamic draw of the sun's maps or the G-buffer that goes into the ray scene: its corners, against the lamps' room.
inline void CountCorners() {
  if (!TakesCasters() || !internal::current_draw) return;
  const std::unique_lock lock(internal::state.mutex);
  internal::state.corners += uint64_t{internal::current_draw->corners} * internal::current_draw->instances;
}

// Before each caster and before the draw after one: whether the caster let in last is in the ray scene (`scene_corners`:
// rt_core's count of this frame's moving corners). One rt_core left out (its lists or its room full) is not taken, and its square
// keeps the game's map.
inline void Settle(uint32_t scene_corners) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  state.scene_corners = scene_corners;
  const auto asked = std::exchange(state.asked, std::nullopt);
  internal::caster_asked.store(false, std::memory_order_relaxed);
  if (!asked || asked->corners == 0 || scene_corners != asked->scene_corners) return;
  state.taken.erase(asked->key);
  state.corners -= asked->corners;
  for (internal::Square& square : state.squares) {
    if (square.atlas == asked->atlas && square.rect == asked->rect) {
      square.whole = false;
    }
  }
}

// A sun map's caster the ray scene takes: whether it is this frame's first copy (a cascade before it, or a lamp's square, may
// hold the same mesh: one is enough). True for each while TakesCasters() is not.
inline bool TakeSunCaster(ID3D11DeviceContext* native, bool every_frame) {
  if (!TakesCasters() || !internal::current_draw) return true;
  uint64_t key = 0;
  if (!internal::TakeOnce(native, *internal::current_draw, every_frame, &key)) return false;
  if (!every_frame) return true;  // a still one: rt_core has its mesh, no corners of this frame's
  CountCorners();
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  state.asked = {.key = key, .corners = uint64_t{internal::current_draw->corners} * internal::current_draw->instances, .scene_corners = state.scene_corners};
  internal::caster_asked.store(true, std::memory_order_relaxed);
  return true;
}

// A draw into the atlas `map`: whether it goes into the ray scene. `can_capture`: the scene can take it (its mask is one the
// rays read, this frame's main view is known). One that can't, and one past the room, leaves its square to the game's map.
inline bool TakeCaster(ID3D11DeviceContext* native, ID3D11Resource* map, uint32_t vertex_shader, bool every_frame, bool can_capture) {
  auto& state = internal::state;
  UINT viewport_count = 1;
  D3D11_VIEWPORT viewport = {};
  native->RSGetViewports(&viewport_count, &viewport);
  ComPtr<ID3D11Texture2D> texture;
  if (viewport_count == 0 || FAILED(map->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return false;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  // A lamp's square is a part of the atlas (at most half of it seen); a mask pass of the lamps may read a sun's map too.
  if (viewport.Width * 2.f > static_cast<float>(desc.Width)) return false;
  const uint64_t atlas = reinterpret_cast<uintptr_t>(map);
  const std::array<float, 4> rect = {viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height};
  const auto find_square = [&] {
    return std::ranges::find_if(state.squares, [&](const internal::Square& known) { return known.atlas == atlas && known.rect == rect; });
  };
  {
    const std::unique_lock lock(state.mutex);
    auto square = find_square();
    if (square == state.squares.end()) {
      state.squares.push_back({.atlas = atlas, .atlas_size = {static_cast<float>(desc.Width), static_cast<float>(desc.Height)}, .rect = rect});
      square = state.squares.end() - 1;
      // While the row takes every lamp each square is one's, also in the frame the game packs the atlas anew.
      square->wanted = state.row_takes_all || std::ranges::any_of(state.last_middles, [&square](const std::array<float, 2>& middle) { return square->Holds(middle); });
    }
    if (!square->wanted || vertex_shader == internal::CLEARING_VERTEX_SHADER) return false;
  }
  ComPtr<ID3D11HullShader> hull_shader;
  native->HSGetShader(hull_shader.GetAddressOf(), nullptr, nullptr);
  const auto draw = internal::current_draw;
  const uint64_t corners = (draw ? uint64_t{draw->corners} * draw->instances : 0);
  if (!can_capture || hull_shader || !draw) {
    const std::unique_lock lock(state.mutex);
    find_square()->whole = false;
    return false;
  }
  {
    // Room first: a caster left out is not marked as taken.
    const std::unique_lock lock(state.mutex);
    if (every_frame && state.corners + corners > internal::MOST_CORNERS) {
      find_square()->whole = false;
      return false;
    }
  }
  uint64_t key = 0;
  if (!internal::TakeOnce(native, *draw, every_frame, &key)) return false;
  if (!every_frame) return true;
  const std::unique_lock lock(state.mutex);
  state.corners += corners;
  state.asked = {.key = key, .corners = corners, .atlas = atlas, .rect = rect, .scene_corners = state.scene_corners};
  internal::caster_asked.store(true, std::memory_order_relaxed);
  return true;
}

// Before the tiled lighting's dispatch (its bindings set): the rays' shadow of each chosen lamp into its slice and channel of
// the lighting's mask (t4). False: nothing written, the mask is the game's.
inline bool Apply(ID3D11DeviceContext* context, const Traced& traced) {
  using internal::objects;
  if (!Active() || traced.lamps.empty() || traced.positions == nullptr || traced.lit_bits == nullptr || traced.light_list == nullptr) {
    // Nothing to put in: the game's mask is not held.
    objects.mask.Reset();
    objects.mask_targets = {};
    return false;
  }
  std::vector<internal::Record> records;
  internal::RecordConstants constants = {.render_size = {traced.render_size[0], traced.render_size[1]}};
  constants.first_records.fill(internal::NO_RECORD);
  uint32_t slices_used = 0;
  {
    const std::shared_lock lock(internal::state.mutex);
    const auto& state = internal::state;
    if (!state.lamps_noted) return false;
    for (const internal::Lamp& lamp : state.lamps) {
      // The helper's lamp that stands for it: the nearest of its reach.
      uint32_t nearest = internal::NO_RECORD;
      float nearest_distance = 0.f;
      for (uint32_t index = 0; index < std::min<size_t>(traced.lamps.size(), internal::MAX_TRACED); ++index) {
        const auto& other = traced.lamps[index];
        if (!internal::SameLamp(lamp.place_reach, other)) continue;
        const float distance = std::hypot(lamp.place_reach[0] - other[0], lamp.place_reach[1] - other[1], lamp.place_reach[2] - other[2]);
        if (nearest == internal::NO_RECORD || distance < nearest_distance) {
          nearest = index;
          nearest_distance = distance;
        }
      }
      if (nearest == internal::NO_RECORD || records.size() == internal::MAX_TRACED) continue;
      internal::Record record = {
          .place_reach = lamp.place_reach,
          .clip_rows = lamp.clip_volume,
          .projector_rows = {lamp.projector[0], lamp.projector[1], lamp.projector[3]},
          .type = lamp.type,
          .next = constants.first_records[nearest],
      };
      bool any_face = false;
      for (uint32_t index = 0; index < internal::FACES; ++index) {
        const internal::Face& face = lamp.faces[index];
        // Its map drawn whole: the rays hold all the map holds. Two frames in a row [OURS: a map the game draws only every few
        // frames, or one at the end of the room, would go back and forth between the rays and the map].
        if (face.mask_place == internal::NO_PLACE || !internal::DrawnWhole(state.squares, face.middle)) continue;
        if (std::ranges::none_of(state.last_whole, [&lamp, index](const internal::WholeFace& before) {
              return before.type == lamp.type && before.face == index && internal::SameLamp(lamp.place_reach, before.place_reach);
            })) {
          continue;
        }
        record.faces[index] = internal::FACE_TRACED | face.mask_place;
        slices_used |= 1u << (face.mask_place / 4);
        any_face = true;
      }
      if (!any_face) continue;
      constants.first_records[nearest] = static_cast<uint32_t>(records.size());
      records.push_back(record);
    }
    if (talesofarise::frame_trace::Tracing()) {
      talesofarise::frame_trace::Note(std::format(
          "torch and lamp shadows: {} lamps chosen of {}, {} traced by the helper, {} written; {} squares drawn, {} of them the lamps', {} whole; "
          "{} casters taken (the sun's too), {:.1f} million corners",
          state.lamps.size(), state.shadowed_lamps, traced.lamps.size(), records.size(), state.squares.size(),
          std::ranges::count(state.squares, true, &internal::Square::wanted),
          std::ranges::count_if(state.squares, [](const internal::Square& square) { return square.wanted && square.whole; }), state.taken.size(),
          static_cast<double>(state.corners) / 1.0e6));
    }
  }
  if (records.empty()) return false;

  ComPtr<ID3D11DeviceContext1> context1;
  ComPtr<ID3D11ShaderResourceView> mask_view;
  ComPtr<ID3D11Buffer> per_batch;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return false;
  UINT batch_first = 0;
  UINT batch_count = 0;
  context->CSGetShaderResources(4, 1, mask_view.GetAddressOf());
  context1->CSGetConstantBuffers1(0, 1, per_batch.GetAddressOf(), &batch_first, &batch_count);
  if (!mask_view || !per_batch) return false;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (!internal::Create(device.Get())) return false;
  ComPtr<ID3D11Resource> mask;
  mask_view->GetResource(mask.GetAddressOf());
  ComPtr<ID3D11Texture2D> mask_texture;
  if (FAILED(mask.As(&mask_texture))) return false;
  D3D11_TEXTURE2D_DESC mask_desc = {};
  mask_texture->GetDesc(&mask_desc);
  if ((mask_desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0 || mask_desc.Width != traced.render_size[0] || mask_desc.Height != traced.render_size[1]) return false;
  if (objects.mask != mask) {
    D3D11_SHADER_RESOURCE_VIEW_DESC mask_view_desc = {};
    mask_view->GetDesc(&mask_view_desc);
    objects.mask.Reset();
    objects.mask_targets = {};
    for (UINT slice = 0; slice < std::min(mask_desc.ArraySize, internal::MAX_SLICES); ++slice) {
      D3D11_RENDER_TARGET_VIEW_DESC target_desc = {.Format = mask_view_desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY};
      target_desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = slice, .ArraySize = 1};
      if (FAILED(device->CreateRenderTargetView(mask.Get(), &target_desc, objects.mask_targets[slice].GetAddressOf()))) return false;
    }
    objects.mask = mask;
  }
  std::array<ID3D11RenderTargetView*, internal::MAX_SLICES> targets = {};
  for (size_t slice = 0; slice < targets.size(); ++slice) {
    if ((slices_used & (1u << slice)) != 0) targets[slice] = objects.mask_targets[slice].Get();
  }

  const D3D11_BOX records_box = {.right = static_cast<UINT>(records.size() * sizeof(internal::Record)), .bottom = 1, .back = 1};
  context->UpdateSubresource(objects.records.Get(), 0, &records_box, records.data(), 0, 0);
  context->UpdateSubresource(objects.record_constants.Get(), 0, nullptr, &constants, 0, 0);

  const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(mask_desc.Width), .Height = static_cast<float>(mask_desc.Height), .MaxDepth = 1.f};
  ID3D11ShaderResourceView* inputs[] = {traced.positions, objects.records_srv.Get()};
  D3D11_BUFFER_DESC batch_desc = {};
  per_batch->GetDesc(&batch_desc);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(objects.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(objects.pixel_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 2, inputs);
  context->PSSetShaderResources(42, 1, &traced.lit_bits);
  // PER_BATCH as the game bound it: the whole buffer (first 0, its size or more) or its range.
  if (batch_first == 0 && batch_count * 16 >= batch_desc.ByteWidth) {
    context->PSSetConstantBuffers(0, 1, per_batch.GetAddressOf());
  } else {
    context1->PSSetConstantBuffers1(0, 1, per_batch.GetAddressOf(), &batch_first, &batch_count);
  }
  context->PSSetConstantBuffers(1, 1, objects.record_constants.GetAddressOf());
  context->PSSetConstantBuffers(9, 1, &traced.light_list);
  context->RSSetState(objects.no_cull.Get());
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  for (size_t pass = 0; pass < objects.blends.size(); ++pass) {
    context->PSSetConstantBuffers(2, 1, objects.pass_constants[pass].GetAddressOf());
    context->OMSetBlendState(objects.blends[pass].Get(), nullptr, 0xFFFFFFFF);
    context->Draw(3, 0);
  }
  return true;
}

// The game's device is going away: the addon's objects on it with it, and what was noted of its textures.
inline void Release() {
  internal::objects = {};
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  state.lamps.clear();
  state.lamps_noted = false;
  state.last_middles.clear();
  state.last_chosen.clear();
  state.last_whole.clear();
  state.row_takes_all = false;
  state.lamp_size = 0.f;
  state.atlases.clear();
  state.last_atlases.clear();
  state.squares.clear();
  state.taken.clear();
}

// With the ray tracing (at launch), before ray_tracing::Install: OnDraw has to run before rt_core's capture. The lamps' mask
// passes note the atlas they read (before mods::shader::Use takes `shaders`).
inline void Install(renodx::mods::shader::CustomShaders* shaders) {
  for (const uint32_t hash : internal::MASK_PASSES) {
    (*shaders)[hash] = {
        .crc32 = hash,
        .on_replace = [](reshade::api::command_list*) { return false; },
        .on_draw =
            [](reshade::api::command_list* cmd_list) {
              if (!Active()) return true;
              auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
              renodx::utils::directx::TryNativeFromReShadeProxy(&context);
              ComPtr<ID3D11ShaderResourceView> view;
              if (context != nullptr) {
                context->PSGetShaderResources(1, 1, view.GetAddressOf());
              }
              if (!view) return true;
              ComPtr<ID3D11Resource> atlas;
              view->GetResource(atlas.GetAddressOf());
              const uint64_t handle = reinterpret_cast<uintptr_t>(atlas.Get());
              const std::unique_lock lock(internal::state.mutex);
              if (std::ranges::find(internal::state.atlases, handle) == internal::state.atlases.end()) {
                internal::state.atlases.push_back(handle);
              }
              return true;
            },
    };
  }
  renodx::utils::command_action::Register(internal::OnDraw, {.command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  renodx::utils::command_action::fast::SetGate(internal::OnDraw, {.active = [](reshade::api::command_list*) { return TakesCasters(); }});
}

inline void Uninstall() {
  renodx::utils::command_action::fast::ClearGate(internal::OnDraw);
  renodx::utils::command_action::Unregister(internal::OnDraw);
  Release();
}

}  // namespace rysesonofrome::torch_shadows
