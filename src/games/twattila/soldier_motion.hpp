/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <shared_mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../utils/log.hpp"
#include "../../utils/vtable.hpp"
#include "./dxbc.hpp"
#include "./vertex_fetch.hpp"

// The soldiers' draws (Attila, R-2397): what a draw records of its instances for the passes that make their motion after the
// draws (soldier_lists.cs, soldier_past.cs) [OURS: NVIDIA writes the motion in the draw's own pixel shader, from SV_PrimitiveID
// and SV_Barycentrics (RTXDI RasterizedGBuffer.hlsl:109-125). D3D11 has no SV_Barycentrics, and last frame's record looked up in
// every draw took 7.39 ms, once an instance in one dispatch 0.055 ms (R-2397 S7)].
namespace twattila::soldier_motion {

using Microsoft::WRL::ComPtr;

// What a soldier's draw binds beside the other moving draws' bindings: the geometry shader that numbers its triangles (null:
// the vertex shader does) and the constants with its first record (null: none of both, today's path), where they start and
// how many (D3D11.1's offsets; both 0: bound without).
struct Bindings {
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11Buffer> record;
  UINT first = 0;
  UINT count = 0;
};

// The passes that make the soldiers' motion of the numbers (soldier_passes.hpp); `pixels` empty: the numbers stay in the targets.
struct PassShaders {
  std::span<const uint8_t> lists;    // soldier_lists.cs
  std::span<const uint8_t> past;     // soldier_past.cs
  std::span<const uint8_t> corners;  // soldier_corners.cs
  std::span<const uint8_t> pixels;   // soldier_pixels.cs
  std::span<const uint8_t> pixels_depth;  // soldier_pixels_depth.cs
};

// A host's soldiers whose triangles a geometry shader numbers where it can (fast_geometry_shader.hpp's Ask and Find; none: the
// vertex shader numbers all): the pattern of a version's shaders, asked once from its bytes on any thread, and that pattern's
// geometry shader, asked at every draw (null: `primitive_id_first`); `gone`: whether that one can't be had any more on this device, then
// the pixel shader reads SV_PrimitiveID. `step`: every present, after the frame's last draw, whether it
// drew soldiers; `refuse`: that shader's numbers named other triangles than the drawn ones. `primitive_id`: where the pixel shader
// reads SV_PrimitiveID itself instead, as NVIDIA's do (vk_lod_clusters render_raster.frag.glsl:198, gl_PrimitiveID).
enum class PrimitiveId : uint8_t { NEVER, OTHER_CARDS, EVERY_CARD };
// Where the triangle's number is its first corner's, from an index buffer of our own (provoking_index.hpp, for the cards where SV_PrimitiveID is slow).
enum class ProvokingIndex : uint8_t { NEVER, LISTED_CARDS, EVERY_CARD };
struct GeometryNumbers {
  ProvokingIndex provoking = ProvokingIndex::NEVER;
  PrimitiveId primitive_id = PrimitiveId::NEVER;
  bool primitive_id_first = false;  // SV_PrimitiveID also while `find` has no answer yet (the add-on's default), not the vertex number
  uint32_t (*ask)(std::span<const uint8_t> vertex_shader) = nullptr;
  ID3D11GeometryShader* (*find)(uint32_t pattern) = nullptr;
  bool (*gone)(uint32_t pattern) = nullptr;
  void (*step)(ID3D11Device* device, ID3D11DeviceContext* native, bool drew) = nullptr;
  void (*refuse)() = nullptr;
  PassShaders passes;
};

// A draw's records start at a multiple of BLOCK (soldier_past.hlsli SOLDIER_BLOCK); a record's bytes (motion_unit_point.vs) and
// typed texels; room for the first frame's; a record's number is drawn as a float, exact up to MOST_RECORDS [OURS: blocks, growth,
// the pages' slots and the meshes' copies below; NVIDIA's samples own their scene and need none].
constexpr UINT BLOCK = 64;
constexpr UINT RECORD_BYTES = 64;
constexpr UINT RECORD_TEXELS = 4;
constexpr UINT FIRST_CAPACITY = 1u << 16;
constexpr UINT MOST_RECORDS = 1u << 24;
// A block's constants, bound by offset: D3D11.1's unit of offsets and counts.
constexpr UINT FIRST_RECORD_CONSTANTS = 16;

// The records of this frame and the last (in turn), and where a draw's start: `first_records` holds BLOCK x k at
// FIRST_RECORD_CONSTANTS x k for every block, written once, so a draw binds its own by offset and nothing is written for it.
struct Records {
  struct Side {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT capacity = 0;
    UINT count = 0;  // up to the last draw's last record
    uint64_t frame = UINT64_MAX;
  };
  std::array<Side, 2> sides;
  size_t index = 0;  // this frame's side
  ComPtr<ID3D11Buffer> first_records;
  UINT first_blocks = 0;
  UINT grown = 0;  // times a side was made larger inside a frame
};

// Room for a draw's `instances` in frame `frame`, its first record in `first`: a side too small is made anew at least twice as
// large, its records so far copied on the GPU. Failed: that draw has no records, what is there stays.
inline HRESULT TakeRecords(ID3D11Device* device, ID3D11DeviceContext* native, uint64_t frame, UINT instances, Records* records, UINT* first) {
  if (records->sides[records->index].frame != frame) {
    records->index ^= 1;
    auto& next = records->sides[records->index];
    next.count = 0;
    next.frame = frame;
  }
  auto& side = records->sides[records->index];
  const uint64_t start = (uint64_t{side.count} + BLOCK - 1) / BLOCK * BLOCK;
  const uint64_t end = start + instances;
  if (end > MOST_RECORDS) return E_OUTOFMEMORY;
  if (end > side.capacity) {
    // As large as the other side: what last frame needed, this one mostly does.
    uint64_t capacity = std::max({FIRST_CAPACITY, side.capacity, records->sides[records->index ^ 1].capacity});
    while (capacity < end) capacity *= 2;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(capacity * RECORD_BYTES), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view.Buffer.NumElements = static_cast<UINT>(capacity * RECORD_TEXELS);
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()); FAILED(result)) return result;
    if (const HRESULT result = device->CreateShaderResourceView(buffer.Get(), &view, srv.GetAddressOf()); FAILED(result)) return result;
    if (side.count != 0) {
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = side.count * RECORD_BYTES, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(buffer.Get(), 0, 0, 0, 0, side.buffer.Get(), 0, &box);
      ++records->grown;
    }
    side.buffer = std::move(buffer);
    side.srv = std::move(srv);
    side.capacity = static_cast<UINT>(capacity);
  }
  if (const UINT blocks = side.capacity / BLOCK; blocks > records->first_blocks) {
    std::vector<uint32_t> constants(size_t{blocks} * FIRST_RECORD_CONSTANTS * 4);
    for (size_t block = 0; block < blocks; ++block) {
      constants[block * FIRST_RECORD_CONSTANTS * 4] = static_cast<uint32_t>(block * BLOCK);
    }
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(constants.size() * sizeof(uint32_t)), .Usage = D3D11_USAGE_IMMUTABLE,
                                    .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = constants.data()};
    ComPtr<ID3D11Buffer> buffer;
    if (const HRESULT result = device->CreateBuffer(&desc, &data, buffer.GetAddressOf()); FAILED(result)) return result;
    records->first_records = std::move(buffer);
    records->first_blocks = blocks;
  }
  *first = static_cast<UINT>(start);
  side.count = static_cast<UINT>(end);
  return S_OK;
}

