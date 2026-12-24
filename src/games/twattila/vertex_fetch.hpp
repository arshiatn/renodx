/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "./dxbc.hpp"

// The soldiers' vertices read by their vertex shader itself instead of the card's input assembler (R-2603), in the game's own compiled shaders. NVIDIA's
// form and default: Donut's useInputAssembler = false, "Using Buffer SRVs is often faster." (include/donut/render/GBufferFillPass.h:95-97; shaders/passes/
// gbuffer_vs.hlsl:81-124: the draw's first vertex + SV_VertexID, its first instance + SV_InstanceID, ByteAddressBuffer.Load; index buffer and draw call stay).
// Where a draw's vertices and rows begin comes in units of four bytes, not in vertices: Donut's shader takes byte offsets too (positionOffset + i_vertex x
// size), and the game packs meshes of 28 and 32 bytes into one buffer at multiples of 32 bytes (4 of 5 recorded soldier draws begin between two vertices).
// The two numbers come as NVIDIA's gl_cadscene_rendertechniques hands its own over ("indexedmdi"): from an instanced stream of 0, 1, 2 .., chosen by its
// offset, so nothing is written for a draw.
// [OURS] The rows' buffer is raw where Donut's is structured: the game's is a vertex buffer, and D3D11 takes no structured one (D3D11.3 spec, 5.4.2).
// [OURS] The inputs of four bytes come through a typed view, where Donut unpacks them in the shader: the card's own conversion, equal to its input
// assembler's to the last bit.
namespace twattila::vertex_fetch {

// The views the shader reads, in slots the game never uses: the vertices as raw bytes and as R8G8B8A8_UNORM, the instances' rows as raw bytes.
constexpr UINT RAW_VERTICES = 100;
constexpr UINT BYTE_VERTICES = 101;
constexpr UINT RAW_ROWS = 102;

// The shader's whole input layout: where the draw's vertices and its rows begin, one number each for all instances. The game's draws use slots 0, 1 and 15.
constexpr UINT FIRST_VERTEX_SLOT = 16;
constexpr UINT FIRST_ROW_SLOT = 17;
constexpr UINT NUMBER_BYTES = 4;
constexpr UINT UNIT_BYTES = 4;
constexpr UINT WHOLE_DRAW = 0x40000000;  // instances a step
constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> NUMBER_LAYOUT = {{
    {.SemanticName = "FIRST", .SemanticIndex = 0, .Format = DXGI_FORMAT_R32_UINT, .InputSlot = FIRST_VERTEX_SLOT, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = WHOLE_DRAW},
    {.SemanticName = "FIRST", .SemanticIndex = 1, .Format = DXGI_FORMAT_R32_UINT, .InputSlot = FIRST_ROW_SLOT, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = WHOLE_DRAW},
}};
// With provoking_index.hpp's indices: a vertex' number is its triangle's, and this stream leads it to the game's vertex (meshoptimizer's `reorder`).
constexpr UINT ORDER_SLOT = 18;
constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> ORDER_LAYOUT = {{
    NUMBER_LAYOUT[0],
    NUMBER_LAYOUT[1],
    {.SemanticName = "ORDER", .SemanticIndex = 0, .Format = DXGI_FORMAT_R32_UINT, .InputSlot = ORDER_SLOT, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA},
}};

// Where a game draw's vertices (slot 0) and rows (slot 1) begin, as it binds and draws them. The row stride is the shader's (FetchInputs).
struct Draw {
  UINT vertex_offset = 0;
  UINT vertex_stride = 0;
  INT base_vertex = 0;  // a draw without indices: its first vertex (SV_VertexID begins at 0 there too)
  UINT row_offset = 0;
  UINT first_instance = 0;
};

// The byte offsets in the buffer of `numbers` numbers 0, 1, 2 .. to bind at FIRST_VERTEX_SLOT and FIRST_ROW_SLOT. None: the draw goes the game's way (an
// offset that is no multiple of UNIT_BYTES; the card would add a first instance to both slots; a number past the buffer's end).
inline std::optional<std::array<UINT, 2>> PlaceNumbers(const Draw& draw, UINT numbers) {
  if (draw.first_instance != 0 || draw.vertex_offset % UNIT_BYTES != 0 || draw.vertex_stride % UNIT_BYTES != 0 || draw.row_offset % UNIT_BYTES != 0) return std::nullopt;
  const int64_t first_vertex = int64_t{draw.vertex_offset / UNIT_BYTES} + (int64_t{draw.base_vertex} * (draw.vertex_stride / UNIT_BYTES));
  const UINT first_row = draw.row_offset / UNIT_BYTES;
  if (first_vertex < 0 || first_vertex >= int64_t{numbers} || first_row >= numbers) return std::nullopt;
  return std::array<UINT, 2>{static_cast<UINT>(first_vertex) * NUMBER_BYTES, first_row * NUMBER_BYTES};
}

// Where an element of an input layout begins in its slot: `said`, or right after the element before it there (D3D11_APPEND_ALIGNED_ELEMENT) at
// a multiple of its size, of four bytes at most. `next_offset`: the slot's, 0 before its first element.
inline UINT ElementOffset(UINT said, UINT bytes, UINT* next_offset) {
  const UINT unit = std::min(bytes, 4u);
  const UINT offset = (said == D3D11_APPEND_ALIGNED_ELEMENT ? ((*next_offset + unit - 1) & ~(unit - 1)) : said);
  *next_offset = offset + bytes;
  return offset;
}

// NUMBER_LAYOUT's layout and the game's one it stands for, of the last soldier's draw (object_motion.hpp; compared only): who reads the bound
// layout inside such a draw takes the game's (GameLayout), and leaves ours bound.
inline std::atomic<ID3D11InputLayout*> number_layout = nullptr;
inline std::atomic<ID3D11InputLayout*> replaced_layout = nullptr;

inline ID3D11InputLayout* GameLayout(ID3D11InputLayout* bound) {
  return (bound != nullptr && bound == number_layout.load(std::memory_order_relaxed) ? replaced_layout.load(std::memory_order_relaxed) : bound);
}

// The index buffer of the last soldier's draw with provoking_index.hpp's (object_motion.hpp; none: null), as it was bound, and the game's binding it
// stands for: who reads the bound index buffer inside such a draw takes the game's, and leaves ours bound. Read and written on the immediate context's
// thread; object_motion.hpp holds both buffers while they stand here.
struct Bound {
  ID3D11Buffer* buffer = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT offset = 0;
};
inline std::atomic<ID3D11Buffer*> order_indices = nullptr;
inline std::atomic<ID3D11Buffer*> replaced_indices = nullptr;
inline std::atomic<DXGI_FORMAT> replaced_index_format = DXGI_FORMAT_UNKNOWN;
inline std::atomic<UINT> replaced_index_offset = 0;

inline Bound GameIndexBuffer(const Bound& bound) {
  if (bound.buffer == nullptr || bound.buffer != order_indices.load(std::memory_order_relaxed)) return bound;
  return {.buffer = replaced_indices.load(std::memory_order_relaxed),
          .format = replaced_index_format.load(std::memory_order_relaxed),
          .offset = replaced_index_offset.load(std::memory_order_relaxed)};
}

// What numbers the soldiers' triangles on the game's card, for the settings page (graphics_page.hpp): the card (SV_PrimitiveID) or provoking_index.hpp.
inline std::atomic_bool numbers_by_order = false;

namespace internal {

using namespace dxbc::internal;

constexpr uint32_t OP_IMAD = 35;
constexpr uint32_t OP_ISHL = 41;
constexpr uint32_t OP_USHR = 85;
constexpr uint32_t OP_DCL_INDEX_RANGE = 91;
constexpr uint32_t OP_F16TOF32 = 131;
constexpr uint32_t OP_DCL_RESOURCE_RAW = 161;
constexpr uint32_t OP_DCL_RESOURCE_STRUCTURED = 162;
constexpr uint32_t OP_LD_RAW = 165;
constexpr uint32_t OPERAND_RESOURCE = 7;
constexpr uint32_t IMMEDIATE_VECTOR = 2u | (dxbc::OPERAND_IMMEDIATE << 12);  // four values follow

// Four components of a register, each from the one two bits of `swizzle` name.
constexpr uint32_t SwizzledOperand(uint32_t type, uint32_t swizzle) { return 2u | (1u << 2) | (swizzle << 4) | (type << 12) | (1u << 20); }
constexpr uint32_t Swizzle(uint32_t x, uint32_t y, uint32_t z, uint32_t w) { return x | (y << 2) | (z << 4) | (w << 6); }
constexpr uint32_t XYZW = Swizzle(0, 1, 2, 3);

// What a format's bytes become: `parts` floats of 32 or 16 bits, or four of 8 bits in this order.
struct Format {
  enum class Kind : uint8_t { FLOATS, HALVES, BYTES };
  Kind kind = Kind::FLOATS;
  uint32_t parts = 0;
  uint32_t swizzle = XYZW;
};

// Where the program's input registers went: a temporary, or another input register.
struct Moved {
  uint32_t type = 0;
  uint32_t reg = 0;
};
using MovedInputs = std::array<std::optional<Moved>, 32>;

// One operand at `at` with its input register moved, and those its indices are read from. Returns its length; 0: malformed, or an input that did not move.
inline size_t MoveInput(std::vector<uint32_t>* tokens, size_t at, size_t end, const MovedInputs& moved) {
  dxbc::Operand operand;
  if (dxbc::ParseOperand(*tokens, at, end, &operand) == 0) return 0;
  const uint32_t token = (*tokens)[at];
  size_t next = at + 1;
  if ((token >> 31) != 0) {
    while (((*tokens)[next] >> 31) != 0) ++next;
    ++next;
  }
  if (operand.type == OPERAND_INPUT) {
    if (((token >> 20) & 3) != 1 || operand.relative || operand.index[0] >= moved.size() || !moved[operand.index[0]]) return 0;
    const Moved& place = *moved[operand.index[0]];
    (*tokens)[at] = (token & ~(0xFFu << 12)) | (place.type << 12);
    (*tokens)[next] = place.reg;
    return operand.length;
  }
  if (!operand.relative) return operand.length;
  const uint32_t dimensions = (token >> 20) & 3;
  for (uint32_t dimension = 0; dimension < dimensions; ++dimension) {
    const uint32_t representation = (token >> (22 + 3 * dimension)) & 7;
    if (representation == 0 || representation == 3) {
      ++next;
    } else if (representation == 1 || representation == 4) {
      next += 2;
    }
    if (representation >= 2) {
      const size_t nested = MoveInput(tokens, next, end, moved);
      if (nested == 0) return 0;
      next += nested;
    }
  }
  return operand.length;
}

}  // namespace internal

// A soldier's vertex shader `code` (the game's own, or dxbc.hpp's TrimOutputs' and AddDrawNumbers' of it) that loads its inputs itself: from the vertices of
// `vertex_stride` bytes in slot 0 and the rows of `row_stride` bytes in slot 1, each input by its element of the draw's input `layout`. Its own instructions stay as
// they are, and its global flags too (whether the driver may merge a multiply and an add decides the last bit of a depth); its inputs become temporaries
// loaded before them. Shader model 5.0 (raw loads, f16tof32); inputs left: NUMBER_LAYOUT's two, SV_InstanceID, SV_VertexID.
// `ordered`: the vertex' place comes from ORDER_LAYOUT's third input instead of SV_VertexID, which `code` hands on as its triangle's number (AddDrawNumbers).
// Empty: refused, the draw goes the game's way (malformed, not a vertex shader, no temporaries, SV_InstanceID not declared, an input by a computed index, the
// views' slots in use, an input the layout lacks or has in a slot, step, format or place not listed here; `ordered` without SV_VertexID).
inline std::vector<uint8_t> FetchInputs(std::span<const uint8_t> code, std::span<const D3D11_INPUT_ELEMENT_DESC> layout, UINT vertex_stride, UINT row_stride,
                                        bool ordered = false) {
  using namespace internal;
  using dxbc::IMMEDIATE_SCALAR;
  using Kind = Format::Kind;
  constexpr uint32_t VERSION_5_0 = 0x00010050u;
  constexpr uint32_t FIRST_VERTEX = 0;  // the input registers
  constexpr uint32_t FIRST_ROW = 1;
  constexpr uint32_t ORDER = 2;
  if (vertex_stride == 0 || vertex_stride % 4 != 0 || row_stride == 0 || row_stride % 4 != 0) return {};
  OpenShader shader;
  if (!Open(code, VERTEX_PROGRAM, &shader) || shader.temps_at == 0) return {};
  std::vector<uint32_t>& tokens = shader.program.tokens;

  // The system's inputs move behind the two numbers, the others into temporaries of their own.
  std::vector<Element> inputs = {
      {.name = "FIRST", .index = 0, .component_type = TYPE_UINT, .reg = FIRST_VERTEX, .mask = 0x1, .rw_mask = 0x1},
      {.name = "FIRST", .index = 1, .component_type = TYPE_UINT, .reg = FIRST_ROW, .mask = 0x1, .rw_mask = 0x1},
  };
  if (ordered) {
    inputs.push_back({.name = "ORDER", .index = 0, .component_type = TYPE_UINT, .reg = ORDER, .mask = 0x1, .rw_mask = 0x1});
  }
  uint32_t temps = tokens[shader.temps_at];
  MovedInputs moved;
  std::vector<Element> loaded;
  std::optional<uint32_t> vertex_id;
  std::optional<uint32_t> instance_id;
  for (const Element& input : shader.inputs) {
    if (input.reg >= moved.size() || moved[input.reg]) return {};
    if (input.system_value == 0) {
      moved[input.reg] = {.type = OPERAND_TEMP, .reg = temps++};
      loaded.push_back(input);
      continue;
    }
    if ((input.system_value != VALUE_INSTANCE_ID && input.system_value != VALUE_VERTEX_ID) || input.mask != 0x1) return {};
    const auto reg = static_cast<uint32_t>(inputs.size());
    if (input.system_value == VALUE_VERTEX_ID) {
      vertex_id = reg;
    } else {
      instance_id = reg;
    }
    moved[input.reg] = {.type = OPERAND_INPUT, .reg = reg};
    inputs.push_back(input);
    inputs.back().reg = reg;
  }
  const bool own_vertex_id = !vertex_id;
  if (own_vertex_id && ordered) return {};
  if (own_vertex_id) {
    vertex_id = static_cast<uint32_t>(inputs.size());
    inputs.push_back({.name = "SV_VertexID", .system_value = VALUE_VERTEX_ID, .component_type = TYPE_UINT, .reg = *vertex_id, .mask = 0x1, .rw_mask = 0x1});
  }
  const uint32_t places = temps++;  // x, y: the vertex in units of four bytes and in bytes, z: the row in bytes
  const uint32_t scratch = temps++;

  // The declarations without the inputs that are loaded now (the parts of each that are read: `parts`), then the instructions.
  dxbc::PartMasks parts = {};
  uint32_t declared = 0;  // the system's inputs, by register: a signature may name one that the program never declares
  std::vector<uint32_t> patched = {VERSION_5_0, 0};
  size_t first_instruction = 0;
  for (size_t at = 2; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (at == shader.first_instruction) first_instruction = patched.size();
    if (at >= shader.first_instruction && opcode != dxbc::OP_CUSTOMDATA) {
      for (size_t operand = FirstOperand(tokens, at); operand < at + length;) {
        const size_t operand_length = MoveInput(&tokens, operand, at + length, moved);
        if (operand_length == 0) return {};
        operand += operand_length;
      }
    } else if (opcode == dxbc::OP_DCL_INPUT || opcode == dxbc::OP_DCL_INPUT_SGV) {
      dxbc::Operand input;
      if (dxbc::ParseOperand(tokens, at + 1, at + length, &input) == 0 || input.index[0] >= moved.size() || !moved[input.index[0]]) return {};
      const bool load = moved[input.index[0]]->type == OPERAND_TEMP;
      if (load != (opcode == dxbc::OP_DCL_INPUT)) return {};
      if (load) {
        parts[input.index[0]] |= input.select & 0xF;
        at += length;
        continue;
      }
      tokens[at + 2] = moved[input.index[0]]->reg;
      declared |= 1u << moved[input.index[0]]->reg;
    } else if (opcode == dxbc::OP_DCL_INPUT_SIV || opcode == OP_DCL_INDEX_RANGE) {
      return {};
    } else if (opcode == dxbc::OP_DCL_RESOURCE || opcode == OP_DCL_RESOURCE_RAW || opcode == OP_DCL_RESOURCE_STRUCTURED) {
      dxbc::Operand resource;
      if (dxbc::ParseOperand(tokens, at + 1, at + length, &resource) == 0 || (resource.index[0] >= RAW_VERTICES && resource.index[0] <= RAW_ROWS)) return {};
    } else if (at + 1 == shader.temps_at) {
      tokens[at + 1] = temps;
    }
    patched.insert(patched.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(at + length));
    at += length;
  }
  if (!instance_id || ((declared >> *instance_id) & 1) == 0 || (!own_vertex_id && ((declared >> *vertex_id) & 1) == 0)) return {};

  // imad places.x, v<vertex, or its place in the game's order>.x, l(stride / 4), v<first vertex>.x; ishl places.y, places.x, l(2); the same for the
  // instance's row in places.z
  const uint32_t input_x = ComponentOperand(OPERAND_INPUT, 0);
  std::vector<uint32_t> loads = {
      OP_IMAD | (9u << 24), MaskedOperand(OPERAND_TEMP, 0x1), places, input_x, (ordered ? ORDER : *vertex_id), IMMEDIATE_SCALAR, vertex_stride / UNIT_BYTES, input_x, FIRST_VERTEX,
      OP_ISHL | (7u << 24), MaskedOperand(OPERAND_TEMP, 0x2), places, ComponentOperand(OPERAND_TEMP, 0), places, IMMEDIATE_SCALAR, 2,
      OP_IMAD | (9u << 24), MaskedOperand(OPERAND_TEMP, 0x4), places, input_x, *instance_id, IMMEDIATE_SCALAR, row_stride / UNIT_BYTES, input_x, FIRST_ROW,
      OP_ISHL | (7u << 24), MaskedOperand(OPERAND_TEMP, 0x4), places, ComponentOperand(OPERAND_TEMP, 2), places, IMMEDIATE_SCALAR, 2};
  for (const Element& input : loaded) {
    const uint32_t mask = parts[input.reg];
    if (mask == 0) continue;
    const auto element = std::ranges::find_if(layout, [&input](const D3D11_INPUT_ELEMENT_DESC& candidate) {
      return candidate.SemanticIndex == input.index
             && std::ranges::equal(std::string_view(candidate.SemanticName), input.name, [](char a, char b) { return a == b || ((a ^ b) == 0x20 && (a | 0x20) >= 'a' && (a | 0x20) <= 'z'); });
    });
    if (element == layout.end()) return {};
    Format format;
    switch (element->Format) {
      case DXGI_FORMAT_R32G32B32A32_FLOAT: format = {.kind = Kind::FLOATS, .parts = 4}; break;
      case DXGI_FORMAT_R32G32_FLOAT:       format = {.kind = Kind::FLOATS, .parts = 2}; break;
      case DXGI_FORMAT_R16G16B16A16_FLOAT: format = {.kind = Kind::HALVES, .parts = 4}; break;
      case DXGI_FORMAT_R16G16_FLOAT:       format = {.kind = Kind::HALVES, .parts = 2}; break;
      case DXGI_FORMAT_R8G8B8A8_UNORM:     format = {.kind = Kind::BYTES, .parts = 4}; break;
      case DXGI_FORMAT_B8G8R8A8_UNORM:     format = {.kind = Kind::BYTES, .parts = 4, .swizzle = Swizzle(2, 1, 0, 3)}; break;
      default:                             return {};
    }
    const bool row = element->InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA;
    if (element->InputSlot != (row ? 1u : 0u) || element->InstanceDataStepRate != (row ? 1u : 0u) || (mask >> format.parts) != 0) return {};
    if (row && format.kind == Kind::BYTES) return {};
    const uint32_t bytes = format.parts * (format.kind == Kind::FLOATS ? 4 : (format.kind == Kind::HALVES ? 2 : 1));
    const uint32_t stride = (row ? row_stride : vertex_stride);
    if (element->AlignedByteOffset % 4 != 0 || element->AlignedByteOffset > stride || bytes > stride - element->AlignedByteOffset) return {};

    // iadd scratch.x, places.<x, y or z>, l(offset)
    const bool typed = format.kind == Kind::BYTES;
    const uint32_t place = (typed ? 0 : (row ? 2 : 1));
    loads.insert(loads.end(), {dxbc::OP_IADD | (7u << 24), MaskedOperand(OPERAND_TEMP, 0x1), scratch, ComponentOperand(OPERAND_TEMP, place), places,
                               IMMEDIATE_SCALAR, (typed ? element->AlignedByteOffset / 4 : element->AlignedByteOffset)});
    const uint32_t destination = moved[input.reg]->reg;
    if (typed) {
      // ld_indexable(buffer)(float,float,float,float) r<input>.<parts>, scratch.xxxx, t<bytes>.<order>
      loads.insert(loads.end(), {0x80000000u | dxbc::OP_LD | (9u << 24), 0x80000042u, 0x00155543u, MaskedOperand(OPERAND_TEMP, mask), destination,
                                 SwizzledOperand(OPERAND_TEMP, 0), scratch, SwizzledOperand(OPERAND_RESOURCE, format.swizzle), BYTE_VERTICES});
      continue;
    }
    // ld_raw_indexable(raw_buffer)(mixed,mixed,mixed,mixed) r<input>.<parts> or the halves' scratch.x(y), scratch.x, t<raw>.xyzw
    const bool halves = format.kind == Kind::HALVES;
    const uint32_t pairs = (format.parts == 4 ? 0x3 : 0x1);
    loads.insert(loads.end(), {0x80000000u | OP_LD_RAW | (9u << 24), 0x800002C2u, 0x00199983u, MaskedOperand(OPERAND_TEMP, (halves ? pairs : mask)), (halves ? scratch : destination),
                               ComponentOperand(OPERAND_TEMP, 0), scratch, SwizzledOperand(OPERAND_RESOURCE, XYZW), (row ? RAW_ROWS : RAW_VERTICES)});
    if (!halves) continue;
    // ushr scratch.z(w), scratch.xxxy, l(16, 16, 16, 16); f16tof32 r<input>.<parts>, scratch.xzyw (its lower 16 bits)
    loads.insert(loads.end(), {OP_USHR | (10u << 24), MaskedOperand(OPERAND_TEMP, pairs << 2), scratch, SwizzledOperand(OPERAND_TEMP, Swizzle(0, 0, 0, 1)), scratch, IMMEDIATE_VECTOR, 16, 16, 16, 16,
                               OP_F16TOF32 | (5u << 24), MaskedOperand(OPERAND_TEMP, mask), destination, SwizzledOperand(OPERAND_TEMP, Swizzle(0, 2, 1, 3)), scratch});
  }
  patched.insert(patched.begin() + static_cast<std::ptrdiff_t>(first_instruction), loads.begin(), loads.end());

  AddDeclarations(&patched, dxbc::OP_DCL_RESOURCE, dxbc::OP_DCL_RESOURCE,
                  {OP_DCL_RESOURCE_RAW | (3u << 24), 0x00107000u, RAW_VERTICES,
                   dxbc::OP_DCL_RESOURCE | (1u << 11) | (4u << 24), 0x00107000u, BYTE_VERTICES, 0x00005555u,  // a buffer of floats
                   OP_DCL_RESOURCE_RAW | (3u << 24), 0x00107000u, RAW_ROWS,
                   dxbc::OP_DCL_INPUT | (3u << 24), MaskedOperand(OPERAND_INPUT, 0x1), FIRST_VERTEX,
                   dxbc::OP_DCL_INPUT | (3u << 24), MaskedOperand(OPERAND_INPUT, 0x1), FIRST_ROW});
  if (ordered) {
    AddDeclarations(&patched, dxbc::OP_DCL_INPUT, dxbc::OP_DCL_INPUT_SGV, {dxbc::OP_DCL_INPUT | (3u << 24), MaskedOperand(OPERAND_INPUT, 0x1), ORDER});
  }
  if (own_vertex_id) {
    AddDeclarations(&patched, dxbc::OP_DCL_INPUT, dxbc::OP_DCL_INPUT_SGV, {dxbc::OP_DCL_INPUT_SGV | (4u << 24), MaskedOperand(OPERAND_INPUT, 0x1), *vertex_id, VALUE_VERTEX_ID});
  }
  patched[1] = static_cast<uint32_t>(patched.size());

  // Only what the runtime reads: the game's resource definitions and statistics are shader model 4's.
  const std::vector<uint8_t> input_data = WriteElements(inputs);
  const std::vector<uint8_t> output_data = WriteElements(shader.outputs);
  const std::span<const uint8_t> program_data(reinterpret_cast<const uint8_t*>(patched.data()), patched.size() * 4);
  const std::array<Chunk, 3> chunks = {{{.tag = "ISGN", .data = input_data}, {.tag = "OSGN", .data = output_data}, {.tag = "SHEX", .data = program_data}}};
  return WriteContainer(chunks);
}

}  // namespace twattila::vertex_fetch
