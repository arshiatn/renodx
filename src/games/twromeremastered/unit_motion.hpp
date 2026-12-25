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
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../talesofarise_dlss/constant_mirror.hpp"

// The motion of what moves on its own: soldiers, banners, grass (dlaa.hpp calls it; row "Object Motion Vectors"). The game has no
// motion vectors: their draws in the depth prepass write them into a target of its own that aa_dlaa_prepare takes (motion.hlsli
// MotionTexel).
// - Soldiers: the game's own draw writes the motion beside the depth [NV: Donut gbuffer_vs.hlsl, gbuffer_ps.hlsl: the motion in the
//   draw that lays the depth down], with our vertex and pixel shader in place of its two: its places and its cut-out to the last bit
//   (motion_unit.hlsli, motion_unit_pixel.hlsli), so its colour pass (EQUAL) meets the same depth. The game skins them in the vertex
//   shader from one set of tables a frame (t8 row and first bone, t9 matrices, t10 bones, t11 look records). Copies of them are last
//   frame's [NV: Donut gbuffer_vs.hlsl:64-66 (the last instance matrix), skinning_cs.hlsl:94-99 (the last bones)], and at the
//   frame's end a table of the drawn ones finds a soldier's row again (motion_unit_entries.cs, motion_common.hlsli SoldierNumbers).
// - Banners and grass, a handful of draws: the same draw once more behind the game's, on the finished depth (EQUAL). Banners: their
//   matrices, cloth and colours copied at the draw; motion_banner_match.cs finds each one's last. Grass: its vertex shader with last
//   frame's wind beside this frame's (motion_grass_*.vs).
// The add-on's own calls go to the native context: neither the rays' captures nor the shader callbacks see them.
namespace twromeremastered::unit_motion {

using Microsoft::WRL::ComPtr;

// The frame a draw belongs to (dlaa.hpp's state).
struct Frame {
  uint64_t index = 0;
  std::array<UINT, 2> size = {};                       // the render's
  std::array<float, 16> view_projection = {};          // the main camera's rows, without the jitter
  std::array<float, 16> previous_view_projection = {};  // of the last frame the upscaler ran in
  bool continued = false;                              // that was the frame before this one
};

struct DrawCall {
  bool indexed = false;
  UINT count = 0;  // indices or vertices, an instance
  UINT instances = 0;
  UINT first = 0;
  INT base_vertex = 0;
  UINT first_instance = 0;
};

enum class Kind : uint8_t {
  SOLDIER,
  BANNER,
  GRASS,
};

struct Shader {
  uint32_t hash = 0;
  Kind kind = Kind::SOLDIER;
  bool table = false;  // soldiers: through t8
  bool bones = false;  // soldiers: reads t10
  std::span<const uint8_t> code;
};

// The prepass's vertex shaders of the three kinds (B6E1E42E draws the colour pass too: IsPrepass tells them apart). Ours give a
// soldier's place in the game's own sums, step for step (test/tw_romer_motion/position_sums.py), the grass's too.
static const std::array<Shader, 21> SHADERS = {{
    {.hash = 0x061E3461, .table = true, .code = __motion_unit_061E3461},
    {.hash = 0x9C4BF134, .table = true, .bones = true, .code = __motion_unit_9C4BF134},
    {.hash = 0x65AEF9ED, .table = true, .bones = true, .code = __motion_unit_65AEF9ED},
    {.hash = 0xE83EE952, .table = true, .code = __motion_unit_E83EE952},
    {.hash = 0x55E0867C, .table = true, .bones = true, .code = __motion_unit_55E0867C},
    {.hash = 0x6D6BF58D, .table = true, .bones = true, .code = __motion_unit_6D6BF58D},
    {.hash = 0xB31241CA, .code = __motion_unit_B31241CA},
    {.hash = 0x798FF28F, .bones = true, .code = __motion_unit_798FF28F},
    {.hash = 0xF72BF632, .bones = true, .code = __motion_unit_F72BF632},
    {.hash = 0x1C3CB126, .code = __motion_unit_1C3CB126},
    {.hash = 0xF14418F8, .bones = true, .code = __motion_unit_F14418F8},
    {.hash = 0x25BC528B, .bones = true, .code = __motion_unit_25BC528B},
    {.hash = 0xB6E1E42E, .kind = Kind::BANNER, .code = __motion_banner},
    {.hash = 0x1839A2B1, .kind = Kind::GRASS, .code = __motion_grass_1839A2B1},
    {.hash = 0x826801BF, .kind = Kind::GRASS, .code = __motion_grass_826801BF},
    // The game's other builds of the grass (the last four with `precise`): in none of the recorded frames.
    {.hash = 0x04E771DF, .kind = Kind::GRASS, .code = __motion_grass_04E771DF},
    {.hash = 0x5BEFF427, .kind = Kind::GRASS, .code = __motion_grass_5BEFF427},
    {.hash = 0x042BA9A4, .kind = Kind::GRASS, .code = __motion_grass_042BA9A4},
    {.hash = 0x5ED0AC07, .kind = Kind::GRASS, .code = __motion_grass_5ED0AC07},
    {.hash = 0x94FB8B52, .kind = Kind::GRASS, .code = __motion_grass_94FB8B52},
    {.hash = 0xA89883E8, .kind = Kind::GRASS, .code = __motion_grass_A89883E8},
}};

// The pixel shaders of the soldiers' depth draws: of all the game's only these two take what those vertex shaders give.
struct PixelShader {
  uint32_t hash = 0;
  std::span<const uint8_t> code;
};
static const std::array<PixelShader, 2> SOLDIER_PIXEL_SHADERS = {{
    {.hash = 0xC5077EB9, .code = __motion_unit_C5077EB9},
    {.hash = 0x82268DBE, .code = __motion_unit_82268DBE},
}};

namespace internal {

// Rooms: a frame past one has no motion of its own there (said once in the log). The recorded battles: up to 245 soldier draws
// with 5,224 soldiers, 4 banner draws with 22 banners.
constexpr UINT DRAWS = 1024;
constexpr UINT SOLDIERS = 32768;
constexpr UINT HEADS = 65536;     // motion_common.hlsli SOLDIER_HEADS
constexpr UINT BANNERS = 256;     // motion_banner.hlsli
constexpr UINT CLOTH_BYTES = 1u << 20u;
constexpr UINT UPLOADS = 4;       // of one table within a prepass
constexpr UINT GRASS_KINDS = 64;
constexpr UINT GRASS_BYTES = 80;
constexpr UINT FIRST_VIEW = 20;   // our vertex shaders' own resources: t20 to t28
constexpr UINT VIEW_COUNT = 9;
constexpr UINT SMALL_CONSTANTS = 256;  // bytes: a buffer this small whose uploads are kept (PrepareSoldiers)

// motion_common.hlsli ObjectMotion.
struct Constants {
  std::array<float, 16> now = {};
  std::array<float, 16> last = {};
  std::array<float, 2> render_size = {};
  uint32_t mesh = 0;
  uint32_t has_last = 0;
  uint32_t first_row = 0;
  std::array<uint32_t, 3> unused = {};
};

// motion_unit_entries.cs DrawnUnit.
struct DrawnUnit {
  uint32_t before = 0;
  uint32_t mesh = 0;
  uint32_t table = 0;
  uint32_t first_entry = 0;
  uint32_t first_row = 0;
  uint32_t first_bone = 0;
  uint32_t known = 0;  // `rows` is the game's b0 row of the draw; else draw_constants has it
  uint32_t unused = 0;
  std::array<uint32_t, 4> rows = {};
};

// motion_banner.hlsli BannerInfo.
struct BannerInfo {
  uint32_t group = 0;
  uint32_t cloth = 0;
  uint32_t cloth_count = 0;
  uint32_t cloth_stride = 0;
};

struct Buffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// The game's tables of a frame.
enum Table : uint8_t {
  TABLE_ENTRIES,   // t8
  TABLE_MATRICES,  // t9
  TABLE_BONES,     // t10
  TABLE_RECORDS,   // t11
  TABLE_COUNT,
};
constexpr std::array<UINT, TABLE_COUNT> TABLE_STRIDES = {8, 64, 32, 48};

// Our copy of one: each upload the prepass's draws read, one behind the other.
struct TableCopy {
  Buffer copy;
  UINT rows = 0;     // room
  UINT used = 0;     // rows
  UINT first = 0;    // the row the last upload starts at
  UINT uploads = 0;
  ID3D11Buffer* game = nullptr;  // what it is a copy of: only compared
  UINT game_first = 0;
};

// The buffer behind a view, its description and the view's first element.
struct GameBuffer {
  ComPtr<ID3D11Buffer> buffer;
  D3D11_BUFFER_DESC desc = {};
  UINT first = 0;
};
// A table as the last draw had it. The view is held, so its address is nobody else's.
struct SeenTable {
  ComPtr<ID3D11ShaderResourceView> view;
  GameBuffer game;
};

struct SoldierSet {
  std::array<TableCopy, TABLE_COUNT> tables;
};

struct BannerSet {
  Buffer matrices;
  Buffer records;
  Buffer infos;
  Buffer cloth;
  UINT count = 0;
  UINT cloth_used = 0;
};

// The wind of one kind of grass (its shader, blades and patches), this frame's and last frame's rows.
struct Grass {
  uint32_t key = 0;
  std::array<ComPtr<ID3D11Buffer>, 2> rows;
  std::array<uint64_t, 2> frames = {};
};

// The game's bindings where ours go for one draw (Bind, Restore). The references are Restore's to give back.
struct GameBindings {
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  std::array<ID3D11Buffer*, 2> constants = {};  // VS b9, b10
  std::array<UINT, 2> first_constants = {};
  std::array<UINT, 2> constant_counts = {};
  std::array<ID3D11ShaderResourceView*, VIEW_COUNT> views = {};
};

// Only on the thread of the game's immediate context (the prepass's draws, RunUpscaler, the present, destroy_device).
struct State {
  ComPtr<ID3D11Device> device;
  bool failed = false;  // an object couldn't be made: nothing more on this device
  std::array<ComPtr<ID3D11VertexShader>, SHADERS.size()> vertex_shaders;
  std::array<ComPtr<ID3D11PixelShader>, SOLDIER_PIXEL_SHADERS.size()> soldier_pixel_shaders;
  ComPtr<ID3D11PixelShader> pixel_shader;  // banners, grass
  ComPtr<ID3D11ComputeShader> entries_shader;
  ComPtr<ID3D11ComputeShader> twins_shader;
  ComPtr<ID3D11ComputeShader> match_shader;
  ComPtr<ID3D11DepthStencilState> equal;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> pass_constants;  // the compute passes' b0

  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11ShaderResourceView> target_srv;
  std::array<UINT, 2> target_size = {};
  uint64_t frame = 0;         // of the sets [now] and the lists
  uint64_t target_frame = 0;  // the target holds this frame's motion
  uint32_t now = 0;

