/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "../../utils/data.hpp"
#include "../../utils/device_proxy.hpp"
#include "../../utils/state.hpp"
#include "../twattila/rt_core.hpp"
#include "./bridge.hpp"
#include "./cut_out_shaders.h"
#include "./replay_shaders.h"

// R.U.S.E.'s draw replay (tools/nontw/ruse/plan.md 10b A1, A3, A4): the game's scene draws again on the DX11 proxy's
// device, each through its vertex shader transpiled to vs_5_0 (replay_shaders.h), the clip positions streamed out:
// the geometry ray tracing needs (A5 gives it to rt_core). A1: every buffer the game fills (map / unmap) mirrored on the
// CPU and uploaded to a D3D11 buffer the first time a replayed draw reads it after a change. A3: the game's vertex
// declarations as D3D11 input layouts, one per declaration and shader, the integer formats ReShade reports read
// normalized and scaled back (the shaders' cbuffer b1). A4: each scene draw recorded (shader, declaration, streams,
// indices, the vertex constants it reads), replayed at the game's present into one stream output buffer. A rigid draw
// seen at its place in an earlier frame (its placement) isn't replayed again: about 1,800 of the B0 trace's 2,200 scene
// draws a frame (tools/nontw/ruse/scripts/ru_trace_static.py), so a frame replays its skinned and moved draws alone.
// R-2689: a draw the game alpha-tests (leaves, fences, nets) goes to the rays with its mask, copied whole from its D3D9 texture
// (FindCutOut, CopyMasks).
namespace ruse::replay {

using Microsoft::WRL::ComPtr;

constexpr UINT STREAM_OUTPUT_BYTES = 64u << 20;  // 4 M clip positions a frame
constexpr UINT STREAMS = 4;
// A placement's model is the camera pass's inverse view-projection (0x88292FC6's c4-c7) x the draw's camera rows: that float
// inverse at world coordinates near 2e6 is a few units off, differently as the camera moves, so a placement keeps its
// place while its translation stays within PLACE_TOLERANCE world units; unseen for PLACE_RELEASE_FRAMES it is forgotten
// [OURS: the game names no object, its draws are told apart by where they are].
constexpr double PLACE_TOLERANCE = 32.0;
constexpr uint64_t PLACE_RELEASE_FRAMES = 600;
// A rigid draw at its placement this many frames since it was made is still: a static mesh for ray tracing (CaptureScene);
// before, and a draw that moves on more than PLACE_TOLERANCE in that time (2 units a frame), it is captured as drawn.
constexpr uint64_t PLACE_STILL_FRAMES = 16;
// The ground pre-pass's vertex shader: its 32 patches are the terrain; the main pass draws it again layer by layer
// (300-odd draws in the same vertex declaration on the B0 trace, each a part of the patches), so those stay out (Record).
constexpr uint32_t GROUND_SHADER = 0xF01502EA;
constexpr uint32_t TERRAIN_SHADER = 0xF28418A2;  // the main pass's terrain

struct Placement {
  std::array<double, 3> translation = {};
  uint64_t frame = 0;        // the last frame a draw had it
  uint64_t made_frame = 0;   // the frame it was made
  uint64_t scene_key = 0;    // ray tracing's key for its static capture (0: none yet)
  // Never reused (0: none): its static capture's first instance, which rt_core's keys hold (both its short and its full
  // one), so one mesh at two places, at a new place or with its buffer written again is a new static mesh.
  uint32_t serial = 0;
  bool unusable = false;  // CaptureScene skipped it (a strip, no layout, an unmirrored buffer): not tried again
  uint64_t look = 0;      // what stands there: a cut-out's version, mask and cut-off (Replay); 0: solid
  uint32_t object = 0;    // the draw at this place whatever its look: the serial of its first placement (SceneShader::mesh)
};

struct Mirror {
  std::vector<uint8_t> bytes;
  uint64_t written = 0;   // its last unmap's number (State::writes): never another buffer's at the same handle
  uint64_t uploaded = 0;  // the one `buffer` holds
  ComPtr<ID3D11Buffer> buffer;
};

struct Mapping {
  uint64_t offset = 0;
  uint64_t size = 0;
  void* data = nullptr;
};

struct Element {
  std::string semantic;
  uint32_t semantic_index = 0;
  uint32_t stream = 0;
  uint32_t offset = 0;
  reshade::api::format format = reshade::api::format::unknown;
};

// A vertex declaration; `serial` tells a declaration made again at a freed handle from the one before.
struct Declaration {
  std::vector<Element> elements;
  uint64_t serial = 0;
};

struct Layout {
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> conversion;  // b1: input_scale[16], input_bias[16]
  uint32_t streams = 0;             // the streams its elements read (bits)
  uint64_t serial = 0;
  bool usable = false;
};

// A mask's place in its texture, in 1/256: corner, then width - 1 and height - 1 (the game's TEXCOORD1 as it is).
constexpr std::array<uint8_t, 4> WHOLE_SHEET = {0, 0, 255, 255};

// A cut-out's mask: level 0's alpha of a D3D9 texture, or of one cell of it, at its own size in a D3D11 texture [NV: dxvk-remix
// bake_opacity_micromap.comp.slang:137-140 reads the texture itself, level 0]. A texture the game fills again or destroys loses its
// entry in State::masks; the next draw makes a new mask with a new serial and a new texture (rt_core knows one by its address).
// The render thread's, as all of the replay's: the game's device isn't made for several threads (BehaviorFlags 0x52).
// Its room: 5.6 MB for a 2048 x 2048 texture with its mips, and as much for the helper's copy.
struct Mask {
  uint32_t serial = 0;  // never reused
  std::array<uint8_t, 4> cell = WHOLE_SHEET;
  std::array<UINT, 2> size = {};
  ComPtr<IDirect3DTexture9> source;        // held until it is copied
  bridge::SharedTexture packed;            // on its way (CopyMasks to UnpackMasks)
  ComPtr<ID3D11ShaderResourceView> view;  // null: no copy, its draws stay solid
};

// The cells the corners of a draw's triangles name (TEXCOORD1).
struct Cells {
  enum class Kind : uint8_t { MIXED, ONE_A_TRIANGLE, ONE };
  Kind kind = Kind::MIXED;
  std::array<uint8_t, 4> cell = WHOLE_SHEET;  // ONE's
};

// The masks' cut-offs (SceneShader::mask_limit points into them): the alpha test's by its reference, and the pixel shaders' own test.
inline const std::array<twattila::rt_scene::MaskLimit, 256> ALPHA_LIMITS = [] {
  std::array<twattila::rt_scene::MaskLimit, 256> limits;
  for (size_t reference = 0; reference < limits.size(); ++reference) {
    limits[reference] = twattila::rt_scene::LimitAt(static_cast<float>(reference) / 255.f);
  }
  return limits;
}();
inline const twattila::rt_scene::MaskLimit OWN_TEST_LIMIT = twattila::rt_scene::LimitAt(0.1f);

struct Draw {
  const ReplayShader* shader = nullptr;
  uint32_t pixel_shader = 0;  // its hash (rays)
  uint64_t declaration = 0;
  std::array<uint64_t, STREAMS> streams = {};
  std::array<uint32_t, STREAMS> offsets = {};
  std::array<uint32_t, STREAMS> strides = {};
  uint64_t index_buffer = 0;
  uint32_t index_offset = 0;
  uint32_t index_size = 2;
  uint32_t index_count = 0;
  uint32_t first_index = 0;
  int32_t vertex_offset = 0;
  uint32_t topology = 4;  // reshade::api::primitive_topology (= D3D11's for lists and strips)
  size_t constants = 0;   // into State::constants, `shader->registers` x 4 floats
  // Its placement (State::placements[place_key][place_index]; place_key 0: none, replayed every frame) and whether an
  // earlier frame had it there already.
  uint64_t place_key = 0;
  uint32_t place_index = 0;
  bool placed = false;
  bool skinned = false;  // bone inputs (BLENDINDICES): never placed, its own capture each frame
  // Cut out as its picture is (null: solid): its vertex shader's version with the mask's UV, the mask, its cut-off and its sampler's
  // addressing (FindCutOut).
  const CutOutShader* cut_out = nullptr;
  std::shared_ptr<Mask> mask;
  const twattila::rt_scene::MaskLimit* limit = nullptr;
  std::array<DWORD, 2> address = {};
};

// The replay shader `draw` is captured with.
inline const ReplayShader& Version(const Draw& draw) { return (draw.cut_out != nullptr) ? draw.cut_out->replay : *draw.shader; }

// Why recorded draws were not replayed (logged with Trace One Frame).
struct Counts {
  uint32_t recorded = 0;
  uint32_t placed = 0;
  uint32_t replayed = 0;
  uint32_t no_shader = 0;
  uint32_t screen_quads = 0;
  uint32_t no_layout = 0;
  uint32_t no_buffer = 0;
  uint32_t fan = 0;
  uint32_t ground_layers = 0;
  uint32_t see_through = 0;
  uint32_t cut_outs = 0;
  uint32_t solid_masks = 0;  // alpha-tested, yet solid in the rays (FindCutOut, CaptureScene)
};

struct State {
  bool enabled = false;  // the Scene Replay row (restart)
  bool rays = false;     // ray_tracing.hpp's row (restart): the draws go to the next frame's trace (CaptureScene)
  // This frame's draws recorded (with the rays only for a try that takes them: addon.cpp sets it at each present), and
  // whether `previous` holds a frame recorded from its start (the next trace's scene whole).
  bool recording = true;
  bool previous_whole = false;
  bool log_next = false;
  bool log_capture = false;
  renodx::utils::data::ParallelNodeHashMap<uint64_t, Mirror, std::shared_mutex> mirrors;
  renodx::utils::data::ParallelFlatHashMap<uint64_t, Mapping, std::shared_mutex> mappings;
  renodx::utils::data::ParallelNodeHashMap<uint64_t, Declaration, std::shared_mutex> declarations;
  std::atomic<uint64_t> declarations_made = 0;
  std::atomic<uint64_t> writes = 0;  // the game's buffer writes so far, all buffers (Mirror::written)
  // The render thread's: the bound declaration, streams, indices and topology.
  uint64_t declaration = 0;
  std::array<uint64_t, STREAMS> streams = {};
  std::array<uint32_t, STREAMS> offsets = {};
  std::array<uint32_t, STREAMS> strides = {};
  uint64_t index_buffer = 0;
  uint32_t index_offset = 0;
  uint32_t index_size = 2;
  uint32_t topology = 4;
  // The game's render states, at D3D9's defaults until it sets them (Record leaves out what isn't solid).
  bool blended = false;
  bool depth_tested = true;
  bool depth_written = true;
  uint32_t color_mask = 0xF;
  bool alpha_tested = false;
  uint32_t alpha_reference = 0;
  reshade::api::compare_op alpha_function = reshade::api::compare_op::always;
  uint64_t ground_declaration = 0;  // this frame's ground pre-pass's (0: not drawn yet)
  std::vector<Draw> draws;
  std::vector<float> constants;
  Counts counts;
  uint64_t frame = 0;
  std::unordered_map<uint64_t, std::vector<Placement>> placements;
  uint32_t serials = 0;
  // The last frame's draws, constants and inverse view-projection, for this frame's trace (rays).
  std::vector<Draw> previous;
  std::vector<float> previous_constants;
  std::array<float, 16> previous_inverse = {};
  bool previous_valid = false;
  Counts previous_counts;  // `previous`'s, for the trace line
  // The cut-outs' masks by their D3D9 texture's handle, those not copied yet, and the cells of each mesh (GetCells).
  renodx::utils::data::ParallelNodeHashMap<uint64_t, std::vector<std::shared_ptr<Mask>>, std::shared_mutex> masks;
  std::vector<std::shared_ptr<Mask>> new_masks;
  uint32_t mask_serials = 0;
  std::unordered_map<uint64_t, Cells> cells;
  std::unordered_set<uint64_t> solid_logged;  // the lines about solid cut-outs, each said once (NoteSolid; 0: a failed copy)
  ComPtr<IDirect3DPixelShader9> mask_copy;
  ComPtr<ID3D11ComputeShader> mask_unpack;
  std::map<std::array<DWORD, 2>, ComPtr<ID3D11SamplerState>> samplers;  // by the addressing
  // The proxy's objects (made on the first replay).
  std::unordered_map<uint32_t, std::pair<ComPtr<ID3D11VertexShader>, ComPtr<ID3D11GeometryShader>>> shaders;
  std::map<std::pair<uint64_t, uint32_t>, Layout> layouts;  // by declaration and shader hash
  ComPtr<ID3D11Buffer> game_constants;  // b0: c0-c255
  ComPtr<ID3D11Buffer> positions;      // the stream output
  ComPtr<ID3D11Query> statistics;
  ComPtr<ID3D11DepthStencilView> capture_depth;    // bound for rt_core's test of the main view (nothing drawn into it)
  std::array<UINT, 2> capture_size = {};           // capture_depth's: the helper's
};
inline State state;

// A1: the game's writes (map_buffer_region fires after Lock with its pointer, unmap before Unlock); the D3D9 device's
// alone (none of the proxy's or another D3D11 device's resources in the mirrors).
inline void OnMapBuffer(reshade::api::device* device, reshade::api::resource resource, uint64_t offset, uint64_t size,
                        reshade::api::map_access access, void** data) {
  if (device->get_api() != reshade::api::device_api::d3d9 || access == reshade::api::map_access::read_only || data == nullptr
      || *data == nullptr) {
    return;
  }
  state.mappings.insert_or_assign(resource.handle, Mapping{.offset = offset, .size = size, .data = *data});
}

inline void OnUnmapBuffer(reshade::api::device* device, reshade::api::resource resource) {
  if (device->get_api() != reshade::api::device_api::d3d9) return;
  Mapping mapping;
  if (!state.mappings.erase_if(resource.handle, [&](const auto& entry) {
        const auto& [handle, written] = entry;
        mapping = written;
        return true;
      })) {
    return;
  }
  const uint64_t buffer_size = device->get_resource_desc(resource).buffer.size;
  const uint64_t size = (mapping.size == 0 || mapping.size == UINT64_MAX) ? (buffer_size - mapping.offset) : mapping.size;
  if (mapping.offset + size > buffer_size) return;
  const auto write = [&](Mirror* mirror) {
    mirror->bytes.resize(buffer_size);
    std::memcpy(mirror->bytes.data() + mapping.offset, mapping.data, size);
    mirror->written = ++state.writes;
  };
  state.mirrors.lazy_emplace_l(
      resource.handle,
      [&](auto& entry) {
        auto& [handle, mirror] = entry;
        write(&mirror);
      },
      [&](const auto& constructor) {
        Mirror mirror;
        write(&mirror);
        constructor(resource.handle, std::move(mirror));
      });
}

// Tells a buffer's content: the number of the game's last write to it (0: none).
inline uint64_t Written(uint64_t handle) {
  uint64_t count = 0;
  state.mirrors.if_contains(handle, [&](const auto& entry) {
    const auto& [key, mirror] = entry;
    count = mirror.written;
  });
  return count;
}

// A texture the game fills again or destroys: its masks are another picture's now. They go outside the map's lock: a mask not copied
// yet can hold the last reference of the game's texture, whose end comes back through OnDestroyResource, which locks this map.
inline void ForgetMasks(uint64_t texture) {
  std::vector<std::shared_ptr<Mask>> released;
  state.masks.erase_if(texture, [&](auto& entry) {
    auto& [handle, masks] = entry;
    released = std::move(masks);
    return true;
  });
}

// UpdateTexture; UpdateSurface and StretchRect. Both before the write: a mask made after it is copied from the new content.
inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource dest) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d9) {
    ForgetMasks(dest.handle);
  }
  return false;
}
inline bool OnCopyTextureRegion(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t, const reshade::api::subresource_box*,
                                reshade::api::resource dest, uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  return OnCopyResource(cmd_list, source, dest);
}

