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
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "./attila64_plugin/soldier_key.h"
#include "./soldier_motion.hpp"

// The passes after the soldiers' draws (Attila, R-2397): every soldier's last frame looked up (soldier_lists.cs,
// soldier_past.cs), then the motion of the pixels their draws left numbers in (soldier_corners.cs, soldier_pixels.cs).
namespace twattila::soldier_motion {

using Texel = std::array<uint32_t, 4>;

// A typed buffer (`structure` != 0: a structured one) and its views.
struct PassBuffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  UINT count = 0;
};

// Room for `count` elements: made anew where `*buffer` has fewer, a power of two of them (the lists by place take their cell by
// the last bits), with what it held.
inline HRESULT ReservePassBuffer(ID3D11Device* device, ID3D11DeviceContext* native, DXGI_FORMAT format, UINT element_bytes, UINT count,
                                 PassBuffer* buffer, UINT misc_flags = 0) {
  if (buffer->count >= count) return S_OK;
  PassBuffer made = {.count = std::bit_ceil(count)};
  const bool structured = format == DXGI_FORMAT_UNKNOWN;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = made.count * element_bytes, .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                  .MiscFlags = misc_flags | (structured ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u),
                                  .StructureByteStride = (structured ? element_bytes : 0u)};
  D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  srv_desc.Buffer.NumElements = made.count;
  D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = format, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  uav_desc.Buffer.NumElements = made.count;
  if (const HRESULT result = device->CreateBuffer(&desc, nullptr, made.buffer.GetAddressOf()); FAILED(result)) return result;
  if (const HRESULT result = device->CreateShaderResourceView(made.buffer.Get(), &srv_desc, made.srv.GetAddressOf()); FAILED(result)) return result;
  if (const HRESULT result = device->CreateUnorderedAccessView(made.buffer.Get(), &uav_desc, made.uav.GetAddressOf()); FAILED(result)) return result;
  if (buffer->buffer) {
    native->CopySubresourceRegion(made.buffer.Get(), 0, 0, 0, 0, buffer->buffer.Get(), 0, nullptr);
  }
  *buffer = std::move(made);
  return S_OK;
}

// `data` from element `first` on.
template <typename Element>
void WritePassBuffer(ID3D11DeviceContext* native, std::span<const Element> data, UINT first, const PassBuffer& buffer) {
  if (data.empty()) return;
  const D3D11_BOX box = {.left = static_cast<UINT>(first * sizeof(Element)), .top = 0, .front = 0,
                         .right = static_cast<UINT>((first + data.size()) * sizeof(Element)), .bottom = 1, .back = 1};
  native->UpdateSubresource(buffer.buffer.Get(), 0, &box, data.data(), 0, 0);
}

// soldier_past.hlsli's soldier_past_frame (b0).
struct PastConstants {
  uint32_t phase = 0;
  uint32_t block_count = 0;
  uint32_t past_block_count = 0;
  uint32_t last_cell = 0;
  float time_step = 0.f;
  uint32_t campaign = 0;
  uint32_t key_slots = 0;
  uint32_t key_frame = 0;
  uint32_t move_count = 0;
  uint32_t last_sibling_cell = 0;
  uint32_t first_block = 0;
  uint32_t unused = 0;
};

// soldier_pixels.hlsli's soldier_pixels_dispatch (b1).
struct PixelConstants {
  uint32_t dispatch = 0;
  uint32_t draw_blocks = 0;
  uint32_t first_triangles = 0;
  uint32_t unused = 0;
};

// The plugin's table of who a soldier is, of the frame now drawn (attila64_plugin/soldier_key.h); empty: everyone is found by
// place.
struct KeyTable {
  std::span<const attila64_plugin::SoldierKeySlot> keys;
  std::span<const std::array<float, 4>> moves;  // plugin_block.h SoldierMove
  uint32_t frame = 0;
};

// soldier_past.hlsli's numbers of the look-up's buffers.
constexpr UINT STATE_TEXELS = 3;
constexpr UINT PLACE_ENTRIES = 4;
constexpr UINT NUMBER_CELLS = 131072 + 65536;
constexpr UINT COUNTS = 17;
constexpr UINT ARGUMENT_WORDS = 15;
// soldier_pixels.hlsli's.
constexpr UINT MESH_BUFFERS = 16;
constexpr UINT INDEX_SLOT = 16;
constexpr UINT VERTEX_SLOT = 32;
constexpr UINT PASS_VIEWS = VERTEX_SLOT + MESH_BUFFERS;
constexpr UINT TRIANGLES_A_GROUP = 64;
constexpr UINT CHECK_COUNTS = 2;
constexpr size_t CHECK_READBACKS = 4;
// The live check's limit: this many frames in a row with more than a thousandth of the read pixels refused, and at least as many.
constexpr UINT REFUSED_FRAMES = 3;
constexpr UINT REFUSED_PIXELS = 100;
// So many presents without soldiers end a battle.
constexpr UINT COUNTED_FRAMES = 600;
constexpr UINT FRAMES_BETWEEN = 300;