// What a draw whose first record is `first` binds for it: its block of `first_records` by offset (`offsets`: D3D11.1's), else
// `one_record`, one constant buffer written for the draw.
inline HRESULT BindFirstRecord(ID3D11Device* device, ID3D11DeviceContext* native, bool offsets, UINT first, const Records& records,
                               ComPtr<ID3D11Buffer>* one_record, Bindings* bindings) {
  if (offsets) {
    bindings->record = records.first_records;
    bindings->first = first / BLOCK * FIRST_RECORD_CONSTANTS;
    bindings->count = FIRST_RECORD_CONSTANTS;
    return S_OK;
  }
  if (!*one_record) {
    constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (const HRESULT result = device->CreateBuffer(&DESC, nullptr, one_record->GetAddressOf()); FAILED(result)) return result;
  }
  const std::array<uint32_t, 4> constants = {first};
  native->UpdateSubresource(one_record->Get(), 0, nullptr, constants.data(), 0, 0);
  bindings->record = *one_record;
  bindings->first = 0;
  bindings->count = 0;
  return S_OK;
}

// The bone pages (the game's animation textures) as the draws of this frame and the last read them: the game packs, draws and
// packs again into the same ones, so a copy is made for every pack of a page, in a slot of one texture array.
constexpr UINT FIRST_PAGE_SLOTS = 20;  // two frames of 10 (R-2397: 10 the usual frame's, 19 the most seen)
constexpr uint64_t PAGE_KEPT_FRAMES = 8;
constexpr UINT NO_SLOT = UINT_MAX;

struct BonePages {
  struct Page {
    ComPtr<ID3D11Texture2D> texture;  // held: no other one comes to its address while it is known
    UINT slot = NO_SLOT;              // the last copy's
    bool written = false;             // by the game since
    uint64_t drawn = 0;               // the last frame a draw read it
  };
  std::vector<Page> pages;
  std::vector<uint64_t> free_from;  // a slot's first frame in which no draw of that or the last frame names it
  ComPtr<ID3D11Texture2D> copies;
  ComPtr<ID3D11ShaderResourceView> srv;
  D3D11_TEXTURE2D_DESC desc = {};  // of `copies`
  uint64_t frame = UINT64_MAX;
  UINT copied = 0;  // pages since the start
  UINT grown = 0;
};

