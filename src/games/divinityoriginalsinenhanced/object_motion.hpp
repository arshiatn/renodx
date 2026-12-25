/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <directxpackedvector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <gtl/phmap.hpp>

#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/constant_mirror.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/draw_match.hpp"
#include "../twattila/dxbc.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/kept_constants.hpp"

// The own motion of characters, moving things, trees, grass and cloth for the helper's upscalers, in Divinity: Original Sin and
// Divinity: Original Sin 2 (its dlaa.hpp includes this). The games have no motion vectors: the camera's come from the depth, and
// over them, before the upscaler, every thing that moves is drawn once more into the bridge's motion texture, each vertex at its
// place now and at its last place [NV: DLSS Programming Guide 310.9.16 3.6.1.1, 3.6.4: "draw the motion vector (only!) for that
// object"; Donut gbuffer_vs.hlsl:98-116], where it is the final depth [OURS OP-214: a pass of its own after the game's draws, its
// pixels kept by the depth; the past of a thing is known only after all draws].
// The vertex program is the game's own, made at run time (dxbc::MotionProgram): its body twice, with this and the last frame's
// constants, so the wind and a material's swelling are in it. Its constants are known by name, never by hash
// (GlobalConstants_DX11.shdh): WorldMatrix (four rows), BoneMatrices (three rows a bone), PerView's global_ViewProjection (b12) and
// PerFrame's global_Data (b13: x the clock; used where a program sways by it, while many declare PerFrame for the fog alone).
// The game's constants are kept as it writes them (kept_constants.hpp). Who a draw was: draw_match.hpp.
// The games leave the textures and vertex streams of earlier draws bound: only what a draw's own shaders and input layout read says who
// it is [NV: dxvk-remix a437ee8 d3d9_rtx.cpp:614 usedSamplerMask, :1134 "Is texture used?", :302 and :335 the declaration's streams].
// Everything here runs on the game's render thread, but the pipelines' events.
namespace divinity::object_motion {

using Microsoft::WRL::ComPtr;
namespace constants = talesofarise::dlss::constants;
namespace kept_constants = twattila::kept_constants;
namespace draw_match = twattila::draw_match;

// How far a thing may come in a frame [NV: rtx_options.h:527 uniqueObjectDistance 300, at :306's 1 cm a unit]: a unit is a metre in
// both games (a human's AIBounds are 1.8 high and run 3.3 to 3.75 a second).
constexpr double REACH = 3.0;

// The frame that begins (OnPresent).
struct Frame {
  bool recording = false;  // the row and an upscaler are on
  bool log = false;        // Trace One Frame: this one
  std::array<UINT, 2> size = {};
};

// The upscaler's inputs this frame's motion is for (Draw).
struct Target {
  std::array<float, 2> jitter = {};  // this frame's, pixels (x right, y up), as written into PerView
  bool continued = false;            // the last frame was upscaled and no cut lies between
  bool later_in_depth = true;        // the camera's motion was made from a depth that holds the later draws too
};

namespace internal {

constexpr UINT VIEW_SLOT = 12;
constexpr UINT TIME_SLOT = 13;
constexpr UINT CONSTANT_SLOTS = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
constexpr UINT STREAMS = 8;
constexpr UINT MATERIAL_TEXTURES = 8;
constexpr UINT VERTEX_TEXTURES = 4;
constexpr UINT BONE_BYTES = 48;
constexpr size_t MESHES_A_FRAME = 64;       // boxes asked for
constexpr UINT MOST_COPIED = 64u << 20;     // bytes of rewritten streams a frame

// Bytes of one constant buffer (a variable's: `slot` its buffer's).
struct ConstantRange {
  UINT slot = 0;
  UINT offset = 0;
  UINT size = 0;
};

// A game's vertex shader that places its vertices with the view-projection.
struct Program {
  std::vector<uint8_t> code;
  std::vector<ConstantRange> buffers;  // but PerView and PerFrame
  std::optional<ConstantRange> matrix;
  std::optional<ConstantRange> bones;
  bool time_declared = false;
  bool clock = false;
  uint32_t textures = 0;  // bits: the slots below VERTEX_TEXTURES it reads
  bool turns = false;  // to the camera, without the clock: a card's turn is not followed
  // Made at its first moving draw.
  bool tried = false;
  std::vector<twattila::dxbc::PastSlot> slots;
  ComPtr<ID3D11VertexShader> shader;
};

struct Element {
  UINT stream = 0;
  UINT offset = 0;
  reshade::api::format format = reshade::api::format::unknown;
};

struct Layout {
  std::optional<Element> position;
  std::optional<Element> bones;
  std::optional<Element> weights;
  uint32_t streams = 0;           // bits: those its elements name
  uint32_t instance_streams = 0;  // bits
};

// Constants of a draw: a slot's bytes from `first` on.
struct Constants {
  std::shared_ptr<const kept_constants::Contents> contents;
  UINT first = 0;