struct Passes {
  ComPtr<ID3D11ComputeShader> lists;
  ComPtr<ID3D11ComputeShader> past;
  ComPtr<ID3D11ComputeShader> corners;
  ComPtr<ID3D11ComputeShader> pixels;
  ComPtr<ID3D11ComputeShader> pixels_depth;  // where the targets have the view depth
  ComPtr<ID3D11Buffer> past_constants;
  ComPtr<ID3D11Buffer> pixel_constants;
  ComPtr<ID3D11Buffer> view_constants;  // motion.hlsli motion_VS
  // This frame's and the last one's, by the records' side (Records::index).
  struct Side {
    PassBuffer blocks;
    PassBuffer states;
    PassBuffer counts;
    UINT looked_up = 0;           // blocks
    uint64_t frame = UINT64_MAX;  // UINT64_MAX: not all of its records have a state
  };
  std::array<Side, 2> sides;
  PassBuffer taken_by;
  PassBuffer least;
  PassBuffer asks;
  PassBuffer pasts;
  PassBuffer sibling_cells;
  PassBuffer sibling_next;
  PassBuffer cells;
  PassBuffer entries;
  PassBuffer number_cells;
  PassBuffer numbers;
  PassBuffer arguments;
  PassBuffer keys;
  PassBuffer moves;
  uint32_t keys_frame = 0;  // the plugin's frame whose table `keys` and `moves` hold (UploadKeys)
  PassBuffer block_draws;
  PassBuffer draws;
  PassBuffer triangle_groups;
  PassBuffer corner_cells;
  PassBuffer corner_entries;
  MeshViews mesh_views;
  // The live check's counts of a frame (soldier_pixels.cs soldier_checked), read back CHECK_READBACKS frames later without a wait.
  PassBuffer checked;
  std::array<ComPtr<ID3D11Buffer>, CHECK_READBACKS> check_readbacks;
  // Whether every draw of a readback's frame had the geometry shader's numbers; none: nothing was copied into it yet (a buffer made
  // without data may hold anything).
  std::array<std::optional<bool>, CHECK_READBACKS> check_by_geometry;
  uint64_t checked_frame = UINT64_MAX;
  UINT frames_refused = 0;           // in a row, of one form
  bool refused_by_geometry = false;  // that form
  // The look-up's counts (soldier_past.hlsli COUNT_...) of a battle's first COUNTED_FRAMES frames with soldiers, for the log.
  std::array<uint64_t, COUNTS> counted = {};
  UINT frames_counted = 0;
  UINT frames_without = 0;  // in a row, presents without soldiers
};

// The compute bindings the passes change, as they were.
struct ComputeState {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11Buffer>, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants;
  std::array<ComPtr<ID3D11ShaderResourceView>, PASS_VIEWS> views;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> outputs;
};
// An array of ComPtr is an array of its pointers (WRL's layout, which GetAddressOf hands out).
static_assert(sizeof(ComputeState::views) == PASS_VIEWS * sizeof(void*));

inline ComputeState SaveComputeState(ID3D11DeviceContext* native) {
  ComputeState state;
  native->CSGetShader(state.shader.GetAddressOf(), nullptr, nullptr);
  native->CSGetConstantBuffers(0, static_cast<UINT>(state.constants.size()), state.constants[0].GetAddressOf());
  native->CSGetShaderResources(0, static_cast<UINT>(state.views.size()), state.views[0].GetAddressOf());
  native->CSGetUnorderedAccessViews(0, static_cast<UINT>(state.outputs.size()), state.outputs[0].GetAddressOf());
  return state;
}

inline void RestoreComputeState(ID3D11DeviceContext* native, const ComputeState& state) {
  native->CSSetShader(state.shader.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, static_cast<UINT>(state.constants.size()), state.constants[0].GetAddressOf());
  // Ours leave the outputs before the game's views of what they wrote come back.
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(state.outputs.size()), state.outputs[0].GetAddressOf(), nullptr);
  native->CSSetShaderResources(0, static_cast<UINT>(state.views.size()), state.views[0].GetAddressOf());
}

