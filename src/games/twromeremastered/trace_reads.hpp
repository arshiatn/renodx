/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../talesofarise_dlss/constant_mirror.hpp"
#include "../twattila/frame_trace.hpp"

// The data run's reads (frame_trace's draw_reads, ReShade.ini [renodx] FrameTraceReads=1;
// tools\tw\romeremastered\plan_1114.md, data run) in Feral's layouts (the dump's bytes: no RDEF in its shaders):
// - the camera every scene VS reads at b5 (rows 8-11 its view-projection, DepthOnly 6EC7EFAD): the buffer's identity,
//   usage and range, and its 12 rows once per buffer and range in each frame read;
// - the frame constants the forward PS read at b8 (row 0's zw the inverse screen size, PBR's asm): 4 rows, the same way;
// - a unit draw's rows (VS b0's first row: row bases; t9 the instance's 64 bytes at b0.y + its first instance, t10 its
//   first bone's 32 bytes at b0.z; the pixel shader's t11 its look record's 48 bytes, four of them the soldier's own numbers
//   (motion_common.hlsli SoldierNumbers); t8 its row and first bone where the shader has it): in the traced frame and the frame after,
//   whether the game rewrites them in place;
// - what else moves or might (unit_motion.hpp and what it leaves out): a banner's matrices (t0) and first vertices, the grass's five
//   rows (b0), the campaign trees' nine (b0), the part tables (t7 at b8.x), an object's own matrix (b7, or its instance stream);
// - each upload of t8 to t11's buffers: which of the four calls, and the vertex shader of the draw it came before (Uploads).
namespace twromeremastered::trace_reads {

// The Unit family's vertex shaders (24 in the dump, names.tsv dx11_Unit.hlsl ... vs_VSMain).
constexpr std::array<uint32_t, 24> UNIT_VERTEX_SHADERS = {
    0x01BC74B8, 0x061E3461, 0x1C3CB126, 0x24CFFC18, 0x25BC528B, 0x2B6DE2E1, 0x50BB3A95, 0x55E0867C,
    0x57AB1233, 0x6589DEF9, 0x65AEF9ED, 0x6D6BF58D, 0x6DC88A9C, 0x755F73A6, 0x798FF28F, 0x7CA1B532,
    0x7E454B94, 0x9C4BF134, 0xB31241CA, 0xC03461BF, 0xE4F329E6, 0xE83EE952, 0xF14418F8, 0xF72BF632,
};

// The unit shaders that take a soldier's row and first bone from t8.
constexpr std::array<uint32_t, 12> UNIT_TABLE_SHADERS = {
    0x061E3461, 0x9C4BF134, 0x65AEF9ED, 0xE83EE952, 0x55E0867C, 0x6D6BF58D, 0x24CFFC18, 0x2B6DE2E1, 0x50BB3A95, 0x6DC88A9C, 0x7CA1B532, 0x7E454B94,
};
constexpr uint32_t BANNER_VERTEX_SHADER = 0xB6E1E42E;
constexpr std::array<uint32_t, 8> GRASS_VERTEX_SHADERS = {0x1839A2B1, 0x826801BF, 0x04E771DF, 0x5BEFF427, 0x042BA9A4, 0x5ED0AC07, 0x94FB8B52, 0xA89883E8};
// Its vertices move by a table of parts: t7, 48 bytes, at its stream's part + b8.x.
constexpr uint32_t PART_VERTEX_SHADER = 0x1847F9CD;
// Objects with a matrix of their own: in b7, or in the instance stream (vertex buffer 1, 64 bytes).
constexpr std::array<uint32_t, 12> OBJECT_VERTEX_SHADERS = {
    0x77472F17, 0x80F680C7, 0xBA9A9AFA, 0xB83EA4E9, 0x12DF6ECD, 0x4DE592B7, 0x65DF1D64, 0x528510E4, 0x80760D1A, 0x89383AAB, 0x89E118EE, 0xA27E1329,
};
constexpr std::array<uint32_t, 4> INSTANCE_VERTEX_SHADERS = {0xC35BD3D6, 0x9594545F, 0x0915A18B, 0x4D7BA6BF};
// The campaign map's trees: their height is taken times b0's row 4 + kind and row 3's w. If these change, the trees move.
constexpr std::array<uint32_t, 2> MAP_TREE_VERTEX_SHADERS = {0xCDDA64F8, 0x60167322};

namespace internal {

using Microsoft::WRL::ComPtr;

struct State {
  std::shared_mutex mutex;
  // The unit draws' tables (t8 to t11), as last seen, and what was written into them since the last traced draw.
  std::array<uint64_t, 4> tables = {};
  std::string uploads;
  bool next_frame = false;                                  // the frame the read buffers belong to
  std::vector<std::pair<ID3D11Buffer*, UINT>> rows_written;  // buffer and first constant, this frame
};
static State state;

// A write into one of the unit tables. The game doesn't make them dynamic, so it is no map; the other three are open.
inline void OnWritten(uint64_t resource, const char* call) {
  const std::unique_lock lock(state.mutex);
  const auto table = std::ranges::find(state.tables, resource);
  if (table == state.tables.end() || state.uploads.size() > 2000) return;
  state.uploads += std::format(" t{} by {}", 8 + (table - state.tables.begin()), call);
}
inline void OnMapBufferRegion(reshade::api::device*, reshade::api::resource resource, uint64_t, uint64_t, reshade::api::map_access access, void**) {
  if (access != reshade::api::map_access::read_only) OnWritten(resource.handle, "map");
}
inline bool OnUpdateBufferRegion(reshade::api::device*, const void*, reshade::api::resource resource, uint64_t, uint64_t) {
  OnWritten(resource.handle, "update");
  return false;
}
inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource, reshade::api::resource target) {
  OnWritten(target.handle, "copy");
  return false;
}
inline bool OnCopyBufferRegion(reshade::api::command_list*, reshade::api::resource, uint64_t, reshade::api::resource target, uint64_t, uint64_t) {
  OnWritten(target.handle, "region copy");
  return false;
}

}  // namespace internal