  // `size` bytes from `offset` on, fewer where the buffer ends.
  [[nodiscard]] std::span<const std::byte> Bytes(UINT offset, UINT size) const {
    const std::span<const std::byte> bytes = contents->Bytes();
    const size_t begin = size_t{first} + offset;
    return begin >= bytes.size() ? std::span<const std::byte>() : bytes.subspan(begin, std::min<size_t>(size, bytes.size() - begin));
  }
};

struct Record {
  std::shared_ptr<Program> program;
  std::shared_ptr<const Layout> layout;
  ComPtr<ID3D11InputLayout> input_layout;
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  std::array<ComPtr<ID3D11Buffer>, STREAMS> streams;  // the layout's
  std::array<UINT, STREAMS> strides = {};
  std::array<UINT, STREAMS> offsets = {};
  ComPtr<ID3D11Buffer> indices;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  // Of indices or vertices.
  UINT count = 0;
  UINT first = 0;
  INT base_vertex = 0;
  UINT instances = 1;
  UINT first_instance = 0;
  std::vector<Constants> constants;  // as Program::buffers
  std::shared_ptr<const kept_constants::Contents> view;
  std::shared_ptr<const kept_constants::Contents> time;
  std::array<ComPtr<ID3D11ShaderResourceView>, VERTEX_TEXTURES> vertex_textures;  // the program's
  std::array<ComPtr<ID3D11SamplerState>, VERTEX_TEXTURES> vertex_samplers;
  ComPtr<ID3D11PixelShader> pixel_shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, MATERIAL_TEXTURES> material_textures;  // the pixel shader's
  ComPtr<ID3D11RasterizerState> rasterizer;
  D3D11_VIEWPORT viewport = {};
  uint64_t mesh = 0;  // draw_match::Draw's: the program, the game's own streams and indices, the ranges
  bool opaque = false;
  bool rewritten = false;  // a stream the game may write again this frame: drawn from `copies`
};

// A mesh's box and the bones its vertices use, read once through staging copies, never waited for.
struct Mesh {
  enum class Step : uint8_t { INDICES, VERTICES, KNOWN, UNKNOWN };
  Step step = Step::UNKNOWN;
  std::vector<uint64_t> buffers;  // compared only: a destroyed one takes the entry with it
  ComPtr<ID3D11Buffer> index_copy;
  std::array<ComPtr<ID3D11Buffer>, STREAMS> stream_copies;
  std::vector<uint32_t> indices;
  uint32_t lowest = 0;
  draw_match::Vector middle = {};
  std::array<uint32_t, 2> bones = {0, std::numeric_limits<uint32_t>::max()};  // first and last
};

struct RecordedFrame {
  std::vector<std::shared_ptr<const Record>> records;
  std::vector<size_t> stands_as;                       // as `records`: the last frame's one it is (draw_match::Draw::stands_as)
  std::vector<draw_match::Draw> draws;                 // as `records`, made by Draw
  gtl::flat_hash_map<uint64_t, size_t> without_time;   // the opaque pass' records that neither bones nor the clock move, by their mesh, pixel shader and constants
  std::shared_ptr<const kept_constants::Contents> view;
  std::shared_ptr<const kept_constants::Contents> time;
  std::array<float, 2> jitter = {};
  bool drawn = false;  // Draw ran: the next frame may take its things from it
};

// The device's objects.
struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11Buffer> pixel_constants;  // b12, motion.hlsli's
  ComPtr<ID3D11Buffer> constants;        // both frames' constants of every drawn thing, in windows
  ComPtr<ID3D11Buffer> copies;           // the rewritten streams' bytes at their draws
  UINT copies_size = 0;
  bool failed = false;
};

// Why draws were left with the camera's motion, and what the uploads look like, for Trace One Frame.
struct Counts {
  uint32_t opaque = 0;
  uint32_t forward = 0;
  uint32_t deferred = 0;
  uint32_t other_view = 0;
  uint32_t no_constants = 0;
  uint32_t no_room = 0;
  uint32_t known_at_draw = 0;
  uint32_t rewritten = 0;
  uint32_t identity_matrices = 0;
  uint32_t drawn_vertex_textures = 0;  // textures the vertex shader reads that the game draws into: this frame's for both places
  uint32_t cards = 0;
  std::chrono::nanoseconds record_time = {};
};

struct State {
  std::shared_mutex mutex;  // `programs`, `layouts`, `material_slots` and `destroyed`
  std::unordered_map<uint64_t, std::shared_ptr<Program>> programs;
  std::unordered_map<uint64_t, std::shared_ptr<const Layout>> layouts;
  std::unordered_map<uint64_t, uint32_t> material_slots;  // a pixel shader's textures below MATERIAL_TEXTURES, bits
  std::vector<uint64_t> destroyed;  // buffers since the last match
  Frame frame;
  // The bound targets (OnBindTargets): the scene's depth and how many colour targets.
  ComPtr<ID3D11Texture2D> bound_depth;
  UINT bound_targets = 0;
  // The buffer whose last upload was the main view's (compared only) and its bytes as they went to the card.
  ID3D11Buffer* view_buffer = nullptr;
  std::shared_ptr<const kept_constants::Contents> view;
  // PerFrame's buffer (compared only) and bytes: other hooks hold its mapped pointer, so it is read back at Unmap.
  std::atomic<ID3D11Buffer*> time_buffer = nullptr;
  std::shared_ptr<const kept_constants::Contents> time;
  ComPtr<ID3D11DeviceContext1> context;  // the recorded draws', asked for once a frame
  RecordedFrame now;
  RecordedFrame last;
  ComPtr<ID3D11Texture2D> scene_depth;  // the recorded draws'
  UINT copies_used = 0;
  std::unordered_map<uint64_t, Mesh> meshes;
  Objects objects;
  Counts counts;
};
static State state;
static std::atomic_bool recording = false;
static thread_local const std::byte* mapped_time = nullptr;

inline std::shared_ptr<const kept_constants::Contents> CopyOf(const void* data, uint32_t size) {
  auto contents = std::make_shared<kept_constants::Contents>(size);
  std::memcpy(contents->Bytes().data(), data, size);
  return contents;
}

inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type == reshade::api::pipeline_subobject_type::input_layout) {
      auto layout = std::make_shared<Layout>();
      std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> ends = {};
      for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
        if (element.semantic == nullptr || element.buffer_binding >= ends.size()) continue;
        layout->streams |= 1u << element.buffer_binding;
        const UINT offset = (element.offset == D3D11_APPEND_ALIGNED_ELEMENT ? ends[element.buffer_binding] : element.offset);
        ends[element.buffer_binding] = (offset + reshade::api::format_row_pitch(element.format, 1) + 3u) & ~3u;
        if (element.instance_step_rate != 0) {
          layout->instance_streams |= 1u << element.buffer_binding;
        }
        const Element found = {.stream = element.buffer_binding, .offset = offset, .format = element.format};
        const std::string_view semantic = element.semantic;
        if (element.semantic_index != 0 || element.buffer_binding >= STREAMS) continue;
        if (semantic == "POSITION") {
          layout->position = found;
        } else if (semantic == "BLENDINDICES") {
          layout->bones = found;
        } else if (semantic == "BLENDWEIGHT") {
          layout->weights = found;
        }
      }
      const std::unique_lock lock(state.mutex);
      state.layouts[pipeline.handle] = std::move(layout);
    }
    const bool pixel_shader = subobject.type == reshade::api::pipeline_subobject_type::pixel_shader;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
    if ((!pixel_shader && subobject.type != reshade::api::pipeline_subobject_type::vertex_shader) || desc == nullptr || desc->code == nullptr) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const auto reflection = twattila::dxbc::ReadReflection(code);
    if (!reflection) continue;
    using twattila::dxbc::Reflection;
    // The texture slots below `end` it reads, bits.
    const auto textures_below = [&](UINT end) {
      uint32_t slots = 0;
      for (const auto& binding : reflection->bindings) {
        if (binding.kind != Reflection::KIND_TEXTURE) continue;
        for (uint32_t slot = binding.slot; slot < end && slot - binding.slot < binding.count; ++slot) slots |= 1u << slot;
      }
      return slots;
    };
    if (pixel_shader) {
      const std::unique_lock lock(state.mutex);
      state.material_slots[pipeline.handle] = textures_below(MATERIAL_TEXTURES);
      continue;
    }
    // A variable the program uses, with its buffer's slot.
    const auto find = [&](std::string_view name) -> std::optional<ConstantRange> {
      const auto variable = std::ranges::find_if(reflection->variables, [&](const auto& candidate) { return candidate.used && candidate.name == name; });
      if (variable == reflection->variables.end()) return std::nullopt;
      const auto* binding = reflection->FindBinding(reflection->buffers[variable->buffer].name, Reflection::KIND_CONSTANT_BUFFER);
      if (binding == nullptr) return std::nullopt;
      return ConstantRange{.slot = binding->slot, .offset = variable->offset, .size = variable->size};
    };
    const auto view = find("global_ViewProjection");
    if (!view || view->slot != VIEW_SLOT) continue;
    Program program = {.matrix = find("WorldMatrix"), .bones = find("BoneMatrices"), .textures = textures_below(VERTEX_TEXTURES)};
    const auto clock = find("global_Data");
    program.clock = clock && clock->slot == TIME_SLOT;
    program.turns = !program.clock && find("global_View");
    if (!program.matrix && !program.bones && !program.clock) continue;
    bool placed = true;
    for (const auto& binding : reflection->bindings) {
      if (binding.kind != Reflection::KIND_CONSTANT_BUFFER || binding.slot == VIEW_SLOT) continue;
      if (binding.slot == TIME_SLOT) {
        program.time_declared = true;
        continue;
      }
      const auto buffer = std::ranges::find(reflection->buffers, binding.name, &Reflection::ConstantBuffer::name);
      placed = placed && buffer != reflection->buffers.end() && binding.slot < CONSTANT_SLOTS;
      if (placed) {
        program.buffers.push_back({.slot = binding.slot, .size = buffer->size});
      }
    }
    if (!placed) continue;
    program.code.assign(code.begin(), code.end());
    const std::unique_lock lock(state.mutex);
    state.programs[pipeline.handle] = std::make_shared<Program>(std::move(program));
  }
}

inline void OnDestroyPipeline(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(state.mutex);
  state.programs.erase(pipeline.handle);
  state.layouts.erase(pipeline.handle);
  state.material_slots.erase(pipeline.handle);
}