// The game writes `texture` (any thread; the caller holds the lock of `pages`): whatever frame that is, its next draw reads
// a new copy.
inline void NotePageWritten(const ID3D11Resource* texture, BonePages* pages) {
  const auto page = std::ranges::find_if(pages->pages, [texture](const BonePages::Page& known) { return known.texture.Get() == texture; });
  if (page != pages->pages.end()) {
    page->written = true;
  }
}

// The slot that holds `texture`'s bones as they are now, for a draw of frame `frame` that reads them through a view of
// `format`. Written since its copy (or without one): copied, with every other page written since (the game closes a page
// before it draws). Failed: no slot, nothing changed for the other draws.
inline HRESULT TakePage(ID3D11Device* device, ID3D11DeviceContext* native, uint64_t frame, ID3D11Texture2D* texture, DXGI_FORMAT format,
                        BonePages* pages, UINT* slot) {
  if (pages->frame != frame) {
    std::erase_if(pages->pages, [frame](const BonePages::Page& page) { return page.drawn + PAGE_KEPT_FRAMES < frame; });
    pages->frame = frame;
  }
  auto page = std::ranges::find_if(pages->pages, [texture](const BonePages::Page& known) { return known.texture.Get() == texture; });
  if (page == pages->pages.end()) {
    page = pages->pages.insert(pages->pages.end(), {.texture = texture});
  }
  page->drawn = frame;
  if (page->written || page->slot == NO_SLOT) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const auto fits = [pages](const D3D11_TEXTURE2D_DESC& other) {
      return other.Width == pages->desc.Width && other.Height == pages->desc.Height && other.Format == pages->desc.Format;
    };
    // One size and format at a time. Made anew at another one: the old copies go once no draw of this or the last frame names them.
    if (pages->copies && !fits(desc)) {
      if (std::ranges::any_of(pages->free_from, [frame](uint64_t from) { return from > frame; })) return E_INVALIDARG;
      pages->copies.Reset();
      pages->srv.Reset();
      pages->free_from.clear();
      for (auto& known : pages->pages) {
        known.slot = NO_SLOT;
      }
    }
    std::vector<BonePages::Page*> copied;
    for (auto& known : pages->pages) {
      if (&known == &*page) {
        copied.push_back(&known);
      } else if (known.written) {
        D3D11_TEXTURE2D_DESC known_desc = {};
        known.texture->GetDesc(&known_desc);
        if (pages->copies && fits(known_desc)) {
          copied.push_back(&known);
        }
      }
    }
    if (const auto free_slots = static_cast<size_t>(std::ranges::count_if(pages->free_from, [frame](uint64_t from) { return from <= frame; }));
        free_slots < copied.size()) {
      const size_t slots = std::max({size_t{FIRST_PAGE_SLOTS}, pages->free_from.size() * 2, pages->free_from.size() + copied.size()});
      desc.MipLevels = 1;
      desc.ArraySize = static_cast<UINT>(slots);
      desc.Usage = D3D11_USAGE_DEFAULT;
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      desc.CPUAccessFlags = 0;
      desc.MiscFlags = 0;
      D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY};
      view.Texture2DArray = {.MostDetailedMip = 0, .MipLevels = 1, .FirstArraySlice = 0, .ArraySize = desc.ArraySize};
      ComPtr<ID3D11Texture2D> copies;
      ComPtr<ID3D11ShaderResourceView> srv;
      if (const HRESULT result = device->CreateTexture2D(&desc, nullptr, copies.GetAddressOf()); FAILED(result)) return result;
      if (const HRESULT result = device->CreateShaderResourceView(copies.Get(), &view, srv.GetAddressOf()); FAILED(result)) return result;
      for (UINT old = 0; old < pages->free_from.size(); ++old) {
        native->CopySubresourceRegion(copies.Get(), old, 0, 0, 0, pages->copies.Get(), old, nullptr);
      }
      pages->grown += (pages->copies ? 1u : 0u);
      pages->copies = std::move(copies);
      pages->srv = std::move(srv);
      pages->desc = desc;
      pages->free_from.resize(slots, 0);
    }
    for (auto* known : copied) {
      const auto taken = static_cast<UINT>(std::ranges::find_if(pages->free_from, [frame](uint64_t from) { return from <= frame; })
                                           - pages->free_from.begin());
      // A page not written since keeps its slot until another takes it.
      for (auto& other : pages->pages) {
        if (other.slot == taken) {
          other.slot = NO_SLOT;
        }
      }
      native->CopySubresourceRegion(pages->copies.Get(), taken, 0, 0, 0, known->texture.Get(), 0, nullptr);
      pages->free_from[taken] = frame + 1;
      known->slot = taken;
      known->written = false;
      ++pages->copied;
    }
  }
  pages->free_from[page->slot] = frame + 2;
  *slot = page->slot;
  return S_OK;
}