// Every mask gone: at either device's end and at a D3D9 Reset. What is recorded stays solid this once.
inline void ReleaseMasks() {
  std::vector<std::shared_ptr<Mask>> released = std::exchange(state.new_masks, {});  // let go at the end, outside the map's lock (ForgetMasks)
  state.masks.for_each_m([&](auto& entry) {
    auto& [handle, masks] = entry;
    std::ranges::move(masks, std::back_inserter(released));
  });
  state.masks.clear();
  for (std::vector<Draw>* const draws : {&state.draws, &state.previous}) {
    for (Draw& draw : *draws) {
      if (draw.cut_out == nullptr) continue;
      draw.cut_out = nullptr;
      released.push_back(std::exchange(draw.mask, nullptr));
    }
  }
  state.mask_copy.Reset();
}

inline void OnDestroyResource(reshade::api::device* device, reshade::api::resource resource) {
  if (device->get_api() != reshade::api::device_api::d3d9) return;
  state.mirrors.erase(resource.handle);
  state.mappings.erase(resource.handle);
  ForgetMasks(resource.handle);
}

// A3: the game's vertex declarations (ReShade's input_layout subobjects), their semantics copied.
inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d9) return;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::input_layout) continue;
    const auto* elements = static_cast<const reshade::api::input_element*>(subobjects[index].data);
    std::vector<Element> copied;
    for (uint32_t element = 0; element < subobjects[index].count; ++element) {
      copied.push_back({
          .semantic = (elements[element].semantic != nullptr) ? elements[element].semantic : "",
          .semantic_index = elements[element].semantic_index,
          .stream = elements[element].buffer_binding,
          .offset = elements[element].offset,
          .format = elements[element].format,
      });
    }
    state.declarations.insert_or_assign(pipeline.handle, Declaration{.elements = std::move(copied), .serial = ++state.declarations_made});
  }
}