  // The depth and its state IsPrepass last said yes to, held.
  ComPtr<ID3D11DepthStencilView> prepass_depth;
  ComPtr<ID3D11DepthStencilState> prepass_depth_state;

  std::array<SeenTable, TABLE_COUNT> seen;
  GameBindings soldier_bindings;  // from BeginSoldiers to EndSoldiers
  std::array<SoldierSet, 2> soldiers;
  Buffer draw_constants;
  Buffer draws;
  Buffer entries;
  Buffer heads;
  std::vector<DrawnUnit> drawn;
  UINT soldier_count = 0;
  uint64_t entries_frame = 0;  // the frame `entries` holds the soldiers of

  std::array<BannerSet, 2> banners;
  std::array<uint64_t, 2> banner_frames = {};
  Buffer matches;
  Buffer taken;

  std::vector<Grass> grass;
  std::vector<std::string_view> said;
};
static State state;
// The game's buffers the newest copies were made of, and whether the game wrote one since.
static std::array<std::atomic<uint64_t>, TABLE_COUNT> followed = {};
static std::array<std::atomic_bool, TABLE_COUNT> written = {};

// Each once.
inline void Say(std::string_view text) {
  if (std::ranges::find(state.said, text) != state.said.end()) return;
  state.said.push_back(text);
  renodx::utils::log::w("[Rome Remastered] Object motion: ", std::string(text));
}

inline void OnWritten(uint64_t resource) {
  for (size_t table = 0; table < TABLE_COUNT; ++table) {
    if (followed[table].load(std::memory_order_relaxed) == resource) written[table].store(true, std::memory_order_relaxed);
  }
}

// The four ways the game can fill a table.
inline void OnMapBufferRegion(reshade::api::device*, reshade::api::resource resource, uint64_t, uint64_t, reshade::api::map_access access, void**) {
  if (access != reshade::api::map_access::read_only) OnWritten(resource.handle);
}
inline bool OnUpdateBufferRegion(reshade::api::device*, const void*, reshade::api::resource resource, uint64_t, uint64_t) {
  OnWritten(resource.handle);
  return false;
}
inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource, reshade::api::resource target) {
  OnWritten(target.handle);
  return false;
}
inline bool OnCopyBufferRegion(reshade::api::command_list*, reshade::api::resource, uint64_t, reshade::api::resource target, uint64_t, uint64_t) {
  OnWritten(target.handle);
  return false;
}

// A buffer on the card of `count` elements: structured with `stride`, words (0) or raw bytes (`raw`: `count` bytes).
inline bool MakeBuffer(UINT stride, UINT count, bool writable, Buffer* made, bool raw = false) {
  *made = {};
  const bool structured = stride != 0;
  const D3D11_BUFFER_DESC desc = {
      .ByteWidth = (raw ? count : count * (structured ? stride : 4u)),
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | (writable ? UINT{D3D11_BIND_UNORDERED_ACCESS} : 0u),
      .MiscFlags = (raw ? UINT{D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS} : (structured ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u)),
      .StructureByteStride = stride,
  };
  if (FAILED(state.device->CreateBuffer(&desc, nullptr, made->buffer.GetAddressOf()))) return false;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
      .Format = (raw ? DXGI_FORMAT_R32_TYPELESS : (structured ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_UINT)),
      .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
  };
  view_desc.BufferEx = {.FirstElement = 0, .NumElements = (raw ? count / 4u : count), .Flags = (raw ? UINT{D3D11_BUFFEREX_SRV_FLAG_RAW} : 0u)};
  if (FAILED(state.device->CreateShaderResourceView(made->buffer.Get(), &view_desc, made->view.GetAddressOf()))) return false;
  if (!writable) return true;
  D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = view_desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  uav_desc.Buffer = {.FirstElement = 0, .NumElements = count};
  return SUCCEEDED(state.device->CreateUnorderedAccessView(made->buffer.Get(), &uav_desc, made->uav.GetAddressOf()));
}