inline void OnDestroyResource(reshade::api::device*, reshade::api::resource resource) {
  if (!recording.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  state.destroyed.push_back(resource.handle);
}

inline void OnMapBufferRegion(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t,
                              reshade::api::map_access access, void** data) {
  auto* buffer = state.time_buffer.load(std::memory_order_relaxed);
  if (buffer == nullptr || reinterpret_cast<ID3D11Buffer*>(resource.handle) != buffer || access == reshade::api::map_access::read_only) return;
  mapped_time = (offset == 0 && data != nullptr) ? static_cast<const std::byte*>(*data) : nullptr;
}

inline void OnUnmapBufferRegion(reshade::api::device*, reshade::api::resource resource) {
  auto* buffer = state.time_buffer.load(std::memory_order_relaxed);
  if (mapped_time == nullptr || reinterpret_cast<ID3D11Buffer*>(resource.handle) != buffer) return;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  state.time = CopyOf(std::exchange(mapped_time, nullptr), desc.ByteWidth);
}

inline bool OnUpdateBufferRegion(reshade::api::device*, const void* data, reshade::api::resource resource, uint64_t offset, uint64_t size) {
  auto* buffer = state.time_buffer.load(std::memory_order_relaxed);
  if (buffer == nullptr || reinterpret_cast<ID3D11Buffer*>(resource.handle) != buffer) return false;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  state.time = (data != nullptr && offset == 0 && size >= desc.ByteWidth) ? CopyOf(data, desc.ByteWidth) : nullptr;
  return false;
}

// The scene's depth bound (the display's size, not a shadow map's or the inventory's portrait).
inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* targets,
                          reshade::api::resource_view depth) {
  if (!recording.load(std::memory_order_relaxed) || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  state.bound_depth.Reset();
  state.bound_targets = 0;
  if (depth.handle == 0) return;
  ComPtr<ID3D11Resource> resource;
  reinterpret_cast<ID3D11View*>(depth.handle)->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.Width != state.frame.size[0] || desc.Height != state.frame.size[1] || desc.SampleDesc.Count != 1) return;
  state.bound_depth = texture;
  for (const auto& target : std::span(targets, count)) state.bound_targets += (target.handle != 0 ? 1u : 0u);
}