inline void OnDestroyPipeline(reshade::api::device* device, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d9) return;
  state.declarations.erase(pipeline.handle);
}

inline void OnBindPipeline(reshade::api::command_list* cmd_list, reshade::api::pipeline_stage stages, reshade::api::pipeline pipeline) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  if ((stages & reshade::api::pipeline_stage::input_assembler) == reshade::api::pipeline_stage::input_assembler) {
    state.declaration = pipeline.handle;
  }
}

inline void OnBindVertexBuffers(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count, const reshade::api::resource* buffers,
                                const uint64_t* offsets, const uint32_t* strides) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  for (uint32_t index = 0; index < count && first + index < STREAMS; ++index) {
    state.streams[first + index] = buffers[index].handle;
    state.offsets[first + index] = static_cast<uint32_t>(offsets[index]);
    state.strides[first + index] = strides[index];
  }
}

inline void OnBindIndexBuffer(reshade::api::command_list* cmd_list, reshade::api::resource buffer, uint64_t offset, uint32_t index_size) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  state.index_buffer = buffer.handle;
  state.index_offset = static_cast<uint32_t>(offset);
  state.index_size = index_size;
}

inline void OnBindPipelineStates(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::dynamic_state* states,
                                 const uint32_t* values) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  for (uint32_t index = 0; index < count; ++index) {
    switch (states[index]) {
      case reshade::api::dynamic_state::primitive_topology:       state.topology = values[index]; break;
      case reshade::api::dynamic_state::blend_enable:             state.blended = values[index] != 0; break;
      case reshade::api::dynamic_state::depth_enable:             state.depth_tested = values[index] != 0; break;
      case reshade::api::dynamic_state::depth_write_mask:         state.depth_written = values[index] != 0; break;
      case reshade::api::dynamic_state::render_target_write_mask: state.color_mask = values[index]; break;
      case reshade::api::dynamic_state::alpha_test_enable:        state.alpha_tested = values[index] != 0; break;
      case reshade::api::dynamic_state::alpha_reference_value:    state.alpha_reference = values[index] & 0xFF; break;
      case reshade::api::dynamic_state::alpha_func:               state.alpha_function = static_cast<reshade::api::compare_op>(values[index]); break;
      default:                                                    break;
    }
  }
}

// The cells `draw`'s triangles name, read in the mirrors once a mesh. MIXED too for a format not known here, a buffer the game never
// wrote or a corner outside it.
inline Cells GetCells(const Draw& draw) {
  Element element;
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
  state.declarations.if_contains(draw.declaration, [&](const auto& entry) {
    const auto& [handle, declared] = entry;
    mix(declared.serial);
    const auto found =
        std::ranges::find_if(declared.elements, [](const Element& listed) { return listed.semantic == "TEXCOORD" && listed.semantic_index == 1; });
    if (found != declared.elements.end()) {
      element = *found;
    }
  });
  const bool swapped = element.format == reshade::api::format::b8g8r8a8_unorm;  // D3DCOLOR; else UBYTE4N
  if ((element.format != reshade::api::format::r8g8b8a8_unorm && !swapped) || element.stream >= STREAMS || draw.index_size > sizeof(uint32_t)) return {};
  const uint64_t vertices = draw.streams[element.stream];
  const uint32_t stride = draw.strides[element.stream];
  const uint32_t offset = draw.offsets[element.stream];
  for (const uint64_t value : {vertices, Written(vertices), (uint64_t{stride} << 32) | offset, draw.index_buffer, Written(draw.index_buffer),
                               (uint64_t{draw.index_offset} << 32) | draw.index_size, (uint64_t{draw.index_count} << 32) | draw.first_index,
                               uint64_t{static_cast<uint32_t>(draw.vertex_offset)}}) {
    mix(value);
  }
  const auto [entry, added] = state.cells.try_emplace(key);
  Cells& cells = entry->second;
  if (!added) return cells;
  // The indices first: never one mirror's lock inside another's.
  std::vector<uint32_t> indices;
  state.mirrors.if_contains(draw.index_buffer, [&](const auto& mirrored) {
    const auto& [handle, mirror] = mirrored;
    const size_t begin = draw.index_offset + (size_t{draw.first_index} * draw.index_size);
    if (begin + (size_t{draw.index_count} * draw.index_size) > mirror.bytes.size()) return;
    indices.resize(draw.index_count);
    for (size_t index = 0; index < indices.size(); ++index) {
      std::memcpy(&indices[index], mirror.bytes.data() + begin + (index * draw.index_size), draw.index_size);
    }
  });
  if (indices.empty()) return cells;
  state.mirrors.if_contains(vertices, [&](const auto& mirrored) {
    const auto& [handle, mirror] = mirrored;
    std::array<uint8_t, 4> first = {};
    std::array<uint8_t, 4> triangle = {};
    bool one = true;
    for (size_t index = 0; index < indices.size(); ++index) {
      const int64_t at = offset + element.offset + ((int64_t{indices[index]} + draw.vertex_offset) * stride);
      std::array<uint8_t, 4> corner = {};
      if (at < 0 || at + static_cast<int64_t>(corner.size()) > static_cast<int64_t>(mirror.bytes.size())) return;
      std::memcpy(corner.data(), mirror.bytes.data() + at, corner.size());
      if (index == 0) {
        first = corner;
      }
      if (index % 3 == 0) {
        triangle = corner;
      }
      if (corner != triangle) return;
      one = one && corner == first;
    }
    if (swapped) {
      std::swap(first[0], first[2]);
    }
    cells = {.kind = (one ? Cells::Kind::ONE : Cells::Kind::ONE_A_TRIANGLE), .cell = first};
  });
  return cells;
}

// A cut-out that goes solid into the rays, counted and said once a pair of shaders and reason.
// [OURS OP-120: Remix reads every fixed-function draw; a shader whose alpha nobody follows has no NVIDIA form, so it stays as it was.]
inline void NoteSolid(const Draw& draw, std::string_view why, uint32_t* count) {
  ++*count;
  if (!state.solid_logged.insert(((uint64_t{draw.shader->hash} << 32) | draw.pixel_shader) ^ std::hash<std::string_view>{}(why)).second) return;
  reshade::log::message(reshade::log::level::info,
                        std::format("[R.U.S.E.] Ray tracing: a cut-out stays solid in the rays (vs {:08X}, ps {:08X}): {}", draw.shader->hash,
                                    draw.pixel_shader, why)
                            .c_str());
}