inline HRESULT MakePasses(ID3D11Device* device, const PassShaders& code, Passes* passes) {
  using Shader = std::pair<std::span<const uint8_t>, ComPtr<ID3D11ComputeShader>*>;
  for (const auto& [bytes, shader] : {Shader{code.lists, &passes->lists}, Shader{code.past, &passes->past}, Shader{code.corners, &passes->corners},
                                      Shader{code.pixels, &passes->pixels}, Shader{code.pixels_depth, &passes->pixels_depth}}) {
    if (const HRESULT result = device->CreateComputeShader(bytes.data(), bytes.size(), nullptr, shader->GetAddressOf()); FAILED(result)) return result;
  }
  const auto make = [device](UINT bytes, ComPtr<ID3D11Buffer>* buffer) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    return device->CreateBuffer(&desc, nullptr, buffer->GetAddressOf());
  };
  if (const HRESULT result = make(sizeof(PastConstants), &passes->past_constants); FAILED(result)) return result;
  for (auto& readback : passes->check_readbacks) {
    constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = (CHECK_COUNTS + COUNTS) * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (const HRESULT result = device->CreateBuffer(&DESC, nullptr, readback.GetAddressOf()); FAILED(result)) return result;
  }
  return make(sizeof(PixelConstants), &passes->pixel_constants);
}

// The frame's draws and where what they left is.
struct FrameDraws {
  uint64_t frame = 0;
  std::span<const Draw> draws;
  const Records* records = nullptr;
  const BonePages* pages = nullptr;
  float time_step = 0.f;  // the game's time since the last frame
  uint32_t campaign = 0;  // frame_history::PlacementWord
  bool cut = false;  // the camera's: nobody has a last frame
};

inline UINT RecordBlocks(const Records& records) {
  return (records.sides[records.index].count + BLOCK - 1) / BLOCK;
}

namespace internal {

inline void BindPass(ID3D11DeviceContext* native, ID3D11ComputeShader* shader, std::span<ID3D11ShaderResourceView* const> views,
                     std::span<ID3D11UnorderedAccessView* const> outputs) {
  constexpr std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> NO_OUTPUTS = {};
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_OUTPUTS.size()), NO_OUTPUTS.data(), nullptr);
  native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
  native->CSSetShader(shader, nullptr, 0);
}

// The look-up's dispatches in order (soldier_past.cs has the reason). `arguments`: the word its size starts at in the indirect
// arguments (soldier_lists.cs LISTS_ARGUMENTS), -1: the size is known here.
struct PastStep {
  bool lists = false;
  uint32_t phase = 0;
  int arguments = -1;
};
constexpr uint32_t LISTS_NUMBER = 0;
constexpr uint32_t LISTS_FREE = 2;
constexpr uint32_t LISTS_ARGUMENTS = 3;
constexpr uint32_t LISTS_WIDE = 4;
constexpr int EVERY_BLOCK_SO_FAR = 12;  // JOIN: from the frame's first block on
constexpr std::array<PastStep, 21> PAST_STEPS = {{
    {.lists = true, .phase = LISTS_NUMBER},
    {.phase = 0},  // NAME
    {.lists = true, .phase = LISTS_ARGUMENTS},
    {.lists = true, .phase = 1, .arguments = 3},  // PLACE
    {.phase = 1, .arguments = 0},                 // SAME
    {.phase = 2, .arguments = 0},                 // AHEAD
    {.phase = 3, .arguments = 0},                 // CLAIM
    {.phase = 4, .arguments = 0},                 // STOOD
    {.phase = 3, .arguments = 0},                 // CLAIM
    {.phase = 5, .arguments = 0},                 // PLACED
    {.lists = true, .phase = LISTS_ARGUMENTS},
    {.lists = true, .phase = LISTS_WIDE, .arguments = 9},
    {.phase = 10, .arguments = 6},                  // GUESS
    {.phase = 3, .arguments = 6},                   // CLAIM
    {.phase = 11, .arguments = 6},                  // GUESSED
    {.phase = 6, .arguments = EVERY_BLOCK_SO_FAR},  // JOIN
    {.lists = true, .phase = LISTS_FREE, .arguments = 9},
    {.phase = 7, .arguments = 6},  // ANY
    {.phase = 3, .arguments = 6},  // CLAIM
    {.phase = 8, .arguments = 6},  // JOIN_ANY
    {.phase = 9, .arguments = 6},  // LAST
}};

}  // namespace internal

