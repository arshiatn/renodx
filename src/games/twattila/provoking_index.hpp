/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./dlaa_bridge.hpp"
#include "./dxbc.hpp"
#include "./soldier_motion.hpp"
#include "./vertex_fetch.hpp"

// The triangle's number behind the soldiers' draws on cards where SV_PrimitiveID is slow (R-2718): meshoptimizer 1.3's provoking index buffer (its
// README.md:828-847, meshoptimizer.h:187-198). Each triangle's first corner carries the triangle's number, which the vertex shader hands on flat from
// SV_VertexID, and an order table leads each new vertex back to the game's (vertex_fetch.hpp ORDER_LAYOUT). Plain D3D11. A draw whose range is not
// ready, or that this can not take, reads SV_PrimitiveID: both are exact, so a wrong choice costs time, never a picture.
//
// Where a range stands: one pool for all meshes, first fit with freed places taken again (Falcor 2 managed_buffer_pool.h:17), at or behind the start the
// draw has in the game's buffer; the bound offset takes that start off again and the game's draw call stays as it is (Mesa u_helpers.c:138-153,
// util_upload_index_buffer). Not one twin for each of the game's buffers: numbers begin at 0 in every range, so two ranges that share indices can not
// stand in one twin. How long it lives: any write into a buffer of the game's drops every range made from it (ANGLE BufferMtl.mm:500-525).
// [OURS OP-142: meshoptimizer's maker is processor code, so a range is ready some presents after it is asked for and the draw reads SV_PrimitiveID
// meanwhile; 32 ranges and 1 MB a frame, 64 MB and 600 presents are numbers no source names; a write recorded on a deferred context lands when its list
// runs, so it refuses the buffer for good, ANGLE and Mesa have no such context.]
//
// Before the first soldier's draw with it a picture of 64 x 64 pixels is drawn through all of this and compared with a formula: nobody here has such a
// card. One pixel wrong twice: SV_PrimitiveID for the rest of the device.
//
// Every function belongs to the immediate context's thread, but Forget (any). Order of the locks: object_motion.hpp's, then this file's, never the other way.
namespace twattila::provoking_index {

using Microsoft::WRL::ComPtr;

// "Notably, AMD RDNA1" (meshoptimizer README.md:830): the PCI numbers of the RX 5000 family, sorted. Linux amdgpu_drv.c pciidlist and AMD's GPUOpen
// device_info.cpp agree on Navi 10 (7310 to 731F), Navi 12 (7360, 7362) and Navi 14 (7340 to 734F) but for 7343, AMD's alone; Cyan Skillfish (13DB to
// 143F) is Linux' alone. The public list pci.ids (pci-ids.ucw.cz, version 2026.12.24) names 16 of the 22 and between 7310 and 7371 no other graphics part;
// it has no line for 13FA, 13FC, 143F, 7318, 731A and 7343. NVIDIA's cards, named by meshoptimizer too, keep her fast geometry shader (fast_geometry_shader.hpp).
constexpr uint32_t AMD = 0x1002;
constexpr std::array<uint32_t, 22> SLOW_CARDS = {0x13DB, 0x13F9, 0x13FA, 0x13FB, 0x13FC, 0x13FE, 0x143F, 0x7310, 0x7312, 0x7318, 0x7319,
                                                 0x731A, 0x731B, 0x731E, 0x731F, 0x7340, 0x7341, 0x7343, 0x7347, 0x734F, 0x7360, 0x7362};
static_assert(std::ranges::is_sorted(SLOW_CARDS));

constexpr bool Listed(const dlaa_bridge::Gpu& gpu) { return gpu.vendor == AMD && std::ranges::binary_search(SLOW_CARDS, gpu.device); }

// The host's, set before the first device. `make`: meshopt_generateProvokingIndexBuffer (none, 32-bit and the other games: nothing here ever runs);
// `soldier_code`: the game's own soldier vertex shader by its hash, as the game made it (empty: not made yet); `check_pixel_shader`:
// soldier_check.ps_4_0.hlsl, compiled; `by_key`: SoldierNumber=provoking.
struct Sources {
  size_t (*make)(unsigned int* destination, unsigned int* reorder, const unsigned int* indices, size_t index_count, size_t vertex_count) = nullptr;
  std::vector<uint8_t> (*soldier_code)(uint32_t hash) = nullptr;
  std::span<const uint8_t> check_pixel_shader;
  bool by_key = false;
};
static Sources sources;

// A draw's indices as the game binds and draws them, and what it binds instead: its index buffer (R32_UINT) and the order table at vertex_fetch::ORDER_SLOT.
struct Draw {
  ID3D11Buffer* buffer = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
  UINT first_index = 0;
  UINT index_count = 0;
};
struct Place {  // held: at the game's exit both may go while a draw is at work
  ComPtr<ID3D11Buffer> indices;
  UINT index_offset = 0;
  ComPtr<ID3D11Buffer> order;
  UINT order_offset = 0;
};

namespace internal {

constexpr UINT VALUE_BYTES = 4;                        // the pool's indices and the table's entries
constexpr uint64_t MOST_VALUES = (64u << 20) / VALUE_BYTES;  // of the pool, and of the table
constexpr uint64_t POOL_STEP = 1u << 20;               // the pool grows by multiples of it
constexpr uint64_t FIRST_TABLE = 1000000;
constexpr uint64_t MOST_VERTICES = 1u << 24;           // a number is drawn as a float
constexpr size_t RANGES_A_FRAME = 32;
constexpr uint64_t BYTES_A_FRAME = 1u << 20;           // copied, and written
constexpr uint64_t READBACK_PRESENTS = 3;              // the frames the game runs ahead of its GPU
constexpr uint64_t KEPT_PRESENTS = 600;

// One buffer for all ranges (the indices, or the order table) and the places taken in it: first value and end.
struct Pool {
  ComPtr<ID3D11Buffer> buffer;
  uint64_t capacity = 0;
  std::map<uint64_t, uint64_t> taken;
};

// The first free place for `count` values at or behind `lowest`; none: the pool would be too large.
inline std::optional<uint64_t> TakePlace(uint64_t lowest, uint64_t count, Pool* pool) {
  uint64_t place = lowest;
  for (const auto& [first, end] : pool->taken) {
    if (first >= place + count) break;
    place = std::max(place, end);
  }
  if (place + count > MOST_VALUES) return std::nullopt;
  pool->taken.emplace(place, place + count);
  return place;
}

// `values` at `place`; a pool too small is made anew with at least `capacity` values, what stands in it copied on the card.
inline HRESULT Write(ID3D11Device* device, ID3D11DeviceContext* native, UINT bind, uint64_t place, std::span<const uint32_t> values, uint64_t capacity, Pool* pool) {
  if (const uint64_t end = place + values.size(); end > pool->capacity) {
    const uint64_t larger = std::min(MOST_VALUES, std::max(end, capacity));
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(larger * VALUE_BYTES), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    ComPtr<ID3D11Buffer> buffer;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()); FAILED(result)) return result;
    if (pool->buffer) {
      native->CopySubresourceRegion(buffer.Get(), 0, 0, 0, 0, pool->buffer.Get(), 0, nullptr);
    }
    pool->buffer = std::move(buffer);
    pool->capacity = larger;
  }
  const D3D11_BOX box = {.left = static_cast<UINT>(place * VALUE_BYTES), .top = 0, .front = 0,
                         .right = static_cast<UINT>((place + values.size()) * VALUE_BYTES), .bottom = 1, .back = 1};
  native->UpdateSubresource(pool->buffer.Get(), 0, &box, values.data(), 0, 0);
  return S_OK;
}