// The mask of `texture`'s `cell`, made when a draw first asks for it and copied at the next try (CopyMasks); null: no 2D texture.
inline std::shared_ptr<Mask> GetMask(uint64_t texture, const std::array<uint8_t, 4>& cell) {
  std::shared_ptr<Mask> mask;
  state.masks.if_contains(texture, [&](const auto& entry) {
    const auto& [handle, masks] = entry;
    const auto found = std::ranges::find_if(masks, [&](const std::shared_ptr<Mask>& made) { return made->cell == cell; });
    if (found != masks.end()) {
      mask = *found;
    }
  });
  if (mask != nullptr) return mask;
  ComPtr<IDirect3DTexture9> source;
  if (texture == 0 || FAILED(reinterpret_cast<IDirect3DBaseTexture9*>(texture)->QueryInterface(IID_PPV_ARGS(source.GetAddressOf())))) return nullptr;
  mask = std::make_shared<Mask>(Mask{.serial = ++state.mask_serials, .cell = cell, .source = std::move(source)});
  state.masks.lazy_emplace_l(
      texture,
      [&](auto& entry) {
        auto& [handle, masks] = entry;
        masks.push_back(mask);
      },
      [&](const auto& constructor) { constructor(texture, std::vector{mask}); });
  state.new_masks.push_back(mask);
  return mask;
}

// `draw` cut out as its picture is: the camera draw's own alpha test with the alpha its pixel shader writes (CUT_OUT_PIXEL_SHADERS), one
// cut-off for every ray. Solid where a part of it can't be had, with a line in ReShade.log. False: the test drops all of it, so it isn't
// in the picture.
// [NV: dxvk-remix src/d3d9/d3d9_rtx.cpp:571-577, src/d3d9/d3d9_rtx_utils.cpp:168-170, src/dxvk/rtx_render/rtx_instance_manager.cpp:838-869;
// the factor stands for its texture factor (bake_opacity_micromap.comp.slang:120-123). OP-120 (cut_out_shaders.h): Remix takes the first
// texture's alpha whatever the shader does with it, here the team's colour in 2A6BD488 and a cube map in 112 shaders.]
inline bool FindCutOut(Draw* draw) {
  if (!state.alpha_tested || state.alpha_function == reshade::api::compare_op::always) return true;
  const auto pixels = std::ranges::lower_bound(CUT_OUT_PIXEL_SHADERS, draw->pixel_shader, {}, &CutOutPixelShader::hash);
  if (pixels == CUT_OUT_PIXEL_SHADERS.end() || pixels->hash != draw->pixel_shader) return true;
  const auto solid = [&](std::string_view why) {
    NoteSolid(*draw, why, &state.counts.solid_masks);
    return true;
  };
  if (state.alpha_function != reshade::api::compare_op::greater_equal) return solid("its alpha test is another one than >=");
  if (state.alpha_reference == 0) return true;
  if (pixels->slot == CutOutPixelShader::UNFOLLOWED) return solid("its alpha isn't followed");
  const float factor = (pixels->factor < 0) ? 1.f : bridge::state.pixel_registers[(static_cast<size_t>(pixels->factor) * 4) + 3];
  const auto reference = static_cast<float>(state.alpha_reference);
  if (!(factor * 255.f >= reference)) return false;
  const auto vertices = std::ranges::lower_bound(CUT_OUT_SHADERS, draw->shader->hash, {}, &CutOutShader::game_hash);
  if (vertices == CUT_OUT_SHADERS.end() || vertices->game_hash != draw->shader->hash || vertices->uv != pixels->uv) {
    return solid("no version with its mask's UV");
  }
  // A wrapped tile's mask is its cell alone, a texture the sampler and the micromap's bake repeat as the shader's frac does.
  // [OURS OP-120: the UV is wrapped at each pixel, which no UV a vertex gives.]
  std::array<uint8_t, 4> cell = WHOLE_SHEET;
  if (vertices->uv == MaskUv::CELL_WRAPPED && vertices->cell) {
    const Cells cells = GetCells(*draw);
    if (cells.kind != Cells::Kind::ONE) return solid("its tiles are of more than one cell");
    cell = cells.cell;
  }
  draw->mask = GetMask((pixels->slot == 0) ? bridge::state.pixel_texture_0 : bridge::state.pixel_texture_1, cell);
  if (draw->mask == nullptr) return solid("no mask bound");
  draw->cut_out = &*vertices;
  draw->limit = pixels->own_test ? &OWN_TEST_LIMIT : &ALPHA_LIMITS[std::min<size_t>(static_cast<size_t>(std::ceil(reference / factor)), 255)];
  if (vertices->uv == MaskUv::CELL_WRAPPED) {
    draw->address = {D3DTADDRESS_WRAP, D3DTADDRESS_WRAP};
  } else {
    draw->address = bridge::state.sampler_address[pixels->slot];
  }
  ++state.counts.cut_outs;
  return true;
}

// A4: a scene draw (the bridge's test: back-buffer-sized target, an INTZ depth) recorded with what it reads; `shader`: its
// vertex shader's row in SHADERS (null: none); `pixel_shader`: its hash, for the rays' cut-outs.
inline void Record(const ReplayShader* shader, uint32_t pixel_shader, uint32_t index_count, uint32_t first_index, int32_t vertex_offset) {
  if (!state.recording) return;
  ++state.counts.recorded;
  if (shader == nullptr) {
    ++state.counts.no_shader;
    return;
  }
  // No camera in its vertex constants: a screen pass's quad (the camera pass's VS 0xF3556541, a scene draw with the game's
  // AA off: run_rn2_rt_084045's frame trace) or a flat projection, nothing CaptureScene can move into this frame's camera.
  if (shader->clip < 0) {
    ++state.counts.screen_quads;
    return;
  }
  if (shader->hash == GROUND_SHADER) {
    state.ground_declaration = state.declaration;
  } else if (state.ground_declaration != 0 && state.declaration == state.ground_declaration) {
    ++state.counts.ground_layers;
    return;
  }
  // See-through draws, not solid in the rays: blended (water, shores, smoke, propellers, the forests' sprites, whose cards
  // turn with the camera: 483 of the trace's 1,806), without depth (the sky dome, the map's lines and text) or colour.
  // The game's shadow maps keep the shadows of those that cast one (Rays Replace Shadow Maps on: the forests' only).
  // The trace's blended terrain (0x801A516E, 192 draws) is a ground layer above: each inside one of the pre-pass's patches
  // (the same vertices and indices).
  if (state.blended || !state.depth_tested || !state.depth_written || state.color_mask == 0) {
    ++state.counts.see_through;
    return;
  }
  Draw draw = {
      .shader = shader,
      .pixel_shader = pixel_shader,
      .declaration = state.declaration,
      .streams = state.streams,
      .offsets = state.offsets,
      .strides = state.strides,
      .index_buffer = state.index_buffer,
      .index_offset = state.index_offset,
      .index_size = state.index_size,
      .index_count = index_count,
      .first_index = first_index,
      .vertex_offset = vertex_offset,
      .topology = state.topology,
      .constants = state.constants.size(),
  };
  if (state.rays && !FindCutOut(&draw)) {
    ++state.counts.see_through;
    return;
  }
  // The version's own constants: a cut-out's UV reads more of them than its clip position.
  const auto& game = bridge::state.vertex_constants;
  state.constants.insert(state.constants.end(), game.begin(), game.begin() + (Version(draw).registers * 4));
  state.draws.push_back(std::move(draw));
}