// The triangle's number: its own as NVIDIA's, or its first vertex' [OURS: only behind a pixel shader that can not take SV_PrimitiveID
// (none known) and with SoldierNumber=vertex, a test. Triangles may share that vertex; the published form without that is provoking_index.hpp's].
enum class NumberForm : uint8_t { VERTEX, PRIMITIVE };
struct VertexLayout {
  UINT position = 0;  // four halves
  UINT bones = 0;     // B8G8R8A8_UNORM, as the weights
  UINT weights = 0;
};
// A soldier's draw as the passes after it read it (the game's mesh read directly, as RTXDI's RasterizedGBuffer.hlsl:109-120
// reads its geometry): where its records and its triangles are, how the vertices hold their bones, what it is looked for by
// next frame (soldier_past.hlsli). It holds both buffers until the passes ran. `page` NO_SLOT: its triangles or its bones can not
// be read (another vertex layout, no list of triangles, no page), its soldiers' motion is not known.
struct Draw {
  UINT first_record = 0;
  UINT records = 0;
  UINT first_index = 0;
  UINT index_count = 0;
  INT base_vertex = 0;
  ComPtr<ID3D11Buffer> index_buffer;
  UINT index_offset = 0;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  ComPtr<ID3D11Buffer> vertex_buffer;
  UINT vertex_offset = 0;
  UINT vertex_stride = 0;
  VertexLayout layout;
  bool four_bones = false;
  NumberForm number = NumberForm::VERTEX;
  bool by_geometry = false;  // `number` is not the raster's own: a geometry shader's or provoking_index.hpp's
  UINT page = NO_SLOT;
  UINT page_width = 0;
  D3D11_CULL_MODE cull = D3D11_CULL_BACK;  // as if clockwise were the front
  uint32_t mesh = 0;
  uint32_t material = 0;
};

// The game's soldier vertex shaders with the draws' two numbers (dxbc.hpp TrimOutputs, AddDrawNumbers): one version for each set
// of parts a pixel shader reads [OURS: NVIDIA's samples hand on the position alone, the game's pixel shaders read more], made
// once a device when a draw first needs it, on a thread pool's thread where the device
// allows that, else SHADERS_A_FRAME a frame on the game's. Until then the draw takes the untrimmed one, made before any draw.
constexpr dxbc::PartMasks EVERY_PART = [] {
  dxbc::PartMasks parts = {};
  parts.fill(0xF);
  return parts;
}();
constexpr size_t SHADERS_A_FRAME = 8;

// One of the game's input layouts of soldiers' meshes, by what it says: two that say the same are one object.
struct InputLayout {
  struct Element {
    std::string name;  // in capitals
    UINT index = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    UINT slot = 0;
    UINT offset = 0;
    UINT step = 0;  // 0: a vertex' own
    bool operator==(const Element&) const = default;
  };
  std::vector<Element> elements;
};

struct NumberShaders {
  enum class State : uint8_t { WANTED, READY, REFUSED };
  // A version that reads its vertices itself (vertex_fetch.hpp FetchInputs, R-2603), for the layout and both strides of its first draw:
  // another one's draw goes the game's way.
  struct Fetch {
    std::shared_ptr<const InputLayout> layout;
    UINT vertex_stride = 0;
    UINT row_stride = 0;
    ComPtr<ID3D11VertexShader> with_vertex_number;
    ComPtr<ID3D11VertexShader> with_record;
    ComPtr<ID3D11VertexShader> with_order;  // NumberShaders::ordered: behind provoking_index.hpp's indices (none: refused, the draw numbered another way)
    std::atomic<State> state = State::WANTED;
  };
  struct Version {
    size_t vertex_shader = 0;  // in `codes`
    const std::vector<uint8_t>* code = nullptr;
    dxbc::PartMasks parts = {};
    // Written by the thread that makes them, read once `state` is READY.
    ComPtr<ID3D11VertexShader> with_vertex_number;
    ComPtr<ID3D11VertexShader> with_record;  // the triangle's number from a geometry shader or the pixel shader
    uint32_t pattern = 0;                    // `ask`'s answer
    std::atomic<State> state = State::WANTED;
    std::unique_ptr<Fetch> fetch;  // set by the game's thread before its job is asked for
  };
  ComPtr<ID3D11Device> device;
  uint32_t (*ask)(std::span<const uint8_t> vertex_shader) = nullptr;  // GeometryNumbers'
  // The game's thread alone: the vertex shaders as the game made them, each one's untrimmed version, and all versions by their
  // vertex shader and parts (asked at every draw).
  std::vector<std::unique_ptr<std::vector<uint8_t>>> codes;
  std::vector<Version*> untrimmed;
  std::map<std::pair<size_t, dxbc::PartMasks>, std::unique_ptr<Version>> versions;
  std::shared_mutex mutex;
  std::vector<Version*> wanted;  // under `mutex`
  std::vector<Version*> fetches_wanted;       // likewise, made after them
  ComPtr<ID3D11InputLayout> fetch_layout;     // likewise: vertex_fetch::NUMBER_LAYOUT, one for all; read once a Fetch is READY
  ComPtr<ID3D11InputLayout> order_layout;     // likewise: vertex_fetch::ORDER_LAYOUT, for Fetch::with_order
  bool ordered = false;                       // set before the first draw
  PTP_WORK worker = nullptr;     // none: made on the game's thread
  std::atomic_uint32_t at_work = 0;  // jobs given to `worker`, not yet through: object_motion.hpp FreeObjects

