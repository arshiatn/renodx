/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "./frame_trace.hpp"
#include "./rt_material.hpp"
#include "./vertex_fetch.hpp"

// The hit materials' one-frame log (R-2386; debug: ReShade.ini [renodx] FrameTraceReads=1 with FrameTrace=1 or
// renodx_trace_now, frame_trace.hpp's draw_reads): what no shader's code tells of the game's materials. After a traced
// draw's line:
// - " blend state": the terrain's layers, rocks, custom tiles, joins and tiles' depth and the grass (STATE_SHADERS): the
//   whole blend, depth, stencil and rasterizer state and the targets' formats, once a different state; a join's constant
//   buffers beside it;
// - " material": each G-buffer writer's draw: its input layout, role textures (usage, bind and misc flags), vertices and
//   instances; its burning instances (the burn value and the place);
// - " light": the point lights' instances (place, reach, colour);
// - " depth draw" / " material draw": the rocks' and custom tiles' depth draws, and whether their material draws come later
//   (the same vertex, index and instance buffers with their offsets, the same indices and instances).
// At the first draw of the frame after: the depth draws without a material draw, and the game's F0 a family as a histogram.
namespace twattila::rt_material::log {

namespace internal {

using Microsoft::WRL::ComPtr;

struct StateShader {
  uint32_t hash = 0;
  bool join = false;  // the full-screen pass that divides the terrain's sums into the G-buffer
};
// Vanilla's, then TDD's.
constexpr auto STATE_SHADERS = std::to_array<StateShader>({
    {.hash = 0x60A41D54},
    {.hash = 0xF8E3854B},
    {.hash = 0x1235D351},
    {.hash = 0x17F0F5DC},
    {.hash = 0x315E9639},
    {.hash = 0xFC1FFD63},
    {.hash = 0xF0B084E0},
    {.hash = 0x4EF8E3EA, .join = true},
    {.hash = 0x03D1BE47, .join = true},
    {.hash = 0xC219B2B6, .join = true},
    {.hash = 0xF300474D, .join = true},
    {.hash = 0x7B0FF908},
    {.hash = 0x39F985CD},
    {.hash = 0x57591D38},
    {.hash = 0x9AE10D4F},
    {.hash = 0x932C7489},
    {.hash = 0x0C3433AB},
    {.hash = 0x41741DC5},
    {.hash = 0x9F311B72, .join = true},
    {.hash = 0x0E413749, .join = true},
    {.hash = 0x3C8F0186, .join = true},
    {.hash = 0xDB48F972, .join = true},
    {.hash = 0x7A90748A, .join = true},
    {.hash = 0x78D5A2EC},
    {.hash = 0xC4631712},
    {.hash = 0xA196A465},
    {.hash = 0x23A8968D},
    {.hash = 0xF348EED4},
});

// The vertex shaders that draw a mesh's depth and, later in the frame, its material.
struct DepthPair {
  uint32_t depth = 0;
  uint32_t material = 0;
};
constexpr auto DEPTH_PAIRS = std::to_array<DepthPair>({
    {.depth = 0xE03E161C, .material = 0x758C250B},  // the rocks
    {.depth = 0x829CDC4F, .material = 0xD8DA0B13},  // the custom tiles
    {.depth = 0xF1C6020E, .material = 0x6A0D0455},
    {.depth = 0x0BF40414, .material = 0xBC15D489},  // TDD's
    {.depth = 0x7E9E7121, .material = 0x44EBD517},
});

// A mesh as a draw names it: its vertex buffer and offset, index buffer, first index, count, base vertex.
using MeshKey = std::tuple<const void*, uint32_t, const void*, uint32_t, uint32_t, int32_t>;
struct DepthDraw {
  uint32_t shader = 0;
  MeshKey mesh;
  const void* instance_buffer = nullptr;  // the second vertex buffer
  uint32_t instance_offset = 0;
  uint32_t first_instance = 0;
  uint32_t instances = 0;
  bool found = false;  // its material draw