// Only with FrameTraceReads=1 (else no game pays for the events).
inline void Install() {
  bool reads = false;
  if (!reshade::get_config_value(nullptr, "renodx", "FrameTraceReads", reads) || !reads) return;
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::register_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyBufferRegion);
}

inline std::string Read(const twattila::frame_trace::Draw& draw) {
  using internal::ComPtr;
  using twattila::frame_trace::ReadBuffer;
  ComPtr<ID3D11DeviceContext1> context;
  if (FAILED(draw.context->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))) return "";

  // A bound constant buffer's identity, range and usage, and its first `rows` rows when not yet written this frame.
  const auto constants = [&](const char* name, ID3D11Buffer* buffer, UINT first, UINT count, UINT rows) {
    if (buffer == nullptr) return std::string();
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    std::string text = std::format(" | {} {:08X} +{}x{} {} bytes usage {} cpu {:x}", name, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer)),
                                   first, count, desc.ByteWidth, static_cast<int>(desc.Usage), desc.CPUAccessFlags);
    {
      const std::unique_lock lock(internal::state.mutex);
      if (internal::state.next_frame != draw.next_frame) {
        internal::state.next_frame = draw.next_frame;
        internal::state.rows_written.clear();
      }
      const std::pair key = {buffer, first};
      if (std::ranges::find(internal::state.rows_written, key) != internal::state.rows_written.end()) return text;
      internal::state.rows_written.push_back(key);
    }
    const auto values = ReadBuffer<float>(draw.context, buffer, first * 16, rows * 4);
    for (size_t row = 0; row + 4 <= values.size(); row += 4) {
      text += std::format("\n   {} c{}: {} {} {} {}", name, row / 4, values[row], values[row + 1], values[row + 2], values[row + 3]);
    }
    return text;
  };

  std::string text;
  {
    ComPtr<ID3D11Buffer> camera;
    UINT first = 0;
    UINT count = 0;
    context->VSGetConstantBuffers1(5, 1, camera.GetAddressOf(), &first, &count);
    text += constants("vs b5", camera.Get(), first, count, 12);
  }
  {
    ComPtr<ID3D11Buffer> frame;
    UINT first = 0;
    UINT count = 0;
    context->PSGetConstantBuffers1(8, 1, frame.GetAddressOf(), &first, &count);
    text += constants("ps b8", frame.Get(), first, count, 4);
  }
  // `rows` structured rows of the VS's (`pixel`: the PS's) t`slot` from `element` on (its view's first element added), as words with `words`.
  const auto row = [&](UINT slot, UINT element, const char* name, UINT rows = 1, bool pixel = false, bool words = false) {
    ComPtr<ID3D11ShaderResourceView> view;
    if (pixel) {
      context->PSGetShaderResources(slot, 1, view.GetAddressOf());
    } else {
      context->VSGetShaderResources(slot, 1, view.GetAddressOf());
    }
    if (!view) return std::string();
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    view->GetDesc(&view_desc);
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(resource.As(&buffer))) return std::string();
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    const UINT stride = desc.StructureByteStride;
    std::string line = std::format("\n   {} t{} {:08X} {} bytes stride {} usage {} cpu {:x} first {} at {}:", name, slot,
                                   static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer.Get())), desc.ByteWidth, stride,
                                   static_cast<int>(desc.Usage), desc.CPUAccessFlags, view_desc.Buffer.FirstElement, element);
    if (stride == 0) return line;
    for (const uint32_t value : ReadBuffer<uint32_t>(draw.context, buffer.Get(), (view_desc.Buffer.FirstElement + element) * stride, rows * stride / 4)) {
      line += (words ? std::format(" {:08X}", value) : std::format(" {}", std::bit_cast<float>(value)));
    }
    return line;
  };
  // Bytes of a vertex buffer from `element` on, as floats, and its layout.
  const auto vertices = [&](UINT slot, UINT element, UINT count) {
    ComPtr<ID3D11Buffer> buffer;
    UINT stride = 0;
    UINT offset = 0;
    context->IAGetVertexBuffers(slot, 1, buffer.GetAddressOf(), &stride, &offset);
    if (!buffer || stride == 0) return std::string();
    std::string line = std::format("\n   vb{} {:08X} stride {} offset {} at {}:", slot, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer.Get())), stride, offset, element);
    for (const float value : ReadBuffer<float>(draw.context, buffer.Get(), offset + (element * stride), count * stride / 4)) line += std::format(" {}", value);
    return line;
  };
  const auto is = [&](const auto& shaders) { return std::ranges::find(shaders, draw.vertex_shader) != shaders.end(); };
  const auto geometry = [&] {
    std::string line = std::format(" | first {} count {} base vertex {} first instance {}", draw.first, draw.count, draw.base_vertex, draw.first_instance);
    for (const auto& element : draw.layout) line += std::format(" {}{} vb{}+{} f{}", element.semantic, element.index, element.slot, element.offset, static_cast<int>(element.format));
    return line;
  };
  const UINT first_vertex = static_cast<UINT>(std::max(draw.base_vertex, 0));
  if (draw.vertex_shader == BANNER_VERTEX_SHADER) {
    return text + geometry() + row(0, 0, "banners", std::min(draw.instances, 3u)) + row(2, 0, "banner records", std::min(draw.instances, 3u), true) + vertices(0, first_vertex, 4);
  }
  const bool grass = is(GRASS_VERTEX_SHADERS);
  const bool map_tree = is(MAP_TREE_VERTEX_SHADERS);
  const bool object = is(OBJECT_VERTEX_SHADERS);
  if (grass || map_tree || object || draw.vertex_shader == PART_VERTEX_SHADER) {
    UINT slot = 8;
    UINT words = 4;
    if (grass || map_tree) {
      slot = 0;
      words = (grass ? 20 : 36);
    } else if (object) {
      slot = 7;
      words = 16;
    }
    ComPtr<ID3D11Buffer> buffer;
    UINT first = 0;
    UINT count = 0;
    context->VSGetConstantBuffers1(slot, 1, buffer.GetAddressOf(), &first, &count);
    text += geometry();
    if (!buffer) return text;
    const auto values = ReadBuffer<uint32_t>(draw.context, buffer.Get(), first * 16, words);
    text += std::format("\n   vs b{} {:08X} +{}:", slot, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer.Get())), first);
    for (const uint32_t value : values) text += std::format(" {}", std::bit_cast<float>(value));
    if (slot == 0) return text;
    if (draw.vertex_shader == PART_VERTEX_SHADER && !values.empty()) text += std::format(" (word 0: {})", values[0]) + row(7, values[0], "parts", 6);
    return text + vertices(0, first_vertex, 4);
  }
  if (is(INSTANCE_VERTEX_SHADERS)) return text + geometry() + vertices(1, draw.first_instance, 1);
  if (!is(UNIT_VERTEX_SHADERS)) return text;

  ComPtr<ID3D11Buffer> bases_buffer;
  UINT first_constant = 0;
  UINT constant_count = 0;
  context->VSGetConstantBuffers1(0, 1, bases_buffer.GetAddressOf(), &first_constant, &constant_count);
  if (!bases_buffer) return text;
  const auto bases = ReadBuffer<uint32_t>(draw.context, bases_buffer.Get(), first_constant * 16, 4);
  if (bases.size() < 4) return text;
  float position_w = 0.f;
  std::memcpy(&position_w, bases.data(), 4);
  text += std::format(" | unit b0 {} {} {} {}", position_w, bases[1], bases[2], bases[3]);
  // How the game writes it (unit_motion.hpp PrepareSoldiers takes the row from its upload), and whether that upload is this row.
  D3D11_BUFFER_DESC bases_desc = {};
  bases_buffer->GetDesc(&bases_desc);
  std::array<uint32_t, 4> uploaded = {};
  const bool known = talesofarise::dlss::constants::Read(bases_buffer.Get(), first_constant * 16u, std::as_writable_bytes(std::span(uploaded)));
  text += std::format(" ({} bytes from {}, usage {}, its upload {})", bases_desc.ByteWidth, first_constant * 16u, static_cast<uint32_t>(bases_desc.Usage),
                      (!known ? "not seen" : (std::ranges::equal(uploaded, bases) ? "the same" : "OTHER")));
  // The first soldier's row and first bone.
  std::array<uint32_t, 2> soldier = {bases[1], bases[2]};
  if (is(UNIT_TABLE_SHADERS)) {
    text += row(8, bases[1], "soldier", std::min(draw.instances, 2u), false, true);
    ComPtr<ID3D11ShaderResourceView> view;
    context->VSGetShaderResources(8, 1, view.GetAddressOf());
    ComPtr<ID3D11Resource> resource;
    if (view) view->GetResource(resource.GetAddressOf());
    if (ComPtr<ID3D11Buffer> buffer; resource && SUCCEEDED(resource.As(&buffer))) {
      if (const auto entry = ReadBuffer<uint32_t>(draw.context, buffer.Get(), bases[1] * 8, 2); entry.size() == 2) soldier = {entry[0], entry[1]};
    }
  }
  text += row(9, soldier[0], "instance");
  text += row(10, soldier[1], "bone");
  text += row(11, soldier[0], "record", 1, true, true);
  {
    const std::unique_lock lock(internal::state.mutex);
    if (!internal::state.uploads.empty()) text += "\n   written before this draw:" + std::exchange(internal::state.uploads, {});
    for (UINT table = 0; table < internal::state.tables.size(); ++table) {
      ComPtr<ID3D11ShaderResourceView> view;
      if (table == 3) {
        context->PSGetShaderResources(8 + table, 1, view.GetAddressOf());
      } else {
        context->VSGetShaderResources(8 + table, 1, view.GetAddressOf());
      }
      if (!view) continue;
      ComPtr<ID3D11Resource> resource;
      view->GetResource(resource.GetAddressOf());
      internal::state.tables[table] = reinterpret_cast<uint64_t>(resource.Get());
    }
  }
  return text;
}

}  // namespace twromeremastered::trace_reads