  NumberShaders() = default;
  NumberShaders(const NumberShaders&) = delete;
  NumberShaders& operator=(const NumberShaders&) = delete;
  ~NumberShaders() {
    if (worker == nullptr) return;
    WaitForThreadpoolWorkCallbacks(worker, TRUE);
    CloseThreadpoolWork(worker);
  }
};

namespace internal {

struct NumberedCodes {
  std::vector<uint8_t> with_vertex_number;
  std::vector<uint8_t> with_record;
};

inline NumberedCodes WriteNumberedCodes(const NumberShaders::Version& version) {
  const std::vector<uint8_t> trimmed = (version.parts == EVERY_PART ? *version.code : dxbc::TrimOutputs(*version.code, version.parts));
  return {.with_vertex_number = dxbc::AddDrawNumbers(trimmed, true), .with_record = dxbc::AddDrawNumbers(trimmed, false)};
}

inline void MakeVersion(const NumberShaders& shaders, NumberShaders::Version* version) {
  const auto [with_vertex_number, with_record] = WriteNumberedCodes(*version);
  const auto make = [&shaders](const std::vector<uint8_t>& bytes, ComPtr<ID3D11VertexShader>* shader) {
    return !bytes.empty() && SUCCEEDED(shaders.device->CreateVertexShader(bytes.data(), bytes.size(), nullptr, shader->GetAddressOf()));
  };
  const bool made = make(with_vertex_number, &version->with_vertex_number) && make(with_record, &version->with_record);
  if (made && shaders.ask != nullptr) {
    version->pattern = shaders.ask(with_record);
  }
  version->state.store((made ? NumberShaders::State::READY : NumberShaders::State::REFUSED), std::memory_order_release);
}

// The next wanted version or fetch made; false: none was left.
inline bool MakeWanted(NumberShaders* shaders) {
  NumberShaders::Version* version = nullptr;
  bool fetches = false;
  {
    const std::unique_lock lock(shaders->mutex);
    fetches = shaders->wanted.empty();
    auto& wanted = (fetches ? shaders->fetches_wanted : shaders->wanted);
    if (wanted.empty()) return false;
    version = wanted.back();
    wanted.pop_back();
  }
  auto& state = (fetches ? version->fetch->state : version->state);
  try {
    if (!fetches) {
      MakeVersion(*shaders, version);
      return true;
    }
    auto& fetch = *version->fetch;
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    for (const auto& element : fetch.layout->elements) {
      elements.push_back({.SemanticName = element.name.c_str(), .SemanticIndex = element.index, .Format = element.format, .InputSlot = element.slot,
                          .AlignedByteOffset = element.offset, .InputSlotClass = (element.step != 0 ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
                          .InstanceDataStepRate = element.step});
    }
    const auto [with_vertex_number, with_record] = WriteNumberedCodes(*version);
    const auto make = [&](const std::vector<uint8_t>& numbered, bool ordered, std::span<const D3D11_INPUT_ELEMENT_DESC> own_layout, ComPtr<ID3D11VertexShader>* shader,
                          ComPtr<ID3D11InputLayout>* layout) {
      const std::vector<uint8_t> code = vertex_fetch::FetchInputs(numbered, elements, fetch.vertex_stride, fetch.row_stride, ordered);
      if (code.empty() || FAILED(shaders->device->CreateVertexShader(code.data(), code.size(), nullptr, shader->GetAddressOf()))) return false;
      const std::unique_lock lock(shaders->mutex);
      return *layout || SUCCEEDED(shaders->device->CreateInputLayout(own_layout.data(), static_cast<UINT>(own_layout.size()), code.data(), code.size(), layout->GetAddressOf()));
    };
    // std::addressof: ComPtr's own & lets go of the layout that the game's thread draws with.
    const bool made = make(with_vertex_number, false, vertex_fetch::NUMBER_LAYOUT, &fetch.with_vertex_number, std::addressof(shaders->fetch_layout))
                      && make(with_record, false, vertex_fetch::NUMBER_LAYOUT, &fetch.with_record, std::addressof(shaders->fetch_layout));
    if (made && shaders->ordered && !make(with_vertex_number, true, vertex_fetch::ORDER_LAYOUT, &fetch.with_order, std::addressof(shaders->order_layout))) {
      fetch.with_order.Reset();
    }
    state.store((made ? NumberShaders::State::READY : NumberShaders::State::REFUSED), std::memory_order_release);
  } catch (...) {  // no memory; nothing thrown may leave a thread pool's callback
    state.store(NumberShaders::State::REFUSED, std::memory_order_release);
  }
  return true;
}

// One more job for the worker, if there is one.
inline void AskWorker(NumberShaders* shaders) {
  if (shaders->worker == nullptr) return;
  ++shaders->at_work;
  SubmitThreadpoolWork(shaders->worker);
}

}  // namespace internal

inline void PrepareNumberShaders(ID3D11Device* device, uint32_t (*ask)(std::span<const uint8_t>), NumberShaders* shaders) {
  shaders->device = device;
  shaders->ask = ask;
  if ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) == 0) {
    shaders->worker = CreateThreadpoolWork(
        [](PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
          NumberShaders* const own = static_cast<NumberShaders*>(context);
          internal::MakeWanted(own);
          --own->at_work;  // nothing of the device behind this
        },
        shaders, nullptr);
  }
}