// The plugin's table on the card, once a frame: for its first look-up or its first card (object_motion.hpp
// MotionKind::SPRITE), whichever comes first.
inline HRESULT UploadKeys(ID3D11Device* device, ID3D11DeviceContext* native, const KeyTable& table, Passes* passes) {
  if (table.keys.empty() || passes->keys_frame == table.frame) return S_OK;
  for (const HRESULT result :
       {ReservePassBuffer(device, native, DXGI_FORMAT_UNKNOWN, sizeof(attila64_plugin::SoldierKeySlot), static_cast<UINT>(table.keys.size()),
                          &passes->keys),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, static_cast<UINT>(table.moves.size()), &passes->moves)}) {
    if (FAILED(result)) return result;
  }
  WritePassBuffer(native, table.keys, 0, passes->keys);
  WritePassBuffer(native, table.moves, 0, passes->moves);
  passes->keys_frame = table.frame;
  return S_OK;
}

// The last frame of every soldier drawn since the frame's last look-up (a part of the frame: soldier_past.hlsli
// soldier_first_block). It changes the compute bindings (ComputeState). Failed: their motion is not known, nor next frame's by
// them.
inline HRESULT LookUp(ID3D11Device* device, ID3D11DeviceContext* native, const FrameDraws& frame, const KeyTable& table, Passes* passes) {
  using namespace internal;
  const Records& records = *frame.records;
  const auto& now = records.sides[records.index];
  const auto& last = records.sides[records.index ^ 1];
  auto& side = passes->sides[records.index];
  const auto& past = passes->sides[records.index ^ 1];
  if (side.frame != frame.frame) {
    side.frame = frame.frame;
    side.looked_up = 0;
  }
  const UINT first_block = side.looked_up;
  const UINT blocks = RecordBlocks(records);
  if (blocks == first_block) return S_OK;
  const UINT past_blocks = (last.frame + 1 == frame.frame && past.frame == last.frame && !frame.cut ? past.looked_up : 0u);

  const UINT most = std::max(now.capacity, last.capacity);
  const auto reserve = [&](DXGI_FORMAT format, UINT element_bytes, UINT count, PassBuffer* buffer, UINT misc_flags = 0) {
    return ReservePassBuffer(device, native, format, element_bytes, count, buffer, misc_flags);
  };
  constexpr auto WORDS = DXGI_FORMAT_R32_UINT;
  constexpr auto TEXELS = DXGI_FORMAT_R32G32B32A32_UINT;
  for (const HRESULT result :
       {reserve(TEXELS, 16, now.capacity / BLOCK, &side.blocks), reserve(TEXELS, 16, now.capacity * STATE_TEXELS, &side.states),
        reserve(WORDS, 4, COUNTS, &side.counts), reserve(WORDS, 4, most, &passes->taken_by), reserve(WORDS, 4, most, &passes->least),
        reserve(WORDS, 4, most * 2, &passes->asks), reserve(WORDS, 4, most * 2, &passes->pasts), reserve(WORDS, 4, most, &passes->sibling_cells),
        reserve(WORDS, 4, most, &passes->sibling_next), reserve(WORDS, 4, most * 4, &passes->cells),
        reserve(TEXELS, 16, most * PLACE_ENTRIES, &passes->entries), reserve(TEXELS, 16, most, &passes->numbers),
        reserve(WORDS, 4, NUMBER_CELLS, &passes->number_cells),
        reserve(WORDS, 4, ARGUMENT_WORDS, &passes->arguments, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS),
        UploadKeys(device, native, table, passes)}) {
    if (FAILED(result)) {
      side.frame = UINT64_MAX;
      return result;
    }
  }

  // A draw that can not be read has no soldiers to look for.
  std::vector<Texel> texels(blocks - first_block);
  for (const Draw& draw : frame.draws) {
    if (draw.page == NO_SLOT || draw.first_record / BLOCK < first_block) continue;
    for (UINT record = 0; record < draw.records; record += BLOCK) {
      texels[((draw.first_record + record) / BLOCK) - first_block] = {draw.mesh, draw.material, draw.page,
                                                                      std::min(draw.records - record, BLOCK) | (draw.page_width << 8)};
    }
  }
  WritePassBuffer<Texel>(native, texels, first_block, side.blocks);

  constexpr std::array<UINT, 4> ZERO = {};
  constexpr std::array<UINT, 4> NOBODY = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  if (first_block == 0) {
    native->ClearUnorderedAccessViewUint(passes->taken_by.uav.Get(), NOBODY.data());
    native->ClearUnorderedAccessViewUint(passes->number_cells.uav.Get(), ZERO.data());
    native->ClearUnorderedAccessViewUint(side.counts.uav.Get(), ZERO.data());
  }
  // The distances of an earlier part's asks are settled: a soldier of this one measures against its own alone.
  native->ClearUnorderedAccessViewUint(passes->least.uav.Get(), NOBODY.data());
  native->ClearUnorderedAccessViewUint(passes->cells.uav.Get(), ZERO.data());
  native->ClearUnorderedAccessViewUint(passes->sibling_cells.uav.Get(), ZERO.data());

  PastConstants constants = {.block_count = blocks - first_block, .past_block_count = past_blocks, .last_cell = passes->cells.count - 1,
                             .time_step = std::max(frame.time_step, 0.f), .campaign = frame.campaign,
                             .key_slots = static_cast<uint32_t>(table.keys.size()), .key_frame = table.frame,
                             .move_count = static_cast<uint32_t>(table.moves.size()), .last_sibling_cell = passes->sibling_cells.count - 1};
  native->CSSetConstantBuffers(0, 1, passes->past_constants.GetAddressOf());
  for (const PastStep& step : PAST_STEPS) {
    if (step.lists && (step.phase == LISTS_WIDE || step.phase == LISTS_FREE)) {
      native->ClearUnorderedAccessViewUint(passes->cells.uav.Get(), ZERO.data());
    }
    constants.phase = step.phase;
    constants.first_block = (step.arguments == EVERY_BLOCK_SO_FAR ? 0u : first_block);
    native->UpdateSubresource(passes->past_constants.Get(), 0, nullptr, &constants, 0, 0);
    const bool sizes = step.lists && step.phase == LISTS_ARGUMENTS;
    std::array<ID3D11ShaderResourceView*, 13> views = {now.srv.Get(), side.blocks.srv.Get(), last.srv.Get(), past.blocks.srv.Get(),
                                                       past.states.srv.Get()};
    views[12] = past.counts.srv.Get();
    if (step.lists) {
      views[5] = passes->taken_by.srv.Get();
      views[6] = (sizes ? side.counts.srv.Get() : nullptr);
      BindPass(native, passes->lists.Get(), views,
               std::array{passes->cells.uav.Get(), passes->entries.uav.Get(), passes->number_cells.uav.Get(), passes->numbers.uav.Get(),
                          (sizes ? passes->arguments.uav.Get() : nullptr)});
    } else {
      views[5] = passes->keys.srv.Get();
      views[6] = passes->moves.srv.Get();
      views[7] = passes->cells.srv.Get();
      views[8] = passes->entries.srv.Get();
      views[9] = passes->number_cells.srv.Get();
      views[10] = passes->numbers.srv.Get();
      views[11] = frame.pages->srv.Get();
      BindPass(native, passes->past.Get(), views,
               std::array{passes->taken_by.uav.Get(), passes->least.uav.Get(), passes->asks.uav.Get(), passes->pasts.uav.Get(),
                          side.states.uav.Get(), side.counts.uav.Get(), passes->sibling_cells.uav.Get(), passes->sibling_next.uav.Get()});
    }
    if (step.arguments >= 0) {
      native->DispatchIndirect(passes->arguments.buffer.Get(), static_cast<UINT>(step.arguments) * 4);
    } else if (sizes) {
      native->Dispatch(1, 1, 1);
    } else if (step.lists) {
      // The frame's first part made the lists by number for all.
      native->Dispatch((first_block == 0 ? past_blocks : 0u), 1, 1);
    } else {
      native->Dispatch(blocks - first_block, 1, 1);
    }
  }
  side.looked_up = blocks;
  return S_OK;
}

