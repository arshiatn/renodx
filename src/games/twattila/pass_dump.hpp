/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11_1.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/path.hpp"
#include "../../utils/settings.hpp"
#include "./output_bindings.hpp"
#include "./vertex_fetch.hpp"

// Pass dump (test only; the D3D11 pass speed round, d3d11_pass_speed.md 3.2): the inputs and outputs of the add-on's own
// D3D11 passes, for an offline replay (test/tw_d3d11_replay) that must give the same bytes. Off unless
// RENODX_TW_PASS_DUMP names a folder: without it Install registers nothing. pass_timing::Install calls Install /
// Uninstall. Not test_hooks.hpp's: its define-before-include order (RENODX_TEST_HOOKS_MEMORY / PROFILE) must not be
// pulled in from here.
// - Trigger: the file renodx_pass_dump_now next to the exe ("<n>[ <label>]", test_hooks' set key pass_dump writes it),
//   read every 30 presents and deleted: the next n frames with an own-pass event go to <folder>\<label>\frame_<present>\.
//   "<n>[ <label>] draws" (64-bit only): n frames in a row, each with an event at every draw and dispatch of the game too
//   (named draw / dispatch), for a replay of the whole frame. There a draw copies a resource only when it is new in the
//   frame or a ReShade event wrote it since (its copy's "reason": first, changed); constant buffers up to 64 KB at every
//   draw ("constants": the add-on's own writes raise no event). What the draws themselves make is not copied at each
//   draw: an own pass's event and the frame's end ("finals") copy it, to check a replay against ("drawn"; "again":
//   nothing known wrote it since its last copy). A last word "@<frame>" waits for the ray tracing's frame of that number
//   (TraceFrame), so the helper's recording and this dump hold the same one; each manifest names the last trace's
//   ("trace_frame"). "stats": each such event's D3D11_QUERY_DATA_PIPELINE_STATISTICS up to the next event (all 0: the
//   add-on skipped the draw). A copy goes to the worker as soon as it is read; the second frame's equal blobs are hard
//   links to the first's.
// - Each event (a pass site's Begin / Pass, at a game command or our own) keeps the game state bound on the native
//   context then (every stage's shader bytes, views, constant buffers with their D3D11.1 offsets, samplers, UAVs; OM,
//   RS, IA and the host draw's arguments), each resource it reads copied then: our passes write through the native
//   context, which no ReShade event sees, so nothing tells a copy is still current (review R-M1); identical bytes are
//   stored once (by a hash). The site's own resources (Resource) are copied at the call and again at End; its CPU state
//   (Value) and constant buffer bytes (Bytes) are kept as they are.
// - Shader bytes: every pipeline's code at init_pipeline (the code the device made: a replacement's or a patch's), by
//   its native object, while enabled; the input layouts' elements too.
// - Copies: CopyResource into staging (typeless for depth: R24G8 carries depth and stencil) at the event, read one present
//   after the frame (Map on the render thread: the immediate context is not free-threaded), hashed and written by a
//   worker. At most 512 MB of staging in flight (the oldest read first when more is needed). x86: each subresource read
//   at once, above 16 MB in strips of rows (depth whole), each Map only with a free block twice its size.
// - Guards: under 50 GB free on the folder's disk stops the dump (asked again while a frame is written: one that would go
//   under it is void); a void "draws" frame's folder is removed and the frame not tried again; less than 2 GB of the video memory budget left skips
//   the frame (a GPU reset ends the 64-bit port's session); a deferred context is skipped. Multisampled resources are
//   named, not copied.
// - The game's clock (constant_frame_rate, the host sets it): a "draws" frame can take over 10 s, and the game steps its
//   battle by up to 0.3 s after such a frame, too far to pair a soldier of one frame with himself in the next. So from
//   CLOCK_LEAD presents before a take until its last frame is read every frame steps the battle by the same 16 ms.
//   "<n> clock @<frame>" holds it alone, for n frames another recorder takes.
// - A frame folder holds blobs\, manifest.json and uses.tsv (lab\dead_outputs.py's columns; rtv / dsv kinds), then
//   done.txt, then the log line "pass_dump: frame <present> done" (no Uninstall needed: the port's AddonUninit never
//   runs). Without done.txt a folder is void.
// - While enabled, every 30 presents: "pass_dump: camera yaw <deg> pitch <deg> pos <x> <y> <z>" from the camera
//   constants a site passes (Camera), for the capture script's camera turn.
namespace twattila::pass_dump {

namespace internal {

using Microsoft::WRL::ComPtr;

constexpr uint32_t POLL_PRESENTS = 30;
constexpr size_t POOL_BYTES = size_t{512} << 20;
constexpr size_t STRIP_BYTES = size_t{16} << 20;
constexpr size_t BACKLOG_BYTES = size_t{2} << 30;
constexpr uint64_t FREE_DISK_BYTES = uint64_t{50} << 30;
constexpr uint64_t DISK_CHECK_BYTES = uint64_t{512} << 20;  // written between two looks at the free space
constexpr uint64_t VIDEO_MEMORY_MARGIN = uint64_t{2} << 30;
constexpr uint64_t CLOCK_LEAD = 16;              // presents: more than the frames the game can have under way
constexpr uint32_t CLOCK_FRAMES_PER_SECOND = 60;  // 1000 / 60 = 16 whole milliseconds a frame
constexpr size_t MAX_IN_FLIGHT = 4096;  // staging copies not read yet ("draws": thousands of small constant buffers)
constexpr UINT CONSTANTS_BYTES = D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16;
constexpr const wchar_t* MARKER = L"renodx_pass_dump_now";
constexpr std::string_view DRAWS_WORD = " draws";

// One subresource's bytes, rows packed (row_bytes each: a block row for compressed formats).
struct Subresource {
  UINT index = 0;
  UINT width = 1;
  UINT height = 1;
  UINT depth = 1;
  UINT row_bytes = 0;
  UINT rows = 1;
  std::vector<uint8_t> data;
  std::string blob;  // the worker's file name in blobs\ (by the bytes' hash)
};

// A resource copied at one point (or CPU bytes: a site's constants, a shader's code).
struct Copy {
  uint64_t id = 0;   // the native resource (the same at every copy of it in the frame)
  std::string kind;  // buffer, texture1d / 2d / 3d, bytes, shader
  std::string desc;  // JSON: the resource's desc fields
  std::string_view reason;  // a "draws" frame's: why it was copied
  ComPtr<ID3D11Resource> staging;
  std::string staging_key;
  size_t staging_bytes = 0;
  bool multisampled = false;  // named only
  bool read_failed = false;   // a Map of its staging failed: the frame is not complete
  std::vector<Subresource> subresources;
};

struct Frame {
  uint64_t present = 0;
  std::filesystem::path folder;
  std::string label;
  std::vector<std::unique_ptr<Copy>> copies;  // the worker fills each subresource's blob
  std::string events;                         // JSON objects, comma separated, in order
  std::string values;                         // frame-level Values (outside any event)
  std::string settings;                       // every setting's key and value at the frame's end (render thread)
  std::string uses;                           // uses.tsv rows
  uint64_t trace_frame = 0;                   // draws: the last trace's frame at its end
  bool draws = false;                         // an event at every draw and dispatch too
  std::string finals;                         // draws: the copies of what the frame drew at its end, by resource (JSON)
  std::string stats;                          // draws: [event index, the eleven pipeline statistics] (JSON)
  std::vector<std::pair<size_t, ComPtr<ID3D11Query>>> queries;  // draws: each draw event's pipeline statistics
  std::string failed;                         // the worker's: the first thing that went wrong
  bool disk_floor = false;                    // the worker's: nothing more is written (its folder goes at its end)
  std::unordered_set<std::string> written;    // the worker's: the blobs in the folder
  std::unordered_map<uint64_t, size_t> shaders;  // copy index of each shader's code by its native object
  size_t event_count = 0;
  uint32_t spans = 0;
  size_t bytes = 0;
};

struct OpenEvent {
  std::string name;
  std::string host;  // JSON
  std::vector<std::pair<std::string, ComPtr<ID3D11Resource>>> resources;
  std::string before;
  std::string values;
  std::string bytes;
  std::vector<ComPtr<ID3D11Resource>> outputs;  // a "draws" frame's: what was bound to be written at its Begin
};

// A resource of the "draws" frame being recorded.
struct Tracked {
  ComPtr<ID3D11Resource> resource;  // held: its address stays its own over the frame
  size_t copy = SIZE_MAX;           // the newest
  bool changed = false;             // written since then by a call a replay does not make
  bool drawn = false;               // bound as an output of a game draw since then
};

// The worker's: a read copy of a "draws" frame, or (null) a whole frame to finish or, `is_void`, to throw away.
struct Job {
  std::shared_ptr<Frame> frame;
  Copy* copy = nullptr;
  bool is_void = false;
};

struct State {
  std::shared_mutex mutex;
  std::filesystem::path root;
  std::filesystem::path exe_folder;
  uint64_t presents = 0;
  uint32_t armed = 0;
  bool armed_draws = false;
  bool armed_clock = false;  // only the game's clock is held for them
  uint64_t armed_from = 0;  // the ray tracing's frame the armed ones start at (0: at once)
  bool clock_held = false;     // constant_frame_rate is set
  uint64_t clock_since = 0;    // the present it was set at
  std::string label = "dump";
  std::shared_ptr<Frame> frame;      // being recorded
  std::shared_ptr<Frame> finishing;  // recorded, read at the next present
  bool open = false;
  OpenEvent event;
  std::unordered_map<ID3D11Resource*, size_t> captured;  // this capture's copies (an event's begin, its end)
  std::unordered_map<ID3D11Resource*, Tracked> tracked;  // a "draws" frame's resources
  bool game_draw = false;                                // a draw's or dispatch's own event is being recorded
  ComPtr<ID3D11Query> open_query;                        // the last draw event's statistics, still counting
  std::deque<Job> in_flight;
  size_t in_flight_bytes = 0;
  std::unordered_map<std::string, std::vector<ComPtr<ID3D11Resource>>> free_staging;
  size_t free_staging_bytes = 0;
  // Every pipeline's code and every input layout's elements, by native object.
  std::unordered_map<uint64_t, std::vector<uint8_t>> shaders;
  std::unordered_map<uint64_t, std::string> layouts;  // JSON
  // The last draw / dispatch event's arguments (JSON).
  std::string draw = "null";
  bool logged_deferred = false;
  // Camera line: the staging copy waiting to be read.
  ComPtr<ID3D11Buffer> camera_staging;
  bool camera_pending = false;
  // Replay checks (test/tw_d3d11_replay): the constant bytes Bytes must see, and what it didn't.
  std::unordered_map<std::string, std::vector<uint8_t>> expected;
  std::vector<std::string> mismatches;
  // The worker.
  std::mutex queue_mutex;
  std::condition_variable queue_wake;
  std::condition_variable queue_room;  // the worker finished a job (a "draws" frame waits for it above BACKLOG_BYTES)
  std::deque<Job> queue;
  size_t queued_bytes = 0;
  size_t backlog_limit = BACKLOG_BYTES;  // the self test's is smaller
  size_t most_queued_bytes = 0;          // for the self test
  bool stopping = false;
  std::atomic_bool worker_idle_exit = false;  // the worker is detached (a joinable thread in a static ends the process at exit)
};
static State state;
static std::atomic_bool enabled = false;    // RENODX_TW_PASS_DUMP set (Install)
static std::atomic_bool recording = false;  // a frame is being recorded: every site and event tests this first
static std::atomic_bool tracking = false;   // a "draws" frame is being recorded: the events that write a resource test this
static std::atomic_uint64_t trace_frame = 0;  // TraceFrame's last
static std::atomic_bool checking = false;   // the replay's expected bytes are set
static std::atomic_bool camera_due = false;
// The add-on's own state an earlier draw left bound, put back before a "draws" event looks at what the game bound
// (object_motion.hpp RestoreBindings). Null: none is ever left.
static void (*restore_game_state)(ID3D11DeviceContext* native) = nullptr;
// A "draws" frame's calls by name: the game's own bound shaders as JSON members, whatever the add-on replaced them with
// (the host sets it).
static std::string (*game_shaders)(reshade::api::command_list* cmd_list) = nullptr;
// The game's own constant frame rate: each of its frames then steps the battle by 1000 / that many whole milliseconds,
// however long the frame takes (0: by the time that went by). False: not set. Null: this game has none.
static bool (*constant_frame_rate)(uint32_t frames_per_second) = nullptr;
// The free bytes on `folder`'s disk (the self test puts its own number here).
static uint64_t (*free_disk_bytes)(const std::filesystem::path& folder) = [](const std::filesystem::path& folder) -> uint64_t {
  std::error_code error;
  const auto space = std::filesystem::space(folder, error);
  return error ? 0 : space.available;
};

// Raw 32-bit words of a desc (D3D11 descs hold no pointers: the same layout on x86 and x64), as a JSON array.
template <typename T>
std::string Words(const T& value) {
  static_assert(sizeof(T) % 4 == 0);
  std::array<uint32_t, sizeof(T) / 4> words = {};
  std::memcpy(words.data(), &value, sizeof(T));
  std::string text = "[";
  for (size_t index = 0; index < words.size(); ++index) text += std::format("{}{}", (index == 0 ? "" : ","), words[index]);
  return text + "]";
}

inline std::string Quoted(std::string_view text) {
  std::string quoted = "\"";
  for (const char character : text) {
    if (character == '"' || character == '\\') {
      quoted += '\\';
    }
    if (static_cast<unsigned char>(character) < 0x20) {
      quoted += std::format("\\u{:04x}", static_cast<int>(character));
      continue;
    }
    quoted += character;
  }
  return quoted + "\"";
}

inline uint64_t Hash(std::span<const uint8_t> bytes) {
  uint64_t hash = 0xCBF29CE484222325ull;
  size_t at = 0;
  for (; at + 8 <= bytes.size(); at += 8) {
    uint64_t word = 0;
    std::memcpy(&word, bytes.data() + at, 8);
    hash = (hash ^ word) * 0x100000001B3ull;
    hash ^= hash >> 29;
  }
  for (; at < bytes.size(); ++at) hash = (hash ^ bytes[at]) * 0x100000001B3ull;
  return hash;
}

inline void Log(const std::string& text) { renodx::utils::log::i(std::format("[Total War] pass_dump: {}", text)); }

// A copy's staging read: its subresources' rows packed into their data; the staging back to the free pool. A "draws"
// frame's goes to the worker at once (its frame's copies together are more than the memory should hold).
inline bool Read(ID3D11DeviceContext* native, const Job& job) {
  Copy* const copy = job.copy;
  bool read = true;
  for (auto& subresource : copy->subresources) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(native->Map(copy->staging.Get(), subresource.index, D3D11_MAP_READ, 0, &mapped))) {
      read = false;
      copy->read_failed = true;
      continue;
    }
    subresource.data.resize(size_t{subresource.row_bytes} * subresource.rows * subresource.depth);
    for (UINT slice = 0; slice < subresource.depth; ++slice) {
      for (UINT row = 0; row < subresource.rows; ++row) {
        std::memcpy(subresource.data.data() + ((size_t{slice} * subresource.rows) + row) * subresource.row_bytes,
                    static_cast<const uint8_t*>(mapped.pData) + (size_t{slice} * mapped.DepthPitch) + (size_t{row} * mapped.RowPitch),
                    subresource.row_bytes);
      }
    }
    native->Unmap(copy->staging.Get(), subresource.index);
  }
  if (state.free_staging_bytes + copy->staging_bytes <= POOL_BYTES) {
    state.free_staging[copy->staging_key].push_back(copy->staging);
    state.free_staging_bytes += copy->staging_bytes;
  }
  copy->staging.Reset();
  state.in_flight_bytes -= copy->staging_bytes;
  if (job.frame->draws) {
    {
      std::unique_lock lock(state.queue_mutex);
      state.queue_room.wait(lock, [] { return state.stopping || state.queued_bytes <= state.backlog_limit; });
      state.queued_bytes += copy->staging_bytes;
      state.most_queued_bytes = std::max(state.most_queued_bytes, state.queued_bytes);
      state.queue.push_back(job);
    }
    state.queue_wake.notify_one();
  }
  return read;
}