// The declaration's elements for `shader`'s inputs as a D3D11 input layout and b1's conversions (made once a pair).
inline Layout* GetLayout(ID3D11Device* device, const Draw& draw, const ReplayShader& shader) {
  Declaration declaration;
  state.declarations.if_contains(draw.declaration, [&](const auto& entry) {
    const auto& [handle, declared] = entry;
    declaration = declared;
  });
  Layout& made = state.layouts[{draw.declaration, shader.hash}];
  if (made.serial == declaration.serial && made.serial != 0) return &made;
  made = {.serial = declaration.serial};
  const std::vector<Element>& elements = declaration.elements;
  std::array<std::array<float, 4>, 32> conversion = {};
  for (auto& scale : std::span(conversion).first(16)) scale = {1.f, 1.f, 1.f, 1.f};
  std::vector<D3D11_INPUT_ELEMENT_DESC> descs;
  const auto shader_inputs = std::span(shader.inputs).first(shader.input_count);
  for (const auto& element : elements) {
    const auto input = std::ranges::find_if(shader_inputs, [&](const ShaderInput& shader_input) {
      return element.semantic == shader_input.semantic && element.semantic_index == shader_input.semantic_index;
    });
    if (input == shader_inputs.end()) continue;
    auto format = static_cast<DXGI_FORMAT>(element.format);
    std::array<float, 4> scale = {1.f, 1.f, 1.f, 1.f};
    std::array<float, 4> bias = {};
    switch (element.format) {
      case reshade::api::format::r8g8b8a8_uint:  // UBYTE4
        format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scale = {255.f, 255.f, 255.f, 255.f};
        break;
      case reshade::api::format::r16g16_sint:  // SHORT2: (x, y, 0, 1)
        format = DXGI_FORMAT_R16G16_SNORM;
        scale = {32767.f, 32767.f, 1.f, 1.f};
        break;
      case reshade::api::format::r16g16b16a16_sint:  // SHORT4
        format = DXGI_FORMAT_R16G16B16A16_SNORM;
        scale = {32767.f, 32767.f, 32767.f, 32767.f};
        break;
      case reshade::api::format::r10g10b10a2_uint:  // UDEC3: (x, y, z, 1)
        format = DXGI_FORMAT_R10G10B10A2_UNORM;
        scale = {1023.f, 1023.f, 1023.f, 0.f};
        bias = {0.f, 0.f, 0.f, 1.f};
        break;
      case reshade::api::format::r10g10b10a2_unorm:  // DEC3N (signed): no D3D11 format
        return &made;
      default:
        break;
    }
    made.streams |= 1u << element.stream;
    conversion[input->input_register] = scale;
    conversion[16 + input->input_register] = bias;
    descs.push_back({
        .SemanticName = input->semantic,
        .SemanticIndex = element.semantic_index,
        .Format = format,
        .InputSlot = element.stream,
        .AlignedByteOffset = element.offset,
        .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA,
    });
  }
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(conversion), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = conversion.data()};
  made.usable = !descs.empty()
                && SUCCEEDED(device->CreateInputLayout(descs.data(), static_cast<UINT>(descs.size()), shader.code.data(),
                                                       shader.code.size(), made.layout.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&desc, &data, made.conversion.GetAddressOf()));
  return &made;
}

// A mirrored buffer on the proxy, uploaded again when the game wrote it since (null: never written by the game). The
// native UpdateSubresource passes ReShade by, so a buffer uploaded again is told to rt_core as an index write: a cluster
// set built over it is rebuilt, not kept over the new indices (Rome Remastered's same-size rewrite).
inline ID3D11Buffer* GetBuffer(ID3D11Device* device, ID3D11DeviceContext* context, uint64_t handle) {
  ID3D11Buffer* result = nullptr;
  bool rewritten = false;
  state.mirrors.modify_if(handle, [&](auto& entry) {
    auto& [key, mirror] = entry;
    if (mirror.buffer == nullptr || mirror.uploaded != mirror.written) {
      rewritten = mirror.buffer != nullptr;
      // 16-byte multiples: compared at that size, or a mirror of another size was made anew at every upload.
      const auto width = static_cast<UINT>((mirror.bytes.size() + 15) & ~size_t{15});
      D3D11_BUFFER_DESC desc = {};
      if (mirror.buffer != nullptr) mirror.buffer->GetDesc(&desc);
      if (mirror.buffer == nullptr || desc.ByteWidth != width) {
        const D3D11_BUFFER_DESC made = {.ByteWidth = width, .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER};
        mirror.buffer.Reset();
        if (FAILED(device->CreateBuffer(&made, nullptr, mirror.buffer.GetAddressOf()))) return;
      }
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(mirror.bytes.size()), .bottom = 1, .back = 1};
      context->UpdateSubresource(mirror.buffer.Get(), 0, &box, mirror.bytes.data(), 0, 0);
      mirror.uploaded = mirror.written;
    }
    result = mirror.buffer.Get();
  });
  // Outside the mirrors' lock (rt_core takes its own).
  if (rewritten && result != nullptr) {
    twattila::rt_scene::internal::OnIndexWrite(renodx::utils::device_proxy::proxy_device_reshade, {reinterpret_cast<uint64_t>(result)}, 0,
                                               UINT64_MAX, twattila::rt_scene::internal::INDEX_HOST_UPLOAD);
  }
  return result;
}

