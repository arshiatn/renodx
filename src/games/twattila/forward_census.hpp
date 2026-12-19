/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "../../utils/state.hpp"
#include "./forward_census_rows.h"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./light_bounce.hpp"
#include "./rt_scene.hpp"

// Forward Census (a button; G1 I0, d_g1_forward_shadow_1218.md section 6; information, it gates no code): the next
// frame's draws of the census's forward rows (FORWARD_ROWS: the sun-map readers, their shadowless twins, the never
// shadowed and the two unlit rows; the game's and the TDD mod's own) into tw_forward_census.txt next to the game's exe. Per draw: its shaders and row, its
// view (the main one or not) and its place against the trace, the occlusion and the tone mapper, its targets, blend,
// depth, stencil and raster state, its counts, whether its mesh and its instance (the mesh and its placement: SH-10) are
// among this frame's G-buffer scene draws or the game's shadow pass, and its samples against the main view's depth from
// four replays under occlusion queries on a copy of that depth (taken at the frame's first census draw in the main view;
// the draws on that depth), no target, no UAV, no stream output, no depth or stencil writes: its own depth test, always,
// in front of (LESS), on (EQUAL) it; behind = always - front - on.
// Once: shadowmap_PS's splits, fade and bounds at the first reader; the OIT lists' fragments a pixel (heads and nodes read
// back after every OIT batch: a pause), the share past K layers. Its events are registered at Install and only test a
// flag outside the census frame. The outcome (saved, or why not) goes to ReShade.log.
// [OURS] The mesh key (the vertex buffer 0, the index buffer and the draw's range) and the instance key (with it the
// placement: the vertex shader's constant buffers b1-b4 with their first constants, its t0-t3, the instance streams and
// range): rt_core's scene key without the vertex shader's hash (a forward draw's shader is never the G-buffer's) and the
// cut-out mask. [OURS] The three D3D11 depth comparisons on the game's own draw: no shader of ours.
namespace twattila::forward_census {

namespace internal {

using Microsoft::WRL::ComPtr;

// [OURS] The census always ends: a query that never answers (a hung or removed GPU) would hold it, and the button,
// forever. 120 presents is past the deepest queue a driver may keep (IDXGIDevice1::SetMaximumFrameLatency: 3 by default,
// 16 at most), so every query the GPU ran has answered by then; the rest print "-".
constexpr uint32_t WAIT_PRESENTS = 120;
constexpr uint32_t HISTOGRAM = 33;  // fragments a pixel: 0..31, 32 and more (the counts past K use each list's length)
constexpr uint32_t EMPTY_HEAD = 0xFFFFFFFF;
constexpr uint32_t OVERFLOW_HEAD = 0xFFFFFFFE;  // 6FB93650: the pixel's list dropped past the node budget

enum class Phase : uint8_t { IDLE, REQUESTED, CENSUS, READING };
// The replays: the draw's own depth test, ALWAYS, LESS (in front of the frame's depth), EQUAL (on it).
enum Test : uint8_t { OWN, ALWAYS, FRONT, ON, TESTS };

struct Draw {
  uint32_t index = 0;
  uint32_t pixel_shader = 0;
  uint32_t vertex_shader = 0;
  const ForwardRow* row = nullptr;
  bool main_view = false;
  bool after_trace = false;
  bool after_occlusion = false;
  bool after_tonemap = false;
  std::string kind;  // draw, indexed, indirect
  uint32_t count = 0;
  uint32_t instances = 0;
  std::string targets;
  std::string state;
  uint64_t mesh = 0;
  uint64_t instance = 0;
  bool replayed = false;
  std::array<ComPtr<ID3D11Query>, TESTS> queries;
};

struct Keys {
  std::unordered_set<uint64_t> meshes;
  std::unordered_set<uint64_t> instances;
  uint32_t draws = 0;
  std::string target;  // its depth target's size and format
};

struct State {
  std::shared_mutex mutex;
  std::atomic_bool in_frame = false;
  Phase phase = Phase::IDLE;
  ComPtr<ID3D11Device> device;
  std::span<const light_bounce::SunDraw> suns;
  uint32_t draws = 0;
  uint32_t first_after_trace = UINT32_MAX;
  uint32_t first_after_tonemap = UINT32_MAX;
  std::vector<Draw> census;
  Keys gbuffer;  // scene shaders' draws with a colour target, before the trace
  uint32_t foliage_gbuffer = 0;
  uint32_t grass_gbuffer = 0;
  std::unordered_map<uintptr_t, Keys> depth_only;  // scene shaders' draws with no colour target, by depth target
  std::map<uint32_t, uint32_t> other_readers;      // pixel shaders reading a sun atlas, neither a row nor a sun draw
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  uintptr_t depth_source = 0;
  std::string depth_note = "no census draw had a depth target";
  std::string shadow_constants = "no reader drew";
  uintptr_t atlas = 0;
  ComPtr<ID3D11UnorderedAccessView> oit_heads;
  ComPtr<ID3D11UnorderedAccessView> oit_nodes;
  std::vector<std::string> oit;
  uint32_t presents_waited = 0;
};
static State state;

inline std::string Describe(ID3D11Resource* resource) {
  if (ComPtr<ID3D11Texture2D> texture; resource != nullptr && SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    return std::format("{}x{}{}{} f{}", desc.Width, desc.Height, desc.ArraySize > 1 ? std::format("[{}]", desc.ArraySize) : "",
                       desc.SampleDesc.Count > 1 ? std::format(" x{}", desc.SampleDesc.Count) : "", static_cast<int>(desc.Format));
  }
  return (resource != nullptr) ? "buffer" : "-";
}

template <typename View>
ComPtr<ID3D11Resource> ResourceOf(View* view) {
  ComPtr<ID3D11Resource> resource;
  if (view != nullptr) {
    view->GetResource(resource.GetAddressOf());
  }
  return resource;
}

// One OIT batch's lists read back (a pause: it waits for the GPU) into a line: the heads' values, the fragments a pixel,
// the share of fragments past K layers. Each list is walked to its end, each node stamped with its list's head: a node
// is in one list alone (its fragment's), so a list that comes back to its own node has a cycle and one that reaches
// another list's node shares its tail (stale heads; both counted apart, not in the fragments). Every node is walked once.
inline std::string ReadLists(ID3D11DeviceContext* context) {
  ComPtr<ID3D11Buffer> heads_buffer;
  ComPtr<ID3D11Buffer> nodes_buffer;
  if (ComPtr<ID3D11Resource> resource = ResourceOf(state.oit_heads.Get()); resource) {
    resource.As(&heads_buffer);
  }
  if (ComPtr<ID3D11Resource> resource = ResourceOf(state.oit_nodes.Get()); resource) {
    resource.As(&nodes_buffer);
  }
  if (!heads_buffer || !nodes_buffer) return "its lists are no buffers";
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const D3D11_BUFFER_DESC count_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> count;
  if (FAILED(device->CreateBuffer(&count_desc, nullptr, count.GetAddressOf()))) return "no staging buffer";
  context->CopyStructureCount(count.Get(), 0, state.oit_nodes.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(count.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return "its node count not read";
  const uint32_t allocated = *static_cast<const uint32_t*>(mapped.pData);
  context->Unmap(count.Get(), 0);
  D3D11_BUFFER_DESC heads_desc = {};
  D3D11_BUFFER_DESC nodes_desc = {};
  heads_buffer->GetDesc(&heads_desc);
  nodes_buffer->GetDesc(&nodes_desc);
  const uint32_t capacity = nodes_desc.ByteWidth / 12;
  const uint32_t nodes_kept = std::min(allocated, capacity);
  const auto heads = frame_trace::ReadBuffer<uint32_t>(context, heads_buffer.Get(), 0, heads_desc.ByteWidth / 4);
  const auto nodes = frame_trace::ReadBuffer<uint32_t>(context, nodes_buffer.Get(), 0, nodes_kept * 3);
  if (heads.empty() || (nodes_kept != 0 && nodes.empty())) return std::format("{} nodes allocated, the lists not read", allocated);
  std::array<uint64_t, HISTOGRAM> pixels = {};
  std::array<uint64_t, 17> past = {};  // fragments past K layers, K = 0..16
  uint64_t empty = 0;
  uint64_t dropped = 0;
  uint64_t other = 0;
  uint64_t cyclic = 0;
  uint64_t shared = 0;
  uint64_t fragments = 0;
  std::vector<uint32_t> owner(nodes_kept, UINT32_MAX);  // the head (its index) whose list walked the node
  for (uint32_t pixel = 0; pixel < heads.size(); ++pixel) {
    const uint32_t head = heads[pixel];
    if (head == EMPTY_HEAD) {
      ++empty;
      continue;
    }
    if (head == OVERFLOW_HEAD) {
      ++dropped;
      continue;
    }
    if (head >= nodes_kept) {
      ++other;
      continue;
    }
    uint32_t length = 0;
    uint32_t node = head;
    while (node < nodes_kept && owner[node] == UINT32_MAX) {
      owner[node] = pixel;
      ++length;
      node = nodes[(size_t{node} * 3) + 2];
    }
    if (node < nodes_kept) {
      if (owner[node] == pixel) {
        ++cyclic;
      } else {
        ++shared;
      }
      continue;
    }
    ++pixels[std::min(length, HISTOGRAM - 1)];
    fragments += length;
    for (uint32_t layers = 0; layers < past.size(); ++layers) past[layers] += (length > layers) ? length - layers : 0;
  }
  std::string text = std::format(
      "{} heads ({} empty, {} dropped past the budget, {} other values, {} lists with a cycle, {} sharing another's tail), {} of {} nodes allocated, "
      "{} fragments in lists;",
      heads.size(), empty, dropped, other, cyclic, shared, allocated, capacity, fragments);
  text += " pixels by fragments:";
  for (uint32_t length = 1; length < HISTOGRAM; ++length) {
    if (pixels[length] != 0) {
      text += std::format(" {}{}:{}", length, length == HISTOGRAM - 1 ? "+" : "", pixels[length]);
    }
  }
  text += "; share past K:";
  uint32_t smallest = UINT32_MAX;
  for (uint32_t layers = 1; layers < past.size(); ++layers) {
    const double share = (fragments != 0) ? static_cast<double>(past[layers]) / static_cast<double>(fragments) : 0.0;
    text += std::format(" {}:{:.4f}", layers, share);
    if (smallest == UINT32_MAX && share <= 0.01) {
      smallest = layers;
    }
  }
  return text + (smallest == UINT32_MAX ? "; no K up to 16 leaves 1 % or less" : std::format("; smallest K at 1 % or less: {}", smallest));
}

// The frame's draws: the census rows' kept (state, keys, replays), the scene shaders' keyed, the other atlas readers counted.
inline void OnAnyDraw(reshade::api::command_list* cmd_list, const char* kind, uint32_t count, uint32_t instances, uint32_t first, int32_t base,
                      uint32_t first_instance, reshade::api::resource indirect_buffer, uint64_t indirect_offset) {
  if (!state.in_frame.load(std::memory_order_relaxed)) return;
  ID3D11DeviceContext* native = rt_scene::internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  const std::lock_guard lock(state.mutex);
  if (state.phase != Phase::CENSUS) return;
  const uint32_t index = state.draws++;
  bool after_trace = false;
  bool after_occlusion = false;
  {
    auto& runtime = rt_scene::internal::runtime;
    const std::unique_lock rt_lock(runtime.mutex);
    after_trace = runtime.traced_frame == runtime.frame;
    after_occlusion = runtime.occlusion_frame == runtime.frame;
  }
  const bool after_tonemap = frame_history::tonemapped.load(std::memory_order_relaxed);
  if (after_trace && state.first_after_trace == UINT32_MAX) {
    state.first_after_trace = index;
  }
  if (after_tonemap && state.first_after_tonemap == UINT32_MAX) {
    state.first_after_tonemap = index;
  }
  const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader);
  const uint32_t vertex_shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader);
  const auto found = std::ranges::lower_bound(FORWARD_ROWS, pixel_shader, {}, &ForwardRow::hash);
  const ForwardRow* row = (found != FORWARD_ROWS.end() && found->hash == pixel_shader) ? &*found : nullptr;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> colours = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> uavs = {};
  ID3D11DepthStencilView* depth_target = nullptr;
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(colours.size()), colours.data(), &depth_target, 0,
                                                    static_cast<UINT>(uavs.size()), uavs.data());
  // Owned here (the Gets added references).
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> colour_refs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> uav_refs;
  for (size_t slot = 0; slot < colours.size(); ++slot) colour_refs[slot].Attach(colours[slot]);
  for (size_t slot = 0; slot < uavs.size(); ++slot) uav_refs[slot].Attach(uavs[slot]);
  ComPtr<ID3D11DepthStencilView> depth_ref;
  depth_ref.Attach(depth_target);
  const ComPtr<ID3D11Resource> depth_resource = ResourceOf(depth_target);
  // The mesh (vertex buffer 0, the index buffer, the draw's range) and the instance (with it the placement: b1-b4 and
  // their first constants, t0-t3, the other vertex buffers, the instance range).
  const auto keys = [&] {
    uint64_t key = 14695981039346656037ull;
    const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    std::array<ID3D11Buffer*, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> buffers = {};
    std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> strides = {};
    std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> offsets = {};
    native->IAGetVertexBuffers(0, 4, buffers.data(), strides.data(), offsets.data());
    ComPtr<ID3D11Buffer> index_buffer;
    DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
    UINT index_offset = 0;
    native->IAGetIndexBuffer(index_buffer.GetAddressOf(), &index_format, &index_offset);
    mix(reinterpret_cast<uintptr_t>(buffers[0]));
    mix((uint64_t{strides[0]} << 32) | offsets[0]);
    mix(reinterpret_cast<uintptr_t>(index_buffer.Get()));
    mix((uint64_t{static_cast<uint32_t>(index_format)} << 32) | index_offset);
    for (const uint64_t value : {uint64_t{count}, uint64_t{first}, uint64_t{static_cast<uint32_t>(base)}}) mix(value);
    const uint64_t mesh = key;
    for (UINT slot = 1; slot < 4; ++slot) {
      mix(reinterpret_cast<uintptr_t>(buffers[slot]));
      mix((uint64_t{strides[slot]} << 32) | offsets[slot]);
    }
    for (auto* buffer : buffers) {
      if (buffer != nullptr) {
        buffer->Release();
      }
    }
    mix(instances);
    mix(first_instance);
    std::array<ID3D11Buffer*, 4> constants = {};
    std::array<UINT, 4> first_constants = {};
    std::array<UINT, 4> constant_counts = {};
    if (ComPtr<ID3D11DeviceContext1> context1; SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->VSGetConstantBuffers1(1, 4, constants.data(), first_constants.data(), constant_counts.data());
    } else {
      native->VSGetConstantBuffers(1, 4, constants.data());
    }
    std::array<ID3D11ShaderResourceView*, 4> textures = {};
    native->VSGetShaderResources(0, 4, textures.data());
    for (size_t slot = 0; slot < constants.size(); ++slot) {
      mix(reinterpret_cast<uintptr_t>(constants[slot]));
      mix(first_constants[slot]);
      if (constants[slot] != nullptr) {
        constants[slot]->Release();
      }
    }
    for (auto* texture : textures) {
      mix(reinterpret_cast<uintptr_t>(texture));
      if (texture != nullptr) {
        texture->Release();
      }
    }
    return std::pair<uint64_t, uint64_t>{mesh, key};
  };
  if (row == nullptr) {
    // An OIT batch ends at the first other draw after it: its lists read (every batch: Bar K reads the frame's last).
    if (state.oit_nodes) {
      state.oit.push_back(std::format("before draw {}: {}", index, ReadLists(native)));
    }
    state.oit_heads.Reset();
    state.oit_nodes.Reset();
    const auto scene = std::ranges::find(rt_scene::internal::scene_shaders, vertex_shader, &rt_scene::SceneShader::hash);
    if (scene != rt_scene::internal::scene_shaders.end()) {
      const auto [mesh, instance] = keys();
      Keys* kept = nullptr;
      if (colours[0] != nullptr && !after_trace) {
        kept = &state.gbuffer;
        state.foliage_gbuffer += scene->foliage ? 1 : 0;
        state.grass_gbuffer += scene->grass ? 1 : 0;
      } else if (colours[0] == nullptr && depth_resource) {
        kept = &state.depth_only[reinterpret_cast<uintptr_t>(depth_resource.Get())];
        if (kept->target.empty()) {
          kept->target = Describe(depth_resource.Get());
        }
      }
      if (kept != nullptr) {
        kept->meshes.insert(mesh);
        kept->instances.insert(instance);
        ++kept->draws;
      }
    }
    if (std::ranges::none_of(state.suns, [&](const light_bounce::SunDraw& sun) { return sun.shader_hash == pixel_shader; })) {
      std::array<ID3D11ShaderResourceView*, 16> views = {};
      native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      bool reads_atlas = false;
      for (auto* view : views) {
        if (view == nullptr) continue;
        // A sun atlas as the sun draws find theirs (rt_scene's OnSunDraw): a square depth texture, 1024 and up.
        D3D11_TEXTURE2D_DESC desc = {};
        if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(ResourceOf(view).As(&texture))) {
          texture->GetDesc(&desc);
        }
        reads_atlas = reads_atlas
                      || (desc.Width == desc.Height && desc.Width >= 1024
                          && (desc.Format == DXGI_FORMAT_R32_TYPELESS || desc.Format == DXGI_FORMAT_R24G8_TYPELESS
                              || desc.Format == DXGI_FORMAT_R16_TYPELESS));
        view->Release();
      }
      if (reads_atlas) {
        ++state.other_readers[pixel_shader];
      }
    }
    return;
  }
  Draw draw = {.index = index, .pixel_shader = pixel_shader, .vertex_shader = vertex_shader, .row = row,
               .main_view = frame_history::MainViewport(native), .after_trace = after_trace, .after_occlusion = after_occlusion,
               .after_tonemap = after_tonemap, .kind = kind, .count = count, .instances = instances};
  std::tie(draw.mesh, draw.instance) = keys();
  // Targets: viewport, colour targets, depth, UAVs.
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &viewport);
  draw.targets = std::format("vp {}x{} at {},{}", viewport.Width, viewport.Height, viewport.TopLeftX, viewport.TopLeftY);
  UINT colour_count = 0;
  for (size_t slot = 0; slot < colours.size(); ++slot) {
    if (colours[slot] == nullptr) continue;
    draw.targets += std::format(" rt{} {}", slot, Describe(ResourceOf(colours[slot]).Get()));
    colour_count = static_cast<UINT>(slot) + 1;
  }
  draw.targets += std::format(" ds {}", Describe(depth_resource.Get()));
  for (size_t slot = colour_count; slot < uavs.size(); ++slot) {
    if (uavs[slot] == nullptr) continue;
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    uavs[slot]->GetDesc(&desc);
    draw.targets += std::format(" u{} {}{}", slot, Describe(ResourceOf(uavs[slot]).Get()),
                                desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER ? std::format(" flags {}", desc.Buffer.Flags) : "");
    // The OIT lists (6FB93650): heads a raw buffer, nodes a structured one with its counter.
    if (row->family == ForwardFamily::OIT_FOLIAGE && desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER) {
      if ((desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_RAW) != 0) {
        state.oit_heads = uavs[slot];
      }
      if ((desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_COUNTER) != 0) {
        state.oit_nodes = uavs[slot];
      }
    }
  }
  // Blend (target 0), depth, stencil, raster.
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {.RenderTarget = {{.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  if (blend) {
    blend->GetDesc(&blend_desc);
  }
  const auto& target0 = blend_desc.RenderTarget[0];
  draw.state = std::format("blend {} {}/{}/{} a {}/{}/{} mask {:X} a2c {} factor {} {} {} {}", target0.BlendEnable != FALSE, static_cast<int>(target0.SrcBlend),
                           static_cast<int>(target0.DestBlend), static_cast<int>(target0.BlendOp), static_cast<int>(target0.SrcBlendAlpha),
                           static_cast<int>(target0.DestBlendAlpha), static_cast<int>(target0.BlendOpAlpha), target0.RenderTargetWriteMask,
                           blend_desc.AlphaToCoverageEnable != FALSE, factor[0], factor[1], factor[2], factor[3]);
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_ref = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_ref);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  if (depth_state) {
    depth_state->GetDesc(&depth_desc);
  }
  draw.state += std::format(" | depth {} func {} write {} stencil {} ref {} read {:X} write {:X} front {}/{}/{}/{}", depth_desc.DepthEnable != FALSE,
                            static_cast<int>(depth_desc.DepthFunc), depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL, depth_desc.StencilEnable != FALSE,
                            stencil_ref, depth_desc.StencilReadMask, depth_desc.StencilWriteMask, static_cast<int>(depth_desc.FrontFace.StencilFunc),
                            static_cast<int>(depth_desc.FrontFace.StencilPassOp), static_cast<int>(depth_desc.FrontFace.StencilFailOp),
                            static_cast<int>(depth_desc.FrontFace.StencilDepthFailOp));
  ComPtr<ID3D11RasterizerState> raster;
  native->RSGetState(raster.GetAddressOf());
  D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
  if (raster) {
    raster->GetDesc(&raster_desc);
  }
  draw.state += std::format(" | cull {} ccw {} scissor {}", static_cast<int>(raster_desc.CullMode), raster_desc.FrontCounterClockwise != FALSE,
                            raster_desc.ScissorEnable != FALSE);
  // The first reader: shadowmap_PS (its splits, fade and bounds: the game's shadow reach) and its atlas.
  if (row->kind == ForwardKind::READER && state.atlas == 0) {
    ID3D11ShaderResourceView* atlas_view = nullptr;
    native->PSGetShaderResources(row->atlas_slot, 1, &atlas_view);
    const ComPtr<ID3D11Resource> atlas = ResourceOf(atlas_view);
    if (atlas_view != nullptr) {
      atlas_view->Release();
    }
    state.atlas = reinterpret_cast<uintptr_t>(atlas.Get());
    ID3D11Buffer* constants = nullptr;
    UINT first_constant = 0;
    UINT constant_count = 0;
    if (ComPtr<ID3D11DeviceContext1> context1; SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->PSGetConstantBuffers1(row->shadow_slot, 1, &constants, &first_constant, &constant_count);
    } else {
      native->PSGetConstantBuffers(row->shadow_slot, 1, &constants);
    }
    if (constants != nullptr) {
      // g_fFadeRange at byte 544, g_iSplitCount 556, g_split_distances 576 (a float a register), g_split_uv_texture_bounds 656.
      const auto c = frame_trace::ReadBuffer<float>(native, constants, (first_constant * 16) + 544, 44);
      constants->Release();
      if (!c.empty()) {
        state.shadow_constants = std::format("ps {:08X} b{} atlas t{} {}: fade {} {}, split count {}, distances {} {} {} {} {}, bounds", pixel_shader,
                                             row->shadow_slot, row->atlas_slot, Describe(atlas.Get()), c[0], c[1], c[3], c[8], c[12], c[16], c[20], c[24]);
        for (size_t split = 0; split < 4; ++split) {
          state.shadow_constants += std::format(" ({} {} {} {})", c[28 + (4 * split)], c[29 + (4 * split)], c[30 + (4 * split)], c[31 + (4 * split)]);
        }
      }
    }
  }
  // The main view's depth, copied at its first census draw there; the replays on that copy (the draws on that depth).
  if (!state.depth && depth_resource && draw.main_view) {
    ComPtr<ID3D11Texture2D> source;
    D3D11_TEXTURE2D_DESC desc = {};
    D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {};
    depth_target->GetDesc(&view_desc);
    view_desc.Flags = 0;
    if (SUCCEEDED(depth_resource.As(&source))) {
      source->GetDesc(&desc);
      desc.CPUAccessFlags = 0;
      desc.MiscFlags = 0;
      if (SUCCEEDED(state.device->CreateTexture2D(&desc, nullptr, state.depth.GetAddressOf()))
          && SUCCEEDED(state.device->CreateDepthStencilView(state.depth.Get(), &view_desc, state.depth_view.GetAddressOf()))) {
        native->CopyResource(state.depth.Get(), source.Get());
        state.depth_source = reinterpret_cast<uintptr_t>(depth_resource.Get());
        state.depth_note = std::format("copied at draw {} ({})", index, Describe(depth_resource.Get()));
      } else {
        state.depth.Reset();
        state.depth_note = std::format("not copied ({})", Describe(depth_resource.Get()));
      }
    }
  }
  if (state.depth_view && reinterpret_cast<uintptr_t>(depth_resource.Get()) == state.depth_source) {
    std::array<D3D11_COMPARISON_FUNC, TESTS> functions = {depth_desc.DepthEnable != FALSE ? depth_desc.DepthFunc : D3D11_COMPARISON_ALWAYS,
                                                           D3D11_COMPARISON_ALWAYS, D3D11_COMPARISON_LESS, D3D11_COMPARISON_EQUAL};
    const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_OCCLUSION};
    std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> no_uavs = {};
    native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, state.depth_view.Get(), 0, static_cast<UINT>(no_uavs.size()), no_uavs.data(), nullptr);
    // No stream output for the replays (with the game's targets bound each would append its vertices to them).
    std::array<ID3D11Buffer*, D3D11_SO_BUFFER_SLOT_COUNT> stream_out = {};
    native->SOGetTargets(static_cast<UINT>(stream_out.size()), stream_out.data());
    std::array<ComPtr<ID3D11Buffer>, D3D11_SO_BUFFER_SLOT_COUNT> stream_out_refs;  // owned here (the Get added references)
    for (size_t slot = 0; slot < stream_out.size(); ++slot) stream_out_refs[slot].Attach(stream_out[slot]);
    const bool streams_out = std::ranges::any_of(stream_out, [](ID3D11Buffer* buffer) { return buffer != nullptr; });
    if (streams_out) {
      native->SOSetTargets(0, nullptr, nullptr);
    }
    for (size_t test = 0; test < TESTS; ++test) {
      const D3D11_DEPTH_STENCIL_DESC replay_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = functions[test]};
      ComPtr<ID3D11DepthStencilState> replay_state;
      if (FAILED(state.device->CreateDepthStencilState(&replay_desc, replay_state.GetAddressOf()))
          || FAILED(state.device->CreateQuery(&query_desc, draw.queries[test].GetAddressOf()))) {
        draw.queries[test].Reset();
        continue;
      }
      native->OMSetDepthStencilState(replay_state.Get(), 0);
      native->Begin(draw.queries[test].Get());
      if (indirect_buffer.handle != 0) {
        auto* arguments = reinterpret_cast<ID3D11Buffer*>(indirect_buffer.handle);
        if (std::string_view(kind) == "indirect indexed") {
          native->DrawIndexedInstancedIndirect(arguments, static_cast<UINT>(indirect_offset));
        } else {
          native->DrawInstancedIndirect(arguments, static_cast<UINT>(indirect_offset));
        }
      } else if (std::string_view(kind) == "indexed") {
        native->DrawIndexedInstanced(count, instances, first, base, first_instance);
      } else {
        native->DrawInstanced(count, instances, first, first_instance);
      }
      native->End(draw.queries[test].Get());
    }
    draw.replayed = true;
    // The game's again: its targets, UAVs (their counters kept), depth state, stream output (offset -1 = each buffer's
    // BufferFilledSize: the game's bind set it to the game's offset and its draws since moved it on, so the game appends
    // where it would have [D3D11: ID3D11DeviceContext::SOSetTargets, pOffsets; D3D11.3 functional spec section 14.4 Current
    // Stream Output Location: "defining the starting offset also redefines the BufferFilledSize value"]).
    std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> keep = {};
    keep.fill(UINT32_MAX);
    native->OMSetRenderTargetsAndUnorderedAccessViews(colour_count, colours.data(), depth_target, colour_count,
                                                      static_cast<UINT>(uavs.size()) - colour_count, uavs.data() + colour_count, keep.data());
    native->OMSetDepthStencilState(depth_state.Get(), stencil_ref);
    if (streams_out) {
      std::array<UINT, D3D11_SO_BUFFER_SLOT_COUNT> append = {};
      append.fill(UINT32_MAX);
      native->SOSetTargets(static_cast<UINT>(stream_out.size()), stream_out.data(), append.data());
    }
  }
  state.census.push_back(std::move(draw));
}