// One more of the game's vertex shaders, as it made it: its place in `codes`. Its untrimmed version is made here; REFUSED: it can
// not carry the numbers.
inline size_t AddNumberShader(std::span<const uint8_t> code, NumberShaders* shaders) {
  auto& version = *shaders->versions.try_emplace({shaders->codes.size(), EVERY_PART}, std::make_unique<NumberShaders::Version>()).first->second;
  version.vertex_shader = shaders->codes.size();
  version.code = shaders->codes.emplace_back(std::make_unique<std::vector<uint8_t>>(code.begin(), code.end())).get();
  version.parts = EVERY_PART;
  internal::MakeVersion(*shaders, &version);
  shaders->untrimmed.push_back(&version);
  return version.vertex_shader;
}

// The version a draw of vertex shader `vertex_shader` (in `codes`) takes with a pixel shader that reads `parts`: that one, or the
// untrimmed one while it is being made (asked for now) or where it was refused.
inline NumberShaders::Version& TakeVersion(size_t vertex_shader, const dxbc::PartMasks& parts, NumberShaders* shaders) {
  auto& known = shaders->versions[{vertex_shader, parts}];
  if (!known) {
    known = std::make_unique<NumberShaders::Version>();
    auto& version = *known;
    version.vertex_shader = vertex_shader;
    version.code = shaders->codes[vertex_shader].get();
    version.parts = parts;
    {
      const std::unique_lock lock(shaders->mutex);
      shaders->wanted.push_back(&version);
    }
    internal::AskWorker(shaders);
  } else if (known->state.load(std::memory_order_acquire) == NumberShaders::State::READY) {
    return *known;
  }
  return *shaders->untrimmed[vertex_shader];
}

// Why a soldier's draw goes the game's way, its vertices through the input assembler (NONE: its shader reads them itself).
enum class GameWay : uint8_t { NONE, NOT_READY, REFUSED, OTHER_LAYOUT, FIRST_INSTANCE, OFFSET, BEFORE_BUFFER, NOT_READABLE, NO_LAYOUT, WAYS };

// Whether `version` reads the vertices of such a draw itself; asked for at its first one.
inline GameWay AskFetch(const std::shared_ptr<const InputLayout>& layout, UINT vertex_stride, UINT row_stride, NumberShaders* shaders, NumberShaders::Version* version) {
  if (!version->fetch) {
    version->fetch = std::make_unique<NumberShaders::Fetch>();
    version->fetch->layout = layout;
    version->fetch->vertex_stride = vertex_stride;
    version->fetch->row_stride = row_stride;
    {
      const std::unique_lock lock(shaders->mutex);
      shaders->fetches_wanted.push_back(version);
    }
    internal::AskWorker(shaders);
    return GameWay::NOT_READY;
  }
  const auto& fetch = *version->fetch;
  if (fetch.layout != layout || fetch.vertex_stride != vertex_stride || fetch.row_stride != row_stride) return GameWay::OTHER_LAYOUT;
  switch (fetch.state.load(std::memory_order_acquire)) {
    case NumberShaders::State::READY:   return GameWay::NONE;
    case NumberShaders::State::REFUSED: return GameWay::REFUSED;
    default:                            return GameWay::NOT_READY;
  }
}

// Once a frame, on the game's thread.
inline void StepNumberShaders(NumberShaders* shaders) {
  if (shaders->worker != nullptr) return;
  for (size_t made = 0; made < SHADERS_A_FRAME && internal::MakeWanted(shaders); ++made) {}
}

// The views of the draws' buffers (typed: R16_UINT indices, R32_UINT vertices), kept from frame to frame. A view holds its
// buffer, so one not asked for in MESH_KEPT_FRAMES goes: else no loaded battle would ever leave video memory.
constexpr uint64_t MESH_KEPT_FRAMES = 8;
struct MeshViews {
  struct View {
    ComPtr<ID3D11ShaderResourceView> srv;
    uint64_t asked = 0;
  };
  std::map<std::pair<ID3D11Buffer*, DXGI_FORMAT>, View> views;
};