inline void CopyBytes(ID3D11DeviceContext* context, ID3D11Buffer* target, UINT target_offset, ID3D11Buffer* source, UINT offset, UINT bytes) {
  const D3D11_BOX box = {.left = offset, .top = 0, .front = 0, .right = offset + bytes, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(target, 0, target_offset, 0, 0, source, 0, &box);
}

inline GameBuffer BufferOf(ID3D11ShaderResourceView* view) {
  GameBuffer result;
  if (view == nullptr) return result;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  if (FAILED(resource.As(&result.buffer))) return result;
  result.buffer->GetDesc(&result.desc);
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
  view->GetDesc(&desc);
  result.first = (desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX) ? desc.BufferEx.FirstElement : desc.Buffer.FirstElement;
  return result;
}

// Whether this frame's copy of a table isn't what `game` holds now.
inline bool Outdated(const TableCopy& table, Table which, const GameBuffer& game) {
  return table.uploads == 0 || table.game != game.buffer.Get() || table.game_first != game.first || written[which].load(std::memory_order_relaxed);
}

// What `game` holds now into our copy from row `first` on.
inline bool CopyTable(ID3D11DeviceContext* context, TableCopy* table, Table which, const GameBuffer& game, UINT first) {
  const UINT stride = TABLE_STRIDES[which];
  if (!game.buffer || game.desc.StructureByteStride != stride || game.first >= game.desc.ByteWidth / stride) {
    Say("the soldiers' tables aren't the known ones; their motion is the camera's.");
    return false;
  }
  if (table->uploads == UPLOADS) {
    Say("the soldiers' tables were written more than four times within one prepass; the last draws' motion is the camera's.");
    return false;
  }
  const UINT rows = (game.desc.ByteWidth / stride) - game.first;
  if (first + rows > table->rows) {
    Buffer larger;
    if (!MakeBuffer(stride, first + rows, false, &larger)) {
      Say("no room for a copy of the soldiers' tables; their motion is the camera's.");
      return false;
    }
    // This frame's earlier uploads: the frame's end and the next frame read them.
    if (table->used != 0) CopyBytes(context, larger.buffer.Get(), 0, table->copy.buffer.Get(), 0, table->used * stride);
    table->copy = std::move(larger);
    table->rows = first + rows;
  }
  written[which].store(false, std::memory_order_relaxed);
  followed[which].store(reinterpret_cast<uint64_t>(game.buffer.Get()), std::memory_order_relaxed);
  CopyBytes(context, table->copy.buffer.Get(), first * stride, game.buffer.Get(), game.first * stride, rows * stride);
  table->first = first;
  table->used = first + rows;
  table->game = game.buffer.Get();
  table->game_first = game.first;
  ++table->uploads;
  return true;
}

inline bool MakeObjects(ID3D11DeviceContext* context) {
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (state.device == device) return !state.failed;
  state = {.device = device, .failed = true};
  for (size_t index = 0; index < SHADERS.size(); ++index) {
    const auto& code = SHADERS[index].code;
    if (FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, state.vertex_shaders[index].GetAddressOf()))) return false;
  }
  for (size_t index = 0; index < SOLDIER_PIXEL_SHADERS.size(); ++index) {
    const auto& code = SOLDIER_PIXEL_SHADERS[index].code;
    if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, state.soldier_pixel_shaders[index].GetAddressOf()))) return false;
  }
  const auto compute = [&](const auto& code, ComPtr<ID3D11ComputeShader>* shader) {
    return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const D3D11_DEPTH_STENCIL_DESC equal = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
  const D3D11_BUFFER_DESC constants = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                       .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  const D3D11_BUFFER_DESC pass_constants = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  bool made = SUCCEEDED(device->CreatePixelShader(std::data(__motion_object), std::size(__motion_object), nullptr, state.pixel_shader.GetAddressOf()))
              && compute(__motion_unit_entries, &state.entries_shader) && compute(__motion_unit_twins, &state.twins_shader)
              && compute(__motion_banner_match, &state.match_shader)
              && SUCCEEDED(device->CreateDepthStencilState(&equal, state.equal.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&constants, nullptr, state.constants.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&pass_constants, nullptr, state.pass_constants.GetAddressOf()))
              && MakeBuffer(16, DRAWS, false, &state.draw_constants) && MakeBuffer(sizeof(DrawnUnit), DRAWS, false, &state.draws)
              && MakeBuffer(16, SOLDIERS, true, &state.entries) && MakeBuffer(0, HEADS, true, &state.heads)
              && MakeBuffer(0, BANNERS, true, &state.matches) && MakeBuffer(0, BANNERS, true, &state.taken);
  for (auto& set : state.banners) {
    made = made && MakeBuffer(64, BANNERS, false, &set.matrices) && MakeBuffer(24, BANNERS, false, &set.records)
           && MakeBuffer(sizeof(BannerInfo), BANNERS, false, &set.infos) && MakeBuffer(0, CLOTH_BYTES, false, &set.cloth, true);
  }
  state.failed = !made;
  if (state.failed) Say("off: its shaders or buffers couldn't be made.");
  return made;
}