// A range of one of the game's index buffers: `first` counts from the buffer's start.
struct Key {
  ID3D11Buffer* buffer = nullptr;
  uint64_t first = 0;
  UINT count = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  auto operator<=>(const Key&) const = default;
};
struct Range {
  enum class State : uint8_t { WANTED, COPIED, MADE, READY, REFUSED };  // COPIED: until the thread pool's answer is there
  ComPtr<ID3D11Buffer> game;  // held: no other buffer comes to its address
  uint64_t version = 0;       // never given twice: an answer that comes late finds no range
  uint64_t asked = 0;         // the last present
  State state = State::WANTED;
  std::vector<uint32_t> indices;  // MADE alone, as `order`
  std::vector<uint32_t> order;
  std::optional<uint64_t> index_place;
  std::optional<uint64_t> order_place;
};
using Ranges = std::map<Key, Range>;

// The indices of some ranges on their way to the processor.
struct Batch {
  struct Part {
    Key key;
    uint64_t version = 0;
    size_t at = 0;  // in `staging`
  };
  ComPtr<ID3D11Buffer> staging;
  size_t bytes = 0;
  uint64_t copied = 0;  // the present
  std::vector<Part> parts;
};

// The picture check: a grid of cells of two triangles drawn as two ranges of one index buffer, the second one's triangles in backward order, four
// instances each, through the game's own soldier vertex shader. VENF worked it out on paper: each of a late table, another range's table or place, lost
// rows and swapped corners makes wrong pixels.
constexpr UINT CHECK_SIZE = 64;
constexpr UINT CHECK_COLUMNS = 16;
constexpr UINT CHECK_ROWS = 4;
constexpr UINT CHECK_TRIANGLES = CHECK_COLUMNS * CHECK_ROWS * 2;
constexpr UINT CHECK_INDICES = CHECK_TRIANGLES * 3;
constexpr UINT CHECK_FIRST_INDEX = 96;
constexpr UINT CHECK_INSTANCES = 4;  // a draw's
constexpr UINT CHECK_VERTEX_BYTES = 28;
constexpr UINT CHECK_ROW_BYTES = 120;
constexpr UINT CHECK_FIRST_VERTEX_BYTE = 32;
constexpr float NOT_DRAWN = -1.f;
constexpr std::array<uint32_t, 2> CHECK_SHADERS = {0x5F9CD405, 0xDC9FBA4A};  // the game's soldier, else the TDD mod's
constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 14> CHECK_LAYOUT = {{
    {"POSITION", 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 2, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 3, DXGI_FORMAT_R16G16_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 4, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 5, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 6, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 7, DXGI_FORMAT_R32G32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
}};

enum class Phase : uint8_t { CODE, MAKING, RANGES, CLEARING, DRAWING, WAITING, RIGHT };
struct Check {
  Phase phase = Phase::CODE;
  uint32_t frames_without_code = 0;
  bool drawn_again = false;
  uint64_t drawn = 0;  // the present
  bool objects_made = false;  // before `made`
  std::atomic_bool made = false;
  ComPtr<ID3DDeviceContextState> context_state;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> rows;
  std::array<std::array<float, CHECK_ROW_BYTES / 4>, size_t{2} * CHECK_INSTANCES> row_values = {};  // written into `rows` before each draw
  soldier_motion::FetchBuffers fetch;
  std::array<ComPtr<ID3D11Buffer>, 2> constants;  // b0, b2
  std::array<ComPtr<ID3D11Buffer>, 2> first_records;  // b10 of each draw
  ComPtr<ID3D11ShaderResourceView> bones;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11Texture2D> readback;
};

struct State {
  std::shared_mutex mutex;  // `ranges`, `refused_buffers`, `jobs`; the rest is the frame thread's
  Ranges ranges;
  std::set<const ID3D11Resource*> refused_buffers;  // written on a deferred context; compared only, an address that comes back stays refused
  std::deque<std::function<void()>> jobs;
  ID3D11Device* device = nullptr;  // the soldiers' (object_motion.hpp holds it); none: not wanted there
  dlaa_bridge::Gpu gpu;
  bool refused = false;
  uint64_t presents = 0;
  uint64_t versions = 0;
  Pool pool;
  Pool table;
  std::deque<Batch> batches;
  Check check;
  PTP_WORK worker = nullptr;
};
static State state;
// Any thread: the game's writes are listened to (Listen, Begin), the buffers of `ranges`, a bit each by its address; what the thread pool's jobs say.
static std::atomic_bool listening = false;
static std::atomic<uint64_t> asked_buffers = 0;
static std::atomic_bool cancelled = false;  // from a refusal (or a Release's start) until everything is gone
static std::atomic_uint32_t at_work = 0;    // jobs given to `state.worker`, not yet through
static std::atomic_bool job_failed = false;
static std::atomic_bool wrong_indices = false;

inline uint64_t BufferBit(const void* buffer) { return uint64_t{1} << (std::hash<const void*>{}(buffer) % 64); }

inline std::string CardName() { return std::format("card 0x{:04X} 0x{:04X}", state.gpu.vendor, state.gpu.device); }

// A range out of the map, its places free; the caller holds the lock and lets `gone` go after it (a release may raise ReShade's events).
inline Ranges::iterator Drop(Ranges::iterator range, std::vector<Range>* gone) {
  if (range->second.index_place) {
    state.pool.taken.erase(*range->second.index_place);
  }
  if (range->second.order_place) {
    state.table.taken.erase(*range->second.order_place);
  }
  gone->push_back(std::move(range->second));
  return state.ranges.erase(range);
}

inline void RunJob(const std::function<void()>& job) {
  try {
    job();
  } catch (...) {  // no memory; nothing thrown may leave a thread pool's callback
    job_failed = true;
  }
}

// `job` on the thread pool, or here where it has no thread for us or where only the frame's thread may use the device (`here`).
inline void StartJob(std::function<void()> job, bool here = false) {
  if (state.worker == nullptr && !here) {
    state.worker = CreateThreadpoolWork(
        [](PTP_CALLBACK_INSTANCE, void*, PTP_WORK) {
          std::function<void()> next;
          {
            const std::unique_lock lock(state.mutex);
            if (!state.jobs.empty()) {
              next = std::move(state.jobs.front());
              state.jobs.pop_front();
            }
          }
          if (next) {
            RunJob(next);
            next = nullptr;  // what it holds of the device goes before the count
          }
          --at_work;
        },
        nullptr, nullptr);
  }
  if (state.worker == nullptr || here) {
    RunJob(job);
    return;
  }
  {
    const std::unique_lock lock(state.mutex);
    state.jobs.push_back(std::move(job));
  }
  ++at_work;
  SubmitThreadpoolWork(state.worker);
}

// Everything on the device goes, the thread pool's work first: at a present only with `at_work` 0 (object_motion.hpp FreeObjects). Without the lock.
inline void Release() {
  cancelled = true;
  if (state.worker != nullptr) {
    WaitForThreadpoolWorkCallbacks(state.worker, TRUE);
    CloseThreadpoolWork(state.worker);
    state.worker = nullptr;
    at_work = 0;  // the jobs that never began
  }
  Ranges gone;
  Pool gone_pool;
  Pool gone_table;
  {
    const std::unique_lock lock(state.mutex);
    gone.swap(state.ranges);
    std::swap(gone_pool, state.pool);
    std::swap(gone_table, state.table);
    state.jobs.clear();
    asked_buffers = 0;
  }
  state.batches.clear();
  std::destroy_at(&state.check);
  std::construct_at(&state.check);
  cancelled = false;
  job_failed = false;
  wrong_indices = false;
  vertex_fetch::numbers_by_order = false;
}

// A batch's ranges made (meshoptimizer README.md:836-838) and proven: `bytes` as they stood in its staging buffer.
inline void MakeRanges(const std::vector<Batch::Part>& parts, const std::vector<uint8_t>& bytes) {
  for (const auto& part : parts) {
    if (cancelled) return;
    std::vector<uint32_t> indices(part.key.count);
    if (part.key.format == DXGI_FORMAT_R16_UINT) {
      std::vector<uint16_t> narrow(part.key.count);
      std::memcpy(narrow.data(), bytes.data() + part.at, narrow.size() * sizeof(uint16_t));
      std::ranges::copy(narrow, indices.begin());
    } else {
      std::memcpy(indices.data(), bytes.data() + part.at, indices.size() * sizeof(uint32_t));
    }
    std::vector<uint32_t> made;
    std::vector<uint32_t> order;
    // meshoptimizer's own checks are asserts: in a release build an index past `vertices` writes outside its tables.
    const uint64_t vertices = uint64_t{std::ranges::max(indices)} + 1;
    bool right = vertices <= MOST_VERTICES;
    if (right) {
      static_assert(sizeof(unsigned int) == sizeof(uint32_t));
      made.resize(indices.size());
      order.resize(static_cast<size_t>(vertices) + (indices.size() / 3));
      order.resize(sources.make(made.data(), order.data(), indices.data(), indices.size(), static_cast<size_t>(vertices)));
      // Every triangle's first corner is its number, and its corners are the game's, turned but never mirrored.
      for (size_t at = 0; at < made.size() && right; at += 3) {
        right = made[at] == at / 3 && made[at] < order.size() && made[at + 1] < order.size() && made[at + 2] < order.size();
        if (!right) break;
        const std::array<uint32_t, 3> corners = {order[made[at]], order[made[at + 1]], order[made[at + 2]]};
        const uint32_t a = indices[at];
        const uint32_t b = indices[at + 1];
        const uint32_t c = indices[at + 2];
        right = corners == std::array{a, b, c} || corners == std::array{b, c, a} || corners == std::array{c, a, b};
      }
      if (!right) {
        wrong_indices = true;
      }
    }
    const std::unique_lock lock(state.mutex);
    const auto range = state.ranges.find(part.key);
    if (range == state.ranges.end() || range->second.version != part.version) continue;
    range->second.state = (right ? Range::State::MADE : Range::State::REFUSED);
    if (right) {
      range->second.indices = std::move(made);
      range->second.order = std::move(order);
    }
  }
}

// The check's objects, of the soldier's vertex shader `code`; false: one could not be made.
inline bool MakeCheck(ID3D11Device* device, const std::vector<uint8_t>& code, Check* check) {
  const auto make_buffer = [device](UINT bytes, UINT bind, UINT misc, const void* data, ComPtr<ID3D11Buffer>* buffer) {
    // The indices as the game's: DEFAULT, for its range is copied like any other.
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc};
    const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
    return SUCCEEDED(device->CreateBuffer(&desc, &start, buffer->GetAddressOf()));
  };
  std::vector<uint16_t> indices(CHECK_FIRST_INDEX + (2 * CHECK_INDICES));
  for (UINT triangle = 0; triangle < CHECK_TRIANGLES; ++triangle) {
    const UINT cell = triangle / 2;
    const UINT corner = ((cell / CHECK_COLUMNS) * (CHECK_COLUMNS + 1)) + (cell % CHECK_COLUMNS);
    const UINT below = corner + CHECK_COLUMNS + 1;
    const std::array<UINT, 3> corners = (triangle % 2 == 0 ? std::array{corner, corner + 1, below} : std::array{below, corner + 1, below + 1});
    for (UINT at = 0; at < corners.size(); ++at) {
      indices[CHECK_FIRST_INDEX + (triangle * 3) + at] = static_cast<uint16_t>(corners[at]);
      indices[CHECK_FIRST_INDEX + CHECK_INDICES + ((CHECK_TRIANGLES - 1 - triangle) * 3) + at] = static_cast<uint16_t>(corners[at]);
    }
  }
  // Halves of the grid's places: c / 8 - 1, -r / 16 and one half.
  const auto half = [](float value) {
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    return static_cast<uint16_t>(value == 0.f ? 0 : (((bits >> 16) & 0x8000u) | ((((bits >> 23) & 0xFFu) - 112u) << 10) | ((bits >> 13) & 0x3FFu)));
  };
  constexpr UINT VERTICES = (CHECK_COLUMNS + 1) * (CHECK_ROWS + 1);
  std::vector<uint8_t> vertices(CHECK_FIRST_VERTEX_BYTE + (VERTICES * CHECK_VERTEX_BYTES));
  for (UINT vertex = 0; vertex < VERTICES; ++vertex) {
    const auto column = static_cast<float>(vertex % (CHECK_COLUMNS + 1));
    const auto row = static_cast<float>(vertex / (CHECK_COLUMNS + 1));
    const std::array<uint16_t, 4> place = {half((column / 8.f) - 1.f), half(-row / 16.f), half(.5f), 0};
    constexpr std::array<uint8_t, 4> ONE_BONE = {0x00, 0x00, 0xFF, 0x00};  // the red byte: weight 1 of the first bone
    uint8_t* const at = vertices.data() + CHECK_FIRST_VERTEX_BYTE + (vertex * CHECK_VERTEX_BYTES);
    std::memcpy(at, place.data(), sizeof(place));
    std::memcpy(at + CHECK_LAYOUT[1].AlignedByteOffset, ONE_BONE.data(), sizeof(ONE_BONE));
  }
  for (size_t instance = 0; instance < check->row_values.size(); ++instance) {
    auto& row = check->row_values[instance];
    row[0] = 1.f;
    row[5] = 1.f;
    row[7] = 1.f - (static_cast<float>(instance) / 4.f);
    row[10] = 1.f;
  }
  constexpr std::array<std::array<float, 4>, 4> BONE = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {}}};
  constexpr size_t CONSTANTS = 256;  // registers: more than the shader names
  std::vector<std::array<float, 4>> camera(CONSTANTS);
  constexpr size_t VIEW_PROJECTION = 9;
  for (size_t axis = 0; axis < 4; ++axis) camera[VIEW_PROJECTION + axis][axis] = 1.f;
  std::vector<std::array<float, 4>> page(CONSTANTS);
  page[0] = {1.f, 1.f, 4.f, 4.f};
  constexpr UINT REGISTER_BYTES = 16;

  const std::vector<uint8_t> vertex = vertex_fetch::FetchInputs(dxbc::AddDrawNumbers(code, true), CHECK_LAYOUT, CHECK_VERTEX_BYTES, CHECK_ROW_BYTES, true);
  const std::vector<uint8_t> pixel = dxbc::AddDrawNumbersToPixel(sources.check_pixel_shader, dxbc::NumberSource::REGISTER);
  if (vertex.empty() || pixel.empty()) return false;
  ComPtr<ID3D11Device1> device1;
  const UINT state_flags = ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0);
  const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
  constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
  constexpr UINT RAW = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
  constexpr UINT RAW_VERTICES = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE;
  // As the game's own rows: the processor writes on while the card reads them by a raw view.
  constexpr D3D11_BUFFER_DESC ROWS = {.ByteWidth = static_cast<UINT>(sizeof(check->row_values)), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = RAW_VERTICES,
                                      .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE, .MiscFlags = RAW};
  bool made = SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
              && SUCCEEDED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, check->context_state.GetAddressOf()))
              && SUCCEEDED(device->CreateRasterizerState(&RASTERIZER, check->rasterizer.GetAddressOf()))
              && SUCCEEDED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, check->vertex_shader.GetAddressOf()))
              && SUCCEEDED(device->CreatePixelShader(pixel.data(), pixel.size(), nullptr, check->pixel_shader.GetAddressOf()))
              && SUCCEEDED(device->CreateInputLayout(vertex_fetch::ORDER_LAYOUT.data(), static_cast<UINT>(vertex_fetch::ORDER_LAYOUT.size()), vertex.data(), vertex.size(),
                                                     check->layout.GetAddressOf()))
              && make_buffer(static_cast<UINT>(indices.size() * sizeof(uint16_t)), D3D11_BIND_INDEX_BUFFER, 0, indices.data(), &check->indices)
              && make_buffer(static_cast<UINT>(vertices.size()), RAW_VERTICES, RAW, vertices.data(), &check->vertices)
              && SUCCEEDED(device->CreateBuffer(&ROWS, nullptr, check->rows.GetAddressOf()))
              && make_buffer(static_cast<UINT>(CONSTANTS) * REGISTER_BYTES, D3D11_BIND_CONSTANT_BUFFER, 0, camera.data(), check->constants.data())
              && make_buffer(static_cast<UINT>(CONSTANTS) * REGISTER_BYTES, D3D11_BIND_CONSTANT_BUFFER, 0, page.data(), &check->constants[1]);
  for (uint32_t draw = 0; draw < check->first_records.size() && made; ++draw) {
    const std::array<uint32_t, 4> first = {draw * CHECK_INSTANCES};
    made = make_buffer(REGISTER_BYTES, D3D11_BIND_CONSTANT_BUFFER, 0, first.data(), &check->first_records[draw]);
  }
  if (!made) return false;
  const D3D11_TEXTURE2D_DESC bones_desc = {.Width = static_cast<UINT>(BONE.size()), .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA bones_data = {.pSysMem = BONE.data(), .SysMemPitch = sizeof(BONE)};
  ComPtr<ID3D11Texture2D> bones;
  D3D11_TEXTURE2D_DESC target_desc = {.Width = CHECK_SIZE, .Height = CHECK_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  made = SUCCEEDED(device->CreateTexture2D(&bones_desc, &bones_data, bones.GetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(bones.Get(), nullptr, check->bones.GetAddressOf()))
         && SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, check->target.GetAddressOf()))
         && SUCCEEDED(device->CreateRenderTargetView(check->target.Get(), nullptr, check->target_view.GetAddressOf()));
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  return made && SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, check->readback.GetAddressOf()));
}