inline HRESULT TakeMeshView(ID3D11Device* device, uint64_t frame, ID3D11Buffer* buffer, DXGI_FORMAT format, MeshViews* views,
                            ID3D11ShaderResourceView** srv) {
  auto& view = views->views[{buffer, format}];
  if (!view.srv) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view_desc.Buffer.NumElements = desc.ByteWidth / (format == DXGI_FORMAT_R16_UINT ? 2u : 4u);
    if (const HRESULT result = device->CreateShaderResourceView(buffer, &view_desc, view.srv.GetAddressOf()); FAILED(result)) {
      views->views.erase({buffer, format});
      return result;
    }
  }
  view.asked = frame;
  *srv = view.srv.Get();
  return S_OK;
}

// Once a frame.
inline void ReleaseMeshViews(uint64_t frame, MeshViews* views) {
  std::erase_if(views->views, [frame](const auto& entry) { return entry.second.asked + MESH_KEPT_FRAMES < frame; });
}

// The game's vertex buffers as those shaders read them, kept as MeshViews (each holds its buffer), and the numbers 0, 1, 2 .. their draws'
// places are chosen from (vertex_fetch.hpp PlaceNumbers).
struct FetchBuffers {
  struct Buffer {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> raw;    // none: made before the hook, or refused with its flags
    ComPtr<ID3D11ShaderResourceView> bytes;  // R8G8B8A8_UNORM
    UINT numbers = 0;                        // its size in units of vertex_fetch::UNIT_BYTES
    uint64_t asked = 0;
  };
  std::map<ID3D11Buffer*, Buffer> buffers;
  ComPtr<ID3D11Buffer> numbers;
  UINT count = 0;
  std::array<ID3D11ShaderResourceView*, 3> bound = {};  // at RAW_VERTICES to RAW_ROWS as set last (compared only)
  uint64_t presents = 0;  // the clock of Buffer::asked: it goes on in frames without soldiers
  uint64_t frame = UINT64_MAX;
  // The soldiers' draws of `frame`, how many of them read their vertices themselves, frames with soldiers so far, the reasons told.
  UINT draws = 0;
  UINT fetched = 0;
  UINT frames = 0;
  uint32_t told = 0;
};

inline const FetchBuffers::Buffer& TakeFetchBuffer(ID3D11Device* device, ID3D11Buffer* buffer, FetchBuffers* buffers) {
  auto& known = buffers->buffers[buffer];
  if (!known.buffer) {
    known.buffer = buffer;
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    known.numbers = desc.ByteWidth / vertex_fetch::UNIT_BYTES;
    if ((desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && (desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) != 0) {
      D3D11_SHADER_RESOURCE_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX};
      raw.BufferEx = {.FirstElement = 0, .NumElements = known.numbers, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW};
      D3D11_SHADER_RESOURCE_VIEW_DESC bytes = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
      bytes.Buffer.NumElements = known.numbers;
      if (FAILED(device->CreateShaderResourceView(buffer, &raw, known.raw.GetAddressOf())) || FAILED(device->CreateShaderResourceView(buffer, &bytes, known.bytes.GetAddressOf()))) {
        known.raw.Reset();
      }
    }
  }
  known.asked = buffers->presents;
  return known;
}

// Room for `count` numbers.
inline HRESULT TakeFetchNumbers(ID3D11Device* device, UINT count, FetchBuffers* buffers) {
  if (count <= buffers->count) return S_OK;
  std::vector<uint32_t> numbers(count);
  std::iota(numbers.begin(), numbers.end(), 0u);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = count * vertex_fetch::NUMBER_BYTES, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = numbers.data()};
  ComPtr<ID3D11Buffer> made;
  if (const HRESULT result = device->CreateBuffer(&desc, &data, made.GetAddressOf()); FAILED(result)) return result;
  buffers->numbers = std::move(made);
  buffers->count = count;
  return S_OK;
}

// The frame's copies of mesh buffers the passes can not read, by the game's buffer (held: no other one comes to its address).
struct MeshCopies {
  struct Copy {
    ComPtr<ID3D11Buffer> game;
    ComPtr<ID3D11Buffer> copy;
  };
  std::map<ID3D11Buffer*, Copy> copies;
  uint64_t frame = UINT64_MAX;
};

// `buffer` where the passes can read it (MeshBufferHook), else a copy of it (`copied` counts them; none expected): of one made
// before the hook once a frame, for all its draws (the game's meshes share buffers of many MB); of a dynamic one at every draw.
inline HRESULT TakeMeshBuffer(ID3D11Device* device, ID3D11DeviceContext* native, uint64_t frame, ID3D11Buffer* buffer, MeshCopies* copies,
                              ComPtr<ID3D11Buffer>* readable, UINT* copied) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const bool dynamic = desc.Usage == D3D11_USAGE_DYNAMIC;  // the game writes it on before the passes read it, readable (HookMeshBuffers) or not
  if (!dynamic && (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0) {
    *readable = buffer;
    return S_OK;
  }
  if (copies->frame != frame) {
    copies->frame = frame;
    copies->copies.clear();
  }
  if (const auto known = copies->copies.find(buffer); known != copies->copies.end()) {
    *readable = known->second.copy;
    return S_OK;
  }
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Buffer> copy;
  if (const HRESULT result = device->CreateBuffer(&desc, nullptr, copy.GetAddressOf()); FAILED(result)) return result;
  native->CopyResource(copy.Get(), buffer);
  if (!dynamic) {
    copies->copies[buffer] = {.game = buffer, .copy = copy};
  }
  *readable = std::move(copy);
  ++*copied;
  return S_OK;
}