// The first moving draw of a frame: last frame's sets change places with it.
inline bool BeginFrame(ID3D11DeviceContext1* context, const Frame& frame) {
  if (!MakeObjects(context)) return false;
  if (state.frame == frame.index) return true;
  if (state.target_size != frame.size) {
    state.target.Reset();
    state.target_view.Reset();
    state.target_srv.Reset();
    state.target_size = {};
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = frame.size[0],
        .Height = frame.size[1],
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R32G32_UINT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
    };
    if (FAILED(state.device->CreateTexture2D(&desc, nullptr, state.target.GetAddressOf()))
        || FAILED(state.device->CreateRenderTargetView(state.target.Get(), nullptr, state.target_view.GetAddressOf()))
        || FAILED(state.device->CreateShaderResourceView(state.target.Get(), nullptr, state.target_srv.GetAddressOf()))) {
      Say("no room for its picture; everything's motion is the camera's.");
      return false;
    }
    state.target_size = frame.size;
  }
  state.frame = frame.index;
  state.now ^= 1u;
  for (auto& table : state.soldiers[state.now].tables) {
    table.used = 0;
    table.uploads = 0;
  }
  state.drawn.clear();
  state.soldier_count = 0;
  state.banners[state.now].count = 0;
  state.banners[state.now].cloth_used = 0;
  std::erase_if(state.grass, [&](const Grass& grass) { return std::ranges::max(grass.frames) + 2 < frame.index; });
  return true;
}

// The same surfaces: FNV-1a over what names them.
inline uint32_t Hash(std::span<const uint64_t> values) {
  uint32_t hash = 2166136261u;
  for (const uint64_t value : values) {
    for (uint32_t shift = 0; shift < 64; shift += 8) hash = (hash ^ static_cast<uint32_t>((value >> shift) & 0xFFu)) * 16777619u;
  }
  return std::max(hash, 1u);
}

struct Geometry {
  ComPtr<ID3D11Buffer> vertices;
  UINT stride = 0;
  UINT offset = 0;
  ComPtr<ID3D11Buffer> indices;
  UINT index_offset = 0;
};
inline Geometry BoundGeometry(ID3D11DeviceContext* context) {
  Geometry geometry;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  context->IAGetVertexBuffers(0, 1, geometry.vertices.GetAddressOf(), &geometry.stride, &geometry.offset);
  context->IAGetIndexBuffer(geometry.indices.GetAddressOf(), &format, &geometry.index_offset);
  return geometry;
}

inline uint64_t Address(const void* object) { return reinterpret_cast<uint64_t>(object); }