// A draw of the main view kept: of the opaque pass (four targets or more), or a later one that writes the scene's depth. The depth
// pre-pass (no target) draws nothing the opaque pass does not draw again.
inline void RecordDraw(reshade::api::command_list* cmd_list, Record&& record) {
  constexpr UINT OPAQUE_TARGETS = 4;
  if (state.bound_depth == nullptr || state.bound_targets == 0 || record.count == 0 || record.instances == 0 || state.now.drawn) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  Counts& counts = state.counts;
  if (state.context.Get() != native) {
    if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
      ++counts.deferred;
      return;
    }
    if (FAILED(native->QueryInterface(IID_PPV_ARGS(state.context.ReleaseAndGetAddressOf())))) return;
  }
  const auto started = (state.frame.log ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{});
  ComPtr<ID3D11VertexShader> vertex_shader;
  native->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
  native->IAGetInputLayout(record.input_layout.GetAddressOf());
  native->PSGetShader(record.pixel_shader.GetAddressOf(), nullptr, nullptr);
  uint32_t material_slots = 0;
  {
    const std::shared_lock lock(state.mutex);
    const auto program = state.programs.find(reinterpret_cast<uint64_t>(vertex_shader.Get()));
    if (program == state.programs.end()) return;
    record.program = program->second;
    const auto layout = state.layouts.find(reinterpret_cast<uint64_t>(record.input_layout.Get()));
    if (layout == state.layouts.end()) return;
    record.layout = layout->second;
    // One that the add-on put in the game's place is not among them: it alone is the material.
    const auto slots = state.material_slots.find(reinterpret_cast<uint64_t>(record.pixel_shader.Get()));
    material_slots = (slots != state.material_slots.end() ? slots->second : 0);
  }
  record.opaque = state.bound_targets >= OPAQUE_TARGETS;
  if (!record.opaque) {
    ComPtr<ID3D11DepthStencilState> depth_state;
    native->OMGetDepthStencilState(depth_state.GetAddressOf(), nullptr);
    D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
    if (depth_state != nullptr) {
      depth_state->GetDesc(&desc);
    }
    if (desc.DepthEnable == FALSE || desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO) return;
  }

  std::array<ID3D11Buffer*, CONSTANT_SLOTS> bound = {};
  std::array<UINT, CONSTANT_SLOTS> firsts = {};
  std::array<UINT, CONSTANT_SLOTS> counts_bound = {};
  state.context->VSGetConstantBuffers1(0, CONSTANT_SLOTS, bound.data(), firsts.data(), counts_bound.data());
  std::array<ComPtr<ID3D11Buffer>, CONSTANT_SLOTS> references;
  for (UINT slot = 0; slot < CONSTANT_SLOTS; ++slot) references[slot].Attach(bound[slot]);
  if (bound[VIEW_SLOT] == nullptr || bound[VIEW_SLOT] != state.view_buffer || firsts[VIEW_SLOT] != 0) {
    ++counts.other_view;
    return;
  }
  record.view = state.view;
  if (record.program->time_declared) {
    if (state.time_buffer.load(std::memory_order_relaxed) != bound[TIME_SLOT]) {
      state.time_buffer.store(bound[TIME_SLOT], std::memory_order_relaxed);
      state.time.reset();
    }
    record.time = (firsts[TIME_SLOT] == 0 ? state.time : nullptr);
  }
  bool known = !record.program->time_declared || record.time != nullptr;
  for (const ConstantRange& buffer : record.program->buffers) {
    if (bound[buffer.slot] == nullptr) {
      known = false;
      continue;
    }
    record.constants.push_back({.contents = kept_constants::Keep(bound[buffer.slot]), .first = firsts[buffer.slot] * 16});
    known = known && record.constants.back().contents != nullptr;
  }
  if (!known) {
    ++counts.no_constants;
    return;
  }

  native->IAGetPrimitiveTopology(&record.topology);
  std::array<ID3D11Buffer*, STREAMS> streams = {};
  native->IAGetVertexBuffers(0, STREAMS, streams.data(), record.strides.data(), record.offsets.data());
  for (UINT stream = 0; stream < STREAMS; ++stream) {
    record.streams[stream].Attach(streams[stream]);
    if (((record.layout->streams >> stream) & 1u) != 0) continue;
    record.streams[stream].Reset();
    record.strides[stream] = 0;
    record.offsets[stream] = 0;
  }
  if (record.index_format != DXGI_FORMAT_UNKNOWN) {
    native->IAGetIndexBuffer(record.indices.GetAddressOf(), &record.index_format, &record.index_offset);
    if (record.indices == nullptr) return;
  }
  for (UINT stream = 0; stream < STREAMS; ++stream) {
    draw_match::Mix(&record.mesh, reinterpret_cast<uint64_t>(record.streams[stream].Get()));
    draw_match::Mix(&record.mesh, (uint64_t{record.offsets[stream]} << 32) | record.strides[stream]);
  }
  for (const uint64_t value : {reinterpret_cast<uint64_t>(record.indices.Get()), uint64_t{record.index_offset}, reinterpret_cast<uint64_t>(record.program.get()),
                               reinterpret_cast<uint64_t>(record.input_layout.Get()), static_cast<uint64_t>(record.topology), uint64_t{record.count}, uint64_t{record.first},
                               static_cast<uint64_t>(int64_t{record.base_vertex}), uint64_t{record.instances}, uint64_t{record.first_instance}}) {
    draw_match::Mix(&record.mesh, value);
  }
  if (material_slots != 0) {
    std::array<ID3D11ShaderResourceView*, MATERIAL_TEXTURES> textures = {};
    native->PSGetShaderResources(0, static_cast<UINT>(std::bit_width(material_slots)), textures.data());
    for (UINT slot = 0; slot < MATERIAL_TEXTURES; ++slot) {
      record.material_textures[slot].Attach(textures[slot]);
      if (((material_slots >> slot) & 1u) == 0) {
        record.material_textures[slot].Reset();
      }
    }
  }

  state.scene_depth = state.bound_depth;
  state.now.view = record.view;
  if (record.time != nullptr) {
    state.now.time = record.time;
  }
  // Most of a frame stands: the last frame's draw with the same mesh, material and constants is this one, known at the draw [NV:
  // dxvk-remix a437ee8 rtx_draw_call_tracker.cpp:237-260, "Level 1: exact identity match"]. Its record goes on, nothing more is asked.
  std::optional<uint64_t> key;
  const auto keep = [&](const std::shared_ptr<const Record>& kept, size_t stands_as) {
    ++(kept->opaque ? counts.opaque : counts.forward);
    if (key) {
      state.now.without_time.try_emplace(*key, state.now.records.size());
    }
    state.now.records.push_back(kept);
    state.now.stands_as.push_back(stands_as);
    if (state.frame.log) {
      counts.record_time += std::chrono::steady_clock::now() - started;
    }
  };
  if (record.opaque && !record.program->bones && !record.program->clock) {
    key = record.mesh;
    draw_match::Mix(&*key, reinterpret_cast<uint64_t>(record.pixel_shader.Get()));
    for (size_t buffer = 0; buffer < record.constants.size(); ++buffer) draw_match::Mix(&*key, record.constants[buffer].Bytes(0, record.program->buffers[buffer].size));
    if (const auto same = state.last.without_time.find(*key); same != state.last.without_time.end() && state.last.records[same->second]->material_textures == record.material_textures) {
      ++counts.known_at_draw;
      keep(state.last.records[same->second], same->second);
      return;
    }
  }

  UINT viewports = 1;
  native->RSGetViewports(&viewports, &record.viewport);
  native->RSGetState(record.rasterizer.GetAddressOf());
  if (record.program->textures != 0) {
    std::array<ID3D11ShaderResourceView*, VERTEX_TEXTURES> vertex_textures = {};
    std::array<ID3D11SamplerState*, VERTEX_TEXTURES> samplers = {};
    native->VSGetShaderResources(0, VERTEX_TEXTURES, vertex_textures.data());
    native->VSGetSamplers(0, VERTEX_TEXTURES, samplers.data());
    for (UINT slot = 0; slot < VERTEX_TEXTURES; ++slot) {
      record.vertex_textures[slot].Attach(vertex_textures[slot]);
      record.vertex_samplers[slot].Attach(samplers[slot]);
      if (((record.program->textures >> slot) & 1u) == 0) {
        record.vertex_textures[slot].Reset();
      }
    }
  }

  // Buffers the game may write again before our draw: their bytes copied on the card now [NV: dxvk-remix d3d9_rtx.cpp:372-384, :785].
  const auto keep_bytes = [&](ComPtr<ID3D11Buffer>* buffer, UINT* offset, UINT begin, UINT size) {
    D3D11_BUFFER_DESC desc = {};
    (*buffer)->GetDesc(&desc);
    if (desc.Usage != D3D11_USAGE_DYNAMIC) return true;
    begin += *offset;
    if (begin >= desc.ByteWidth) return false;
    size = std::min(size, desc.ByteWidth - begin);
    // As if the whole stream lay there: `place` is where `begin` was, so never before what is left out ahead of it.
    const UINT skipped = begin - *offset;
    if (size > MOST_COPIED || skipped > MOST_COPIED) return false;
    const UINT place = (std::max(state.copies_used, skipped) + 15u) & ~15u;
    state.copies_used = std::min(place + size, MOST_COPIED);
    if (place + size > state.objects.copies_size) return false;
    const D3D11_BOX box = {.left = begin, .right = begin + size, .bottom = 1, .back = 1};
    native->CopySubresourceRegion(state.objects.copies.Get(), 0, place, 0, 0, buffer->Get(), 0, &box);
    *buffer = state.objects.copies;
    *offset = place - skipped;
    record.rewritten = true;
    return true;
  };
  bool room = viewports != 0;
  for (UINT stream = 0; stream < STREAMS; ++stream) {
    if (record.streams[stream] == nullptr) continue;
    const UINT stride = record.strides[stream];
    if (((record.layout->instance_streams >> stream) & 1u) != 0) {
      room = room && keep_bytes(std::addressof(record.streams[stream]), &record.offsets[stream], record.first_instance * stride, record.instances * stride);
    } else if (record.indices == nullptr) {
      room = room && keep_bytes(std::addressof(record.streams[stream]), &record.offsets[stream], record.first * stride, record.count * stride);
    } else {
      room = room && keep_bytes(std::addressof(record.streams[stream]), &record.offsets[stream], 0, std::numeric_limits<UINT>::max());
    }
  }
  if (record.indices != nullptr) {
    const UINT index_size = (record.index_format == DXGI_FORMAT_R32_UINT ? 4 : 2);
    room = room && keep_bytes(std::addressof(record.indices), &record.index_offset, record.first * index_size, record.count * index_size);
  }
  if (!room) {
    ++counts.no_room;
    return;
  }
  counts.rewritten += (record.rewritten ? 1 : 0);
  keep(std::make_shared<const Record>(std::move(record)), draw_match::NOT_KNOWN);
}

inline bool OnDraw(reshade::api::command_list* cmd_list, uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) {
  if (recording.load(std::memory_order_relaxed)) {
    RecordDraw(cmd_list, {.count = vertex_count, .first = first_vertex, .instances = instance_count, .first_instance = first_instance});
  }
  return false;
}

inline bool OnDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                          int32_t vertex_offset, uint32_t first_instance) {
  if (recording.load(std::memory_order_relaxed)) {
    // Any format but none: indexed (RecordDraw reads the bound one).
    RecordDraw(cmd_list, {.index_format = DXGI_FORMAT_R16_UINT, .count = index_count, .first = first_index, .base_vertex = vertex_offset, .instances = instance_count, .first_instance = first_instance});
  }
  return false;
}