namespace internal {

// The game's index and vertex buffers readable by the passes: ID3D11Device::CreateBuffer of the driver's device (a slot all
// D3D11 devices of the process share, changed while `mesh_device` is set, any thread; another device's meshes too, which harms
// nothing: refused with the flag, one is made without). Not ReShade's create_resource:
// up to 6.8.0 it hands wrong start data on for a D3D11 buffer an add-on changed. What a buffer got its GetDesc says.
using CreateBufferFunction = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
constexpr size_t CREATE_BUFFER_SLOT = 3;
static std::atomic<ID3D11Device*> mesh_device = nullptr;  // the game's; null: nothing is changed
// The vertex buffers as raw bytes too, the dynamic ones with them (vertex_fetch.hpp): NVIDIA's cards and those of provoking_index.hpp alone (HookMeshBuffers).
static std::atomic_bool raw_vertices = false;
static CreateBufferFunction original_create_buffer = nullptr;  // the slot's own
// The same, there before the slot is changed and never taken away: other threads may be inside CreateMeshBuffer.
static std::atomic<CreateBufferFunction> create_buffer = nullptr;
static renodx::utils::vtable::Slot<CreateBufferFunction> create_buffer_slot;

static HRESULT STDMETHODCALLTYPE CreateMeshBuffer(ID3D11Device* device, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* data,
                                                  ID3D11Buffer** buffer) {
  const auto create = create_buffer.load(std::memory_order_acquire);
  if (desc != nullptr && mesh_device.load(std::memory_order_relaxed) != nullptr
      && (desc->BindFlags == D3D11_BIND_INDEX_BUFFER || desc->BindFlags == D3D11_BIND_VERTEX_BUFFER)
      && (desc->Usage != D3D11_USAGE_DYNAMIC || (raw_vertices.load(std::memory_order_relaxed) && desc->BindFlags == D3D11_BIND_VERTEX_BUFFER))) {
    D3D11_BUFFER_DESC readable = *desc;
    if (raw_vertices.load(std::memory_order_relaxed) && desc->BindFlags == D3D11_BIND_VERTEX_BUFFER && desc->MiscFlags == 0 && desc->ByteWidth % vertex_fetch::UNIT_BYTES == 0) {
      readable.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    }
    readable.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    if (const HRESULT result = create(device, &readable, data, buffer); SUCCEEDED(result)) return result;
  }
  return create(device, desc, data, buffer);
}

}  // namespace internal

inline void UnhookMeshBuffers() {
  internal::mesh_device.store(nullptr, std::memory_order_relaxed);
  if (internal::create_buffer_slot.installed_address == nullptr) return;
  try {
    renodx::utils::vtable::Uninstall(&internal::create_buffer_slot);
  } catch (const std::exception& error) {
    renodx::utils::log::w("[Total War] Soldier motion: CreateBuffer could not be put back: ", error.what());
  }
}

// The buffers `device` (the driver's own, not ReShade's proxy) makes from now on; at the device's start, before the game loads.
// `raw_vertices`: its vertex buffers for vertex_fetch.hpp too.
inline void HookMeshBuffers(ID3D11Device* device, bool raw_vertices = false) {
  internal::raw_vertices.store(raw_vertices, std::memory_order_relaxed);
  void** const address = *reinterpret_cast<void***>(device) + internal::CREATE_BUFFER_SLOT;
  if (internal::create_buffer_slot.installed_address != address) {
    UnhookMeshBuffers();
    if (internal::create_buffer_slot.installed_address != nullptr) return;  // still in: another table's stays as it is
    internal::create_buffer.store(reinterpret_cast<internal::CreateBufferFunction>(*address), std::memory_order_release);
    internal::create_buffer_slot = {.object = device, .index = internal::CREATE_BUFFER_SLOT, .original = &internal::original_create_buffer,
                                    .replacement = internal::CreateMeshBuffer};
    try {
      renodx::utils::vtable::Install(&internal::create_buffer_slot);
    } catch (const std::exception& error) {
      internal::create_buffer_slot = {};
      renodx::utils::log::w("[Total War] Soldier motion: the soldiers' meshes are copied once a frame: ", error.what());
      return;
    }
  }
  internal::mesh_device.store(device, std::memory_order_relaxed);
}

}  // namespace twattila::soldier_motion