// Whether soldiers were drawn since the last look-up of theirs.
inline bool Waiting(const FrameDraws& frame, const Passes& passes) {
  const auto& side = passes.sides[frame.records->index];
  return !frame.draws.empty() && (side.frame != frame.frame || side.looked_up < RecordBlocks(*frame.records));
}

// soldier_pixels.hlsli's flags of a draw.
constexpr uint32_t DRAW_VERTEX_SHIFT = 4;
constexpr uint32_t DRAW_FOUR_BONES = 1u << 8;
constexpr uint32_t DRAW_BY_VERTEX = 1u << 9;
constexpr uint32_t DRAW_FRONT = 1u << 10;
constexpr uint32_t DRAW_BACK = 1u << 11;
constexpr uint32_t DRAW_READABLE = 1u << 12;
constexpr uint32_t DRAW_DISPATCH_SHIFT = 16;

// The soldiers' pixels in `drawn` (the draws' two targets: a motion or a soldier's numbers, a depth or his mark) made motions, the
// others handed on, all into `resolved`, `size` pixels. The frame's soldiers are looked up (LookUp). `view_constants`: motion.hlsli's motion_VS of the frame, its rows taking places from the eye. It
// changes the compute bindings. Failed: nothing was written. Targets whose depth has a second channel (the view depth) get the shader made
// with SOLDIER_WITH_DEPTH (soldier_pixels.cs), and `normals` is its.
inline HRESULT ResolvePixels(ID3D11Device* device, ID3D11DeviceContext* native, const FrameDraws& frame, std::span<const std::byte> view_constants,
                             const std::array<UINT, 2>& size, const std::array<ID3D11ShaderResourceView*, 2>& drawn,
                             const std::array<ID3D11UnorderedAccessView*, 2>& resolved, Passes* passes, ID3D11UnorderedAccessView* normals = nullptr) {
  using namespace internal;
  const Records& records = *frame.records;
  const auto& side = passes->sides[records.index];
  const UINT blocks = RecordBlocks(records);
  // The dispatches: each the meshes it reads (MESH_BUFFERS index and as many vertex buffers) and its groups of triangles.
  struct Dispatch {
    std::vector<ID3D11ShaderResourceView*> indices;
    std::vector<ID3D11ShaderResourceView*> vertices;
    std::vector<Texel> triangles;
  };
  std::vector<Dispatch> dispatches(1);
  std::vector<uint32_t> block_draws(blocks, UINT32_MAX);
  std::vector<std::array<Texel, 4>> draws(frame.draws.size());
  // A mesh's lists by (its dispatch, index buffer's slot, first index, triangles): its first cell, first entry and last cell.
  std::map<std::array<uint32_t, 4>, std::array<uint32_t, 3>> corner_lists;
  UINT corner_cells = 0;
  UINT corner_entries = 0;
  ReleaseMeshViews(frame.frame, &passes->mesh_views);
  for (size_t index = 0; index < draws.size(); ++index) {
    const Draw& draw = frame.draws[index];
    auto& texels = draws[index];
    for (UINT record = 0; record < draw.records; record += BLOCK) {
      block_draws[(draw.first_record + record) / BLOCK] = static_cast<uint32_t>(index);
    }
    texels[0] = {draw.first_record, draw.records, 0, draw.index_count / 3};
    const UINT index_bytes = (draw.index_format == DXGI_FORMAT_R16_UINT ? 2u : 4u);
    ID3D11ShaderResourceView* indices = nullptr;
    ID3D11ShaderResourceView* vertices = nullptr;
    // The views are of whole words.
    if (side.frame != frame.frame || draw.page == NO_SLOT || (draw.index_format != DXGI_FORMAT_R16_UINT && draw.index_format != DXGI_FORMAT_R32_UINT)
        || draw.index_offset % index_bytes != 0
        || ((draw.vertex_offset | draw.vertex_stride | draw.layout.position | draw.layout.bones | draw.layout.weights) % 4) != 0
        || FAILED(TakeMeshView(device, frame.frame, draw.index_buffer.Get(), draw.index_format, &passes->mesh_views, &indices))
        || FAILED(TakeMeshView(device, frame.frame, draw.vertex_buffer.Get(), DXGI_FORMAT_R32_UINT, &passes->mesh_views, &vertices))) {
      continue;
    }
    const auto slot_of = [](ID3D11ShaderResourceView* view, const std::vector<ID3D11ShaderResourceView*>& bound) {
      return static_cast<uint32_t>(std::ranges::find(bound, view) - bound.begin());
    };
    auto dispatch = std::ranges::find_if(dispatches, [&](const Dispatch& known) {
      return slot_of(indices, known.indices) < MESH_BUFFERS && slot_of(vertices, known.vertices) < MESH_BUFFERS;
    });
    if (dispatch == dispatches.end()) {
      dispatch = dispatches.insert(dispatches.end(), Dispatch{});
    }
    const uint32_t index_slot = slot_of(indices, dispatch->indices);
    if (index_slot == dispatch->indices.size()) {
      dispatch->indices.push_back(indices);
    }
    const uint32_t vertex_slot = slot_of(vertices, dispatch->vertices);
    if (vertex_slot == dispatch->vertices.size()) {
      dispatch->vertices.push_back(vertices);
    }
    const auto number = static_cast<uint32_t>(dispatch - dispatches.begin());
    const uint32_t first_index = draw.first_index + (draw.index_offset / index_bytes);
    const uint32_t triangles = draw.index_count / 3;
    std::array<uint32_t, 3> lists = {};
    if (draw.number == NumberForm::VERTEX && triangles != 0) {
      const auto [known, added] = corner_lists.try_emplace({number, index_slot, first_index, triangles});
      if (added) {
        const uint32_t cells = std::bit_ceil(triangles);
        known->second = {corner_cells, corner_entries, cells - 1};
        for (uint32_t first = 0; first < triangles; first += TRIANGLES_A_GROUP) {
          dispatch->triangles.push_back({first_index + (first * 3), corner_entries + first, corner_cells,
                                         std::min(triangles - first, TRIANGLES_A_GROUP) | (index_slot << 8)
                                             | (static_cast<uint32_t>(std::countr_zero(cells)) << 16)});
        }
        corner_cells += cells;
        corner_entries += triangles;
      }
      lists = known->second;
    }
    texels[0][2] = first_index;
    texels[1] = {static_cast<uint32_t>(draw.base_vertex), draw.vertex_offset / 4, draw.vertex_stride / 4,
                 index_slot | (vertex_slot << DRAW_VERTEX_SHIFT) | (draw.four_bones ? DRAW_FOUR_BONES : 0u)
                     | (draw.number == NumberForm::VERTEX ? DRAW_BY_VERTEX : 0u) | (draw.cull != D3D11_CULL_FRONT ? DRAW_FRONT : 0u)
                     | (draw.cull != D3D11_CULL_BACK ? DRAW_BACK : 0u) | DRAW_READABLE | (number << DRAW_DISPATCH_SHIFT)};
    texels[2] = {draw.layout.position / 4, draw.layout.bones / 4, draw.layout.weights / 4, draw.page};
    texels[3] = {draw.page_width, lists[0], lists[1], lists[2]};
  }

  std::vector<Texel> triangle_groups;
  std::vector<UINT> first_triangles;
  for (const Dispatch& dispatch : dispatches) {
    first_triangles.push_back(static_cast<UINT>(triangle_groups.size()));
    triangle_groups.insert(triangle_groups.end(), dispatch.triangles.begin(), dispatch.triangles.end());
  }
  const auto draw_texels = std::span(reinterpret_cast<const Texel*>(draws.data()), draws.size() * 4);
  if (!passes->view_constants) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(view_constants.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, passes->view_constants.GetAddressOf()); FAILED(result)) return result;
  }
  for (const HRESULT result :
       {ReservePassBuffer(device, native, DXGI_FORMAT_R32_UINT, 4, blocks, &passes->block_draws),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32G32B32A32_UINT, 16, static_cast<UINT>(draw_texels.size()), &passes->draws),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32G32B32A32_UINT, 16, static_cast<UINT>(triangle_groups.size()), &passes->triangle_groups),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32_UINT, 4, corner_cells, &passes->corner_cells),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32G32_UINT, 8, corner_entries, &passes->corner_entries),
        ReservePassBuffer(device, native, DXGI_FORMAT_R32_UINT, 4, CHECK_COUNTS, &passes->checked)}) {
    if (FAILED(result)) return result;
  }
  WritePassBuffer<uint32_t>(native, block_draws, 0, passes->block_draws);
  WritePassBuffer(native, draw_texels, 0, passes->draws);
  WritePassBuffer<Texel>(native, triangle_groups, 0, passes->triangle_groups);
  native->UpdateSubresource(passes->view_constants.Get(), 0, nullptr, view_constants.data(), 0, 0);

  constexpr UINT VIEW_CONSTANTS_SLOT = 12;
  native->CSSetConstantBuffers(1, 1, passes->pixel_constants.GetAddressOf());
  native->CSSetConstantBuffers(VIEW_CONSTANTS_SLOT, 1, passes->view_constants.GetAddressOf());
  const auto constants_of = [&](size_t dispatch) {
    return PixelConstants{.dispatch = static_cast<uint32_t>(dispatch), .draw_blocks = blocks, .first_triangles = first_triangles[dispatch]};
  };
  const auto add_meshes = [&](const Dispatch& dispatch, std::array<ID3D11ShaderResourceView*, PASS_VIEWS>* views) {
    std::ranges::copy(dispatch.indices, views->begin() + INDEX_SLOT);
    std::ranges::copy(dispatch.vertices, views->begin() + VERTEX_SLOT);
  };
  constexpr std::array<UINT, 4> ZERO = {};
  if (passes->checked_frame != frame.frame) {
    passes->checked_frame = frame.frame;
    native->ClearUnorderedAccessViewUint(passes->checked.uav.Get(), ZERO.data());
  }
  if (corner_entries != 0) {
    native->ClearUnorderedAccessViewUint(passes->corner_cells.uav.Get(), ZERO.data());
  }
  for (size_t dispatch = 0; dispatch < dispatches.size(); ++dispatch) {
    if (dispatches[dispatch].triangles.empty()) continue;
    std::array<ID3D11ShaderResourceView*, PASS_VIEWS> views = {passes->triangle_groups.srv.Get()};
    add_meshes(dispatches[dispatch], &views);
    const PixelConstants constants = constants_of(dispatch);
    native->UpdateSubresource(passes->pixel_constants.Get(), 0, nullptr, &constants, 0, 0);
    BindPass(native, passes->corners.Get(), views, std::array{passes->corner_cells.uav.Get(), passes->corner_entries.uav.Get()});
    native->Dispatch(static_cast<UINT>(dispatches[dispatch].triangles.size()), 1, 1);
  }
  const auto& past = passes->sides[records.index ^ 1];
  D3D11_SHADER_RESOURCE_VIEW_DESC depth = {};
  drawn[1]->GetDesc(&depth);
  ID3D11ComputeShader* const pixels = (depth.Format == DXGI_FORMAT_R32G32_FLOAT ? passes->pixels_depth : passes->pixels).Get();
  for (size_t dispatch = 0; dispatch < dispatches.size(); ++dispatch) {
    std::array<ID3D11ShaderResourceView*, PASS_VIEWS> views = {
        drawn[0], drawn[1], records.sides[records.index].srv.Get(), records.sides[records.index ^ 1].srv.Get(),
        passes->pasts.srv.Get(), passes->block_draws.srv.Get(), passes->draws.srv.Get(), past.blocks.srv.Get(), frame.pages->srv.Get(),
        passes->moves.srv.Get(), passes->corner_cells.srv.Get(), passes->corner_entries.srv.Get()};
    add_meshes(dispatches[dispatch], &views);
    const PixelConstants constants = constants_of(dispatch);
    native->UpdateSubresource(passes->pixel_constants.Get(), 0, nullptr, &constants, 0, 0);
    BindPass(native, pixels, views, std::array{resolved[0], resolved[1], passes->checked.uav.Get(), normals});
    native->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
  }
  return S_OK;
}