// x86: one subresource of `resource` read now, through a staging texture of that subresource alone (above STRIP_BYTES
// in strips of rows; depth and multisampled resources only whole, as D3D11 copies them).
inline bool ReadNow(ID3D11DeviceContext* native, ID3D11Resource* resource, D3D11_RESOURCE_DIMENSION dimension, Subresource* subresource,
                    DXGI_FORMAT staging_format, bool depth) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const UINT whole_rows = subresource->rows;
  const size_t row_bytes = size_t{subresource->row_bytes} * subresource->depth;
  // A block compressed texture's sides are whole blocks, its last mips' (2 x 2, 1 x 1) staging too.
  const UINT block = reshade::api::format_is_block_compressed(static_cast<reshade::api::format>(staging_format)) ? 4 : 1;
  const auto whole_blocks = [block](UINT texels) { return (texels + block - 1) / block * block; };
  const UINT strip_rows = (depth || dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
                              ? whole_rows
                              : std::clamp(static_cast<UINT>(STRIP_BYTES / std::max<size_t>(row_bytes, 1)), 1u, whole_rows);
  subresource->data.resize(row_bytes * whole_rows);
  for (UINT first_row = 0; first_row < whole_rows; first_row += strip_rows) {
    const UINT rows = std::min(strip_rows, whole_rows - first_row);
    ComPtr<ID3D11Resource> staging;
    HRESULT made = E_FAIL;
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = subresource->row_bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Buffer> buffer;
      made = device->CreateBuffer(&staging_desc, nullptr, buffer.GetAddressOf());
      staging = buffer;
    } else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
      const D3D11_TEXTURE3D_DESC staging_desc = {.Width = whole_blocks(subresource->width), .Height = whole_blocks(subresource->height), .Depth = subresource->depth, .MipLevels = 1,
                                                 .Format = staging_format, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Texture3D> texture;
      made = device->CreateTexture3D(&staging_desc, nullptr, texture.GetAddressOf());
      staging = texture;
    } else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE1D) {
      const D3D11_TEXTURE1D_DESC staging_desc = {.Width = subresource->width, .MipLevels = 1, .ArraySize = 1, .Format = staging_format,
                                                 .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Texture1D> texture;
      made = device->CreateTexture1D(&staging_desc, nullptr, texture.GetAddressOf());
      staging = texture;
    } else {
      const D3D11_TEXTURE2D_DESC staging_desc = {.Width = whole_blocks(subresource->width),
                                                 .Height = std::min(whole_blocks(subresource->height), rows * block), .MipLevels = 1,
                                                 .ArraySize = 1, .Format = staging_format, .SampleDesc = {.Count = 1},
                                                 .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Texture2D> texture;
      made = device->CreateTexture2D(&staging_desc, nullptr, texture.GetAddressOf());
      staging = texture;
    }
    if (FAILED(made)) return false;
    if (strip_rows == whole_rows) {
      native->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, resource, subresource->index, nullptr);
    } else {
      const D3D11_BOX box = {.left = 0, .top = first_row * block, .front = 0, .right = subresource->width,
                             .bottom = std::min(subresource->height, (first_row + rows) * block), .back = 1};
      native->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, resource, subresource->index, &box);
    }
    // x86's Map guard: the address space's largest free block must hold twice the strip.
    size_t largest_free = 0;
    MEMORY_BASIC_INFORMATION info = {};
    for (auto* address = static_cast<uint8_t*>(nullptr); VirtualQuery(address, &info, sizeof(info)) == sizeof(info);
         address = static_cast<uint8_t*>(info.BaseAddress) + info.RegionSize) {
      if (info.State == MEM_FREE) {
        largest_free = std::max(largest_free, static_cast<size_t>(info.RegionSize));
      }
      if (static_cast<uint8_t*>(info.BaseAddress) + info.RegionSize < address) break;
    }
    if (largest_free < 2 * row_bytes * rows) return false;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    for (UINT slice = 0; slice < subresource->depth; ++slice) {
      for (UINT row = 0; row < rows; ++row) {
        std::memcpy(subresource->data.data() + ((size_t{slice} * whole_rows) + first_row + row) * subresource->row_bytes,
                    static_cast<const uint8_t*>(mapped.pData) + (size_t{slice} * mapped.DepthPitch) + (size_t{row} * mapped.RowPitch),
                    subresource->row_bytes);
      }
    }
    native->Unmap(staging.Get(), 0);
  }
  return true;
}