// A draw's soldiers into this frame's list, and what it reads of last frame's; false: it has no motion of its own.
inline bool PrepareSoldiers(ID3D11DeviceContext1* context, const Shader& shader, const DrawCall& draw, Constants* constants,
                            std::array<ID3D11ShaderResourceView*, VIEW_COUNT>* views) {
  if (state.drawn.size() == DRAWS || draw.instances > SOLDIERS - state.soldier_count) {
    Say("more soldiers on screen than it has room for; the rest has the camera's motion.");
    return false;
  }
  std::array<ID3D11ShaderResourceView*, TABLE_COUNT> game_views = {};
  context->VSGetShaderResources(8, 3, game_views.data());
  // Every soldier's pixel shader reads the records, not every vertex shader.
  context->PSGetShaderResources(11, 1, &game_views[TABLE_RECORDS]);
  for (size_t table = 0; table < TABLE_COUNT; ++table) {
    auto& seen = state.seen[table];
    if (seen.view.Get() != game_views[table]) {
      seen = {.view = game_views[table], .game = BufferOf(game_views[table])};
    }
    if (game_views[table] != nullptr) game_views[table]->Release();
  }
  auto& tables = state.soldiers[state.now].tables;
  const auto games = [](Table table) -> const GameBuffer& { return state.seen[table].game; };
  // A soldier's row is one number in both: their copies start at the same row.
  if (Outdated(tables[TABLE_MATRICES], TABLE_MATRICES, games(TABLE_MATRICES)) || Outdated(tables[TABLE_RECORDS], TABLE_RECORDS, games(TABLE_RECORDS))) {
    const UINT first = std::max(tables[TABLE_MATRICES].used, tables[TABLE_RECORDS].used);
    for (const Table table : {TABLE_MATRICES, TABLE_RECORDS}) {
      if (!CopyTable(context, &tables[table], table, games(table), first)) return false;
    }
  }
  for (const auto& [table, read] : {std::pair{TABLE_ENTRIES, shader.table}, std::pair{TABLE_BONES, shader.bones}}) {
    if (read && Outdated(tables[table], table, games(table)) && !CopyTable(context, &tables[table], table, games(table), tables[table].used)) return false;
  }
  const Geometry geometry = BoundGeometry(context);
  constants->mesh = Hash(std::array{Address(geometry.vertices.Get()), uint64_t{geometry.offset}, Address(geometry.indices.Get()),
                                    uint64_t{geometry.index_offset}, uint64_t{draw.first}, uint64_t{draw.count},
                                    static_cast<uint64_t>(draw.base_vertex)});
  constants->first_row = tables[TABLE_RECORDS].first;
  DrawnUnit unit = {
      .before = state.soldier_count,
      .mesh = constants->mesh,
      .table = (shader.table ? 1u : 0u),
      .first_entry = tables[TABLE_ENTRIES].first,
      .first_row = tables[TABLE_MATRICES].first,
      .first_bone = tables[TABLE_BONES].first,
  };
  // The draw's row of b0: the game writes one for each draw. From its upload; not known yet: copied on the card, which costs the card
  // more than the draw itself (a copy between two draws makes it finish the first: 6 to 10 us each, measured).
  ComPtr<ID3D11Buffer> game_constants;
  UINT first_constant = 0;
  UINT constant_count = 0;
  context->VSGetConstantBuffers1(0, 1, game_constants.GetAddressOf(), &first_constant, &constant_count);
  if (!game_constants) return false;
  if (talesofarise::dlss::constants::Read(game_constants.Get(), first_constant * 16u, std::as_writable_bytes(std::span(unit.rows)))) {
    unit.known = 1;
  } else {
    CopyBytes(context, state.draw_constants.buffer.Get(), static_cast<UINT>(state.drawn.size()) * 16u, game_constants.Get(), first_constant * 16u, 16u);
    D3D11_BUFFER_DESC desc = {};
    game_constants->GetDesc(&desc);
    if (desc.ByteWidth <= SMALL_CONSTANTS) {
      talesofarise::dlss::constants::Watch(game_constants.Get(), desc.ByteWidth);
    } else {
      Say("the soldiers' rows come in a large buffer: each of their draws costs a copy on the card.");
    }
  }
  state.drawn.push_back(unit);
  state.soldier_count += draw.instances;
  constants->has_last = (constants->has_last != 0 && state.entries_frame + 1 == state.frame) ? 1u : 0u;
  const auto& last = state.soldiers[state.now ^ 1u].tables;
  *views = {last[TABLE_MATRICES].copy.view.Get(), last[TABLE_BONES].copy.view.Get(), last[TABLE_RECORDS].copy.view.Get(), state.heads.view.Get(),
            state.entries.view.Get(), tables[TABLE_RECORDS].copy.view.Get()};
  return true;
}