// A mesh's box and bones one step further: its indices, then the vertices they name, each through a staging copy.
inline void ReadMesh(ID3D11Device* device, ID3D11DeviceContext* context, const Record& record, Mesh* mesh) {
  const auto copy = [&](ID3D11Buffer* source, UINT begin, UINT size, ComPtr<ID3D11Buffer>* staging) {
    D3D11_BUFFER_DESC desc = {};
    source->GetDesc(&desc);
    if (size == 0 || begin >= desc.ByteWidth || size > desc.ByteWidth - begin) return false;
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = size, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(device->CreateBuffer(&staging_desc, nullptr, staging->ReleaseAndGetAddressOf()))) return false;
    const D3D11_BOX box = {.left = begin, .right = begin + size, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging->Get(), 0, 0, 0, 0, source, 0, &box);
    return true;
  };
  const Layout& layout = *record.layout;
  const UINT index_size = (record.index_format == DXGI_FORMAT_R32_UINT ? 4 : 2);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (mesh->buffers.empty()) {
    mesh->buffers.push_back(reinterpret_cast<uint64_t>(record.indices.Get()));
    for (const auto& stream : record.streams) mesh->buffers.push_back(reinterpret_cast<uint64_t>(stream.Get()));
    if (record.rewritten || !layout.position || record.streams[layout.position->stream] == nullptr) return;
    if (record.indices != nullptr) {
      if (copy(record.indices.Get(), record.index_offset + (record.first * index_size), record.count * index_size, &mesh->index_copy)) {
        mesh->step = Mesh::Step::INDICES;
      }
      return;
    }
    for (UINT vertex = 0; vertex < record.count; ++vertex) mesh->indices.push_back(record.first + vertex);
  } else if (mesh->step == Mesh::Step::INDICES) {
    if (context->Map(mesh->index_copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) != S_OK) return;
    mesh->indices.resize(record.count);
    for (size_t index = 0; index < mesh->indices.size(); ++index) {
      uint32_t value = 0;
      std::memcpy(&value, static_cast<const std::byte*>(mapped.pData) + (index * index_size), index_size);
      mesh->indices[index] = value + static_cast<uint32_t>(record.base_vertex);
    }
    context->Unmap(mesh->index_copy.Get(), 0);
    mesh->index_copy.Reset();
  }
  if (mesh->step != Mesh::Step::VERTICES) {
    mesh->step = Mesh::Step::UNKNOWN;
    const auto [lowest, highest] = std::ranges::minmax(mesh->indices);
    mesh->lowest = lowest;
    for (const auto& element : {layout.position, layout.bones, layout.weights}) {
      if (!element || mesh->stream_copies[element->stream] != nullptr || record.streams[element->stream] == nullptr) continue;
      const UINT stride = record.strides[element->stream];
      if (!copy(record.streams[element->stream].Get(), record.offsets[element->stream] + (lowest * stride), (highest - lowest + 1) * stride,
                &mesh->stream_copies[element->stream])) {
        return;
      }
    }
    mesh->step = Mesh::Step::VERTICES;
    return;
  }

  std::array<const std::byte*, STREAMS> bytes = {};
  bool ready = true;
  for (UINT stream = 0; stream < STREAMS && ready; ++stream) {
    if (mesh->stream_copies[stream] == nullptr) continue;
    ready = context->Map(mesh->stream_copies[stream].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) == S_OK;
    bytes[stream] = (ready ? static_cast<const std::byte*>(mapped.pData) : nullptr);
  }
  if (ready) {
    // An element's bytes at a vertex; nothing where the stream is too short for it.
    const auto at = [&](const Element& element, uint32_t vertex, void* destination, size_t size) {
      std::memcpy(destination, bytes[element.stream] + (size_t{vertex - mesh->lowest} * record.strides[element.stream]) + element.offset, size);
    };
    draw_match::Vector low = {1e30, 1e30, 1e30};
    draw_match::Vector high = {-1e30, -1e30, -1e30};
    std::array<uint32_t, 2> bones = {std::numeric_limits<uint32_t>::max(), 0};
    const bool halves = layout.position->format == reshade::api::format::r16g16b16a16_float;
    const bool floats = layout.position->format == reshade::api::format::r32g32b32_float || layout.position->format == reshade::api::format::r32g32b32a32_float;
    const bool weighted = record.program->bones && layout.bones && layout.weights && bytes[layout.bones->stream] != nullptr
                          && bytes[layout.weights->stream] != nullptr && layout.bones->format == reshade::api::format::r8g8b8a8_uint
                          && (layout.weights->format == reshade::api::format::r8g8b8a8_unorm || layout.weights->format == reshade::api::format::r32g32b32a32_float);
    if (halves || floats) {
      for (const uint32_t vertex : mesh->indices) {
        std::array<float, 3> place = {};
        if (halves) {
          std::array<DirectX::PackedVector::HALF, 3> packed = {};
          at(*layout.position, vertex, packed.data(), sizeof(packed));
          for (size_t axis = 0; axis < 3; ++axis) place[axis] = DirectX::PackedVector::XMConvertHalfToFloat(packed[axis]);
        } else {
          at(*layout.position, vertex, place.data(), sizeof(place));
        }
        for (size_t axis = 0; axis < 3; ++axis) {
          low[axis] = std::min(low[axis], double{place[axis]});
          high[axis] = std::max(high[axis], double{place[axis]});
        }
        if (!weighted) continue;
        // An index without a weight names no bone [NV: dxvk-remix d3d9_rtx.cpp:966-1014].
        std::array<uint8_t, 4> indices = {};
        std::array<float, 4> weights = {};
        at(*layout.bones, vertex, indices.data(), sizeof(indices));
        if (layout.weights->format == reshade::api::format::r8g8b8a8_unorm) {
          std::array<uint8_t, 4> packed = {};
          at(*layout.weights, vertex, packed.data(), sizeof(packed));
          std::ranges::copy(packed, weights.begin());
        } else {
          at(*layout.weights, vertex, weights.data(), sizeof(weights));
        }
        for (size_t influence = 0; influence < 4; ++influence) {
          if (weights[influence] == 0.f) continue;
          bones = {std::min<uint32_t>(bones[0], indices[influence]), std::max<uint32_t>(bones[1], indices[influence])};
        }
      }
      for (size_t axis = 0; axis < 3; ++axis) mesh->middle[axis] = (low[axis] + high[axis]) * 0.5;
      if (bones[0] <= bones[1]) {
        mesh->bones = bones;
      }
    }
    mesh->step = (halves || floats) ? Mesh::Step::KNOWN : Mesh::Step::UNKNOWN;
    mesh->indices = {};
  }
  for (UINT stream = 0; stream < STREAMS; ++stream) {
    if (bytes[stream] != nullptr) {
      context->Unmap(mesh->stream_copies[stream].Get(), 0);
    }
    if (ready) {
      mesh->stream_copies[stream].Reset();
    }
  }
}

}  // namespace internal

// A view uploaded into `buffer`, `bytes` as they go to the card (the jitter in): the main view's, or another one's (null).
inline void NoteView(ID3D11Buffer* buffer, const void* bytes, uint32_t size) {
  auto& state = internal::state;
  if (!internal::recording.load(std::memory_order_relaxed)) return;
  if (bytes != nullptr) {
    state.view_buffer = buffer;
    state.view = internal::CopyOf(bytes, size);
  } else if (state.view_buffer == buffer) {
    state.view_buffer = nullptr;
  }
}

// Every present: this frame's things are the last one's now, where their motion was drawn.
inline void OnPresent(const Frame& frame) {
  auto& state = internal::state;
  if (state.now.drawn) {
    std::swap(state.last, state.now);
  } else {
    state.last = {};
  }
  // The old frame's room is used again.
  state.context.Reset();
  state.now.records.clear();
  state.now.stands_as.clear();
  state.now.without_time.clear();
  state.now.view.reset();
  state.now.time.reset();
  state.now.drawn = false;
  // Room for the rewritten streams as the last frame asked for it.
  auto& objects = state.objects;
  if (objects.device != nullptr && state.copies_used > objects.copies_size && !objects.failed) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = std::bit_ceil(state.copies_used), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER};
    objects.copies_size = (SUCCEEDED(objects.device->CreateBuffer(&desc, nullptr, objects.copies.ReleaseAndGetAddressOf())) ? desc.ByteWidth : 0);
  }
  state.copies_used = 0;
  state.counts = {};
  state.scene_depth.Reset();
  if (!frame.recording && internal::recording.load(std::memory_order_relaxed)) {
    // Off: nothing of the game's is held.
    kept_constants::Drop();
    state.last = {};
    state.now = {};
    state.meshes.clear();
    state.bound_depth.Reset();
    state.view_buffer = nullptr;
    state.view.reset();
    state.time_buffer.store(nullptr, std::memory_order_relaxed);
    state.time.reset();
    objects.constants.Reset();
    objects.copies.Reset();
    objects.copies_size = 0;
    const std::unique_lock lock(state.mutex);
    state.destroyed.clear();
  }
  if (frame.recording) {
    kept_constants::TakeWrites();
    constants::SetCounting(frame.log);
  }
  state.frame = frame;
  internal::recording.store(frame.recording, std::memory_order_relaxed);
}