// `resource` copied now (once per capture): its index in the frame's copies, SIZE_MAX: none. A game draw's (a "draws"
// frame) takes the newest copy while nothing but draws wrote the resource since, except its `constants`.
inline size_t Snapshot(ID3D11DeviceContext* native, ID3D11Resource* resource, bool constants = false) {
  if (resource == nullptr) return SIZE_MAX;
  if (const auto found = state.captured.find(resource); found != state.captured.end()) return found->second;
  auto& frame = *state.frame;
  auto copy = std::make_unique<Copy>();
  Tracked* tracked = nullptr;
  if (frame.draws) {
    tracked = &state.tracked[resource];
    if (tracked->copy == SIZE_MAX) {
      tracked->resource = resource;
      copy->reason = "first";
    } else if (tracked->changed) {
      copy->reason = "changed";
    } else if (state.game_draw && !constants) {
      return tracked->copy;
    } else if (constants) {
      copy->reason = "constants";
    } else {
      copy->reason = (tracked->drawn ? "drawn" : "again");
    }
  }
  copy->id = reinterpret_cast<uintptr_t>(resource);
  D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
  resource->GetType(&dimension);
  // Depth formats read through their typeless group (staging can't be a depth format; the bits are the same).
  const auto staging_format = [](DXGI_FORMAT format) {
    const auto typeless = static_cast<DXGI_FORMAT>(reshade::api::format_to_typeless(static_cast<reshade::api::format>(format)));
    switch (format) {
      case DXGI_FORMAT_D24_UNORM_S8_UINT:
      case DXGI_FORMAT_D32_FLOAT:
      case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
      case DXGI_FORMAT_D16_UNORM:
        return typeless;
      default:
        return format;
    }
  };
  // A texture's subresources (mip-major within each array slice, D3D11's order) with their packed row sizes.
  const auto add_subresources = [&](DXGI_FORMAT format, UINT width, UINT height, UINT depth, UINT mips, UINT slices) {
    for (UINT slice = 0; slice < slices; ++slice) {
      for (UINT mip = 0; mip < mips; ++mip) {
        Subresource subresource = {.index = mip + (slice * mips), .width = std::max(1u, width >> mip), .height = std::max(1u, height >> mip),
                                   .depth = std::max(1u, depth >> mip)};
        subresource.row_bytes = reshade::api::format_row_pitch(static_cast<reshade::api::format>(format), subresource.width);
        if (subresource.row_bytes == 0) return false;
        subresource.rows = reshade::api::format_slice_pitch(static_cast<reshade::api::format>(format), subresource.row_bytes, subresource.height)
                           / subresource.row_bytes;
        copy->subresources.push_back(std::move(subresource));
      }
    }
    return true;
  };
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  bool copyable = true;
  // D3D11 copies a depth-stencil resource's subresource only whole (x86 reads it without strips).
  bool depth_stencil = false;
  switch (dimension) {
    case D3D11_RESOURCE_DIMENSION_BUFFER: {
      D3D11_BUFFER_DESC desc = {};
      static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
      copy->kind = "buffer";
      copy->desc = std::format(R"({{"ByteWidth":{},"Usage":{},"BindFlags":{},"CPUAccessFlags":{},"MiscFlags":{},"StructureByteStride":{}}})",
                               desc.ByteWidth, static_cast<int>(desc.Usage), desc.BindFlags, desc.CPUAccessFlags, desc.MiscFlags, desc.StructureByteStride);
      copy->subresources.push_back({.width = desc.ByteWidth, .row_bytes = desc.ByteWidth});
      copy->staging_key = std::format("b{}", desc.ByteWidth);
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
      D3D11_TEXTURE1D_DESC desc = {};
      static_cast<ID3D11Texture1D*>(resource)->GetDesc(&desc);
      copy->kind = "texture1d";
      copy->desc = std::format(R"({{"Width":{},"MipLevels":{},"ArraySize":{},"Format":{},"Usage":{},"BindFlags":{},"CPUAccessFlags":{},"MiscFlags":{}}})",
                               desc.Width, desc.MipLevels, desc.ArraySize, static_cast<int>(desc.Format), static_cast<int>(desc.Usage), desc.BindFlags,
                               desc.CPUAccessFlags, desc.MiscFlags);
      format = staging_format(desc.Format);
      depth_stencil = (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
      copyable = add_subresources(format, desc.Width, 1, 1, desc.MipLevels, desc.ArraySize);
      copy->staging_key = std::format("1:{}:{}:{}:{}", desc.Width, desc.MipLevels, desc.ArraySize, static_cast<int>(format));
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
      D3D11_TEXTURE2D_DESC desc = {};
      static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
      copy->kind = "texture2d";
      copy->desc = std::format(
          R"({{"Width":{},"Height":{},"MipLevels":{},"ArraySize":{},"Format":{},"SampleCount":{},"SampleQuality":{},"Usage":{},"BindFlags":{},"CPUAccessFlags":{},"MiscFlags":{}}})",
          desc.Width, desc.Height, desc.MipLevels, desc.ArraySize, static_cast<int>(desc.Format), desc.SampleDesc.Count, desc.SampleDesc.Quality,
          static_cast<int>(desc.Usage), desc.BindFlags, desc.CPUAccessFlags, desc.MiscFlags);
      format = staging_format(desc.Format);
      depth_stencil = (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
      copy->multisampled = desc.SampleDesc.Count > 1;
      copyable = !copy->multisampled && add_subresources(format, desc.Width, desc.Height, 1, desc.MipLevels, desc.ArraySize);
      copy->staging_key = std::format("2:{}:{}:{}:{}:{}", desc.Width, desc.Height, desc.MipLevels, desc.ArraySize, static_cast<int>(format));
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
      D3D11_TEXTURE3D_DESC desc = {};
      static_cast<ID3D11Texture3D*>(resource)->GetDesc(&desc);
      copy->kind = "texture3d";
      copy->desc = std::format(R"({{"Width":{},"Height":{},"Depth":{},"MipLevels":{},"Format":{},"Usage":{},"BindFlags":{},"CPUAccessFlags":{},"MiscFlags":{}}})",
                               desc.Width, desc.Height, desc.Depth, desc.MipLevels, static_cast<int>(desc.Format), static_cast<int>(desc.Usage),
                               desc.BindFlags, desc.CPUAccessFlags, desc.MiscFlags);
      format = staging_format(desc.Format);
      copyable = add_subresources(format, desc.Width, desc.Height, desc.Depth, desc.MipLevels, 1);
      copy->staging_key = std::format("3:{}:{}:{}:{}:{}", desc.Width, desc.Height, desc.Depth, desc.MipLevels, static_cast<int>(format));
      break;
    }
    default:
      copyable = false;
      break;
  }
  if (!copyable) {
    copy->subresources.clear();
  }
  for (const auto& subresource : copy->subresources) {
    copy->staging_bytes += size_t{subresource.row_bytes} * subresource.rows * subresource.depth;
  }
  frame.bytes += copy->staging_bytes;
  // The game's predicate skips copies as it skips draws: the staging would keep older bytes.
  const PredicateOff predicate_off(native);
  bool copied = copy->subresources.empty();
  if constexpr (sizeof(void*) == 4) {
    // x86: read at once (the address space has no room for a whole frame's staging).
    copied = true;
    for (auto& subresource : copy->subresources) {
      copied = copied && ReadNow(native, resource, dimension, &subresource, format, depth_stencil);
    }
  } else if (!copied) {
    // The oldest copies read first while the in-flight pool is full.
    while (!state.in_flight.empty()
           && (state.in_flight_bytes + copy->staging_bytes > POOL_BYTES || (frame.draws && state.in_flight.size() >= MAX_IN_FLIGHT))) {
      const Job oldest = state.in_flight.front();
      state.in_flight.pop_front();
      if (!Read(native, oldest)) {
        Log(std::format("a copy of {:#x} could not be read", oldest.copy->id));
      }
    }
    auto& pool = state.free_staging[copy->staging_key];
    if (!pool.empty()) {
      copy->staging = pool.back();
      pool.pop_back();
      state.free_staging_bytes -= copy->staging_bytes;
    } else {
      HRESULT made = E_FAIL;
      switch (dimension) {
        case D3D11_RESOURCE_DIMENSION_BUFFER: {
          const D3D11_BUFFER_DESC desc = {.ByteWidth = copy->subresources[0].row_bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
          ComPtr<ID3D11Buffer> buffer;
          made = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf());
          copy->staging = buffer;
          break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
          D3D11_TEXTURE1D_DESC desc = {};
          static_cast<ID3D11Texture1D*>(resource)->GetDesc(&desc);
          desc = {.Width = desc.Width, .MipLevels = desc.MipLevels, .ArraySize = desc.ArraySize, .Format = format, .Usage = D3D11_USAGE_STAGING,
                  .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
          ComPtr<ID3D11Texture1D> texture;
          made = device->CreateTexture1D(&desc, nullptr, texture.GetAddressOf());
          copy->staging = texture;
          break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
          D3D11_TEXTURE2D_DESC desc = {};
          static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
          desc = {.Width = desc.Width, .Height = desc.Height, .MipLevels = desc.MipLevels, .ArraySize = desc.ArraySize, .Format = format,
                  .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
          ComPtr<ID3D11Texture2D> texture;
          made = device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
          copy->staging = texture;
          break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
          D3D11_TEXTURE3D_DESC desc = {};
          static_cast<ID3D11Texture3D*>(resource)->GetDesc(&desc);
          desc = {.Width = desc.Width, .Height = desc.Height, .Depth = desc.Depth, .MipLevels = desc.MipLevels, .Format = format,
                  .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
          ComPtr<ID3D11Texture3D> texture;
          made = device->CreateTexture3D(&desc, nullptr, texture.GetAddressOf());
          copy->staging = texture;
          break;
        }
        default:
          break;
      }
      if (FAILED(made)) {
        copy->staging.Reset();
      }
    }
    if (copy->staging) {
      native->CopyResource(copy->staging.Get(), resource);
      state.in_flight.push_back({.frame = state.frame, .copy = copy.get()});
      state.in_flight_bytes += copy->staging_bytes;
      copied = true;
    }
  }
  if (!copied) {
    Log(std::format("{:#x} could not be copied: frame {} void", copy->id, frame.present));
    recording.store(false);
  }
  frame.copies.push_back(std::move(copy));
  state.captured[resource] = frame.copies.size() - 1;
  if (tracked != nullptr) {
    tracked->copy = frame.copies.size() - 1;
    tracked->changed = false;
    tracked->drawn = false;
  }
  return frame.copies.size() - 1;
}

// CPU bytes kept as a copy (a site's constants, a shader's code).
inline size_t KeepBytes(std::string_view kind, const void* data, size_t size) {
  auto copy = std::make_unique<Copy>();
  copy->kind = kind;
  copy->desc = std::format(R"({{"bytes":{}}})", size);
  copy->subresources.push_back({.width = static_cast<UINT>(size), .row_bytes = static_cast<UINT>(size)});
  copy->subresources[0].data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
  state.frame->bytes += size;
  state.frame->copies.push_back(std::move(copy));
  return state.frame->copies.size() - 1;
}

inline std::string Index(size_t copy) { return (copy == SIZE_MAX) ? std::string("-1") : std::format("{}", copy); }

inline std::string ShaderCopy(ID3D11DeviceChild* shader) {
  if (shader == nullptr) return "-1";
  const auto id = reinterpret_cast<uintptr_t>(shader);
  auto& frame = *state.frame;
  if (const auto found = frame.shaders.find(id); found != frame.shaders.end()) return Index(found->second);
  const auto code = state.shaders.find(id);
  if (code == state.shaders.end()) return "-2";  // made before the dump was enabled, or the add-on's own (native)
  frame.shaders[id] = KeepBytes("shader", code->second.data(), code->second.size());
  return Index(frame.shaders[id]);
}

// The game state bound on `native` now (JSON), every resource it names copied.
inline std::string HostState(ID3D11DeviceContext* native) {
  ComPtr<ID3D11DeviceContext1> native1;
  native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf()));
  const auto view_resource = [&](ID3D11View* view) {
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    return Snapshot(native, resource.Get());
  };
  std::string text = "{";
  const auto stage = [&](std::string_view key, ID3D11DeviceChild* shader, auto get_views, auto get_buffers, auto get_buffers1, auto get_samplers) {
    text += std::format(R"({}"{}":{{"shader":{},"srv":[)", (text.size() > 1 ? "," : ""), key, ShaderCopy(shader));
    std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
    (native->*get_views)(0, static_cast<UINT>(views.size()), views.data());
    bool first = true;
    for (UINT slot = 0; slot < views.size(); ++slot) {
      if (views[slot] == nullptr) continue;
      D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
      views[slot]->GetDesc(&desc);
      text += std::format("{}[{},{},{}]", (first ? "" : ","), slot, Index(view_resource(views[slot])), Words(desc));
      views[slot]->Release();
      first = false;
    }
    text += R"(],"cb":[)";
    std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
    std::array<UINT, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> first_constants = {};
    std::array<UINT, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constant_counts = {};
    if (native1) {
      (native1.Get()->*get_buffers1)(0, static_cast<UINT>(buffers.size()), buffers.data(), first_constants.data(), constant_counts.data());
    } else {
      (native->*get_buffers)(0, static_cast<UINT>(buffers.size()), buffers.data());
    }
    first = true;
    for (UINT slot = 0; slot < buffers.size(); ++slot) {
      if (buffers[slot] == nullptr) continue;
      D3D11_BUFFER_DESC desc = {};
      buffers[slot]->GetDesc(&desc);
      text += std::format("{}[{},{},{},{}]", (first ? "" : ","), slot, Index(Snapshot(native, buffers[slot], desc.ByteWidth <= CONSTANTS_BYTES)),
                          first_constants[slot], constant_counts[slot]);
      buffers[slot]->Release();
      first = false;
    }
    text += R"(],"sampler":[)";
    std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
    (native->*get_samplers)(0, static_cast<UINT>(samplers.size()), samplers.data());
    first = true;
    for (UINT slot = 0; slot < samplers.size(); ++slot) {
      if (samplers[slot] == nullptr) continue;
      D3D11_SAMPLER_DESC desc = {};
      samplers[slot]->GetDesc(&desc);
      text += std::format("{}[{},{}]", (first ? "" : ","), slot, Words(desc));
      samplers[slot]->Release();
      first = false;
    }
    text += "]";
  };
  const auto uavs = [&](std::span<ID3D11UnorderedAccessView*> list, UINT first_slot) {
    std::string items;
    for (UINT index = 0; index < list.size(); ++index) {
      if (list[index] == nullptr) continue;
      D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
      list[index]->GetDesc(&desc);
      items += std::format("{}[{},{},{}]", (items.empty() ? "" : ","), first_slot + index, Index(view_resource(list[index])), Words(desc));
      list[index]->Release();
    }
    return "[" + items + "]";
  };
  {
    ComPtr<ID3D11VertexShader> shader;
    native->VSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("vs", shader.Get(), &ID3D11DeviceContext::VSGetShaderResources, &ID3D11DeviceContext::VSGetConstantBuffers,
          &ID3D11DeviceContext1::VSGetConstantBuffers1, &ID3D11DeviceContext::VSGetSamplers);
    text += "}";
  }
  {
    ComPtr<ID3D11HullShader> shader;
    native->HSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("hs", shader.Get(), &ID3D11DeviceContext::HSGetShaderResources, &ID3D11DeviceContext::HSGetConstantBuffers,
          &ID3D11DeviceContext1::HSGetConstantBuffers1, &ID3D11DeviceContext::HSGetSamplers);
    text += "}";
  }
  {
    ComPtr<ID3D11DomainShader> shader;
    native->DSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("ds", shader.Get(), &ID3D11DeviceContext::DSGetShaderResources, &ID3D11DeviceContext::DSGetConstantBuffers,
          &ID3D11DeviceContext1::DSGetConstantBuffers1, &ID3D11DeviceContext::DSGetSamplers);
    text += "}";
  }
  {
    ComPtr<ID3D11GeometryShader> shader;
    native->GSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("gs", shader.Get(), &ID3D11DeviceContext::GSGetShaderResources, &ID3D11DeviceContext::GSGetConstantBuffers,
          &ID3D11DeviceContext1::GSGetConstantBuffers1, &ID3D11DeviceContext::GSGetSamplers);
    text += "}";
  }
  {
    ComPtr<ID3D11PixelShader> shader;
    native->PSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("ps", shader.Get(), &ID3D11DeviceContext::PSGetShaderResources, &ID3D11DeviceContext::PSGetConstantBuffers,
          &ID3D11DeviceContext1::PSGetConstantBuffers1, &ID3D11DeviceContext::PSGetSamplers);
    text += "}";
  }
  {
    ComPtr<ID3D11ComputeShader> shader;
    native->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    stage("cs", shader.Get(), &ID3D11DeviceContext::CSGetShaderResources, &ID3D11DeviceContext::CSGetConstantBuffers,
          &ID3D11DeviceContext1::CSGetConstantBuffers1, &ID3D11DeviceContext::CSGetSamplers);
    std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> list = {};
    native->CSGetUnorderedAccessViews(0, static_cast<UINT>(list.size()), list.data());
    text += R"(,"uav":)" + uavs(list, 0) + "}";
  }
  // OM.
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
  text += R"(,"om":{"rtv":[)";
  bool first = true;
  for (UINT slot = 0; slot < targets.size(); ++slot) {
    if (targets[slot] == nullptr) continue;
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    targets[slot]->GetDesc(&desc);
    text += std::format("{}[{},{},{}]", (first ? "" : ","), slot, Index(view_resource(targets[slot])), Words(desc));
    targets[slot]->Release();
    first = false;
  }
  text += R"(],"dsv":)";
  if (depth != nullptr) {
    D3D11_DEPTH_STENCIL_VIEW_DESC desc = {};
    depth->GetDesc(&desc);
    text += std::format("[{},{}]", Index(view_resource(depth)), Words(desc));
    depth->Release();
  } else {
    text += "null";
  }
  {
    std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> list = {};
    native->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(list.size()), list.data());
    text += R"(,"uav":)" + uavs(list, 0);
  }
  ComPtr<ID3D11BlendState> blend;
  std::array<FLOAT, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {};
  if (blend) {
    blend->GetDesc(&blend_desc);
  }
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_ref = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_ref);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {};
  if (depth_state) {
    depth_state->GetDesc(&depth_desc);
  }
  text += std::format(R"(,"blend":{},"blend_factor":[{},{},{},{}],"sample_mask":{},"depth_stencil":{},"stencil_ref":{}}})",
                      (blend ? Words(blend_desc) : "null"), blend_factor[0], blend_factor[1], blend_factor[2], blend_factor[3], sample_mask,
                      (depth_state ? Words(depth_desc) : "null"), stencil_ref);
  // RS.
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};
  UINT viewport_count = static_cast<UINT>(viewports.size());
  native->RSGetViewports(&viewport_count, viewports.data());
  std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> scissors = {};
  UINT scissor_count = static_cast<UINT>(scissors.size());
  native->RSGetScissorRects(&scissor_count, scissors.data());
  ComPtr<ID3D11RasterizerState> rasterizer;
  native->RSGetState(rasterizer.GetAddressOf());
  D3D11_RASTERIZER_DESC rasterizer_desc = {};
  if (rasterizer) {
    rasterizer->GetDesc(&rasterizer_desc);
  }
  text += R"(,"rs":{"viewports":[)";
  for (UINT index = 0; index < viewport_count; ++index) {
    const auto& viewport = viewports[index];
    text += std::format("{}[{},{},{},{},{},{}]", (index == 0 ? "" : ","), viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height,
                        viewport.MinDepth, viewport.MaxDepth);
  }
  text += R"(],"scissors":[)";
  for (UINT index = 0; index < scissor_count; ++index) {
    const auto& scissor = scissors[index];
    text += std::format("{}[{},{},{},{}]", (index == 0 ? "" : ","), scissor.left, scissor.top, scissor.right, scissor.bottom);
  }
  text += std::format(R"(],"state":{}}})", (rasterizer ? Words(rasterizer_desc) : "null"));
  // IA.
  ComPtr<ID3D11InputLayout> layout;
  native->IAGetInputLayout(layout.GetAddressOf());
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  std::string layout_text = "null";
  if (layout) {
    const auto found = state.layouts.find(reinterpret_cast<uintptr_t>(vertex_fetch::GameLayout(layout.Get())));
    layout_text = (found == state.layouts.end() ? std::string(R"("unknown")") : found->second);
  }
  text += std::format(R"(,"ia":{{"layout":{},"topology":{},"vb":[)", layout_text, static_cast<int>(topology));
  std::array<ID3D11Buffer*, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> vertex_buffers = {};
  std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> strides = {};
  std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> offsets = {};
  native->IAGetVertexBuffers(0, static_cast<UINT>(vertex_buffers.size()), vertex_buffers.data(), strides.data(), offsets.data());
  first = true;
  for (UINT slot = 0; slot < vertex_buffers.size(); ++slot) {
    if (vertex_buffers[slot] == nullptr) continue;
    text += std::format("{}[{},{},{},{}]", (first ? "" : ","), slot, Index(Snapshot(native, vertex_buffers[slot])), strides[slot], offsets[slot]);
    vertex_buffers[slot]->Release();
    first = false;
  }
  ComPtr<ID3D11Buffer> index_buffer;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  native->IAGetIndexBuffer(index_buffer.GetAddressOf(), &index_format, &index_offset);
  if (const auto game = vertex_fetch::GameIndexBuffer({.buffer = index_buffer.Get(), .format = index_format, .offset = index_offset}); game.buffer != nullptr) {
    text += std::format(R"(],"ib":[{},{},{}]}})", Index(Snapshot(native, game.buffer)), static_cast<int>(game.format), game.offset);
  } else {
    text += R"(],"ib":null})";
  }
  return text + R"(,"draw":)" + state.draw + "}";
}