// The triangle's number at a pixel of the check's picture: of the first range, or of the second one, whose triangles stand backward.
constexpr std::array<float, 2> CheckPixel(UINT x, UINT y) {
  const UINT record = y / 8;
  const UINT cell = (CHECK_COLUMNS * ((y % 8) / 2)) + (x / 4);
  const bool lower = ((static_cast<float>(x % 4) + .5f) / 4.f) + ((static_cast<float>(y % 2) + .5f) / 2.f) > 1.f;
  const UINT triangle = (2 * cell) + (lower ? 1 : 0);
  return {static_cast<float>(record), static_cast<float>(y < CHECK_SIZE / 2 ? triangle : (CHECK_TRIANGLES - 1 - triangle))};
}

}  // namespace internal

// Whether soldiers may be drawn so on the device at hand (Begin; not refused since).
inline bool Wanted() { return internal::state.device != nullptr && !internal::state.refused; }

// SV_PrimitiveID for the rest of this device. With a job at work its objects go at a later Step.
inline void Refuse(std::string_view reason) {
  if (!Wanted()) return;
  internal::state.refused = true;
  internal::cancelled = true;
  vertex_fetch::numbers_by_order = false;
  if (internal::at_work == 0) {
    internal::Release();
  }
  renodx::utils::log::w("[Total War] Soldier numbers: the card's own from now on, ", internal::CardName(), ": ", std::string(reason), ".");
}