// Once a frame, after its last reader: its live check's counts on their way back and those of CHECK_READBACKS frames before read.
// The look-up's are read with them (Passes::counted). `by_geometry`: this frame's draws had a geometry shader's numbers, none the vertex number.
// True: the REFUSED_FRAMESth frame in a row of one form (Passes::refused_by_geometry) now had too many triangles refused.
inline bool ReadChecked(ID3D11DeviceContext* native, const Records& records, bool by_geometry, Passes* passes) {
  if (passes->checked_frame == UINT64_MAX) {
    if (++passes->frames_without == FRAMES_BETWEEN) {
      passes->counted = {};
      passes->frames_counted = 0;
    }
    return false;
  }
  passes->frames_without = 0;
  const size_t slot = passes->checked_frame % CHECK_READBACKS;
  ID3D11Buffer* const readback = passes->check_readbacks[slot].Get();
  auto& read_by_geometry = passes->check_by_geometry[slot];
  bool refused = false;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (read_by_geometry && SUCCEEDED(native->Map(readback, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
    std::array<uint32_t, CHECK_COUNTS + COUNTS> counts = {};
    std::memcpy(counts.data(), mapped.pData, sizeof(counts));
    native->Unmap(readback, 0);
    if (*read_by_geometry != passes->refused_by_geometry) {
      passes->refused_by_geometry = *read_by_geometry;
      passes->frames_refused = 0;
    }
    passes->frames_refused = (counts[1] >= REFUSED_PIXELS && counts[1] > counts[0] / 1000 ? passes->frames_refused + 1 : 0u);
    refused = passes->frames_refused == REFUSED_FRAMES;
    std::ranges::transform(passes->counted, std::span(counts).last<COUNTS>(), passes->counted.begin(), std::plus<uint64_t>());
    ++passes->frames_counted;
  }
  constexpr D3D11_BOX CHECKED = {.left = 0, .top = 0, .front = 0, .right = CHECK_COUNTS * 4, .bottom = 1, .back = 1};
  constexpr D3D11_BOX LOOKED_UP = {.left = 0, .top = 0, .front = 0, .right = COUNTS * 4, .bottom = 1, .back = 1};
  native->CopySubresourceRegion(readback, 0, 0, 0, 0, passes->checked.buffer.Get(), 0, &CHECKED);
  if (const auto& counts = passes->sides[records.index].counts.buffer; counts) {
    native->CopySubresourceRegion(readback, 0, CHECK_COUNTS * 4, 0, 0, counts.Get(), 0, &LOOKED_UP);
  }
  read_by_geometry = by_geometry;
  passes->checked_frame = UINT64_MAX;
  return refused;
}

}  // namespace twattila::soldier_motion