// The resources bound on `native` to be written now: the OM stage's targets, depth and UAVs, the compute stage's UAVs.
inline std::vector<ComPtr<ID3D11Resource>> Outputs(ID3D11DeviceContext* native) {
  std::vector<ComPtr<ID3D11Resource>> outputs;
  const auto add = [&](ID3D11View* view) {
    if (view == nullptr) return;
    view->GetResource(outputs.emplace_back().GetAddressOf());
    view->Release();
  };
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> uavs = {};
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), &depth, 0, static_cast<UINT>(uavs.size()),
                                                    uavs.data());
  std::ranges::for_each(targets, add);
  add(depth);
  std::ranges::for_each(uavs, add);
  uavs = {};
  native->CSGetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data());
  std::ranges::for_each(uavs, add);
  return outputs;
}

// A "draws" frame's resource written by something a replay does not run (state.mutex held).
inline void MarkChanged(ID3D11Resource* resource) {
  if (const auto found = state.tracked.find(resource); found != state.tracked.end()) {
    found->second.changed = true;
  }
}

// The last draw event's statistics end: at the next event's start, at the frame's end.
inline void EndStatistics(ID3D11DeviceContext* native) {
  if (state.open_query == nullptr) return;
  native->End(state.open_query.Get());
  state.open_query.Reset();
}