// The game's writes into its index buffers are listened to from now on (a device where soldiers will be drawn so), or not.
inline void Listen(bool listen) { internal::listening.store(listen, std::memory_order_release); }

// The device of the soldiers goes: with everything of it.
inline void End() {
  auto& state = internal::state;
  internal::Release();
  state.device = nullptr;
  state.refused = false;
}

// Soldiers are drawn so on `device` (`gpu`: its card) from their picture check on. Again on the same device (the player's anti-aliasing was off and took the
// motion's objects with it): made and checked anew, but a refusal stays.
inline void Begin(ID3D11Device* device, const dlaa_bridge::Gpu& gpu) {
  const bool refused = internal::state.device == device && internal::state.refused;
  End();
  internal::state.device = device;
  internal::state.gpu = gpu;
  internal::state.refused = refused;
  Listen(true);
}

inline void OnDestroyDevice(ID3D11Device* device) {
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  if (device != nullptr && device == internal::state.device) {
    End();
  }
}

// The add-on's unload.
inline void Uninstall() {
  End();
  Listen(false);
  const std::unique_lock lock(internal::state.mutex);
  internal::state.refused_buffers.clear();
}

// The game writes `buffer`, whatever part of it: every range made of it goes. `later`: on a deferred context, so the write lands when its list runs, and
// the buffer is refused from now on. Any thread, before the write.
inline void Forget(ID3D11Resource* buffer, bool later) {
  using namespace internal;
  if (buffer == nullptr || !listening.load(std::memory_order_acquire)) return;
  if (!later && (asked_buffers.load(std::memory_order_acquire) & BufferBit(buffer)) == 0) return;
  if (later) {
    ComPtr<ID3D11Buffer> written;
    D3D11_BUFFER_DESC desc = {};
    if (FAILED(buffer->QueryInterface(IID_PPV_ARGS(written.GetAddressOf())))) return;
    written->GetDesc(&desc);
    if ((desc.BindFlags & D3D11_BIND_INDEX_BUFFER) == 0) return;
  }
  std::vector<Range> gone;  // after the lock
  const std::unique_lock lock(state.mutex);
  if (later) {
    state.refused_buffers.insert(buffer);
  }
  for (auto range = state.ranges.begin(); range != state.ranges.end();) {
    range = (static_cast<ID3D11Resource*>(range->first.buffer) == buffer ? Drop(range, &gone) : std::next(range));
  }
}