inline bool OnDraw(reshade::api::command_list* cmd_list, uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) {
  OnAnyDraw(cmd_list, "draw", vertex_count, instance_count, first_vertex, 0, first_instance, {0}, 0);
  return false;
}

inline bool OnDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                          int32_t vertex_offset, uint32_t first_instance) {
  OnAnyDraw(cmd_list, "indexed", index_count, instance_count, first_index, vertex_offset, first_instance, {0}, 0);
  return false;
}

inline bool OnIndirect(reshade::api::command_list* cmd_list, reshade::api::indirect_command type, reshade::api::resource buffer, uint64_t offset,
                       uint32_t, uint32_t) {
  if (type == reshade::api::indirect_command::draw) {
    OnAnyDraw(cmd_list, "indirect", 0, 0, 0, 0, 0, buffer, offset);
  } else if (type == reshade::api::indirect_command::draw_indexed) {
    OnAnyDraw(cmd_list, "indirect indexed", 0, 0, 0, 0, 0, buffer, offset);
  }
  return false;
}

// The census frame's per-frame parts let go (not the device).
inline void Clear() {
  state.draws = 0;
  state.first_after_trace = UINT32_MAX;
  state.first_after_tonemap = UINT32_MAX;
  state.census.clear();
  state.gbuffer = {};
  state.foliage_gbuffer = 0;
  state.grass_gbuffer = 0;
  state.depth_only.clear();
  state.other_readers.clear();
  state.depth.Reset();
  state.depth_view.Reset();
  state.depth_source = 0;
  state.depth_note = "no census draw had a depth target";
  state.shadow_constants = "no reader drew";
  state.atlas = 0;
  state.oit_heads.Reset();
  state.oit_nodes.Reset();
  state.oit.clear();
}