inline void AddEvent(const OpenEvent& event, std::string_view after) {
  auto& frame = *state.frame;
  // "copies" ("draws"): how many copies there were at its end, so a replay takes each one where it was made.
  frame.events += std::format(R"({}{{"index":{},{}"name":{},"host":{},"before":{{{}}},"after":{{{}}},"values":{{{}}},"bytes":{{{}}}}})",
                              (frame.event_count == 0 ? "" : ",\n"), frame.event_count,
                              (frame.draws ? std::format(R"("copies":{},)", frame.copies.size()) : ""), Quoted(event.name), event.host, event.before, after,
                              event.values, event.bytes);
  ++frame.event_count;
}

// The open event's end: its resources copied again, its JSON added to the frame.
inline void CloseEvent(ID3D11DeviceContext* native) {
  if (!state.open) return;
  state.open = false;
  state.captured.clear();
  if (state.frame->draws) {
    for (const auto& output : state.event.outputs) MarkChanged(output.Get());
    for (const auto& output : Outputs(native)) MarkChanged(output.Get());
  }
  std::string after;
  for (const auto& [name, resource] : state.event.resources) {
    after += std::format("{}{}:{}", (after.empty() ? "" : ","), Quoted(name), Index(Snapshot(native, resource.Get())));
  }
  state.captured.clear();
  AddEvent(state.event, after);
  state.event = {};
}

// A game draw's or dispatch's own event in a "draws" frame, before the call: the state bound now and its arguments
// (state.draw; `arguments`: an indirect call's buffer; `values`: the event's values).
inline void DrawEvent(ID3D11DeviceContext* native, const char* name, ID3D11Resource* arguments = nullptr, const std::string& values = "") {
  if (restore_game_state != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    restore_game_state(native);
  }
  const std::unique_lock lock(state.mutex);
  if (state.frame == nullptr || !state.frame->draws || !recording.load()) return;
  if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    if (!state.logged_deferred) {
      Log("a deferred context's draw skipped");
    }
    state.logged_deferred = true;
    return;
  }
  CloseEvent(native);
  EndStatistics(native);
  state.captured.clear();
  state.game_draw = true;
  OpenEvent event = {.name = name, .host = HostState(native), .values = values};
  if (arguments != nullptr) {
    event.before = std::format(R"("arguments":{})", Index(Snapshot(native, arguments)));
  }
  state.game_draw = false;
  state.captured.clear();
  for (const auto& output : Outputs(native)) {
    if (const auto found = state.tracked.find(output.Get()); found != state.tracked.end()) {
      found->second.drawn = true;
    }
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  if (SUCCEEDED(device->CreateQuery(&STATISTICS, state.open_query.GetAddressOf()))) {
    native->Begin(state.open_query.Get());
    state.frame->queries.emplace_back(state.frame->event_count, state.open_query);
  }
  AddEvent(event, "");
}

// The worker: each frame's blobs (once per hash), manifest.json, uses.tsv, then done.txt and the log line only when
// every copy was read and every file written (else "frame N FAILED": the folder stays without done.txt). A "draws"
// frame's copies come one by one before it.
inline void Work() {
  std::shared_ptr<Frame> draws_frame;       // the "draws" frame whose copies come now
  std::shared_ptr<Frame> last_draws_frame;  // the one before it
  uint64_t unchecked_bytes = DISK_CHECK_BYTES;  // written since the last look at the free space
  while (true) {
    Job job;
    {
      std::unique_lock lock(state.queue_mutex);
      state.queue_wake.wait(lock, [] { return state.stopping || !state.queue.empty(); });
      if (state.queue.empty()) break;
      job = state.queue.front();
      state.queue.pop_front();
    }
    const auto& frame = job.frame;
    if (frame->draws && job.copy != nullptr && frame != draws_frame) {
      last_draws_frame = draws_frame;
      draws_frame = frame;
    }
    std::error_code error;
    std::filesystem::create_directories(frame->folder / "blobs", error);
    std::string& failed = frame->failed;
    if (error && failed.empty()) {
      failed = std::format("blobs folder: {}", error.message());
    }
    // False: not there, or cut.
    const auto write_file = [&](const std::filesystem::path& path, std::string_view bytes) {
      if (frame->disk_floor) return false;
      unchecked_bytes += bytes.size();
      if (unchecked_bytes >= DISK_CHECK_BYTES) {
        // Room for this file and all until the next look.
        if (free_disk_bytes(state.root) < FREE_DISK_BYTES + DISK_CHECK_BYTES + bytes.size()) {
          frame->disk_floor = true;
          failed = std::format("the disk would go under {} GB free", FREE_DISK_BYTES >> 30);
          return false;
        }
        unchecked_bytes = 0;
      }
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      file.close();
      if (!file && failed.empty()) {
        failed = std::format("{} not written", path.filename().string());
      }
      return static_cast<bool>(file);
    };
    const auto write_blobs = [&](Copy* copy) {
      if (copy->read_failed && failed.empty()) {
        failed = std::format("a copy of {:#x} not read", copy->id);
      }
      for (auto& subresource : copy->subresources) {
        if (subresource.data.empty() && subresource.row_bytes != 0) continue;
        subresource.blob = std::format("{:016x}_{}.bin", Hash(subresource.data), subresource.data.size());
        if (frame->written.insert(subresource.blob).second) {
          const auto path = frame->folder / "blobs" / subresource.blob;
          std::error_code not_linked = std::make_error_code(std::errc::no_such_file_or_directory);
          // Not from a failed frame: the file may be cut.
          if (frame->draws && last_draws_frame != nullptr && last_draws_frame->failed.empty() && last_draws_frame->written.contains(subresource.blob)) {
            std::filesystem::create_hard_link(last_draws_frame->folder / "blobs" / subresource.blob, path, not_linked);
          }
          if (not_linked) {
            write_file(path, {reinterpret_cast<const char*>(subresource.data.data()), subresource.data.size()});
          }
        }
        std::vector<uint8_t>().swap(subresource.data);
      }
    };
    if (job.copy != nullptr) {
      write_blobs(job.copy);
      {
        const std::unique_lock lock(state.queue_mutex);
        state.queued_bytes -= job.copy->staging_bytes;
      }
      state.queue_room.notify_one();
      continue;
    }
    if (job.is_void) {
      failed = "void";
      std::filesystem::remove_all(frame->folder, error);
      continue;
    }
    for (const auto& copy : frame->copies) write_blobs(copy.get());
    std::string copies;
    for (size_t index = 0; index < frame->copies.size(); ++index) {
      const auto& copy = *frame->copies[index];
      std::string subresources;
      for (const auto& subresource : copy.subresources) {
        subresources += std::format(R"({}{{"index":{},"width":{},"height":{},"depth":{},"row_bytes":{},"rows":{},"blob":{}}})",
                                    (subresources.empty() ? "" : ","), subresource.index, subresource.width, subresource.height, subresource.depth,
                                    subresource.row_bytes, subresource.rows, Quoted(subresource.blob));
      }
      copies += std::format(R"({}{{"id":"{:#x}","kind":"{}","desc":{},"multisampled":{},{}"subresources":[{}]}})", (index == 0 ? "" : ",\n"), copy.id, copy.kind,
                            copy.desc, (copy.multisampled ? "true" : "false"), (copy.reason.empty() ? "" : std::format(R"("reason":"{}",)", copy.reason)),
                            subresources);
    }
    // "version": raise it whenever a member goes or changes its meaning (its readers refuse another number).
    const std::string manifest = std::format(
        "{{\"version\":1,\"present\":{},\"label\":{},\"pointer_bits\":{},\"settings\":{{{}}},\"values\":{{{}}},\n{}\"copies\":[\n{}\n],\n\"events\":[\n{}\n]}}\n",
        frame->present, Quoted(frame->label), sizeof(void*) * 8, frame->settings, frame->values,
        (frame->draws ? std::format("\"draws\":true,\n\"trace_frame\":{},\n\"finals\":{{{}}},\n\"stats\":[{}],\n", frame->trace_frame, frame->finals,
                                    frame->stats)
                      : ""),
        copies, frame->events);
    if (write_file(frame->folder / "manifest.json.tmp", manifest)) {
      std::filesystem::rename(frame->folder / "manifest.json.tmp", frame->folder / "manifest.json", error);
    }
    if (error && failed.empty()) {
      failed = std::format("manifest rename: {}", error.message());
    }
    write_file(frame->folder / "uses.tsv", "# frame\tspan\tstem\tkind\tslot\tresource\n" + frame->uses);
    if (const auto done = frame->folder / "done.txt";
        failed.empty() && !write_file(done, std::format("{} events, {} copies\n", frame->event_count, frame->copies.size()))) {
      std::filesystem::remove(done, error);  // a cut one
    }
    if (!failed.empty()) {
      Log(std::format("frame {} FAILED ({}): no done.txt, {}", frame->present, failed, renodx::utils::path::ToUtf8(frame->folder)));
      if (frame->disk_floor) {
        std::filesystem::remove_all(frame->folder, error);
        unchecked_bytes = DISK_CHECK_BYTES;
      }
    } else {
      Log(std::format("frame {} done ({} events, {} copies, {})", frame->present, frame->event_count, frame->copies.size(), renodx::utils::path::ToUtf8(frame->folder)));
    }
    if (!frame->draws) {
      {
        const std::unique_lock lock(state.queue_mutex);
        state.queued_bytes -= frame->bytes;
      }
      state.queue_room.notify_one();
    }
  }
  state.worker_idle_exit.store(true);
}

// The video memory budget's room for the copies (a GPU reset ends the port's session): `why` when not.
inline bool VideoMemoryRoom(ID3D11DeviceContext* native, std::string* why) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIAdapter3> adapter3;
  if (FAILED(device.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf())) || FAILED(adapter.As(&adapter3))) {
    *why = "no IDXGIAdapter3";
    return false;
  }
  DXGI_QUERY_VIDEO_MEMORY_INFO local = {};
  DXGI_QUERY_VIDEO_MEMORY_INFO non_local = {};
  adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local);
  adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &non_local);
  // A UMA adapter (WARP, integrated GPUs) has no non-local segment: its staging copies are in the local one.
  if (local.CurrentUsage + VIDEO_MEMORY_MARGIN > local.Budget
      || (non_local.Budget != 0 && non_local.CurrentUsage + (2 * POOL_BYTES) > non_local.Budget)) {
    *why = std::format("video memory: local {} of {} MB, non-local {} of {} MB", local.CurrentUsage >> 20, local.Budget >> 20,
                       non_local.CurrentUsage >> 20, non_local.Budget >> 20);
    return false;
  }
  return true;
}