// What a draw binds instead of its indices; none: not ready (asked for now), not to be had, or the picture check is not right yet. It holds until the
// frame's end. `checking`: the check's own draws.
inline std::optional<Place> Find(const Draw& draw, bool checking = false) {
  using namespace internal;
  if (!Wanted()) return std::nullopt;
  const UINT index_bytes = (draw.format == DXGI_FORMAT_R32_UINT ? 4 : 2);
  if (draw.buffer == nullptr || (draw.format != DXGI_FORMAT_R16_UINT && draw.format != DXGI_FORMAT_R32_UINT) || draw.offset % index_bytes != 0) return std::nullopt;
  const Key key = {.buffer = draw.buffer, .first = uint64_t{draw.offset / index_bytes} + draw.first_index, .count = draw.index_count, .format = draw.format};
  const std::unique_lock lock(state.mutex);
  const auto [known, added] = state.ranges.try_emplace(key);
  Range& range = known->second;
  range.asked = state.presents;
  if (added) {
    range.game = draw.buffer;
    range.version = ++state.versions;
    D3D11_BUFFER_DESC desc = {};
    draw.buffer->GetDesc(&desc);
    constexpr UINT READ_ONLY = D3D11_BIND_INDEX_BUFFER | D3D11_BIND_SHADER_RESOURCE;
    const bool written_later = !checking && state.refused_buffers.contains(draw.buffer);  // the check's own is written by nobody: only an old address could match
    // The processor's access: a write by Map tells nobody.
    if (key.count == 0 || key.count % 3 != 0 || desc.Usage == D3D11_USAGE_DYNAMIC || desc.CPUAccessFlags != 0 || (desc.BindFlags & ~READ_ONLY) != 0
        || (key.first + key.count) * index_bytes > desc.ByteWidth || key.first + key.count > MOST_VALUES || written_later) {
      range.state = Range::State::REFUSED;
    }
    static bool said = false;
    if (written_later && !said) {
      renodx::utils::log::i("[Total War] Soldier numbers: a mesh whose indices were written on a deferred context keeps the card's own numbers.");
      said = true;
    }
    asked_buffers.fetch_or(BufferBit(draw.buffer), std::memory_order_release);
  }
  if (range.state != Range::State::READY || (!checking && state.check.phase != Phase::RIGHT)) return std::nullopt;
  // The place is at or behind the start in the game's buffer, so at or behind the draw's first index.
  return Place{.indices = state.pool.buffer,
               .index_offset = static_cast<UINT>((*range.index_place - draw.first_index) * VALUE_BYTES),
               .order = state.table.buffer,
               .order_offset = static_cast<UINT>(*range.order_place * VALUE_BYTES)};
}