// A4 at the game's present: this frame's recorded draws, each rigid one given its placement (`inverse_view_projection`:
// the camera pass's c4-c7, rows; empty: unknown, none placed); those not placed in an earlier frame through their replay
// shaders into `positions` (triangles of clip positions in draw order), the proxy's state as it was after.
inline void Replay(std::span<const float> inverse_view_projection) {
  auto* proxy_reshade = renodx::utils::device_proxy::proxy_device_reshade;
  state.ground_declaration = 0;
  if (!state.enabled || proxy_reshade == nullptr || state.draws.empty()) {
    state.draws.clear();
    state.constants.clear();
    state.previous.clear();
    state.previous_whole = false;
    state.counts = {};
    return;
  }
  ++state.frame;
  for (auto& draw : state.draws) {
    const auto inputs = std::span(draw.shader->inputs).first(draw.shader->input_count);
    draw.skinned = std::ranges::any_of(inputs, [](const ShaderInput& input) { return std::strcmp(input.semantic, "BLENDINDICES") == 0; });
    if (draw.skinned || inverse_view_projection.size() != 16 || draw.shader->clip < 0) continue;
    // Its model's rows 0-2 (the inverse x its camera rows, acting on column vectors), in doubles.
    const float* registers = state.constants.data() + draw.constants;
    const float* camera = registers + (draw.shader->clip * 4);
    std::array<double, 12> model = {};
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 4; ++column) {
        for (int k = 0; k < 4; ++k) {
          model[(row * 4) + column] += static_cast<double>(inverse_view_projection[(row * 4) + k]) * camera[(k * 4) + column];
        }
      }
    }
    uint64_t key = 14695981039346656037ull;
    const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    mix(draw.shader->hash);
    mix(draw.declaration);
    for (UINT stream = 0; stream < STREAMS; ++stream) {
      mix(draw.streams[stream]);
      mix((uint64_t{draw.strides[stream]} << 32) | draw.offsets[stream]);
      mix(Written(draw.streams[stream]));
    }
    mix(draw.index_buffer);
    mix(Written(draw.index_buffer));
    mix((uint64_t{draw.index_offset} << 32) | draw.index_size);
    mix((uint64_t{draw.index_count} << 32) | draw.first_index);
    mix((uint64_t{static_cast<uint32_t>(draw.vertex_offset)} << 32) | draw.topology);
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 3; ++column) {
        mix(static_cast<uint64_t>(std::llround(model[(row * 4) + column] * 1024.0)));
      }
    }
    for (uint32_t index = 0; index < draw.shader->registers * 4u; ++index) {
      if ((draw.shader->place_constants >> (index / 4) & 1) != 0) mix(std::bit_cast<uint32_t>(registers[index]));
    }
    // A cut-out's look: its version with the constants of its UV, its mask, how that is read and cut.
    uint64_t look = 0;
    if (draw.cut_out != nullptr) {
      const ReplayShader& version = Version(draw);
      look = 14695981039346656037ull;
      const auto add = [&look](uint64_t value) { look = (look ^ value) * 1099511628211ull; };
      add(version.hash);
      add(draw.mask->serial);
      add(draw.limit->key);
      add((uint64_t{draw.address[0]} << 32) | draw.address[1]);
      for (uint32_t index = 0; index < version.registers * 4u; ++index) {
        if ((version.place_constants >> (index / 4) & 1) != 0) add(std::bit_cast<uint32_t>(registers[index]));
      }
    }
    const std::array<double, 3> translation = {model[3], model[7], model[11]};
    auto& candidates = state.placements[key];
    const auto nearby = [&](const Placement& placement) {
      return placement.frame != state.frame && std::abs(placement.translation[0] - translation[0]) <= PLACE_TOLERANCE
             && std::abs(placement.translation[1] - translation[1]) <= PLACE_TOLERANCE
             && std::abs(placement.translation[2] - translation[2]) <= PLACE_TOLERANCE;
    };
    auto found = std::ranges::find_if(candidates, [&](const Placement& placement) { return nearby(placement) && placement.look == look; });
    draw.placed = found != candidates.end();
    if (draw.placed) {
      found->frame = state.frame;
      ++state.counts.placed;
    } else {
      // The same draw with another look (its mask filled again, another cut-off) takes its placement over as the same object: its old
      // still copy leaves the rays with the first capture of the new look (SceneShader::mesh), not after the helper's 300 frames.
      // Else a new place, in a placement unseen for PLACE_RELEASE_FRAMES if the key has one.
      found = std::ranges::find_if(candidates, nearby);
      const uint32_t serial = ++state.serials;
      const uint32_t object = (found != candidates.end()) ? found->object : serial;
      if (found == candidates.end()) {
        found = std::ranges::find_if(candidates, [](const Placement& placement) { return placement.frame + PLACE_RELEASE_FRAMES < state.frame; });
      }
      if (found == candidates.end()) {
        found = candidates.insert(candidates.end(), Placement{});
      }
      *found = {.translation = translation, .frame = state.frame, .made_frame = state.frame, .serial = serial, .look = look, .object = object};
    }
    draw.place_key = key;
    draw.place_index = static_cast<uint32_t>(found - candidates.begin());
  }
  if ((state.frame % 64) == 0) {
    std::erase_if(state.placements, [](const auto& entry) {
      const auto& [key, candidates] = entry;
      return std::ranges::all_of(candidates, [](const Placement& placement) { return placement.frame + PLACE_RELEASE_FRAMES < state.frame; });
    });
    if (state.cells.size() > 4096) {
      state.cells.clear();
    }
  }
  // With ray tracing the next frame's trace takes them (CaptureScene, in its camera): nothing replayed here.
  if (state.rays) {
    state.log_capture = state.log_next;
    state.log_next = false;
    state.previous_valid = inverse_view_projection.size() == 16;
    if (state.previous_valid) std::ranges::copy(inverse_view_projection, state.previous_inverse.begin());
    state.previous = std::move(state.draws);
    state.previous_constants = std::move(state.constants);
    state.previous_whole = state.recording;
    state.previous_counts = state.counts;
    state.draws.clear();
    state.constants.clear();
    state.counts = {};
    return;
  }
  auto* device = reinterpret_cast<ID3D11Device*>(proxy_reshade->get_native());
  ComPtr<ID3D11DeviceContext> context;
  device->GetImmediateContext(context.GetAddressOf());
  if (state.positions == nullptr) {
    const D3D11_BUFFER_DESC positions = {.ByteWidth = STREAM_OUTPUT_BYTES, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_BUFFER_DESC constants = {.ByteWidth = 256 * 16, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                         .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    const D3D11_QUERY_DESC statistics = {.Query = D3D11_QUERY_SO_STATISTICS};
    if (FAILED(device->CreateBuffer(&positions, nullptr, state.positions.GetAddressOf()))
        || FAILED(device->CreateBuffer(&constants, nullptr, state.game_constants.GetAddressOf()))
        || FAILED(device->CreateQuery(&statistics, state.statistics.GetAddressOf()))) {
      reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Scene Replay: no stream output buffer: off");
      state.enabled = false;
      return;
    }
  }
  ID3D11Buffer* target = state.positions.Get();
  const UINT start = 0;
  context->SOSetTargets(1, &target, &start);
  context->PSSetShader(nullptr, nullptr, 0);
  ID3D11Buffer* const game_constants = state.game_constants.Get();
  if (state.log_next) context->Begin(state.statistics.Get());
  for (const auto& draw : state.draws) {
    if (draw.placed) continue;
    if (draw.topology != static_cast<uint32_t>(reshade::api::primitive_topology::triangle_list)
        && draw.topology != static_cast<uint32_t>(reshade::api::primitive_topology::triangle_strip)) {
      ++state.counts.fan;
      continue;
    }
    auto& [vertex_shader, stream_out] = state.shaders[draw.shader->hash];
    if (vertex_shader == nullptr) {
      constexpr D3D11_SO_DECLARATION_ENTRY ENTRY = {.Stream = 0, .SemanticName = "SV_Position", .SemanticIndex = 0, .StartComponent = 0,
                                                    .ComponentCount = 4, .OutputSlot = 0};
      const UINT stride = 16;
      device->CreateVertexShader(draw.shader->code.data(), draw.shader->code.size(), nullptr, vertex_shader.GetAddressOf());
      device->CreateGeometryShaderWithStreamOutput(draw.shader->code.data(), draw.shader->code.size(), &ENTRY, 1, &stride, 1,
                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, stream_out.GetAddressOf());
    }
    const Layout* layout = GetLayout(device, draw, *draw.shader);
    if (!layout->usable || vertex_shader == nullptr || stream_out == nullptr) {
      ++state.counts.no_layout;
      continue;
    }
    std::array<ID3D11Buffer*, STREAMS> streams = {};
    bool buffers_found = (GetBuffer(device, context.Get(), draw.index_buffer) != nullptr) && (layout->streams >> STREAMS) == 0;
    for (UINT stream = 0; stream < STREAMS; ++stream) {
      if ((layout->streams & (1u << stream)) == 0) continue;
      streams[stream] = GetBuffer(device, context.Get(), draw.streams[stream]);
      buffers_found = buffers_found && streams[stream] != nullptr;
    }
    if (!buffers_found) {
      ++state.counts.no_buffer;
      continue;
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(game_constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) continue;
    std::memcpy(mapped.pData, state.constants.data() + draw.constants, draw.shader->registers * 4 * sizeof(float));
    context->Unmap(game_constants, 0);
    const std::array<ID3D11Buffer*, 2> constant_buffers = {game_constants, layout->conversion.Get()};
    context->VSSetConstantBuffers(0, 2, constant_buffers.data());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->GSSetShader(stream_out.Get(), nullptr, 0);
    context->IASetInputLayout(layout->layout.Get());
    context->IASetVertexBuffers(0, STREAMS, streams.data(), draw.strides.data(), draw.offsets.data());
    context->IASetIndexBuffer(GetBuffer(device, context.Get(), draw.index_buffer),
                              (draw.index_size == 4) ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, draw.index_offset);
    context->IASetPrimitiveTopology(static_cast<D3D11_PRIMITIVE_TOPOLOGY>(draw.topology));
    context->DrawIndexed(draw.index_count, draw.first_index, draw.vertex_offset);
    ++state.counts.replayed;
  }
  if (state.log_next) context->End(state.statistics.Get());
  ID3D11Buffer* const no_target = nullptr;
  context->SOSetTargets(1, &no_target, &start);
  context->GSSetShader(nullptr, nullptr, 0);
  context->VSSetShader(nullptr, nullptr, 0);
  context->IASetInputLayout(nullptr);
  const std::array<ID3D11Buffer*, STREAMS> no_streams = {};
  const std::array<UINT, STREAMS> zeros = {};
  context->IASetVertexBuffers(0, STREAMS, no_streams.data(), zeros.data(), zeros.data());
  context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
  if (state.log_next) {
    // Trace One Frame: what the replay did (the wait for its statistics is this frame's only).
    D3D11_QUERY_DATA_SO_STATISTICS written = {};
    while (context->GetData(state.statistics.Get(), &written, sizeof(written), 0) == S_FALSE) {
      YieldProcessor();
    }
    const Counts& counts = state.counts;
    reshade::log::message(reshade::log::level::info,
                          std::format("[R.U.S.E.] Scene Replay: {} scene draws, {} at their earlier place, {} replayed ({} triangles, {} "
                                      "needed), skipped: {} unknown shader, {} screen quads, {} no layout, {} unmirrored buffer, {} fan, {} ground "
                                      "layers (the pre-pass's patches hold them), {} see-through; {} mirrored buffers, {} placement keys",
                                      counts.recorded, counts.placed, counts.replayed, written.NumPrimitivesWritten,
                                      written.PrimitivesStorageNeeded, counts.no_shader, counts.screen_quads, counts.no_layout, counts.no_buffer, counts.fan,
                                      counts.ground_layers, counts.see_through, state.mirrors.size(), state.placements.size())
                              .c_str());
    state.log_next = false;
  }
  state.draws.clear();
  state.constants.clear();
  state.counts = {};
}

// At the rays' try: the new masks into textures of their own on the proxy, texel for texel. First on the game's device, before the
// D3D11 queue waits for it.
inline void CopyMasks(IDirect3DDevice9* host, ID3D11Device* proxy) {
  if (state.new_masks.empty()) return;
  ComPtr<IDirect3DDevice9Ex> host_ex;
  if (FAILED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))
      || (state.mask_copy == nullptr
          && FAILED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(__mask_copy.data()), state.mask_copy.GetAddressOf())))) {
    return;
  }
  for (const auto& mask : state.new_masks) {
    D3DSURFACE_DESC desc = {};
    mask->source->GetLevelDesc(0, &desc);
    mask->size = {std::max(1u, (desc.Width * (mask->cell[2] + 1u)) / 256u), std::max(1u, (desc.Height * (mask->cell[3] + 1u)) / 256u)};
    if (!bridge::MakeShared(proxy, host_ex.Get(), D3DFMT_A8R8G8B8, &mask->packed, false, {(mask->size[0] + 3u) / 4u, mask->size[1]})) {
      mask->packed = {};
      continue;
    }
    const std::array<IDirect3DSurface9*, 1> target = {mask->packed.host_surface.Get()};
    const std::array<IDirect3DBaseTexture9*, 1> texture = {mask->source.Get()};
    const std::array<float, 4> cell = {static_cast<float>(desc.Width * mask->cell[0]) / 256.f, static_cast<float>(desc.Height * mask->cell[1]) / 256.f,
                                       1.f / static_cast<float>(desc.Width), 1.f / static_cast<float>(desc.Height)};
    bridge::DrawQuad(host, target, state.mask_copy.Get(), texture, cell);
  }
}