// Arming: `text` "<n>[ <label>][ draws]".
inline void Arm(std::string_view text) {
  uint32_t frames = 0;
  size_t at = 0;
  while (at < text.size() && text[at] >= '0' && text[at] <= '9') frames = (frames * 10) + static_cast<uint32_t>(text[at++] - '0');
  std::string label(text.substr(std::min(at, text.size())));
  while (!label.empty() && (label.back() == '\r' || label.back() == '\n' || label.back() == ' ')) label.pop_back();
  uint64_t from = 0;
  if (const size_t mark = label.rfind(" @"); mark != std::string::npos) {
    from = std::strtoull(label.c_str() + mark + 2, nullptr, 10);
    label.resize(mark);
  }
  const bool clock_alone = label == " clock";
  const bool draws = label.ends_with(DRAWS_WORD);
  if (draws) {
    if constexpr (sizeof(void*) == 4) {
      Log("\"draws\" needs a 64-bit game: not armed");
      return;
    }
    label.resize(label.size() - DRAWS_WORD.size());
  }
  label.erase(0, label.find_first_not_of(" \t"));
  const bool plain = std::ranges::all_of(label, [](char character) {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9')
           || character == '_' || character == '-';
  });
  if (!label.empty() && plain) {
    state.label = label;
  }
  state.armed += frames;
  state.armed_draws = draws;
  state.armed_clock = clock_alone;
  state.armed_from = from;
  Log(std::format("armed {} frames (label {}){}{}{}", frames, state.label, (draws ? " with every draw" : (clock_alone ? ", the game's clock alone" : "")),
                  (from != 0 ? std::format(" from the ray tracing's frame {} on", from) : ""),
                  (plain ? "" : "; the label is not plain, the last one kept")));
}

// Each present (before the add-on's other present work): the recorded frame closed (read at the next present, then
// written by the worker), the marker polled, the camera line, the next frame started while armed.
inline void Present(ID3D11DeviceContext* native) {
  const std::unique_lock lock(state.mutex);
  ++state.presents;
  // Copies of a frame (read now) leave the in-flight list; a later frame's stay in it.
  const auto drop_in_flight = [](const Frame& frame) {
    std::erase_if(state.in_flight, [&](const Job& job) { return job.frame.get() == &frame; });
  };
  if (state.finishing) {
    for (const auto& copy : state.finishing->copies) {
      if (copy->staging) {
        Read(native, {.frame = state.finishing, .copy = copy.get()});
      }
    }
    drop_in_flight(*state.finishing);
    for (const auto& [event, query] : state.finishing->queries) {
      std::array<UINT64, sizeof(D3D11_QUERY_DATA_PIPELINE_STATISTICS) / sizeof(UINT64)> counts = {};
      HRESULT got = S_FALSE;
      while (got == S_FALSE) got = native->GetData(query.Get(), counts.data(), sizeof(counts), 0);
      std::string row = std::format("{}", event);
      for (const UINT64 count : counts) row += (got == S_OK ? std::format(",{}", count) : std::string(",null"));
      state.finishing->stats += std::format("{}[{}]", (state.finishing->stats.empty() ? "" : ","), row);
    }
    state.finishing->queries.clear();
    Log(std::format("frame {} copied ({} MB)", state.finishing->present, state.finishing->bytes >> 20));
    {
      const std::unique_lock queue_lock(state.queue_mutex);
      if (!state.finishing->draws) {
        state.queued_bytes += state.finishing->bytes;
      }
      state.queue.push_back({.frame = state.finishing});
    }
    state.queue_wake.notify_one();
    state.finishing.reset();
  }
  if (state.frame) {
    CloseEvent(native);
    if (state.frame->draws) {
      tracking.store(false);
      state.frame->trace_frame = trace_frame.load(std::memory_order_relaxed);
      EndStatistics(native);
      std::vector<ID3D11Resource*> drawn;
      for (const auto& [resource, tracked] : state.tracked) {
        if (tracked.drawn && !tracked.changed) {
          drawn.push_back(resource);
        }
      }
      for (ID3D11Resource* resource : drawn) {
        state.frame->finals += std::format(R"({}"{:#x}":{})", (state.frame->finals.empty() ? "" : ","), reinterpret_cast<uintptr_t>(resource),
                                           Index(Snapshot(native, resource)));
      }
      state.captured.clear();
      state.tracked.clear();
    }
    if (recording.load() && state.frame->event_count != 0) {
      if (renodx::utils::settings::settings != nullptr) {
        for (const auto* setting : *renodx::utils::settings::settings) {
          if (setting->key.empty()) continue;
          state.frame->settings += std::format("{}{}:{}", (state.frame->settings.empty() ? "" : ","), Quoted(setting->key), setting->GetValue());
        }
      }
      state.finishing = state.frame;
      --state.armed;
    } else {
      // Nothing of ours ran (not counted), or void: its copies dropped.
      for (const auto& copy : state.frame->copies) {
        if (copy->staging) {
          copy->staging.Reset();
          state.in_flight_bytes -= copy->staging_bytes;
        }
      }
      drop_in_flight(*state.frame);
      if (state.frame->draws && !recording.load()) {
        // The worker has its first copies already, and what stopped it (memory) stops the next one too.
        state.armed = 0;
        Log(std::format("frame {} void: its folder goes, it is not tried again", state.frame->present));
        {
          const std::unique_lock queue_lock(state.queue_mutex);
          state.queue.push_back({.frame = state.frame, .is_void = true});
        }
        state.queue_wake.notify_one();
      }
    }
    state.frame.reset();
    recording.store(false);
  }
  if (state.camera_pending) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (native->Map(state.camera_staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) == S_OK) {
      // The camera constants' line (camera_VS_PS: c0 its position, c13-c16 inv_view; either packing: the one whose
      // translation is c0), yaw and pitch of its forward axis in degrees (y up).
      const auto* constants = static_cast<const float*>(mapped.pData);
      const float* position = constants;
      const float* inv_view = constants + (13 * 4);
      const auto at_position = [&](const std::array<float, 3>& value) {
        return std::abs(value[0] - position[0]) + std::abs(value[1] - position[1]) + std::abs(value[2] - position[2])
               < 0.01f * (1.f + std::abs(position[0]) + std::abs(position[1]) + std::abs(position[2]));
      };
      std::array<float, 3> forward = {inv_view[8], inv_view[9], inv_view[10]};  // rows: c15
      if (!at_position({inv_view[12], inv_view[13], inv_view[14]}) && at_position({inv_view[3], inv_view[7], inv_view[11]})) {
        forward = {inv_view[2], inv_view[6], inv_view[10]};  // columns: the z column
      }
      const float length = std::sqrt((forward[0] * forward[0]) + (forward[1] * forward[1]) + (forward[2] * forward[2]));
      constexpr float DEGREES = 57.29577951f;
      const float yaw = std::atan2(forward[0], forward[2]) * DEGREES;
      const float pitch = (length > 0.f ? std::asin(std::clamp(forward[1] / length, -1.f, 1.f)) * DEGREES : 0.f);
      Log(std::format("camera yaw {:.2f} pitch {:.2f} pos {:.3f} {:.3f} {:.3f}", yaw, pitch, position[0], position[1], position[2]));
      native->Unmap(state.camera_staging.Get(), 0);
      state.camera_pending = false;
    }
  }
  if (state.presents % POLL_PRESENTS == 0) {
    camera_due.store(!state.camera_pending);
    if (std::ifstream marker(state.exe_folder / MARKER, std::ios::binary); marker) {
      std::string text((std::istreambuf_iterator<char>(marker)), std::istreambuf_iterator<char>());
      marker.close();
      // Only once: a marker that can not be removed would ask again at every look.
      if (std::error_code ignored; std::filesystem::remove(state.exe_folder / MARKER, ignored)) {
        Arm(text);
      }
    }
  }
  // The next frame right away while armed (consecutive frames: the histories go on).
  const uint64_t next_trace = trace_frame.load(std::memory_order_relaxed) + 1;
  if (const bool hold = state.finishing != nullptr || (state.armed != 0 && next_trace + CLOCK_LEAD >= state.armed_from);
      constant_frame_rate != nullptr && hold != state.clock_held) {
    const bool set = constant_frame_rate(hold ? CLOCK_FRAMES_PER_SECOND : 0);
    state.clock_held = hold;
    state.clock_since = state.presents;
    Log(std::format("present {}: the game's clock {}", state.presents,
                    (!set ? "NOT set: another build of the game"
                          : (hold ? std::format("steps {} ms a frame", 1000 / CLOCK_FRAMES_PER_SECOND) : std::string("is its own again")))));
  }
  if (state.armed == 0 || next_trace < state.armed_from) return;
  if (state.armed_from == 0 && constant_frame_rate != nullptr && state.presents < state.clock_since + CLOCK_LEAD) return;
  if (state.armed_clock) {
    if (next_trace >= state.armed_from + state.armed) {
      state.armed = 0;
    }
    return;
  }
  if (const uint64_t space = free_disk_bytes(state.root); space < FREE_DISK_BYTES) {
    Log(std::format("stopped: {} GB free on the dump folder's disk (needs {})", space >> 30, FREE_DISK_BYTES >> 30));
    state.armed = 0;
    return;
  }
  {
    const std::unique_lock queue_lock(state.queue_mutex);
    if (state.queued_bytes > BACKLOG_BYTES && !state.armed_draws) return;  // "draws": in a row, each copy waits instead
  }
  if (std::string why; !VideoMemoryRoom(native, &why)) {
    Log(std::format("frame {} skipped: {}", state.presents, why));
    return;
  }
  state.frame = std::make_shared<Frame>();
  state.frame->present = state.presents;
  state.frame->label = state.label;
  state.frame->folder = state.root / state.label / std::format("frame_{}", state.presents);
  state.frame->draws = state.armed_draws;
  state.draw = "null";
  recording.store(true);
  tracking.store(state.frame->draws);
}

inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  if (queue->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(queue->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  Present(native);
}

inline void KeepDraw(reshade::api::command_list* cmd_list, std::string text, ID3D11Resource* arguments = nullptr) {
  if (!recording.load(std::memory_order_relaxed) || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  const bool dispatch = text.starts_with(R"({"kind":"dispatch")");
  {
    const std::unique_lock lock(state.mutex);
    state.draw = std::move(text);
  }
  if (!tracking.load(std::memory_order_relaxed)) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  DrawEvent(native, (dispatch ? "dispatch" : "draw"), arguments, (game_shaders == nullptr ? "" : game_shaders(cmd_list)));
}

inline bool OnDraw(reshade::api::command_list* cmd_list, uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) {
  if (recording.load(std::memory_order_relaxed)) {
    KeepDraw(cmd_list, std::format(R"({{"kind":"draw","vertex_count":{},"instance_count":{},"first_vertex":{},"first_instance":{}}})", vertex_count,
                                   instance_count, first_vertex, first_instance));
  }
  return false;
}

inline bool OnDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset,
                          uint32_t first_instance) {
  if (recording.load(std::memory_order_relaxed)) {
    KeepDraw(cmd_list,
             std::format(R"({{"kind":"indexed","index_count":{},"instance_count":{},"first_index":{},"vertex_offset":{},"first_instance":{}}})", index_count,
                         instance_count, first_index, vertex_offset, first_instance));
  }
  return false;
}

inline bool OnDispatch(reshade::api::command_list* cmd_list, uint32_t x, uint32_t y, uint32_t z) {
  if (recording.load(std::memory_order_relaxed)) {
    KeepDraw(cmd_list, std::format(R"({{"kind":"dispatch","x":{},"y":{},"z":{}}})", x, y, z));
  }
  return false;
}

// "draws": the calls that write a resource without a draw (tracking tested first, so nothing outside such a frame).
inline bool OnIndirect(reshade::api::command_list* cmd_list, reshade::api::indirect_command type, reshade::api::resource buffer, uint64_t offset,
                       uint32_t draw_count, uint32_t stride) {
  if (tracking.load(std::memory_order_relaxed)) {
    KeepDraw(cmd_list,
             std::format(R"({{"kind":"{}","type":{},"offset":{},"count":{},"stride":{}}})",
                         (type == reshade::api::indirect_command::dispatch ? "dispatch_indirect" : "indirect"), static_cast<int>(type), offset, draw_count, stride),
             reinterpret_cast<ID3D11Resource*>(buffer.handle));
  }
  return false;
}

inline void NoteWritten(reshade::api::resource resource) {
  if (!tracking.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  MarkChanged(reinterpret_cast<ID3D11Resource*>(resource.handle));
}

inline void OnMapBuffer(reshade::api::device*, reshade::api::resource resource, uint64_t, uint64_t, reshade::api::map_access access, void**) {
  if (access != reshade::api::map_access::read_only) {
    NoteWritten(resource);
  }
}

inline void OnMapTexture(reshade::api::device*, reshade::api::resource resource, uint32_t, const reshade::api::subresource_box*, reshade::api::map_access access,
                         reshade::api::subresource_data*) {
  if (access != reshade::api::map_access::read_only) {
    NoteWritten(resource);
  }
}

inline bool OnUpdateBuffer(reshade::api::device*, const void*, reshade::api::resource dest, uint64_t, uint64_t) {
  NoteWritten(dest);
  return false;
}

inline bool OnUpdateTexture(reshade::api::device*, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                            const reshade::api::subresource_box*) {
  NoteWritten(dest);
  return false;
}

inline bool OnUpdateBufferCommand(reshade::api::command_list*, const void*, reshade::api::resource dest, uint64_t, uint64_t) {
  NoteWritten(dest);
  return false;
}

inline bool OnUpdateTextureCommand(reshade::api::command_list*, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                                   const reshade::api::subresource_box*) {
  NoteWritten(dest);
  return false;
}

inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource, reshade::api::resource dest) {
  NoteWritten(dest);
  return false;
}

inline bool OnCopyBuffer(reshade::api::command_list*, reshade::api::resource, uint64_t, reshade::api::resource dest, uint64_t, uint64_t) {
  NoteWritten(dest);
  return false;
}

inline bool OnCopyTexture(reshade::api::command_list*, reshade::api::resource, uint32_t, const reshade::api::subresource_box*, reshade::api::resource dest,
                          uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  NoteWritten(dest);
  return false;
}

inline bool OnResolve(reshade::api::command_list*, reshade::api::resource, uint32_t, const reshade::api::subresource_box*, reshade::api::resource dest, uint32_t,
                      uint32_t, uint32_t, uint32_t, reshade::api::format) {
  NoteWritten(dest);
  return false;
}

inline void NoteWrittenView(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  if (!tracking.load(std::memory_order_relaxed)) return;
  NoteWritten(cmd_list->get_device()->get_resource_from_view(view));
}

inline bool OnClearDepth(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const float*, const uint8_t*, uint32_t,
                         const reshade::api::rect*) {
  NoteWrittenView(cmd_list, view);
  return false;
}

template <typename T>
bool OnClearView(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const T*, uint32_t, const reshade::api::rect*) {
  NoteWrittenView(cmd_list, view);
  return false;
}

inline bool OnGenerateMipmaps(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  NoteWrittenView(cmd_list, view);
  return false;
}

// A command list made on another context: what it writes is not known, so everything is copied again.
inline void OnExecuteCommandList(reshade::api::command_list*, reshade::api::command_list*) {
  if (!tracking.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  for (auto& [resource, tracked] : state.tracked) tracked.changed = true;
  Log("a command list ran in a \"draws\" frame: its draws are not in the dump");
}

// The events a "draws" frame needs, registered or not.
inline void UseDrawsEvents(bool use) {
  const auto set = [use]<reshade::addon_event EVENT>(auto callback) {
    if (use) {
      reshade::register_event<EVENT>(callback);
    } else {
      reshade::unregister_event<EVENT>(callback);
    }
  };
  set.operator()<reshade::addon_event::draw_or_dispatch_indirect>(OnIndirect);
  set.operator()<reshade::addon_event::map_buffer_region>(OnMapBuffer);
  set.operator()<reshade::addon_event::map_texture_region>(OnMapTexture);
  set.operator()<reshade::addon_event::update_buffer_region>(OnUpdateBuffer);
  set.operator()<reshade::addon_event::update_texture_region>(OnUpdateTexture);
  set.operator()<reshade::addon_event::update_buffer_region_command>(OnUpdateBufferCommand);
  set.operator()<reshade::addon_event::update_texture_region_command>(OnUpdateTextureCommand);
  set.operator()<reshade::addon_event::copy_resource>(OnCopyResource);
  set.operator()<reshade::addon_event::copy_buffer_region>(OnCopyBuffer);
  set.operator()<reshade::addon_event::copy_texture_region>(OnCopyTexture);
  set.operator()<reshade::addon_event::resolve_texture_region>(OnResolve);
  set.operator()<reshade::addon_event::clear_depth_stencil_view>(OnClearDepth);
  set.operator()<reshade::addon_event::clear_render_target_view>(OnClearView<float>);
  set.operator()<reshade::addon_event::clear_unordered_access_view_uint>(OnClearView<uint32_t>);
  set.operator()<reshade::addon_event::clear_unordered_access_view_float>(OnClearView<float>);
  set.operator()<reshade::addon_event::generate_mipmaps>(OnGenerateMipmaps);
  set.operator()<reshade::addon_event::execute_secondary_command_list>(OnExecuteCommandList);
}

// The code each pipeline was made with (a replacement's or a patch's: what runs), the input layouts' elements.
inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects,
                           reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    const auto& subobject = subobjects[index];
    switch (subobject.type) {
      case reshade::api::pipeline_subobject_type::vertex_shader:
      case reshade::api::pipeline_subobject_type::hull_shader:
      case reshade::api::pipeline_subobject_type::domain_shader:
      case reshade::api::pipeline_subobject_type::geometry_shader:
      case reshade::api::pipeline_subobject_type::pixel_shader:
      case reshade::api::pipeline_subobject_type::compute_shader: {
        const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
        if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) break;
        const auto* code = static_cast<const uint8_t*>(desc->code);
        const std::unique_lock lock(state.mutex);
        state.shaders[pipeline.handle].assign(code, code + desc->code_size);
        break;
      }
      case reshade::api::pipeline_subobject_type::input_layout: {
        const auto* elements = static_cast<const reshade::api::input_element*>(subobject.data);
        std::string text = "[";
        for (uint32_t element = 0; element < subobject.count; ++element) {
          const auto& item = elements[element];
          text += std::format(R"({}{{"semantic":{},"index":{},"format":{},"slot":{},"offset":{},"stride":{},"step_rate":{}}})", (element == 0 ? "" : ","),
                              Quoted(item.semantic == nullptr ? "" : item.semantic), item.semantic_index, static_cast<int>(item.format), item.buffer_binding,
                              item.offset, item.stride, item.instance_step_rate);
        }
        const std::unique_lock lock(state.mutex);
        state.layouts[pipeline.handle] = text + "]";
        break;
      }
      default:
        break;
    }
  }
}

inline void OnDestroyPipeline(reshade::api::device* device, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(state.mutex);
  state.shaders.erase(pipeline.handle);
  state.layouts.erase(pipeline.handle);
}

// The folder, the exe's, the worker (Install, and the replay's self test without ReShade).
inline void Start(const std::filesystem::path& root) {
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  state.root = root;
  std::error_code ignored;
  std::filesystem::create_directories(root, ignored);
  state.exe_folder = std::filesystem::path(exe).parent_path();
  // A marker a last run left would arm this one at once.
  std::filesystem::remove(state.exe_folder / MARKER, ignored);
  state.stopping = false;
  state.worker_idle_exit.store(false);
  std::thread(Work).detach();
  enabled.store(true);
}

// The worker stopped after the frames queued, waited for at most `wait_ms` (frames still queued then are lost: their
// folders have no done.txt): false when it had not finished.
inline bool Stop(int wait_ms) {
  enabled.store(false);
  recording.store(false);
  {
    const std::unique_lock lock(state.queue_mutex);
    state.stopping = true;
  }
  state.queue_wake.notify_one();
  for (int waited = 0; waited < wait_ms && !state.worker_idle_exit.load(); waited += 10) Sleep(10);
  return state.worker_idle_exit.load();
}

}  // namespace internal

// The ray tracing's frame number at its trace (rt_core.hpp; the helper's and the light log's).
inline void TraceFrame(uint64_t frame) { internal::trace_frame.store(frame, std::memory_order_relaxed); }
inline uint64_t LastTraceFrame() { return internal::trace_frame.load(std::memory_order_relaxed); }

inline bool Recording() { return internal::recording.load(std::memory_order_relaxed); }