  bool operator==(const DepthDraw&) const = default;
};

constexpr uint32_t F0_PAIRS = 4096;
constexpr uint32_t F0_BINS = 16;
// rt_material_f0.cs_5_0.hlsl's: each bin's upper edge but the last one's.
constexpr std::array<float, F0_BINS - 1> F0_EDGES = {0.005f, 0.01f, 0.02f, 0.03f, 0.04f, 0.05f, 0.06f, 0.07f, 0.08f, 0.1f, 0.15f, 0.2f, 0.3f, 0.5f, 0.8f};
// A family's pair of maps. Skin apart: its reflectance is the scale of a Phong term, no F0.
using F0Key = std::tuple<Family, bool, ComPtr<ID3D11Resource>, ComPtr<ID3D11Resource>>;

struct State {
  std::mutex mutex;
  std::span<const uint32_t> light_shaders;
  std::span<const uint8_t> f0_code;
  std::set<std::pair<uint32_t, std::string>> states;
  std::vector<DepthDraw> depth_draws;
  std::map<F0Key, uint32_t> f0_rows;  // each pair's row in `histogram`
  uint32_t f0_dropped = 0;            // pairs past F0_PAIRS
  ComPtr<ID3D11ComputeShader> f0_shader;
  ComPtr<ID3D11Buffer> histogram;
  ComPtr<ID3D11UnorderedAccessView> histogram_view;
  ComPtr<ID3D11Buffer> f0_constants;
  ComPtr<ID3D11SamplerState> f0_sampler;
};
static State state;

// The draw's instances of an instanced float input, `count` floats each; empty: not in the layout, or not floats.
inline std::vector<std::array<float, 4>> ReadInstances(const frame_trace::Draw& draw, std::string_view semantic, uint32_t index, uint32_t count) {
  std::vector<std::array<float, 4>> instances;
  const auto element = std::ranges::find_if(draw.layout, [&](const auto& candidate) {
    return candidate.per_instance && candidate.index == index && candidate.semantic == semantic;
  });
  if (element == draw.layout.end()) return instances;
  const auto format = static_cast<DXGI_FORMAT>(element->format);
  const uint32_t floats = (format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 4 : format == DXGI_FORMAT_R32G32B32_FLOAT ? 3
                                                                      : format == DXGI_FORMAT_R32G32_FLOAT      ? 2
                                                                      : format == DXGI_FORMAT_R32_FLOAT         ? 1
                                                                                                                : 0);
  ComPtr<ID3D11Buffer> buffer;
  UINT stride = 0;
  UINT offset = 0;
  draw.context->IAGetVertexBuffers(element->slot, 1, buffer.GetAddressOf(), &stride, &offset);
  if (floats < count || !buffer || stride == 0) return instances;
  const UINT first = offset + (draw.first_instance * stride);
  const auto bytes = frame_trace::ReadBuffer<uint8_t>(draw.context, buffer.Get(), first, draw.instances * stride);
  for (size_t at = element->offset; at + (floats * 4) <= bytes.size(); at += stride) {
    std::memcpy(instances.emplace_back().data(), bytes.data() + at, size_t{floats} * 4);
  }
  return instances;
}

// Where a layout's instances keep their burn (tests.cpp of test/tw_hit_materials: TEXCOORD7.x at the pixel shader, the units'
// TEXCOORD7.z, the trees' TEXCOORD5.z / .w) and the three rows that place them.
struct BurnInput {
  Layout layout = {};
  std::string_view semantic;
  uint32_t index = 0;
  uint32_t component = 0;
  std::string_view rows;
  uint32_t first_row = 0;
};
constexpr auto BURN_INPUTS = std::to_array<BurnInput>({
    {.layout = Layout::RIGID, .semantic = "POSITION", .index = 6, .component = 0, .rows = "POSITION", .first_row = 1},
    {.layout = Layout::UNIT, .semantic = "TEXCOORD", .index = 7, .component = 0, .rows = "TEXCOORD", .first_row = 0},
    {.layout = Layout::BRANCH, .semantic = "TEXCOORD", .index = 6, .component = 2, .rows = "TEXCOORD", .first_row = 0},
    {.layout = Layout::LEAF, .semantic = "TEXCOORD", .index = 6, .component = 2, .rows = "TEXCOORD", .first_row = 0},
});
}  // namespace internal

// `light_shaders`: the pixel shaders of the game's point lights; `f0_code`: rt_material_f0's. Both live as long as the add-on.
inline void Install(std::span<const uint32_t> light_shaders, std::span<const uint8_t> f0_code) {
  internal::state.light_shaders = light_shaders;
  internal::state.f0_code = f0_code;
}

// frame_trace::Options' draw_reads.
inline std::string Read(const frame_trace::Draw& draw) {
  using namespace internal;
  const std::lock_guard lock(state.mutex);
  ID3D11DeviceContext* context = draw.context;
  if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return "";
  std::string text;
  if (draw.next_frame) {
    if (state.states.empty() && state.depth_draws.empty() && state.f0_rows.empty()) return "";
    // After the traced frame: what it left open, and the F0 counts; then the log is as before it.
    text = std::format("\n  depth draws {}, without a material draw {}:", state.depth_draws.size(),
                       std::ranges::count(state.depth_draws, false, &DepthDraw::found));
    for (size_t i = 0; i < state.depth_draws.size(); ++i) {
      if (!state.depth_draws[i].found) text += std::format(" {}", i);
    }
    if (!state.f0_rows.empty()) {
      const auto counts = frame_trace::ReadBuffer<uint32_t>(context, state.histogram.Get(), 0, F0_PAIRS * F0_BINS);
      std::map<std::pair<Family, bool>, std::pair<uint32_t, std::array<uint64_t, F0_BINS>>> families;
      for (const auto& [key, row] : state.f0_rows) {
        auto& [pairs, bins] = families[{std::get<0>(key), std::get<1>(key)}];
        ++pairs;
        for (size_t bin = 0; bin < F0_BINS && !counts.empty(); ++bin) bins[bin] += counts[(size_t{row} * F0_BINS) + bin];
      }
      text += "\n  F0 bins under";
      for (const float edge : F0_EDGES) text += std::format(" {}", edge);
      text += std::format(" 1; pairs left out {}", state.f0_dropped);
      for (const auto& [family, counted] : families) {
        text += std::format("\n  F0 family {}{} pairs {}:", static_cast<int>(family.first), (family.second ? " skin" : ""), counted.first);
        for (const uint64_t count : counted.second) text += std::format(" {}", count);
      }
    }
    state.states.clear();
    state.depth_draws.clear();
    state.f0_rows.clear();
    state.f0_dropped = 0;
    state.f0_sampler.Reset();  // the objects are made anew (the counts from 0) at the next traced frame
    return text;
  }
  // The rocks' and custom tiles' draws: a depth draw kept, a material draw matched to the first one of its mesh and instances
  // still open (the key S4's records have); one of the same mesh with other instances is named beside it.
  const auto pair = std::ranges::find_if(DEPTH_PAIRS, [&](const DepthPair& candidate) {
    return candidate.depth == draw.vertex_shader || candidate.material == draw.vertex_shader;
  });
  if (pair != DEPTH_PAIRS.end()) {
    DepthDraw current = {.shader = pair->depth, .first_instance = draw.first_instance, .instances = draw.instances};
    std::array<ComPtr<ID3D11Buffer>, 2> vertices;
    ComPtr<ID3D11Buffer> indices;
    std::array<UINT, 2> strides = {};
    std::array<UINT, 2> offsets = {};
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    for (UINT slot = 0; slot < 2; ++slot) context->IAGetVertexBuffers(slot, 1, vertices[slot].GetAddressOf(), &strides[slot], &offsets[slot]);
    context->IAGetIndexBuffer(indices.GetAddressOf(), &format, nullptr);
    current.mesh = {vertices[0].Get(), offsets[0], vertex_fetch::GameIndexBuffer({.buffer = indices.Get(), .format = format}).buffer, draw.first, draw.count, draw.base_vertex};
    current.instance_buffer = vertices[1].Get();
    current.instance_offset = offsets[1];
    if (draw.vertex_shader == pair->depth) {
      state.depth_draws.push_back(current);
      text += std::format("\n  depth draw {}", state.depth_draws.size() - 1);
    } else {
      const auto open = std::ranges::find(state.depth_draws, current);
      const auto same_mesh = std::ranges::find_if(state.depth_draws, [&](const DepthDraw& depth) {
        return !depth.found && depth.shader == current.shader && depth.mesh == current.mesh;
      });
      if (open != state.depth_draws.end()) {
        open->found = true;
        text += std::format("\n  material draw of depth draw {}", open - state.depth_draws.begin());
      } else {
        text += "\n  material draw of no depth draw";
        if (same_mesh != state.depth_draws.end()) text += std::format(" (depth draw {}: its mesh, other instances)", same_mesh - state.depth_draws.begin());
      }
    }
  }
  if (const auto shader = std::ranges::find(STATE_SHADERS, draw.pixel_shader, &StateShader::hash); shader != STATE_SHADERS.end()) {
    // The bound output state whole (D3D11's numbers): what the draw adds to its targets and which faces it shows.
    ComPtr<ID3D11BlendState> blend;
    std::array<float, 4> factor = {};
    UINT sample_mask = 0;
    context->OMGetBlendState(blend.GetAddressOf(), factor.data(), &sample_mask);
    D3D11_BLEND_DESC blend_desc = CD3D11_BLEND_DESC(D3D11_DEFAULT);
    if (blend) blend->GetDesc(&blend_desc);
    std::string output = std::format(" factor {} {} {} {} mask {:08X} coverage {} independent {}", factor[0], factor[1], factor[2], factor[3], sample_mask,
                                     blend_desc.AlphaToCoverageEnable, blend_desc.IndependentBlendEnable);
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    ComPtr<ID3D11DepthStencilView> depth_view;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.GetAddressOf());
    for (size_t slot = 0; slot < targets.size(); ++slot) {
      ComPtr<ID3D11RenderTargetView> target;
      target.Attach(targets[slot]);
      if (!target) continue;
      const auto& form = blend_desc.RenderTarget[blend_desc.IndependentBlendEnable != FALSE ? slot : 0];
      D3D11_RENDER_TARGET_VIEW_DESC view_desc = {};
      target->GetDesc(&view_desc);
      ComPtr<ID3D11Resource> resource;
      target->GetResource(resource.GetAddressOf());
      D3D11_TEXTURE2D_DESC desc = {};
      if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
      output += std::format("\n   rt{} f{} v{} blend {} colour {} {} {} alpha {} {} {} write {:x}", slot, static_cast<int>(desc.Format),
                            static_cast<int>(view_desc.Format), form.BlendEnable, static_cast<int>(form.SrcBlend), static_cast<int>(form.DestBlend),
                            static_cast<int>(form.BlendOp), static_cast<int>(form.SrcBlendAlpha), static_cast<int>(form.DestBlendAlpha),
                            static_cast<int>(form.BlendOpAlpha), form.RenderTargetWriteMask);
    }
    ComPtr<ID3D11DepthStencilState> depth;
    UINT stencil_ref = 0;
    context->OMGetDepthStencilState(depth.GetAddressOf(), &stencil_ref);
    D3D11_DEPTH_STENCIL_DESC depth_desc = CD3D11_DEPTH_STENCIL_DESC(D3D11_DEFAULT);
    if (depth) depth->GetDesc(&depth_desc);
    D3D11_DEPTH_STENCIL_VIEW_DESC depth_view_desc = {};
    if (depth_view) depth_view->GetDesc(&depth_view_desc);
    const auto face = [](const D3D11_DEPTH_STENCILOP_DESC& op) {
      return std::format("{} {} {} {}", static_cast<int>(op.StencilFunc), static_cast<int>(op.StencilPassOp), static_cast<int>(op.StencilFailOp),
                         static_cast<int>(op.StencilDepthFailOp));
    };
    output += std::format("\n   depth v{} flags {} on {} write {} func {} stencil {} ref {} read {:x} write {:x} front {} back {}",
                          static_cast<int>(depth_view_desc.Format), depth_view_desc.Flags, depth_desc.DepthEnable, static_cast<int>(depth_desc.DepthWriteMask),
                          static_cast<int>(depth_desc.DepthFunc), depth_desc.StencilEnable, stencil_ref, depth_desc.StencilReadMask, depth_desc.StencilWriteMask,
                          face(depth_desc.FrontFace), face(depth_desc.BackFace));
    ComPtr<ID3D11RasterizerState> rasterizer;
    context->RSGetState(rasterizer.GetAddressOf());
    D3D11_RASTERIZER_DESC raster = CD3D11_RASTERIZER_DESC(D3D11_DEFAULT);
    if (rasterizer) rasterizer->GetDesc(&raster);
    output += std::format("\n   raster fill {} cull {} ccw {} bias {} {} {} clip {} scissor {} multisample {}", static_cast<int>(raster.FillMode),
                          static_cast<int>(raster.CullMode), raster.FrontCounterClockwise, raster.DepthBias, raster.DepthBiasClamp,
                          raster.SlopeScaledDepthBias, raster.DepthClipEnable, raster.ScissorEnable, raster.MultisampleEnable);
    if (state.states.emplace(draw.pixel_shader, output).second) {
      text += "\n  blend state" + output;
      if (shader->join) {
        std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
        context->PSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
        for (size_t slot = 0; slot < buffers.size(); ++slot) {
          ComPtr<ID3D11Buffer> buffer;
          buffer.Attach(buffers[slot]);
          if (!buffer) continue;
          D3D11_BUFFER_DESC desc = {};
          buffer->GetDesc(&desc);
          text += std::format("\n   b{} {} bytes:", slot, desc.ByteWidth);
          for (const float value : frame_trace::ReadBuffer<float>(context, buffer.Get(), 0, desc.ByteWidth / 4)) text += std::format(" {}", value);
        }
      }
    }
  }
  if (const auto map = FindMap(draw.pixel_shader); map) {
    text += std::format("\n  material family {} vertices {} instances {}", static_cast<int>(map->family), draw.count, draw.instances);
    text += "\n  layout";
    for (const auto& element : draw.layout) {
      text += std::format(" {}{} f{} vb{}+{}{}", element.semantic, element.index, static_cast<int>(element.format), element.slot, element.offset,
                          (element.per_instance ? " instanced" : ""));
    }
    text += "\n  textures";
    for (size_t role = 0; role < ROLE_COUNT; ++role) {
      const uint8_t slot = map->textures[role];
      if (slot == NO_SLOT) continue;
      text += std::format(" [{} t{}", std::ranges::find(ROLE_NAMES, static_cast<Role>(role), &RoleName::role)->name, slot);
      ComPtr<ID3D11ShaderResourceView> view;
      context->PSGetShaderResources(slot, 1, view.GetAddressOf());
      if (view) {
        ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) {
          D3D11_TEXTURE2D_DESC desc = {};
          texture->GetDesc(&desc);
          D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
          view->GetDesc(&view_desc);
          text += std::format(" {} {}x{} x{} mips {} f{} v{} usage {} bind {:x} cpu {:x} misc {:x}", static_cast<const void*>(resource.Get()), desc.Width,
                              desc.Height, desc.ArraySize, desc.MipLevels, static_cast<int>(desc.Format), static_cast<int>(view_desc.Format),
                              static_cast<int>(desc.Usage), desc.BindFlags, desc.CPUAccessFlags, desc.MiscFlags);
        } else {
          text += " no 2D texture";
        }
      } else {
        text += " none bound";
      }
      text += "]";
    }
    const auto input = std::ranges::find(BURN_INPUTS, LayoutOf(map->family), &BurnInput::layout);
    if (input != BURN_INPUTS.end() && (map->Slot(Role::FIRE) != NO_SLOT || map->Slot(Role::BURNT_DIFFUSE) != NO_SLOT)) {
      const auto burns = ReadInstances(draw, input->semantic, input->index, input->component + 1);
      const auto burning = [&](const std::array<float, 4>& burn) { return burn[input->component] > 0.f; };
      if (burns.empty()) {
        text += "\n  burning: not known (no such instance input)";
      } else if (std::ranges::any_of(burns, burning)) {
        std::array<std::vector<std::array<float, 4>>, 3> rows;
        for (uint32_t row = 0; row < 3; ++row) rows[row] = ReadInstances(draw, input->rows, input->first_row + row, 4);
        text += "\n  burning";
        for (size_t i = 0; i < burns.size(); ++i) {
          if (!burning(burns[i])) continue;
          text += std::format(" [{} burn {}", i, burns[i][input->component]);
          if (i < rows[0].size() && i < rows[1].size() && i < rows[2].size()) text += std::format(" at {} {} {}", rows[0][i][3], rows[1][i][3], rows[2][i][3]);
          text += "]";
        }
      }
    }
    // A pair of maps' F0, counted the first time a family shows it; the compute stage left as it was.
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
    std::array<ComPtr<ID3D11Resource>, 2> maps;
    if (!state.f0_code.empty() && map->Slot(Role::GLOSS) != NO_SLOT && map->Slot(Role::SPECULAR_COLOUR) != NO_SLOT) {
      context->PSGetShaderResources(map->Slot(Role::GLOSS), 1, views[0].GetAddressOf());
      context->PSGetShaderResources(map->Slot(Role::SPECULAR_COLOUR), 1, views[1].GetAddressOf());
    }
    const bool mapped = views[0] && views[1];
    bool made = state.f0_sampler != nullptr;
    if (mapped && !made) {
      ComPtr<ID3D11Device> device;
      context->GetDevice(device.GetAddressOf());
      const std::vector<uint32_t> zeros(size_t{F0_PAIRS} * F0_BINS);
      const D3D11_SUBRESOURCE_DATA init = {.pSysMem = zeros.data()};
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(zeros.size() * 4),
                                      .Usage = D3D11_USAGE_DEFAULT,
                                      .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
      D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
      view_desc.Buffer = {.FirstElement = 0, .NumElements = F0_PAIRS * F0_BINS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW};
      const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                               .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                               .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                               .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                               .MaxLOD = D3D11_FLOAT32_MAX};
      made = SUCCEEDED(device->CreateComputeShader(state.f0_code.data(), state.f0_code.size(), nullptr, state.f0_shader.ReleaseAndGetAddressOf()))
             && SUCCEEDED(device->CreateBuffer(&desc, &init, state.histogram.ReleaseAndGetAddressOf()))
             && SUCCEEDED(device->CreateUnorderedAccessView(state.histogram.Get(), &view_desc, state.histogram_view.ReleaseAndGetAddressOf()))
             && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, state.f0_constants.ReleaseAndGetAddressOf()))
             && SUCCEEDED(device->CreateSamplerState(&sampler_desc, state.f0_sampler.ReleaseAndGetAddressOf()));
    }
    if (mapped) {
      views[0]->GetResource(maps[0].GetAddressOf());
      views[1]->GetResource(maps[1].GetAddressOf());
    }
    F0Key key = {map->family, map->Slot(Role::SKIN_MASK) != NO_SLOT, maps[0], maps[1]};
    const bool counted = !mapped || !made || state.f0_rows.contains(key);
    if (!counted && state.f0_rows.size() == F0_PAIRS) {
      ++state.f0_dropped;
    } else if (!counted) {
      const std::array<uint32_t, 4> constants = {static_cast<uint32_t>(state.f0_rows.size())};
      state.f0_rows.emplace(std::move(key), constants[0]);
      context->UpdateSubresource(state.f0_constants.Get(), 0, nullptr, constants.data(), 0, 0);

      ComPtr<ID3D11ComputeShader> old_shader;
      std::array<ID3D11ClassInstance*, 256> old_instances = {};
      UINT old_instance_count = static_cast<UINT>(old_instances.size());
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> old_views;
      ComPtr<ID3D11SamplerState> old_sampler;
      ComPtr<ID3D11Buffer> old_constants;
      ComPtr<ID3D11UnorderedAccessView> old_target;
      context->CSGetShader(old_shader.GetAddressOf(), old_instances.data(), &old_instance_count);
      for (UINT slot = 0; slot < old_views.size(); ++slot) context->CSGetShaderResources(slot, 1, old_views[slot].GetAddressOf());
      context->CSGetSamplers(0, 1, old_sampler.GetAddressOf());
      context->CSGetConstantBuffers(0, 1, old_constants.GetAddressOf());
      context->CSGetUnorderedAccessViews(0, 1, old_target.GetAddressOf());

      context->CSSetShader(state.f0_shader.Get(), nullptr, 0);
      for (UINT slot = 0; slot < views.size(); ++slot) context->CSSetShaderResources(slot, 1, views[slot].GetAddressOf());
      context->CSSetSamplers(0, 1, state.f0_sampler.GetAddressOf());
      context->CSSetConstantBuffers(0, 1, state.f0_constants.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, state.histogram_view.GetAddressOf(), nullptr);
      context->Dispatch(64 / 8, 64 / 8, 1);

      context->CSSetShader(old_shader.Get(), old_instances.data(), old_instance_count);
      for (UINT i = 0; i < old_instance_count; ++i) old_instances[i]->Release();
      for (UINT slot = 0; slot < old_views.size(); ++slot) context->CSSetShaderResources(slot, 1, old_views[slot].GetAddressOf());
      context->CSSetSamplers(0, 1, old_sampler.GetAddressOf());
      context->CSSetConstantBuffers(0, 1, old_constants.GetAddressOf());
      constexpr UINT KEEP_COUNTER = ~0u;
      context->CSSetUnorderedAccessViews(0, 1, old_target.GetAddressOf(), &KEEP_COUNTER);
    }
  }
  if (std::ranges::find(state.light_shaders, draw.pixel_shader) != state.light_shaders.end()) {
    const auto colours = ReadInstances(draw, "POSITION", 1, 3);
    const auto places = ReadInstances(draw, "POSITION", 2, 4);
    text += std::format("\n  light instances {}{}", draw.instances, (places.empty() ? " (not known)" : ""));
    for (size_t i = 0; i < places.size() && i < colours.size(); ++i) {
      text += std::format(" [at {} {} {} reach {} colour {} {} {}]", places[i][0], places[i][1], places[i][2], places[i][3], colours[i][0], colours[i][1],
                          colours[i][2]);
    }
  }
  return text;
}

}  // namespace twattila::rt_material::log