// Before the upscaler, over the camera's motion in the bridge's motion texture: the frame's moving things.
inline void Draw(ID3D11DeviceContext* context, const Target& target) {
  using internal::Record;
  auto& state = internal::state;
  auto& objects = state.objects;
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (!internal::recording.load(std::memory_order_relaxed)) return;
  const auto started = std::chrono::steady_clock::now();
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  if (objects.device != device) {
    objects = {.device = device};
    const D3D11_BUFFER_DESC pixel_constants = {.ByteWidth = 13 * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    objects.failed = !talesofarise::dlss::MakeContextState(device.Get(), &objects.private_state)
                     || FAILED(device->CreatePixelShader(__object_motion.data(), __object_motion.size(), nullptr, objects.pixel_shader.GetAddressOf()))
                     || FAILED(device->CreateBuffer(&pixel_constants, nullptr, objects.pixel_constants.GetAddressOf()));
    if (objects.failed) {
      renodx::utils::log::w("[Divinity] Object motion: its objects could not be made: the camera's motion alone.");
    }
  }

  // Meshes whose buffers are gone (another buffer may lie at the address now).
  {
    std::vector<uint64_t> destroyed;
    {
      const std::unique_lock lock(state.mutex);
      destroyed.swap(state.destroyed);
    }
    if (!destroyed.empty()) {
      const std::unordered_set<uint64_t> gone(destroyed.begin(), destroyed.end());
      std::erase_if(state.meshes, [&](const auto& entry) {
        const auto& [key, mesh] = entry;
        return std::ranges::any_of(mesh.buffers, [&](uint64_t buffer) { return gone.contains(buffer); });
      });
    }
  }
  if (objects.failed || state.now.records.empty()) return;

  // What the match knows of each draw.
  auto& now = state.now;
  std::unordered_map<ID3D11ShaderResourceView*, bool> written_views;
  // A view of a texture the game draws into.
  const auto written = [&](ID3D11ShaderResourceView* view) {
    const auto [entry, added] = written_views.try_emplace(view);
    if (added) {
      ComPtr<ID3D11Resource> resource;
      view->GetResource(resource.GetAddressOf());
      if (ComPtr<ID3D11Texture2D> plane; SUCCEEDED(resource.As(&plane))) {
        D3D11_TEXTURE2D_DESC desc = {};
        plane->GetDesc(&desc);
        entry->second = (desc.BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_UNORDERED_ACCESS)) != 0;
      }
    }
    return entry->second;
  };
  size_t meshes_asked = 0;
  uint32_t boxes_missing = 0;
  now.draws.clear();
  for (size_t index = 0; index < now.records.size(); ++index) {
    const size_t stands_as = now.stands_as[index];
    // (Its box may still be on its way from the card.)
    if (stands_as != draw_match::NOT_KNOWN && (state.last.draws[stands_as].boxed || state.last.draws[stands_as].copies)) {
      now.draws.push_back(state.last.draws[stands_as]);
      now.draws.back().stands_as = stands_as;
      continue;
    }
    const Record& record = *now.records[index];
    const internal::Program& program = *record.program;
    draw_match::Draw draw = {.mesh = record.mesh, .clock = program.clock, .copies = record.instances > 1 || (!program.matrix && !program.bones), .skinned = program.bones.has_value(), .stands_as = stands_as};
    draw_match::Mix(&draw.material, reinterpret_cast<uint64_t>(record.pixel_shader.Get()));
    for (const auto& texture : record.material_textures) {
      if (texture == nullptr) continue;
      // Two of the game's own that take turns (the exposure) are one material.
      draw_match::Mix(&draw.material, written(texture.Get()) ? 0 : reinterpret_cast<uint64_t>(texture.Get()));
    }
    for (const auto& texture : record.vertex_textures) state.counts.drawn_vertex_textures += (texture != nullptr && written(texture.Get()) ? 1 : 0);

    // Copies have no box to look for.
    std::optional<std::array<uint32_t, 2>> bones;
    const internal::Mesh* known = nullptr;
    // (Nor have rewritten streams: a new range each time would be a new mesh.)
    if (!draw.copies && !record.rewritten) {
      const auto [entry, added] = state.meshes.try_emplace(draw.mesh);
      auto& mesh = entry->second;
      if ((added || mesh.buffers.empty()) ? meshes_asked++ < internal::MESHES_A_FRAME
                                          : (mesh.step == internal::Mesh::Step::INDICES || mesh.step == internal::Mesh::Step::VERTICES)) {
        internal::ReadMesh(device.Get(), context, record, &mesh);
      }
      if (mesh.step == internal::Mesh::Step::KNOWN) {
        known = &mesh;
      } else {
        ++boxes_missing;
      }
    }
    // The bytes of a variable of this draw; empty: its buffer is shorter.
    const auto bytes_of = [&](const internal::ConstantRange& range) -> std::span<const std::byte> {
      const auto buffer = std::ranges::find(program.buffers, range.slot, &internal::ConstantRange::slot);
      if (buffer == program.buffers.end()) return {};
      return record.constants[static_cast<size_t>(buffer - program.buffers.begin())].Bytes(range.offset, range.size);
    };
    if (program.bones) {
      const uint32_t last_bone = std::max(program.bones->size / internal::BONE_BYTES, 1u) - 1;
      bones = {0, last_bone};
      if (known != nullptr) {
        bones = {std::min(known->bones[0], last_bone), std::min(known->bones[1], last_bone)};
      }
    }
    draw.identity = draw.mesh;
    draw_match::Mix(&draw.identity, draw.material);
    for (const internal::ConstantRange& buffer : program.buffers) {
      if (!program.bones || program.bones->slot != buffer.slot) {
        draw_match::Mix(&draw.identity, bytes_of(buffer));
        continue;
      }
      // Of the bones only those the mesh uses: above them lies what other characters left.
      const UINT bones_end = program.bones->offset + program.bones->size;
      draw_match::Mix(&draw.identity, bytes_of({.slot = buffer.slot, .size = program.bones->offset}));
      draw_match::Mix(&draw.identity, bytes_of({.slot = buffer.slot, .offset = program.bones->offset + ((*bones)[0] * internal::BONE_BYTES),
                                                .size = ((*bones)[1] - (*bones)[0] + 1) * internal::BONE_BYTES}));
      draw_match::Mix(&draw.identity, bytes_of({.slot = buffer.slot, .offset = bones_end, .size = std::max(buffer.size, bones_end) - bones_end}));
    }
    std::array<double, 12> matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    draw.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    if (program.matrix) {
      if (const auto bytes = bytes_of(*program.matrix); bytes.size() >= sizeof(draw.matrix)) {
        const auto identity = draw.matrix;
        std::memcpy(draw.matrix.data(), bytes.data(), sizeof(draw.matrix));
        std::ranges::copy(draw.matrix, matrix.begin());
        state.counts.identity_matrices += (draw.skinned && draw.matrix == identity ? 1 : 0);
      }
    }
    if (known != nullptr) {
      draw.boxed = true;
      draw.middle = draw_match::Moved(matrix, known->middle);
      if (program.bones) {
        std::array<double, 12> mean = {};
        const auto bytes = bytes_of(*program.bones);
        for (uint32_t bone = (*bones)[0]; bone <= (*bones)[1]; ++bone) {
          std::array<float, 12> rows = {};
          if (size_t{bone + 1} * internal::BONE_BYTES > bytes.size()) break;
          std::memcpy(rows.data(), bytes.data() + (size_t{bone} * internal::BONE_BYTES), sizeof(rows));
          for (size_t value = 0; value < rows.size(); ++value) mean[value] += double{rows[value]} / ((*bones)[1] - (*bones)[0] + 1);
        }
        draw.pose.middle = draw_match::Moved(matrix, draw_match::Moved(mean, known->middle));
        const draw_match::Vector origin = draw_match::Moved(matrix, draw_match::Moved(mean, {}));
        for (size_t axis = 0; axis < 3; ++axis) {
          draw_match::Vector unit = {};
          unit[axis] = 1.0;
          draw.pose.axes[axis] = draw_match::Moved(matrix, draw_match::Moved(mean, unit));
          for (size_t part = 0; part < 3; ++part) draw.pose.axes[axis][part] -= origin[part];
        }
      }
    }
    now.draws.push_back(draw);
  }
  now.jitter = {2.f * target.jitter[0] / static_cast<float>(state.frame.size[0]), 2.f * target.jitter[1] / static_cast<float>(state.frame.size[1])};
  now.drawn = true;
  if (!target.continued || !state.last.drawn) return;

  draw_match::Report report;
  const std::vector<draw_match::Match> matches = draw_match::Find(now.draws, state.last.draws, REACH, state.frame.log ? &report : nullptr);
  const auto matched = std::chrono::steady_clock::now();

  // The scene's depth as the recorded draws left it; without a view of it the bridge's, for the opaque pass' draws alone.
  ComPtr<ID3D11ShaderResourceView> depth;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  state.scene_depth->GetDesc(&depth_desc);
  if ((depth_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0) {
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = depth_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    switch (depth_desc.Format) {
      case DXGI_FORMAT_R24G8_TYPELESS: view_desc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
      case DXGI_FORMAT_R32G8X24_TYPELESS: view_desc.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
      case DXGI_FORMAT_R32_TYPELESS: view_desc.Format = DXGI_FORMAT_R32_FLOAT; break;
      case DXGI_FORMAT_R16_TYPELESS: view_desc.Format = DXGI_FORMAT_R16_UNORM; break;
      default: break;
    }
    device->CreateShaderResourceView(state.scene_depth.Get(), &view_desc, depth.GetAddressOf());
  }
  const bool own_depth = depth != nullptr;
  if (!own_depth) {
    depth = bridge.depth.srv;
  }

  // Each thing's constants of both frames, every upload once.
  struct Window {
    std::span<const std::byte> bytes;
    UINT first = 0;  // in constants
  };
  constexpr UINT WINDOW_BYTES = 256;  // VSSetConstantBuffers1's windows: multiples of 16 constants
  std::vector<Window> windows;
  std::unordered_map<const std::byte*, size_t> window_of;
  UINT constants_size = 0;
  const auto window = [&](const std::shared_ptr<const kept_constants::Contents>& contents, UINT begin) {
    const std::span<const std::byte> bytes = contents->Bytes().subspan(std::min<size_t>(begin, contents->Bytes().size()));
    const auto [entry, added] = window_of.try_emplace(bytes.data(), windows.size());
    if (added) {
      windows.push_back({.bytes = bytes, .first = constants_size / 16});
      constants_size += (static_cast<UINT>(bytes.size()) + WINDOW_BYTES - 1) & ~(WINDOW_BYTES - 1);
    }
    return entry->second;
  };
  struct Bound {
    UINT slot = 0;
    size_t window = 0;
  };
  struct Redraw {
    const Record* record = nullptr;
    std::vector<Bound> constants;
  };
  std::vector<Redraw> redraws;
  std::array<uint32_t, 5> motions = {};
  uint32_t refused = 0;
  double largest_distance = 0.0;
  const auto last_time = state.last.time;
  for (size_t index = 0; index < matches.size(); ++index) {
    const draw_match::Match& match = matches[index];
    ++motions[static_cast<size_t>(match.motion)];
    state.counts.cards += (match.motion == draw_match::Motion::STANDS && now.records[index]->program->turns ? 1 : 0);
    const Record& record = *now.records[index];
    // Behind a later draw the camera's motion is another thing's: its own place through the last camera [NV: dxvk-remix a437ee8
    // rtx_draw_call_tracker.cpp:335-357, a new one's last transform is this one].
    const bool camera_misses = !target.later_in_depth && !record.opaque && (match.motion == draw_match::Motion::STANDS || match.motion == draw_match::Motion::NONE);
    if (match.motion != draw_match::Motion::PAST && match.motion != draw_match::Motion::OWN && !camera_misses) continue;
    internal::Program& program = *record.program;
    const Record& past = (match.motion == draw_match::Motion::PAST ? *state.last.records[match.past] : record);
    largest_distance = std::max(largest_distance, match.distance);
    if (!std::exchange(program.tried, true)) {
      const std::vector<uint8_t> code = twattila::dxbc::MotionProgram(program.code, &program.slots);
      if (!code.empty()) {
        device->CreateVertexShader(code.data(), code.size(), nullptr, program.shader.GetAddressOf());
      }
    }
    if (program.shader == nullptr || (program.time_declared && last_time == nullptr) || (!own_depth && !record.opaque)) {
      ++refused;
      continue;
    }
    Redraw redraw = {.record = &record};
    for (const auto& slot : program.slots) {
      if (slot.now == internal::VIEW_SLOT) {
        redraw.constants.push_back({slot.now, window(record.view, 0)});
        redraw.constants.push_back({slot.before, window(state.last.view, 0)});
      } else if (slot.now == internal::TIME_SLOT) {
        redraw.constants.push_back({slot.now, window(record.time, 0)});
        redraw.constants.push_back({slot.before, window(last_time, 0)});
      } else {
        const auto buffer = static_cast<size_t>(std::ranges::find(program.buffers, slot.now, &internal::ConstantRange::slot) - program.buffers.begin());
        if (buffer == program.buffers.size()) continue;
        redraw.constants.push_back({slot.now, window(record.constants[buffer].contents, record.constants[buffer].first)});
        redraw.constants.push_back({slot.before, window(past.constants[buffer].contents, past.constants[buffer].first)});
      }
    }
    redraws.push_back(std::move(redraw));
  }

  if (!redraws.empty()) {
    ComPtr<ID3D11RenderTargetView> motion;
    D3D11_BUFFER_DESC constants_desc = {};
    if (objects.constants != nullptr) {
      objects.constants->GetDesc(&constants_desc);
    }
    bool made = SUCCEEDED(device->CreateRenderTargetView(bridge.motion.texture.Get(), nullptr, motion.GetAddressOf()));
    if (made && constants_desc.ByteWidth < constants_size) {
      constants_desc = {.ByteWidth = std::bit_ceil(constants_size), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
      made = SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, objects.constants.ReleaseAndGetAddressOf()));
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (!made || FAILED(context->Map(objects.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
      renodx::utils::log::w("[Divinity] Object motion: its target or constants could not be made: the camera's motion alone.");
      objects.failed = true;
      return;
    }
    for (const Window& kept : windows) {
      auto* place = static_cast<std::byte*>(mapped.pData) + (size_t{kept.first} * 16);
      std::memcpy(place, kept.bytes.data(), kept.bytes.size());
      std::memset(place + kept.bytes.size(), 0, ((kept.bytes.size() + WINDOW_BYTES - 1) & ~size_t{WINDOW_BYTES - 1}) - kept.bytes.size());
    }
    context->Unmap(objects.constants.Get(), 0);

    const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    std::array<float, 13 * 4> pixel_constants = {};  // motion.hlsli's: motion_times.zw, motion_jitter
    pixel_constants[34] = static_cast<float>(state.frame.size[0]);
    pixel_constants[35] = static_cast<float>(state.frame.size[1]);
    pixel_constants[44] = now.jitter[0];
    pixel_constants[45] = now.jitter[1];
    pixel_constants[46] = state.last.jitter[0];
    pixel_constants[47] = state.last.jitter[1];
    context->UpdateSubresource(objects.pixel_constants.Get(), 0, nullptr, pixel_constants.data(), 0, 0);
    context->OMSetRenderTargets(1, motion.GetAddressOf(), nullptr);
    context->PSSetShader(objects.pixel_shader.Get(), nullptr, 0);
    context->PSSetConstantBuffers(12, 1, objects.pixel_constants.GetAddressOf());
    context->PSSetShaderResources(0, 1, depth.GetAddressOf());
    // The raster of the game's own draw: its state (sides, bias, clip) without the scissor.
    std::unordered_map<ID3D11RasterizerState*, ComPtr<ID3D11RasterizerState>> rasterizers;
    for (const Redraw& redraw : redraws) {
      const Record& record = *redraw.record;
      auto [rasterizer, added] = rasterizers.try_emplace(record.rasterizer.Get());
      if (added && record.rasterizer != nullptr) {
        D3D11_RASTERIZER_DESC desc = {};
        record.rasterizer->GetDesc(&desc);
        desc.ScissorEnable = FALSE;
        desc.MultisampleEnable = FALSE;
        desc.AntialiasedLineEnable = FALSE;
        device->CreateRasterizerState(&desc, rasterizer->second.GetAddressOf());
      }
      context->RSSetState(rasterizer->second.Get());
      context->RSSetViewports(1, &record.viewport);
      context->VSSetShader(record.program->shader.Get(), nullptr, 0);
      for (const Bound& bound : redraw.constants) {
        const Window& kept = windows[bound.window];
        ID3D11Buffer* buffer = objects.constants.Get();
        const UINT count = std::min((static_cast<UINT>(kept.bytes.size()) + WINDOW_BYTES - 1) / WINDOW_BYTES * 16u, UINT{D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT});
        context1->VSSetConstantBuffers1(bound.slot, 1, &buffer, &kept.first, &count);
      }
      if (record.program->textures != 0) {
        std::array<ID3D11ShaderResourceView*, internal::VERTEX_TEXTURES> textures = {};
        std::array<ID3D11SamplerState*, internal::VERTEX_TEXTURES> samplers = {};
        std::ranges::transform(record.vertex_textures, textures.begin(), [](const auto& texture) { return texture.Get(); });
        std::ranges::transform(record.vertex_samplers, samplers.begin(), [](const auto& sampler) { return sampler.Get(); });
        context->VSSetShaderResources(0, internal::VERTEX_TEXTURES, textures.data());
        context->VSSetSamplers(0, internal::VERTEX_TEXTURES, samplers.data());
      }
      std::array<ID3D11Buffer*, internal::STREAMS> streams = {};
      std::ranges::transform(record.streams, streams.begin(), [](const auto& stream) { return stream.Get(); });
      context->IASetInputLayout(record.input_layout.Get());
      context->IASetPrimitiveTopology(record.topology);
      context->IASetVertexBuffers(0, internal::STREAMS, streams.data(), record.strides.data(), record.offsets.data());
      if (record.indices != nullptr) {
        context->IASetIndexBuffer(record.indices.Get(), record.index_format, record.index_offset);
        context->DrawIndexedInstanced(record.count, record.instances, record.first, record.base_vertex, record.first_instance);
      } else {
        context->DrawInstanced(record.count, record.instances, record.first, record.first_instance);
      }
    }
  }
  if (!state.frame.log) return;

  // Trace One Frame: this frame's draws, uploads and match.
  const auto milliseconds = [](auto time) { return std::chrono::duration<double, std::milli>(time).count(); };
  const internal::Counts& counts = state.counts;
  const kept_constants::Writes writes = kept_constants::TakeWrites();
  std::ranges::sort(report.beyond_reach);
  std::string beyond;
  for (size_t index = 0; index < std::min<size_t>(report.beyond_reach.size(), 3); ++index) beyond += std::format(" {:.2f}", report.beyond_reach[index]);
  renodx::utils::log::i(std::format(
      "[Divinity] Object motion: {} opaque ({} known at the draw) and {} later draws kept; left out: {} another view, {} constants not seen, {} no room, {} deferred. "
      "{} draws from rewritten buffers ({} KB). Constants written by {} discard maps, {} other maps, {} updates, {} partial ones.",
      counts.opaque, counts.known_at_draw, counts.forward, counts.other_view, counts.no_constants, counts.no_room, counts.deferred, counts.rewritten,
      state.copies_used / 1024, writes.discard_maps, writes.other_maps, writes.updates, writes.partial_updates));
  renodx::utils::log::i(std::format(
      "[Divinity] Object motion: {} twins, {} stand, {} new, {} found ({} doubtful, largest way {:.3f}, nearest beyond {}:{}), {} by the time alone; "
      "{} drawn, {} refused; {} standing cards, {} drawn-into vertex textures, {} skinned with an identity matrix; {} boxes not read; largest group {}; depth {}; {} KB of constants; "
      "record {:.2f} ms, match {:.2f} ms, draw {:.2f} ms.",
      motions[0], motions[1], motions[2], motions[3], report.doubtful, largest_distance, REACH, beyond, motions[4], redraws.size(), refused,
      counts.cards, counts.drawn_vertex_textures, counts.identity_matrices, boxes_missing, report.largest_group, own_depth ? "the game's" : "the bridge's", constants_size / 1024,
      milliseconds(counts.record_time), milliseconds(matched - started), milliseconds(std::chrono::steady_clock::now() - matched)));
}

// The game's device is going away.
inline void OnDestroyDevice(ID3D11Device* device) {
  auto& state = internal::state;
  if (state.objects.device != nullptr && state.objects.device.Get() != device) return;
  state.now = {};
  state.last = {};
  state.meshes.clear();
  state.bound_depth.Reset();
  state.scene_depth.Reset();
  state.view_buffer = nullptr;
  state.view.reset();
  state.time_buffer.store(nullptr, std::memory_order_relaxed);
  state.time.reset();
  state.context.Reset();
  state.objects = {};
  const std::unique_lock lock(state.mutex);
  state.destroyed.clear();
  // The doubled programs are the old device's: made again at their next moving draw.
  for (auto& [pipeline, program] : state.programs) {
    program->shader.Reset();
    program->tried = false;
  }
}

// The page's row (graphics_page.hpp places it: has_object_motion), after AppendAa.
inline void AppendRow(std::vector<renodx::utils::settings::Setting*>* settings, twattila::feature_settings::AaSliders* sliders) {
  settings->push_back(new renodx::utils::settings::Setting{
      .key = "AntiAliasingObjectMotion",
      .binding = &sliders->object_motion,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 1.f,
      .label = "Object Motion Vectors",
      .section = twattila::feature_settings::AA_SECTION,
      .labels = {"Off", "On"},
      .is_enabled = [sliders] { return twattila::feature_settings::Upscaling(*sliders); },
  });
}
inline constexpr const char* TOOLTIP =
    "Characters, trees and other moving things tell DLSS how they move, so they stay sharp.\n"
    "Off: a little faster, moving things can smear.";

// Before every other hook that holds a mapped constant buffer's pointer: Keep's room is handed out first.
inline void Install() {
  constants::log_tag = "[Divinity constants]";
  constants::Use(DLL_PROCESS_ATTACH);
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindTargets);
  reshade::register_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindTargets);
  reshade::unregister_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  constants::Use(DLL_PROCESS_DETACH);
}

}  // namespace divinity::object_motion