// Then on the proxy, after its wait: one channel, with the mips the helper starts a texture with (hit_texture_pages.hpp).
inline void UnpackMasks(ID3D11Device* proxy, ID3D11DeviceContext* context) {
  if (state.new_masks.empty()) return;
  if (state.mask_unpack == nullptr) {
    proxy->CreateComputeShader(__mask_unpack.data(), __mask_unpack.size(), nullptr, state.mask_unpack.GetAddressOf());
  }
  constexpr std::array<ID3D11ShaderResourceView*, 1> NO_VIEW = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 1> NO_OUTPUT = {};
  bool all = state.mask_unpack != nullptr;
  context->CSSetShader(state.mask_unpack.Get(), nullptr, 0);
  for (const auto& mask : state.new_masks) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = mask->size[0],
        .Height = mask->size[1],
        .MipLevels = 0,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8_UNORM,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET,
        .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS,
    };
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> packed;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11UnorderedAccessView> output;
    if (state.mask_unpack != nullptr && mask->packed.proxy != nullptr
        && SUCCEEDED(proxy->CreateShaderResourceView(mask->packed.proxy.Get(), nullptr, packed.GetAddressOf()))
        && SUCCEEDED(proxy->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
        && SUCCEEDED(proxy->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))
        && SUCCEEDED(proxy->CreateUnorderedAccessView(texture.Get(), nullptr, output.GetAddressOf()))) {
      context->CSSetShaderResources(0, 1, packed.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, output.GetAddressOf(), nullptr);
      context->Dispatch((mask->size[0] + 7u) / 8u, (mask->size[1] + 7u) / 8u, 1);
      context->CSSetUnorderedAccessViews(0, 1, NO_OUTPUT.data(), nullptr);
      context->GenerateMips(view.Get());
      mask->view = std::move(view);
    } else {
      all = false;
    }
    mask->packed = {};
    mask->source.Reset();  // outside every lock: its last reference comes back through OnDestroyResource
  }
  context->CSSetShaderResources(0, 1, NO_VIEW.data());
  state.new_masks.clear();
  if (!all && state.solid_logged.insert(0).second) {
    reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Ray tracing: a cut-out's mask couldn't be copied: it stays solid in the rays (said once)");
  }
}