// Every present, after the frame's last draw: a range's state changes here alone (but for a write into its buffer), so a frame has one form for it.
inline void Step(ID3D11Device* device, ID3D11DeviceContext* native, bool drew) {
  using namespace internal;
  if (cancelled && at_work == 0) {
    Release();
  }
  if (!Wanted() || device != state.device) return;
  ++state.presents;
  if (job_failed) {
    Refuse("no memory for its index buffers");
    return;
  }
  if (wrong_indices.exchange(false)) {
    static bool said = false;
    if (!said) {
      renodx::utils::log::w("[Total War] Soldier numbers: a mesh's provoking indices were not its triangles, it keeps the card's own numbers.");
      said = true;
    }
  }

  // The indices that have come: to the thread pool.
  while (!state.batches.empty() && state.batches.front().copied + READBACK_PRESENTS <= state.presents) {
    Batch& batch = state.batches.front();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = native->Map(batch.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) break;
    if (FAILED(result)) {
      Refuse(std::format("the game's indices could not be read (0x{:08X})", static_cast<uint32_t>(result)));
      return;
    }
    const auto* const first = static_cast<const uint8_t*>(mapped.pData);
    std::vector<uint8_t> bytes(first, first + batch.bytes);
    native->Unmap(batch.staging.Get(), 0);
    StartJob([parts = std::move(batch.parts), bytes = std::move(bytes)] { MakeRanges(parts, bytes); });
    state.batches.pop_front();
  }

  HRESULT failure = S_OK;
  std::vector<Range> gone;  // after the lock
  {
    const std::unique_lock lock(state.mutex);
    uint64_t buffers = 0;
    uint64_t end = 0;  // of the ranges asked for, in the game's buffers: the pool's size
    for (auto range = state.ranges.begin(); range != state.ranges.end();) {
      if (range->second.asked + KEPT_PRESENTS < state.presents) {
        range = Drop(range, &gone);
        continue;
      }
      buffers |= BufferBit(range->first.buffer);
      if (range->second.state != Range::State::REFUSED) {
        end = std::max(end, range->first.first + range->first.count);
      }
      ++range;
    }
    asked_buffers.store(buffers, std::memory_order_release);

    // Those made: into the pool and the table.
    uint64_t written = 0;
    for (auto& [key, range] : state.ranges) {
      if (range.state != Range::State::MADE) continue;
      const uint64_t bytes = (range.indices.size() + range.order.size()) * VALUE_BYTES;
      if (written != 0 && written + bytes > BYTES_A_FRAME) continue;
      range.index_place = TakePlace(key.first, range.indices.size(), &state.pool);
      range.order_place = (range.index_place ? TakePlace(0, range.order.size(), &state.table) : std::nullopt);
      if (!range.order_place) {
        if (range.index_place) {
          state.pool.taken.erase(*range.index_place);
          range.index_place.reset();
        }
        range.state = Range::State::REFUSED;
        continue;
      }
      const uint64_t pool_end = std::max(end, *range.index_place + range.indices.size());
      failure = Write(device, native, D3D11_BIND_INDEX_BUFFER, *range.index_place, range.indices, (pool_end + POOL_STEP - 1) / POOL_STEP * POOL_STEP, &state.pool);
      if (SUCCEEDED(failure)) {
        failure = Write(device, native, D3D11_BIND_VERTEX_BUFFER, *range.order_place, range.order, std::max(FIRST_TABLE, state.table.capacity * 2), &state.table);
      }
      if (FAILED(failure)) break;
      written += bytes;
      range.indices = {};
      range.order = {};
      range.state = Range::State::READY;
    }

    // Those asked for: copied on the card.
    Batch batch = {.copied = state.presents};
    std::vector<Ranges::iterator> copied;
    for (auto range = state.ranges.begin(); range != state.ranges.end() && SUCCEEDED(failure) && copied.size() < RANGES_A_FRAME; ++range) {
      if (range->second.state != Range::State::WANTED) continue;
      const size_t bytes = size_t{range->first.count} * (range->first.format == DXGI_FORMAT_R32_UINT ? 4 : 2);
      if (batch.bytes != 0 && batch.bytes + bytes > BYTES_A_FRAME) continue;
      batch.parts.push_back({.key = range->first, .version = range->second.version, .at = batch.bytes});
      batch.bytes += (bytes + 3) / 4 * 4;
      copied.push_back(range);
    }
    if (!copied.empty()) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(batch.bytes), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      failure = device->CreateBuffer(&desc, nullptr, batch.staging.GetAddressOf());
      for (size_t part = 0; part < copied.size() && SUCCEEDED(failure); ++part) {
        const Key& key = copied[part]->first;
        const UINT index_bytes = (key.format == DXGI_FORMAT_R32_UINT ? 4 : 2);
        const D3D11_BOX box = {.left = static_cast<UINT>(key.first * index_bytes), .top = 0, .front = 0,
                               .right = static_cast<UINT>((key.first + key.count) * index_bytes), .bottom = 1, .back = 1};
        native->CopySubresourceRegion(batch.staging.Get(), 0, static_cast<UINT>(batch.parts[part].at), 0, 0, key.buffer, 0, &box);
        copied[part]->second.state = Range::State::COPIED;
      }
      if (SUCCEEDED(failure)) {
        state.batches.push_back(std::move(batch));
      }
    }
  }
  if (FAILED(failure)) {
    Refuse(std::format("no memory for its index buffers (0x{:08X})", static_cast<uint32_t>(failure)));
    return;
  }

  // The picture check.
  Check& check = state.check;
  const auto place = [&check](UINT range) {
    // Bound at an offset, as the game's may be: the pool's own offset is not 0 then.
    return Find({.buffer = check.indices.Get(), .format = DXGI_FORMAT_R16_UINT, .offset = CHECK_FIRST_INDEX * 2, .first_index = range * CHECK_INDICES, .index_count = CHECK_INDICES}, true);
  };
  switch (check.phase) {
    case Phase::CODE: {
      std::vector<uint8_t> code;
      for (const uint32_t hash : CHECK_SHADERS) {
        if (code.empty()) {
          code = sources.soldier_code(hash);
        }
      }
      if (code.empty()) {
        check.frames_without_code += (drew ? 1 : 0);
        if (check.frames_without_code > KEPT_PRESENTS) {
          Refuse("the soldiers' shader it is checked with was not made");
        }
        return;
      }
      check.phase = Phase::MAKING;
      StartJob(
          [device, code = std::move(code), &check] {
            check.objects_made = MakeCheck(device, code, &check);
            check.made.store(true, std::memory_order_release);
          },
          (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0);
      return;
    }

    case Phase::MAKING:
      if (!check.made.load(std::memory_order_acquire)) return;
      if (!check.objects_made) {
        Refuse("the picture check's objects could not be made");
        return;
      }
      check.phase = Phase::RANGES;
      [[fallthrough]];

    case Phase::RANGES: {
      const bool first = place(0).has_value();
      if (const bool second = place(1).has_value(); first && second) {
        check.phase = Phase::CLEARING;
        return;
      }
      // Refused, they would never come.
      const bool refused = [&check] {
        const std::shared_lock lock(state.mutex);
        return std::ranges::any_of(state.ranges, [&check](const auto& entry) {
          const auto& [key, range] = entry;
          return key.buffer == check.indices.Get() && range.state == Range::State::REFUSED;
        });
      }();
      if (refused) {
        Refuse("the picture check's own indices were refused");
      }
      return;
    }

    // A frame before the picture, never right before it: fast_geometry_shader.hpp's Phase::CLEARING says why.
    case Phase::CLEARING: {
      constexpr std::array<float, 4> CLEARED = {NOT_DRAWN, NOT_DRAWN, NOT_DRAWN, NOT_DRAWN};
      native->ClearRenderTargetView(check.target_view.Get(), CLEARED.data());
      check.phase = Phase::DRAWING;
      return;
    }

    case Phase::DRAWING: {
      const std::array<std::optional<Place>, 2> places = {place(0), place(1)};
      if (!places[0] || !places[1]) {
        check.phase = Phase::RANGES;
        return;
      }
      ComPtr<ID3D11DeviceContext1> context1;
      const auto& vertices = soldier_motion::TakeFetchBuffer(device, check.vertices.Get(), &check.fetch);
      const auto& rows = soldier_motion::TakeFetchBuffer(device, check.rows.Get(), &check.fetch);
      if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))) || !vertices.raw || !rows.raw
          || FAILED(soldier_motion::TakeFetchNumbers(device, std::max(vertices.numbers, rows.numbers), &check.fetch))) {
        Refuse("the picture check's objects could not be made");
        return;
      }
      const std::array<ID3D11ShaderResourceView*, 3> views = {vertices.raw.Get(), vertices.bytes.Get(), rows.raw.Get()};
      ComPtr<ID3DDeviceContextState> game_state;
      context1->SwapDeviceContextState(check.context_state.Get(), game_state.GetAddressOf());
      constexpr D3D11_VIEWPORT VIEWPORT = {.Width = CHECK_SIZE, .Height = CHECK_SIZE, .MaxDepth = 1.f};
      constexpr UINT PAGE_BUFFER = 2;
      std::array<ID3D11RenderTargetView*, dxbc::MOTION_TARGET + 1> targets = {};
      targets[dxbc::MOTION_TARGET] = check.target_view.Get();
      native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      native->IASetInputLayout(check.layout.Get());
      native->VSSetShader(check.vertex_shader.Get(), nullptr, 0);
      native->VSSetConstantBuffers(0, 1, check.constants[0].GetAddressOf());
      native->VSSetConstantBuffers(PAGE_BUFFER, 1, check.constants[1].GetAddressOf());
      native->VSSetShaderResources(0, 1, check.bones.GetAddressOf());
      native->VSSetShaderResources(vertex_fetch::RAW_VERTICES, static_cast<UINT>(views.size()), views.data());
      native->PSSetShader(check.pixel_shader.Get(), nullptr, 0);
      native->RSSetState(check.rasterizer.Get());
      native->RSSetViewports(1, &VIEWPORT);
      native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
      for (UINT draw = 0; draw < places.size(); ++draw) {
        const auto offsets = vertex_fetch::PlaceNumbers(
            {.vertex_offset = CHECK_FIRST_VERTEX_BYTE, .vertex_stride = CHECK_VERTEX_BYTES, .row_offset = draw * CHECK_INSTANCES * CHECK_ROW_BYTES}, check.fetch.count);
        if (!offsets) continue;  // its pixels stay undrawn: refused below
        // This draw's rows alone, the second's behind the first's while the card may still read those.
        constexpr size_t DRAW_ROWS = size_t{CHECK_INSTANCES} * CHECK_ROW_BYTES;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(native->Map(check.rows.Get(), 0, (draw == 0 ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE), 0, &mapped))) continue;
        std::memcpy(static_cast<uint8_t*>(mapped.pData) + (draw * DRAW_ROWS), &check.row_values[size_t{draw} * CHECK_INSTANCES], DRAW_ROWS);
        native->Unmap(check.rows.Get(), 0);
        const std::array<ID3D11Buffer*, 3> streams = {check.fetch.numbers.Get(), check.fetch.numbers.Get(), places[draw]->order.Get()};
        constexpr std::array<UINT, 3> STRIDES = {vertex_fetch::NUMBER_BYTES, vertex_fetch::NUMBER_BYTES, VALUE_BYTES};
        const std::array<UINT, 3> starts = {(*offsets)[0], (*offsets)[1], places[draw]->order_offset};
        native->IASetVertexBuffers(vertex_fetch::FIRST_VERTEX_SLOT, static_cast<UINT>(streams.size()), streams.data(), STRIDES.data(), starts.data());
        native->IASetIndexBuffer(places[draw]->indices.Get(), DXGI_FORMAT_R32_UINT, places[draw]->index_offset);
        native->VSSetConstantBuffers(dxbc::RECORD_BUFFER, 1, check.first_records[draw].GetAddressOf());
        native->DrawIndexedInstanced(CHECK_INDICES, CHECK_INSTANCES, draw * CHECK_INDICES, 0, 0);
      }
      native->ClearState();  // of the check's own state: it holds nothing of the pool's
      context1->SwapDeviceContextState(game_state.Get(), nullptr);
      native->CopyResource(check.readback.Get(), check.target.Get());
      check.drawn = state.presents;
      check.phase = Phase::WAITING;
      return;
    }

    case Phase::WAITING: {
      if (state.presents < check.drawn + READBACK_PRESENTS) return;
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      const HRESULT result = native->Map(check.readback.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
      if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;
      if (FAILED(result)) {
        Refuse(std::format("the picture check could not be read (0x{:08X})", static_cast<uint32_t>(result)));
        return;
      }
      uint32_t wrong = 0;
      for (UINT y = 0; y < CHECK_SIZE; ++y) {
        std::array<std::array<float, 2>, CHECK_SIZE> pixels = {};
        std::memcpy(pixels.data(), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), sizeof(pixels));
        for (UINT x = 0; x < CHECK_SIZE; ++x) wrong += (pixels[x] != CheckPixel(x, y) ? 1 : 0);
      }
      native->Unmap(check.readback.Get(), 0);
      if (wrong != 0 && check.drawn_again) {
        Refuse(std::format("the picture check has {} wrong pixels of {}", wrong, CHECK_SIZE * CHECK_SIZE));
        return;
      }
      if (wrong != 0) {
        check.drawn_again = true;
        check.phase = Phase::CLEARING;
        return;
      }
      std::destroy_at(&check);
      std::construct_at(&check);
      check.phase = Phase::RIGHT;
      vertex_fetch::numbers_by_order = true;
      renodx::utils::log::i("[Total War] Soldier numbers: meshoptimizer's provoking index buffer, ", CardName(),
                            (sources.by_key ? " (SoldierNumber=provoking)" : " (its list of slow cards)"), ", check right.");
      return;
    }

    case Phase::RIGHT: return;
  }
}

}  // namespace twattila::provoking_index