// An event at a pass site (its name "<module>.<pass>"), until End or the next Begin / present: the game state bound
// on `native` now with every resource it names, copied.
inline void Begin(ID3D11DeviceContext* native, const char* name) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed) || native == nullptr) return;
  const std::unique_lock lock(state.mutex);
  if (state.frame == nullptr) return;
  if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    if (!state.logged_deferred) {
      Log("a deferred context's event skipped");
    }
    state.logged_deferred = true;
    return;
  }
  CloseEvent(native);
  EndStatistics(native);
  state.captured.clear();
  state.open = true;
  state.event = {.name = name};
  state.event.host = HostState(native);
  if (state.frame->draws) {
    state.event.outputs = Outputs(native);
  }
}

inline void End(ID3D11DeviceContext* native) {
  if (!internal::recording.load(std::memory_order_relaxed) || native == nullptr) return;
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.frame == nullptr) return;
  internal::CloseEvent(native);
}

// Begin .. End around a scope.
class Pass {
 public:
  Pass(ID3D11DeviceContext* native, const char* name) : native_(native) { Begin(native, name); }
  ~Pass() { End(native_); }
  Pass(const Pass&) = delete;
  Pass& operator=(const Pass&) = delete;

 private:
  ID3D11DeviceContext* native_;
};

// One of the open event's own resources ("<module>.<name>"): copied now and again at its end.
inline void Resource(ID3D11DeviceContext* native, const char* name, ID3D11Resource* resource) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed) || resource == nullptr) return;
  const std::unique_lock lock(state.mutex);
  if (!state.open) return;
  state.captured.clear();
  state.event.before += std::format("{}{}:{}", (state.event.before.empty() ? "" : ","), Quoted(name), Index(Snapshot(native, resource)));
  state.captured.clear();
  state.event.resources.emplace_back(name, resource);
}

// A view's resource, with the view's format and dimension as the event's values "<name>.view_format" / ".view_dimension"
// (the replay makes the same view).
inline void Resource(ID3D11DeviceContext* native, const char* name, ID3D11View* view) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed) || view == nullptr) return;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  Resource(native, name, resource.Get());
  std::array<int, 2> format = {-1, -1};
  if (ComPtr<ID3D11ShaderResourceView> srv; SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(srv.GetAddressOf())))) {
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
    srv->GetDesc(&desc);
    format = {static_cast<int>(desc.Format), static_cast<int>(desc.ViewDimension)};
  } else if (ComPtr<ID3D11UnorderedAccessView> uav; SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(uav.GetAddressOf())))) {
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    uav->GetDesc(&desc);
    format = {static_cast<int>(desc.Format), static_cast<int>(desc.ViewDimension)};
  }
  const std::unique_lock lock(state.mutex);
  if (!state.open) return;
  state.event.values += std::format("{}{}:{},{}:{}", (state.event.values.empty() ? "" : ","), Quoted(std::format("{}.view_format", name)), format[0],
                                    Quoted(std::format("{}.view_dimension", name)), format[1]);
}

// A CPU value of the open event (else of the frame) that feeds a constant buffer or a branch.
template <typename T>
  requires std::is_arithmetic_v<T>
inline void Value(const char* name, T value) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  if (state.frame == nullptr) return;
  std::string& values = (state.open ? state.event.values : state.frame->values);
  values += std::format("{}{}:{}", (values.empty() ? "" : ","), Quoted(name), value);
}

// CPU bytes of the open event (`name`: a module's runtime settings, a struct the replay sets as they were), kept as they
// are.
inline void Keep(const char* name, const void* data, size_t size) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  if (state.frame == nullptr || !state.open) return;
  state.event.bytes += std::format("{}{}:{}", (state.event.bytes.empty() ? "" : ","), Quoted(name), Index(KeepBytes("bytes", data, size)));
}

// Constant bytes a site builds (`name`, before it uploads them): kept with the open event (Keep). False: the replay's expected
// bytes differ (test/tw_d3d11_replay's check before a dispatch), the pass must not run. True in the game.
[[nodiscard]] inline bool Bytes(const char* name, const void* data, size_t size) {
  using namespace internal;
  if (checking.load(std::memory_order_relaxed)) {
    const std::unique_lock lock(state.mutex);
    if (const auto found = state.expected.find(name); found != state.expected.end()) {
      const auto* bytes = static_cast<const uint8_t*>(data);
      if (found->second.size() != size || !std::equal(found->second.begin(), found->second.end(), bytes)) {
        size_t word = 0;
        while (word * 4 < size && word * 4 < found->second.size() && std::memcmp(found->second.data() + word * 4, bytes + word * 4, 4) == 0) ++word;
        state.mismatches.push_back(std::format("{}: word {} ({} bytes, {} expected)", name, word, size, found->second.size()));
        return false;
      }
    }
  }
  Keep(name, data, size);
  return true;
}

// The camera constants (camera_VS_PS, Attila's layout) for the camera line, while enabled, every 30 presents.
inline void Camera(ID3D11DeviceContext* native, ID3D11Buffer* camera) {
  using namespace internal;
  if (!camera_due.load(std::memory_order_relaxed) || camera == nullptr) return;
  const std::unique_lock lock(state.mutex);
  if (!camera_due.exchange(false)) return;
  D3D11_BUFFER_DESC desc = {};
  camera->GetDesc(&desc);
  if (desc.ByteWidth < 17 * 16) return;
  D3D11_BUFFER_DESC staging_desc = {};
  if (state.camera_staging) {
    state.camera_staging->GetDesc(&staging_desc);
  }
  if (staging_desc.ByteWidth != desc.ByteWidth) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const D3D11_BUFFER_DESC made_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    state.camera_staging.Reset();
    if (FAILED(device->CreateBuffer(&made_desc, nullptr, state.camera_staging.GetAddressOf()))) return;
  }
  native->CopyResource(state.camera_staging.Get(), camera);
  state.camera_pending = true;
}

// OwnPass's end (pass_timing.hpp): the pass's bindings as uses.tsv rows (span: the mark's number in the frame; stem:
// its name, the shader's embed name; compute: the CS stage's views and UAVs, else the VS and PS stages' views and OM's
// targets and UAVs).
inline void OwnPassDone(ID3D11DeviceContext* native, const char* name, bool compute) {
  using namespace internal;
  if (!recording.load(std::memory_order_relaxed) || native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  const std::unique_lock lock(state.mutex);
  if (state.frame == nullptr) return;
  auto& frame = *state.frame;
  if (frame.draws) {
    for (const auto& output : Outputs(native)) MarkChanged(output.Get());
  }
  const uint32_t span = frame.spans++;
  const auto row = [&](std::string_view kind, std::string_view slot, ID3D11View* view) {
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    frame.uses += std::format("{}\t{}\t{}\t{}\t{}\t{:#x}\n", frame.present, span, name, kind, slot, reinterpret_cast<uintptr_t>(resource.Get()));
    view->Release();
  };
  std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
  if (compute) {
    native->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> uavs = {};
    native->CSGetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data());
    for (UINT slot = 0; slot < uavs.size(); ++slot) {
      if (uavs[slot] != nullptr) row("uav", std::format("u{}:0", slot), uavs[slot]);
    }
  } else {
    native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> vertex_views = {};
    native->VSGetShaderResources(0, static_cast<UINT>(vertex_views.size()), vertex_views.data());
    for (UINT slot = 0; slot < vertex_views.size(); ++slot) {
      if (vertex_views[slot] != nullptr) {
        row("srv", std::format("vs_t{}:0", slot), vertex_views[slot]);
      }
    }
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    ID3D11DepthStencilView* depth = nullptr;
    std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> uavs = {};
    native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), &depth, 0, static_cast<UINT>(uavs.size()),
                                                      uavs.data());
    for (UINT slot = 0; slot < uavs.size(); ++slot) {
      if (uavs[slot] != nullptr) {
        row("uav", std::format("u{}:0", slot), uavs[slot]);
      }
    }
    // A blended target is read too (rtv_blend); the depth is read by the depth or stencil test (dsv), and written by
    // the state (dsv_write). A null state is D3D11's default: no blending, depth test and write on.
    ComPtr<ID3D11BlendState> blend;
    native->OMGetBlendState(blend.GetAddressOf(), nullptr, nullptr);
    D3D11_BLEND_DESC blend_desc = {};
    if (blend) {
      blend->GetDesc(&blend_desc);
    }
    for (UINT slot = 0; slot < targets.size(); ++slot) {
      if (targets[slot] == nullptr) continue;
      row(blend_desc.RenderTarget[blend_desc.IndependentBlendEnable ? slot : 0].BlendEnable ? "rtv_blend" : "rtv", std::format("o{}:0", slot), targets[slot]);
    }
    ComPtr<ID3D11DepthStencilState> depth_state;
    native->OMGetDepthStencilState(depth_state.GetAddressOf(), nullptr);
    D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
    if (depth_state) {
      depth_state->GetDesc(&depth_desc);
    }
    const bool tested = depth_desc.DepthEnable || depth_desc.StencilEnable;
    const bool written = (depth_desc.DepthEnable && depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL)
                         || (depth_desc.StencilEnable && depth_desc.StencilWriteMask != 0);
    if (depth != nullptr && tested) {
      row(written ? "dsv_write" : "dsv", "oDepth:0", depth);
    } else if (depth != nullptr) {
      depth->Release();
    }
  }
  for (UINT slot = 0; slot < views.size(); ++slot) {
    if (views[slot] != nullptr) row("srv", std::format("t{}:0", slot), views[slot]);
  }
}

// RENODX_TW_PASS_DUMP=<folder>: the dump's events registered (pass_timing::Install, before the add-on's other draw and
// present events); unset: nothing.
inline void Install() {
  const DWORD size = GetEnvironmentVariableW(L"RENODX_TW_PASS_DUMP", nullptr, 0);
  if (size == 0 || internal::enabled.load()) return;
  if (size == 1) {
    internal::Log("RENODX_TW_PASS_DUMP is empty: off");
    return;
  }
  std::wstring folder(size, L'\0');
  folder.resize(GetEnvironmentVariableW(L"RENODX_TW_PASS_DUMP", folder.data(), size));
  internal::Start(folder);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::register_event<reshade::addon_event::dispatch>(internal::OnDispatch);
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  if constexpr (sizeof(void*) == 8) {
    internal::UseDrawsEvents(true);
  }
  internal::Log(std::format("on: {} ({}-bit), marker {}", renodx::utils::path::ToUtf8(internal::state.root), sizeof(void*) * 8,
                            renodx::utils::path::ToUtf8(internal::state.exe_folder / internal::MARKER)));
}

// AddonUninit can run under the loader lock (DLL unload): the worker is waited for at most 2 s.
inline void Uninstall() {
  if (!internal::enabled.load()) return;
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::unregister_event<reshade::addon_event::dispatch>(internal::OnDispatch);
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  if constexpr (sizeof(void*) == 8) {
    internal::UseDrawsEvents(false);
  }
  if (!internal::Stop(2000)) {
    internal::Log("the worker had not finished after 2 s: queued frames have no done.txt");
  }
}

}  // namespace twattila::pass_dump