// A5, at this frame's trace (ray_tracing.hpp; rays): the last frame's scene draws into rt_core's scene in this frame's
// camera (their camera rows x the camera's move: `view_projection`, rows acting on column vectors, x the last frame's inverse),
// bound natively on the proxy's device. A still rigid draw at a placement rt_core still has is only marked drawn; a still
// one not captured yet becomes a static mesh at its placement's key (Placement::serial); the others (skinned: their bones
// are in b0, outside rt_core's key; moving, new or unplaced) are captured as drawn each frame.
inline void CaptureScene(reshade::api::command_list* cmd_list, const std::array<double, 16>& view_projection) {
  auto* proxy_reshade = renodx::utils::device_proxy::proxy_device_reshade;
  if (!state.rays || proxy_reshade == nullptr || !state.previous_valid || state.previous.empty()) return;
  auto* device = reinterpret_cast<ID3D11Device*>(proxy_reshade->get_native());
  ComPtr<ID3D11DeviceContext> context;
  device->GetImmediateContext(context.GetAddressOf());
  // The depth at the helper's size (rt_core's main view), made again when that size changes (a resolution change).
  const std::array<UINT, 2> helper_size = {twattila::dlaa_bridge::bridge.width, twattila::dlaa_bridge::bridge.height};
  if (state.capture_depth == nullptr || state.capture_size != helper_size) {
    const D3D11_BUFFER_DESC constants = {.ByteWidth = 256 * 16, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                         .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    const D3D11_TEXTURE2D_DESC depth = {.Width = helper_size[0], .Height = helper_size[1],
                                        .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    ComPtr<ID3D11Texture2D> depth_texture;
    if ((state.game_constants == nullptr && FAILED(device->CreateBuffer(&constants, nullptr, state.game_constants.GetAddressOf())))
        || FAILED(device->CreateTexture2D(&depth, nullptr, depth_texture.GetAddressOf()))
        || FAILED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, state.capture_depth.ReleaseAndGetAddressOf()))) {
      reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Ray tracing: the scene's objects weren't made: off");
      state.capture_depth.Reset();
      state.rays = false;
      return;
    }
    state.capture_size = helper_size;
  }
  std::array<double, 16> move = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) {
        move[(row * 4) + column] += view_projection[(row * 4) + k] * state.previous_inverse[(k * 4) + column];
      }
    }
  }
  context->OMSetRenderTargets(0, nullptr, state.capture_depth.Get());
  context->PSSetShader(nullptr, nullptr, 0);
  ID3D11Buffer* const game_constants = state.game_constants.Get();
  uint32_t kept = 0;
  uint32_t captured = 0;
  uint32_t skipped = 0;
  std::array<float, 1024> registers = {};
  for (const auto& draw : state.previous) {
    Placement* placement = nullptr;
    if (const auto found = state.placements.find(draw.place_key); found != state.placements.end() && draw.place_index < found->second.size()) {
      placement = &found->second[draw.place_index];
    }
    if (draw.placed && placement != nullptr && placement->scene_key != 0 && twattila::rt_scene::MarkDrawn(placement->scene_key)) {
      ++kept;
      continue;
    }
    if (placement != nullptr && placement->unusable) {
      ++skipped;
      continue;
    }
    ID3D11Buffer* const indices = GetBuffer(device, context.Get(), draw.index_buffer);
    const bool listed = draw.topology == static_cast<uint32_t>(reshade::api::primitive_topology::triangle_list) && indices != nullptr;
    const Layout* layout = nullptr;
    std::array<ID3D11Buffer*, STREAMS> streams = {};
    const auto ready = [&](const ReplayShader& shader) {
      layout = GetLayout(device, draw, shader);
      bool found = layout->usable && (layout->streams >> STREAMS) == 0;
      for (UINT stream = 0; found && stream < STREAMS; ++stream) {
        if ((layout->streams & (1u << stream)) == 0) continue;
        streams[stream] = GetBuffer(device, context.Get(), draw.streams[stream]);
        found = streams[stream] != nullptr;
      }
      return found;
    };
    // Cut out with its mask's copy; without one, or with a UV that isn't linear over its triangles, the solid mesh.
    bool cut_out = listed && draw.cut_out != nullptr;
    if (cut_out) {
      std::string_view solid;
      if (draw.mask->view == nullptr) {
        solid = "its mask wasn't copied";
      } else if (draw.cut_out->cell && GetCells(draw).kind == Cells::Kind::MIXED) {
        solid = "its cells can't be used (more than one in a triangle, or an unknown vertex format)";
      } else if (!ready(draw.cut_out->replay)) {
        solid = "its mask's UV isn't in its vertices";
      }
      if (!solid.empty()) {
        NoteSolid(draw, solid, &state.previous_counts.solid_masks);
        cut_out = false;
      }
    }
    const bool usable = cut_out || (listed && ready(*draw.shader));
    const ReplayShader& version = cut_out ? draw.cut_out->replay : *draw.shader;
    // Its reason stays while its placement does (a buffer the game writes later, or written again, is a new placement).
    if (!usable && placement != nullptr) {
      placement->unusable = true;
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (!usable || FAILED(context->Map(game_constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
      ++skipped;
      continue;
    }
    // Its camera rows (c0-c3, c4-c7, or c192-c195 after a skinned draw's bones) in this frame's camera, the other registers
    // as the game set them.
    const float* game = state.previous_constants.data() + draw.constants;
    const size_t floats = version.registers * 4u;
    const size_t camera = version.clip * 4u;
    std::copy_n(game, floats, registers.begin());
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) {
        double moved = 0.0;
        for (int k = 0; k < 4; ++k) moved += move[(row * 4) + k] * game[camera + (k * 4) + column];
        registers[camera + (row * 4) + column] = static_cast<float>(moved);
      }
    }
    std::memcpy(mapped.pData, registers.data(), floats * sizeof(float));
    context->Unmap(game_constants, 0);
    const std::array<ID3D11Buffer*, 2> constant_buffers = {game_constants, layout->conversion.Get()};
    context->VSSetConstantBuffers(0, 2, constant_buffers.data());
    context->IASetInputLayout(layout->layout.Get());
    context->IASetVertexBuffers(0, STREAMS, streams.data(), draw.strides.data(), draw.offsets.data());
    context->IASetIndexBuffer(indices, (draw.index_size == 4) ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, draw.index_offset);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    // Still: a static mesh with its placement's serial as the first instance (the replay's layouts are per vertex: the
    // same draw); else captured as drawn, each draw its own.
    const bool still = !draw.skinned && placement != nullptr && state.frame >= placement->made_frame + PLACE_STILL_FRAMES;
    if (cut_out) {
      ComPtr<ID3D11SamplerState>& sampler = state.samplers[draw.address];
      if (sampler == nullptr) {
        // D3D9's addressing numbers are D3D11's. rt_core asks it for the addressing alone.
        const D3D11_SAMPLER_DESC desc = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = static_cast<D3D11_TEXTURE_ADDRESS_MODE>(draw.address[0]),
            .AddressV = static_cast<D3D11_TEXTURE_ADDRESS_MODE>(draw.address[1]),
            .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .MaxAnisotropy = 1,
            .ComparisonFunc = D3D11_COMPARISON_NEVER,
            .MaxLOD = D3D11_FLOAT32_MAX,
        };
        device->CreateSamplerState(&desc, sampler.GetAddressOf());
      }
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->PSSetShaderResources(0, 1, draw.mask->view.GetAddressOf());
    }
    const uint64_t key = twattila::rt_scene::CaptureReplayed(
        cmd_list,
        {.hash = version.hash, .capture_shader = version.code, .cut_out = cut_out,
         .terrain = draw.shader->hash == GROUND_SHADER || draw.shader->hash == TERRAIN_SHADER, .dynamic = !still,
         .uv_semantic = (cut_out ? "TEXCOORD" : nullptr), .mask_channel = (cut_out ? 0u : 3u), .mask_limit = (cut_out ? draw.limit : nullptr),
         .every_draw = !still, .mesh = (placement != nullptr ? placement->object : 0u)},
        {.index_count = draw.index_count, .instance_count = 1, .first_index = draw.first_index, .vertex_offset = draw.vertex_offset,
         .first_instance = (still ? placement->serial : 0u)});
    if (still) {
      placement->scene_key = key;
    }
    ++captured;
  }
  const std::array<ID3D11Buffer*, 2> no_constants = {};
  constexpr std::array<ID3D11ShaderResourceView*, 1> NO_MASK = {};
  constexpr std::array<ID3D11SamplerState*, 1> NO_SAMPLER = {};
  context->VSSetConstantBuffers(0, 2, no_constants.data());
  context->PSSetShaderResources(0, 1, NO_MASK.data());
  context->PSSetSamplers(0, 1, NO_SAMPLER.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->IASetInputLayout(nullptr);
  const std::array<ID3D11Buffer*, STREAMS> no_streams = {};
  const std::array<UINT, STREAMS> zeros = {};
  context->IASetVertexBuffers(0, STREAMS, no_streams.data(), zeros.data(), zeros.data());
  context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
  if (state.log_capture) {
    uint64_t mask_bytes = 0;
    state.masks.for_each([&](const auto& entry) {
      const auto& [handle, masks] = entry;
      for (const auto& mask : masks) {
        if (mask->view == nullptr) continue;
        mask_bytes += (uint64_t{mask->size[0]} * mask->size[1] * 4) / 3;  // one byte a texel, with its mips
      }
    });
    reshade::log::message(reshade::log::level::info,
                          std::format("[R.U.S.E.] Ray tracing: {} scene draws of the last frame, {} kept in the scene, {} captured, {} "
                                      "skipped (strip or fan, no layout, unmirrored buffer); {} cut out, {} solid instead, {} masks made so far "
                                      "({} MB now, as much again in the helper); {} placement keys",
                                      state.previous.size(), kept, captured, skipped, state.previous_counts.cut_outs,
                                      state.previous_counts.solid_masks, state.mask_serials, mask_bytes >> 20, state.placements.size())
                              .c_str());
    state.log_capture = false;
  }
}

// The game's D3D9 device going: its buffers and declarations with it; the proxy's: its objects (made again on the next
// replay); no other device's.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device == bridge::state.host_device) {
    ReleaseMasks();
    state.cells.clear();
    state.mirrors.clear();
    state.mappings.clear();
    state.declarations.clear();
    state.draws.clear();
    state.constants.clear();
    state.previous.clear();
    state.previous_whole = false;
    state.placements.clear();
    return;
  }
  if (!renodx::utils::device_proxy::IsProxyDevice(device)) return;
  ReleaseMasks();
  state.mask_unpack.Reset();
  state.samplers.clear();
  state.shaders.clear();
  state.layouts.clear();
  state.game_constants.Reset();
  state.positions.Reset();
  state.statistics.Reset();
  state.capture_depth.Reset();
  state.mirrors.for_each_m([](auto& entry) {
    auto& [handle, mirror] = entry;
    mirror.buffer.Reset();
    mirror.uploaded = 0;
  });
}

}  // namespace ruse::replay