// The banners of a draw: this frame's copies, and each one's last (motion_banner_match.cs).
inline bool PrepareBanners(ID3D11DeviceContext1* context, const DrawCall& draw, Constants* constants, std::array<ID3D11ShaderResourceView*, VIEW_COUNT>* views) {
  auto& set = state.banners[state.now];
  const auto& last = state.banners[state.now ^ 1u];
  if (draw.instances > BANNERS - set.count) {
    Say("more than 256 banners on screen; the rest has the camera's motion.");
    return false;
  }
  ComPtr<ID3D11ShaderResourceView> matrices_view;
  context->VSGetShaderResources(0, 1, matrices_view.GetAddressOf());
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> pixel_views;  // its two pictures, its records
  for (UINT slot = 0; slot < pixel_views.size(); ++slot) context->PSGetShaderResources(slot, 1, pixel_views[slot].GetAddressOf());
  const GameBuffer matrices = BufferOf(matrices_view.Get());
  const GameBuffer records = BufferOf(pixel_views[2].Get());
  const Geometry geometry = BoundGeometry(context);
  if (matrices.desc.StructureByteStride != 64 || (matrices.first + draw.instances) * 64u > matrices.desc.ByteWidth || records.desc.StructureByteStride != 24
      || (records.first + draw.instances) * 24u > records.desc.ByteWidth || !geometry.vertices) {
    Say("the banners' tables aren't the known ones; their motion is the camera's.");
    return false;
  }
  if (state.banner_frames[state.now] != state.frame) {
    state.banner_frames[state.now] = state.frame;
    constexpr std::array<UINT, 4> NONE_TAKEN = {};
    context->ClearUnorderedAccessViewUint(state.taken.uav.Get(), NONE_TAKEN.data());
  }
  CopyBytes(context, set.matrices.buffer.Get(), set.count * 64u, matrices.buffer.Get(), matrices.first * 64u, draw.instances * 64u);
  CopyBytes(context, set.records.buffer.Get(), set.count * 24u, records.buffer.Get(), records.first * 24u, draw.instances * 24u);

  // The cloth: the game writes its vertices each frame. An index can't reach past the draw's own number of indices in a mesh drawn
  // whole from its first vertex; one that does takes this frame's cloth (motion_banner.vs).
  BannerInfo info = {
      .group = Hash(std::array{Address(geometry.indices.Get()), uint64_t{geometry.index_offset}, uint64_t{draw.first}, uint64_t{draw.count},
                               Address(pixel_views[0].Get()), Address(pixel_views[1].Get())}),
      .cloth = set.cloth_used,
      .cloth_stride = geometry.stride,
  };
  D3D11_BUFFER_DESC vertices = {};
  geometry.vertices->GetDesc(&vertices);
  const int64_t start = int64_t{geometry.offset} + (int64_t{draw.base_vertex} * geometry.stride);
  if (geometry.stride >= 12 && geometry.stride % 4 == 0 && start >= 0 && start < vertices.ByteWidth) {
    const UINT count = std::min(draw.count, (vertices.ByteWidth - static_cast<UINT>(start)) / geometry.stride);
    if (count * geometry.stride <= CLOTH_BYTES - set.cloth_used) {
      if (count != 0) CopyBytes(context, set.cloth.buffer.Get(), set.cloth_used, geometry.vertices.Get(), static_cast<UINT>(start), count * geometry.stride);
      info.cloth_count = count;
      set.cloth_used += count * geometry.stride;
    } else {
      Say("no room for all banners' cloth; the rest moves as a whole.");
    }
  }
  const std::vector<BannerInfo> infos(draw.instances, info);
  const D3D11_BOX box = {.left = set.count * UINT{sizeof(BannerInfo)}, .top = 0, .front = 0, .right = (set.count + draw.instances) * UINT{sizeof(BannerInfo)}, .bottom = 1, .back = 1};
  context->UpdateSubresource(set.infos.buffer.Get(), 0, &box, infos.data(), 0, 0);

  constants->has_last = (constants->has_last != 0 && state.banner_frames[state.now ^ 1u] + 1 == state.frame) ? 1u : 0u;
  constants->first_row = set.count;
  if (constants->has_last != 0) {
    const std::array<uint32_t, 4> pass = {set.count, draw.instances, last.count, info.group};
    context->UpdateSubresource(state.pass_constants.Get(), 0, nullptr, pass.data(), 0, 0);
    ComPtr<ID3D11ComputeShader> game_shader;
    context->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    ComPtr<ID3D11Buffer> game_constants;
    UINT first_constant = 0;
    UINT constant_count = 0;
    context->CSGetConstantBuffers1(0, 1, game_constants.GetAddressOf(), &first_constant, &constant_count);
    std::array<ComPtr<ID3D11ShaderResourceView>, 5> game_views;
    for (UINT slot = 0; slot < game_views.size(); ++slot) context->CSGetShaderResources(slot, 1, game_views[slot].GetAddressOf());
    std::array<ComPtr<ID3D11UnorderedAccessView>, 2> game_uavs;
    for (UINT slot = 0; slot < game_uavs.size(); ++slot) context->CSGetUnorderedAccessViews(slot, 1, game_uavs[slot].GetAddressOf());

    const std::array<ID3D11UnorderedAccessView*, 2> uavs = {state.matches.uav.Get(), state.taken.uav.Get()};
    const std::array<ID3D11ShaderResourceView*, 5> inputs = {set.matrices.view.Get(), set.records.view.Get(), last.matrices.view.Get(), last.records.view.Get(),
                                                             last.infos.view.Get()};
    context->CSSetShader(state.match_shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, state.pass_constants.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
    context->CSSetShaderResources(0, 5, inputs.data());
    context->Dispatch(1, 1, 1);

    context->CSSetShader(game_shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers1(0, 1, game_constants.GetAddressOf(), (game_constants ? &first_constant : nullptr), (game_constants ? &constant_count : nullptr));
    const std::array<ID3D11UnorderedAccessView*, 2> uavs_back = {game_uavs[0].Get(), game_uavs[1].Get()};
    context->CSSetUnorderedAccessViews(0, 2, uavs_back.data(), nullptr);
    std::array<ID3D11ShaderResourceView*, 5> views_back = {};
    std::ranges::transform(game_views, views_back.begin(), [](const auto& view) { return view.Get(); });
    context->CSSetShaderResources(0, 5, views_back.data());
  }
  set.count += draw.instances;
  *views = {nullptr, nullptr, nullptr, state.matches.view.Get(), nullptr, nullptr, last.matrices.view.Get(), last.infos.view.Get(), last.cloth.view.Get()};
  return true;
}

// The grass's wind rows of this frame kept, last frame's for its redraw's b10 (none: this frame's, no sway of its own).
inline bool PrepareGrass(ID3D11DeviceContext1* context, const Shader& shader, const Constants& constants, ComPtr<ID3D11Buffer>* wind) {
  ComPtr<ID3D11ShaderResourceView> blades;
  context->VSGetShaderResources(0, 1, blades.GetAddressOf());
  ComPtr<ID3D11Buffer> game_rows;
  UINT first_constant = 0;
  UINT constant_count = 0;
  context->VSGetConstantBuffers1(0, 1, game_rows.GetAddressOf(), &first_constant, &constant_count);
  if (!game_rows) return false;
  const Geometry geometry = BoundGeometry(context);
  const uint32_t key = Hash(std::array{uint64_t{shader.hash}, Address(blades.Get()), Address(geometry.vertices.Get())});
  auto grass = std::ranges::find(state.grass, key, &Grass::key);
  if (grass == state.grass.end()) {
    if (state.grass.size() == GRASS_KINDS) {
      Say("more than 64 kinds of grass on screen; the rest has the camera's motion.");
      return false;
    }
    Grass made = {.key = key};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = GRASS_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    for (auto& rows : made.rows) {
      if (FAILED(state.device->CreateBuffer(&desc, nullptr, rows.GetAddressOf()))) return false;
    }
    grass = state.grass.insert(state.grass.end(), std::move(made));
  }
  if (grass->frames[state.now] != state.frame) {
    grass->frames[state.now] = state.frame;
    CopyBytes(context, grass->rows[state.now].Get(), 0, game_rows.Get(), first_constant * 16u, GRASS_BYTES);
  }
  const bool known = constants.has_last != 0 && grass->frames[state.now ^ 1u] + 1 == state.frame;
  *wind = grass->rows[known ? (state.now ^ 1u) : state.now];
  return true;
}

// What our shaders of a draw are given; the first one of a frame clears the target. False: no room.
inline bool Upload(ID3D11DeviceContext1* context, const Constants& constants) {
  if (state.target_frame != state.frame) {
    constexpr std::array<float, 4> NOT_WRITTEN = {};
    context->ClearRenderTargetView(state.target_view.Get(), NOT_WRITTEN.data());
    state.target_frame = state.frame;
  }
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(state.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
  std::memcpy(mapped.pData, &constants, sizeof(constants));
  context->Unmap(state.constants.Get(), 0);
  return true;
}

// Ours in the game's places for one draw: the shaders, the constants (`wind`: b10), last frame's tables, the motion target beside the
// game's depth. Everything else stays the game's.
inline void Bind(ID3D11DeviceContext1* context, const Shader& shader, ID3D11PixelShader* pixel_shader, ID3D11Buffer* wind,
                 const std::array<ID3D11ShaderResourceView*, VIEW_COUNT>& views, GameBindings* game) {
  context->VSGetShader(game->vertex_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  context->PSGetShader(game->pixel_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  context->OMGetRenderTargets(0, nullptr, game->depth.ReleaseAndGetAddressOf());
  context->OMGetBlendState(game->blend.ReleaseAndGetAddressOf(), game->blend_factor.data(), &game->sample_mask);
  context->VSGetConstantBuffers1(9, 2, game->constants.data(), game->first_constants.data(), game->constant_counts.data());
  context->VSGetShaderResources(FIRST_VIEW, VIEW_COUNT, game->views.data());

  const std::array<ID3D11Buffer*, 2> constants = {state.constants.Get(), wind};
  context->VSSetShader(state.vertex_shaders[static_cast<size_t>(&shader - SHADERS.data())].Get(), nullptr, 0);
  context->PSSetShader(pixel_shader, nullptr, 0);
  context->VSSetConstantBuffers(9, 2, constants.data());
  context->VSSetShaderResources(FIRST_VIEW, VIEW_COUNT, views.data());
  context->OMSetRenderTargets(1, state.target_view.GetAddressOf(), game->depth.Get());
  // The game's may write no colour: it has no target here.
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
}

inline void Restore(ID3D11DeviceContext1* context, GameBindings* game) {
  context->OMSetRenderTargets(0, nullptr, game->depth.Get());
  context->OMSetBlendState(game->blend.Get(), game->blend_factor.data(), game->sample_mask);
  context->VSSetShader(game->vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(game->pixel_shader.Get(), nullptr, 0);
  context->VSSetShaderResources(FIRST_VIEW, VIEW_COUNT, game->views.data());
  for (UINT slot = 0; slot < game->constants.size(); ++slot) {
    ID3D11Buffer*& constants = game->constants[slot];
    if (constants == nullptr) {
      context->VSSetConstantBuffers(9 + slot, 1, &constants);
      continue;
    }
    context->VSSetConstantBuffers1(9 + slot, 1, &constants, &game->first_constants[slot], &game->constant_counts[slot]);
    constants->Release();
    constants = nullptr;
  }
  for (auto*& view : game->views) {
    if (view != nullptr) view->Release();
    view = nullptr;
  }
}

inline Constants ConstantsOf(const Frame& frame) {
  return {
      .now = frame.view_projection,
      .last = frame.previous_view_projection,
      .render_size = {static_cast<float>(frame.size[0]), static_cast<float>(frame.size[1])},
      .has_last = (frame.continued ? 1u : 0u),
  };
}

}  // namespace internal

inline const Shader* Find(uint32_t hash) {
  const auto shader = std::ranges::find(SHADERS, hash, &Shader::hash);
  return (shader != SHADERS.end()) ? &*shader : nullptr;
}

// A draw of the main view's depth prepass: no colour target, a depth target of the render's size with one sample that it writes, the
// whole of it. Its viewport's corner: the jitter may have moved it (dlaa.hpp JitterViewport), so the caller says which are right.
inline bool IsPrepass(ID3D11DeviceContext* context, const std::array<UINT, 2>& size, bool viewport_moved) {
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  context->RSGetViewports(&count, &viewport);
  if (count == 0 || viewport.Width != static_cast<float>(size[0]) || viewport.Height != static_cast<float>(size[1])
      || (!viewport_moved && (viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f))) {
    return false;
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets.data(), depth.GetAddressOf());
  bool colour = false;
  for (auto* target : targets) {
    if (target == nullptr) continue;
    colour = true;
    target->Release();
  }
  if (colour || !depth) return false;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT reference = 0;
  context->OMGetDepthStencilState(depth_state.GetAddressOf(), &reference);
  if (depth_state != internal::state.prepass_depth_state) {
    // None bound: the default writes.
    D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
    if (depth_state) depth_state->GetDesc(&desc);
    if (desc.DepthEnable == FALSE || desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL) return false;
    internal::state.prepass_depth_state = std::move(depth_state);
  }
  if (depth != internal::state.prepass_depth || internal::state.target_size != size) {
    ComPtr<ID3D11Resource> resource;
    depth->GetResource(resource.GetAddressOf());
    D3D11_TEXTURE2D_DESC desc = {};
    if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
    if (desc.Width != size[0] || desc.Height != size[1] || desc.SampleDesc.Count != 1) return false;
    internal::state.prepass_depth = std::move(depth);
  }
  return true;
}

// A soldiers' draw of the prepass (IsPrepass) that is about to run, `pixel_shader` the game's: ours in place of its two shaders until
// EndSoldiers. False: it runs as the game made it.
inline bool BeginSoldiers(ID3D11DeviceContext1* context, const Frame& frame, const Shader& shader, uint32_t pixel_shader, const DrawCall& draw) {
  using internal::state;
  if (draw.instances == 0 || draw.count == 0 || !internal::BeginFrame(context, frame)) return false;
  internal::Constants constants = internal::ConstantsOf(frame);
  std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> views = {};
  // Without a last frame the upscaler starts anew and takes no motion; the next frame needs this one's soldiers.
  if (!internal::PrepareSoldiers(context, shader, draw, &constants, &views) || !frame.continued) return false;
  const auto known = std::ranges::find(SOLDIER_PIXEL_SHADERS, pixel_shader, &PixelShader::hash);
  if (known == SOLDIER_PIXEL_SHADERS.end()) {
    internal::Say("soldiers drawn with a pixel shader that isn't known; their motion is the camera's.");
    return false;
  }
  if (!internal::Upload(context, constants)) return false;
  internal::Bind(context, shader, state.soldier_pixel_shaders[static_cast<size_t>(known - SOLDIER_PIXEL_SHADERS.begin())].Get(), nullptr, views,
                 &state.soldier_bindings);
  return true;
}
inline void EndSoldiers(ID3D11DeviceContext1* context) { internal::Restore(context, &internal::state.soldier_bindings); }

// Behind a banners' or grass's draw of the prepass (IsPrepass), the game's bindings still in place: once more, into the motion target.
inline void Redraw(ID3D11DeviceContext1* context, const Frame& frame, const Shader& shader, const DrawCall& draw) {
  using internal::state;
  if (draw.instances == 0 || draw.count == 0 || !internal::BeginFrame(context, frame)) return;
  internal::Constants constants = internal::ConstantsOf(frame);
  std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> views = {};
  ComPtr<ID3D11Buffer> wind;
  const bool prepared = (shader.kind == Kind::BANNER) ? internal::PrepareBanners(context, draw, &constants, &views)
                                                      : internal::PrepareGrass(context, shader, constants, &wind);
  if (!prepared || !frame.continued || !internal::Upload(context, constants)) return;
  internal::GameBindings game;
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT game_reference = 0;
  context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_reference);
  internal::Bind(context, shader, state.pixel_shader.Get(), wind.Get(), views, &game);
  context->OMSetDepthStencilState(state.equal.Get(), 0);
  if (draw.indexed) {
    context->DrawIndexedInstanced(draw.count, draw.instances, draw.first, draw.base_vertex, draw.first_instance);
  } else {
    context->DrawInstanced(draw.count, draw.instances, draw.first, draw.first_instance);
  }
  internal::Restore(context, &game);
  context->OMSetDepthStencilState(game_depth_state.Get(), game_reference);
}

// The motion target when `frame`'s draws are in it; null: none, everything's motion is the camera's.
inline ID3D11ShaderResourceView* Target(uint64_t frame) {
  return (internal::state.target_frame == frame) ? internal::state.target_srv.Get() : nullptr;
}

// The frame's end (dlaa.hpp RunUpscaler, which puts the compute stage's t0 to t3, u0, u1 and b0 back): its soldiers into the table
// the next frame looks them up in.
inline void KeepSoldiers(ID3D11DeviceContext* context, uint64_t frame) {
  using internal::state;
  if (!state.device || state.failed || state.frame != frame || state.drawn.empty() || state.entries_frame == frame) return;
  const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(state.drawn.size() * sizeof(internal::DrawnUnit)), .bottom = 1, .back = 1};
  context->UpdateSubresource(state.draws.buffer.Get(), 0, &box, state.drawn.data(), 0, 0);
  const std::array<uint32_t, 4> pass = {static_cast<uint32_t>(state.drawn.size()), state.soldier_count};
  context->UpdateSubresource(state.pass_constants.Get(), 0, nullptr, pass.data(), 0, 0);
  constexpr std::array<UINT, 4> END = {};
  context->ClearUnorderedAccessViewUint(state.heads.uav.Get(), END.data());
  const auto& tables = state.soldiers[state.now].tables;
  const std::array<ID3D11ShaderResourceView*, 4> views = {state.draw_constants.view.Get(), state.draws.view.Get(), tables[internal::TABLE_ENTRIES].copy.view.Get(),
                                                          tables[internal::TABLE_RECORDS].copy.view.Get()};
  const std::array<ID3D11UnorderedAccessView*, 2> uavs = {state.entries.uav.Get(), state.heads.uav.Get()};
  context->CSSetConstantBuffers(0, 1, state.pass_constants.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 2, uavs.data(), nullptr);
  context->CSSetShaderResources(0, 4, views.data());
  for (auto* shader : {state.entries_shader.Get(), state.twins_shader.Get()}) {
    context->CSSetShader(shader, nullptr, 0);
    context->Dispatch((state.soldier_count + 63u) / 64u, 1, 1);
  }
  constexpr std::array<ID3D11ShaderResourceView*, 4> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_UAVS = {};
  context->CSSetShaderResources(0, 4, NO_VIEWS.data());
  context->CSSetUnorderedAccessViews(0, 2, NO_UAVS.data(), nullptr);
  state.entries_frame = frame;
}

// Everything let go (the row or the upscaler off, the device gone).
inline void Release() {
  if (!internal::state.device) return;
  internal::state = {};
  for (auto& buffer : internal::followed) buffer.store(0);
}

inline void Install() {
  talesofarise::dlss::constants::log_tag = "[Rome Remastered constants]";
  talesofarise::dlss::constants::Use(DLL_PROCESS_ATTACH);
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::register_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
}

inline void Uninstall() {
  talesofarise::dlss::constants::Use(DLL_PROCESS_DETACH);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
}

}  // namespace twromeremastered::unit_motion