// Each present: starts a requested census frame, ends it, writes the file once its queries answered.
inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  const std::lock_guard lock(state.mutex);
  if (state.phase == Phase::IDLE || queue->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(queue->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (state.phase != Phase::REQUESTED && device != state.device) return;
  switch (state.phase) {
    case Phase::REQUESTED:
      Clear();
      state.device = device;
      state.phase = Phase::CENSUS;
      state.in_frame.store(true);
      break;
    case Phase::CENSUS:
      state.in_frame.store(false);
      if (state.oit_nodes) {
        state.oit.push_back(std::format("at the present: {}", ReadLists(context)));
      }
      state.oit_heads.Reset();
      state.oit_nodes.Reset();
      state.depth.Reset();
      state.depth_view.Reset();
      state.presents_waited = 0;
      state.phase = Phase::READING;
      break;
    case Phase::READING: {
      const bool answered = std::ranges::all_of(state.census, [&](const Draw& draw) {
        return std::ranges::all_of(draw.queries, [&](const ComPtr<ID3D11Query>& query) {
          return !query || context->GetData(query.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        });
      });
      if (!answered && ++state.presents_waited <= WAIT_PRESENTS) break;
      // The census read (the queries answered, or "-" where one gave nothing in WAIT_PRESENTS presents), the file written.
      const auto in = [](const Keys& keys, uint64_t mesh, uint64_t instance) {
        return std::format("{}/{}", keys.meshes.contains(mesh) ? "mesh" : "-", keys.instances.contains(instance) ? "instance" : "-");
      };
      const Keys none;
      const auto shadow_pass = state.depth_only.find(state.atlas != 0 ? state.atlas : static_cast<uintptr_t>(rt_scene::internal::shadow_map.load(std::memory_order_relaxed)));
      const Keys& sun_map = (shadow_pass != state.depth_only.end()) ? shadow_pass->second : none;
      constexpr std::array<const char*, 4> KINDS = {"reader", "twin", "never shadowed", "not sun-lit"};
      constexpr std::array<const char*, 4> FAMILIES = {"rigid", "units", "oit foliage", "water"};
      std::string text = std::format(
          "Forward census (G1 I0): {} draws this frame; the first after the trace {}, after the tone mapper {}; {} census draws.\n"
          "Depth: {}. shadowmap_PS: {}.\n"
          "Samples (pixels x MSAA): the draw replayed on the main view's depth copy with its own depth test, always, in front (LESS), on (EQUAL); "
          "behind = always - front - on.\n"
          "G-buffer / shadow pass: its mesh and its instance (mesh + placement) among this frame's G-buffer scene draws / the sun map's depth-only draws.\n\n"
          "draw\tps\tvs\tkind\tfamily\tset\tldr\tbuilds\tmain view\tafter trace\tafter occlusion\tafter tone mapper\tcommand\tcount\tinstances\t"
          "own\talways\tfront\ton\tbehind\tG-buffer\tshadow pass\ttargets\tstate\n",
          state.draws, state.first_after_trace, state.first_after_tonemap, state.census.size(), state.depth_note, state.shadow_constants);
      struct Sum {
        uint32_t draws = 0;
        std::array<uint64_t, TESTS> pixels = {};
      };
      std::map<uint32_t, Sum> by_shader;
      uint32_t ldr_draws = 0;
      for (const auto& draw : state.census) {
        std::array<uint64_t, TESTS> pixels = {};
        std::array<bool, TESTS> read = {};
        for (size_t test = 0; test < TESTS; ++test) {
          read[test] = draw.queries[test] && context->GetData(draw.queries[test].Get(), &pixels[test], sizeof(uint64_t), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        }
        const auto value = [&](size_t test) { return (draw.replayed && read[test]) ? std::to_string(pixels[test]) : std::string("-"); };
        const bool all = draw.replayed && std::ranges::all_of(read, [](bool done) { return done; });
        const std::string behind = all ? std::to_string(pixels[ALWAYS] - std::min(pixels[ALWAYS], pixels[FRONT] + pixels[ON])) : "-";
        text += std::format("{}\t{:08X}\t{:08X}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", draw.index, draw.pixel_shader,
                            draw.vertex_shader, KINDS[static_cast<size_t>(draw.row->kind)], FAMILIES[static_cast<size_t>(draw.row->family)],
                            draw.row->set == ForwardSet::TDD ? "TDD" : "vanilla", draw.row->ldr,
                            draw.row->builds, draw.main_view, draw.after_trace, draw.after_occlusion, draw.after_tonemap, draw.kind, draw.count,
                            draw.instances, value(OWN), value(ALWAYS), value(FRONT), value(ON), behind, in(state.gbuffer, draw.mesh, draw.instance),
                            in(sun_map, draw.mesh, draw.instance), draw.targets, draw.state);
        auto& sum = by_shader[draw.pixel_shader];
        ++sum.draws;
        for (size_t test = 0; test < TESTS; ++test) sum.pixels[test] += read[test] ? pixels[test] : 0;
        ldr_draws += draw.row->ldr ? 1 : 0;
      }
      text += "\nBy pixel shader: ps, draws, pixels own / always / front / on\n";
      for (const auto& [shader, sum] : by_shader) {
        text += std::format("{:08X}\t{}\t{}\t{}\t{}\t{}\n", shader, sum.draws, sum.pixels[OWN], sum.pixels[ALWAYS], sum.pixels[FRONT], sum.pixels[ON]);
      }
      text += std::format("\nHDR-off (gamma_correct_ldr) row draws: {}.\n", ldr_draws);
      text += std::format("G-buffer scene draws before the trace: {} ({} meshes, {} instances); foliage {}, grass {}.\n", state.gbuffer.draws,
                          state.gbuffer.meshes.size(), state.gbuffer.instances.size(), state.foliage_gbuffer, state.grass_gbuffer);
      text += "Scene shaders' depth-only draws by depth target (the sun map's is the shadow pass):\n";
      for (const auto& [target, keys] : state.depth_only) {
        text += std::format("  {}{}: {} draws, {} meshes, {} instances\n", keys.target, target == state.atlas ? " (the readers' atlas)" : "", keys.draws,
                            keys.meshes.size(), keys.instances.size());
      }
      text += "Other pixel shaders reading a sun atlas (no census row, no sun draw): ";
      for (const auto& [shader, draws] : state.other_readers) text += std::format("{:08X} x{} ", shader, draws);
      text += state.other_readers.empty() ? "none.\n" : "\n";
      text += std::format("OIT lists by batch ({} batches, every one read):\n", state.oit.size());
      for (const auto& batch : state.oit) text += "  " + batch + "\n";
      if (state.oit.empty()) {
        text += "  none (no OIT draw with heads and nodes, or Alpha Blend OIT off).\n";
      }
      std::wstring exe(32768, L'\0');
      exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
      const auto path = std::filesystem::path(exe).parent_path() / "tw_forward_census.txt";
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      file.close();
      if (file.fail()) {
        renodx::utils::log::e(std::format("[Total War] Forward census: {} census draws of {} draws, NOT saved: {} could not be written.", state.census.size(),
                                          state.draws, path.string()));
      } else {
        renodx::utils::log::i(std::format("[Total War] Forward census: {} census draws of {} draws, saved to {}.", state.census.size(), state.draws,
                                          path.string()));
      }
      Clear();
      state.device.Reset();
      state.phase = Phase::IDLE;
      break;
    }
    case Phase::IDLE:
      break;
  }
}

// The run's device going away, or the add-on unloading (nullptr): nothing running, everything let go.
inline void OnDestroyDevice(reshade::api::device* destroyed) {
  const std::lock_guard lock(state.mutex);
  if (destroyed != nullptr) {
    if (destroyed->get_api() != reshade::api::device_api::d3d11) return;
    auto* native = reinterpret_cast<ID3D11Device*>(destroyed->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native != state.device.Get()) return;
  }
  if (state.phase != Phase::IDLE) {
    renodx::utils::log::w("[Total War] Forward census: stopped (the device went away or the add-on unloaded), nothing saved: run it again.");
  }
  state.in_frame.store(false);
  state.phase = Phase::IDLE;
  Clear();
  state.device.Reset();
}

}  // namespace internal

// `suns`: the add-on's sun draws (kept while installed: their pixel shaders read the atlas and are no forward rows).
inline void Install(std::span<const light_bounce::SunDraw> suns) {
  {
    const std::lock_guard lock(internal::state.mutex);
    internal::state.suns = suns;
  }
  reshade::register_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(internal::OnIndirect);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(internal::OnIndirect);
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  internal::OnDestroyDevice(nullptr);
  const std::lock_guard lock(internal::state.mutex);
  internal::state.suns = {};
}

inline renodx::utils::settings::Setting* Button(const std::string& section) {
  return new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = "Forward Census (One Frame)",
      .section = section,
      .tooltip = "The next frame's forward-lit draws (units, buildings, water, OIT leaves), saved as tw_forward_census.txt\n"
                 "next to the game's exe (a pause while it reads them; the outcome in ReShade.log).",
      // The next frame's census (none while one runs).
      .on_change = []() {
        const std::lock_guard lock(internal::state.mutex);
        if (internal::state.phase == internal::Phase::IDLE) {
          internal::state.phase = internal::Phase::REQUESTED;
        }
      },
  };
}

}  // namespace twattila::forward_census
