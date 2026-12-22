/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The soldiers' vertex shaders that load their inputs themselves (R-2603, vertex_fetch.hpp's FetchInputs) against the game's own compiled ones, on the card:
 * its 8 soldier vertex shaders, or the TDD mod's 8, over the same buffers as the game's: vertices of 28 and 32 bytes in ONE buffer, a dynamic buffer of rows of
 * 120 bytes written while drawing, both bound between two vertices or rows, as most of the game's draws. Made-up soldiers and the recorded ones (scene2.bin:
 * the meshes and places of a traced heavy battle; its meshes have 28 bytes a vertex, the 32 byte ones get their extra input from the normal), and the places of
 * every soldier draw of five recorded battles (recorded_draws.py). The two numbers come from the stream (NUMBER_LAYOUT, PlaceNumbers).
 *
 * Bars, written before the first run:
 * - B-BYTES: each of the 8 patched, whole and in every combination R-2397 makes of it; the game's instructions unchanged but for the inputs' registers.
 * - B-OUT: every output of the vertex shader (stream output, 4096 made-up vertices of random bits, without NaN and infinity, x 64 rows, then every recorded mesh
 *   x 2 soldiers): 0 words differ.
 * - B-OLD: the 16 shaders of ours the soldiers are drawn with where the numbers are not (motion_draw_unit_*, SoldierMotion=old), last frame's tables empty:
 *   the same as B-OUT. MISSED (12-22): the picture's outputs 0 words in all 16, the motion's of the two four-bone ones with motion_past.hlsli 978 of 232 million
 *   words by at most 3 steps (random bits: more), the driver rounds their sums in another order. So the add-on leaves the old way's shaders the game's way: it
 *   has to stay as it was, bit for bit.
 * - B-REAL: of the recorded battles' soldier draws all whose inputs come from slots 0 and 1 go our way (100 %), and with each draw's own buffers' sizes, offsets,
 *   strides and number of rows 0 words of the outputs differ; with the offsets rounded down to whole vertices and rows every batch differs.
 * - B-PIC: every pattern of parts x every pixel shader that fits: "whole" (the game's shader patched), "trim" (TrimOutputs, patched), "vertex" (both
 *   numbers, patched), "explicit" (the record, patched, NVIDIA's fast geometry shader behind it): 0 pixels differ in targets, depth and stencil, and the
 *   numbers are right (tw_soldier_numbers' bars). "recorded": every recorded mesh the same, at least 95 % of these draws with a pixel to show.
 * - B-BACK: a draw of the game's own behind one of ours, its layout put back (it reads slot 15 too, the buffer of zeros the 64-bit game keeps there): 0 pixels.
 * - B-RING: the rows thrown away, or written on between two draws, with our view of them bound all the while: 0 pixels; the second write left out must show.
 * - B-WAY: an offset between two vertices, one between two rows (most of the game's draws): ours, 0 pixels; a first instance: PlaceNumbers refuses, 0 pixels.
 * - B-FAULT: each planted fault changes the picture of each of the 8.
 */

#include <windows.h>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "src/games/twattila/nvapi.hpp"
#include "src/games/twattila/vertex_fetch.hpp"
#include "test/part_names.hpp"
#include "test/tw_device.hpp"
#include "test/tw_soldier_numbers/shaders.hpp"

using Microsoft::WRL::ComPtr;
using namespace soldier_numbers;
namespace vertex_fetch = twattila::vertex_fetch;

namespace {

constexpr UINT PICTURE_SIZE = 512;
constexpr UINT INSTANCES = 3;
constexpr UINT ROW_FLOATS = 30;
constexpr UINT ROW_BYTES = ROW_FLOATS * 4;
constexpr UINT SKIPPED_ROWS = 700;      // before the draws' rows: the buffer's offset
constexpr UINT SKIPPED_VERTICES = 300;  // the same for the vertices
constexpr UINT PACKING = 32;            // the game begins its meshes of either stride at multiples of 32 bytes, its rows at multiples of 8
constexpr UINT ROW_PLACE = 16;
constexpr UINT TARGETS = 5;
constexpr UINT DRAWN = 0x55;
constexpr uint32_t FIRST_RECORD = 100032;
constexpr UINT MAX_ROWS = 40000;
constexpr uint32_t PIXELS_NEEDED = 2000;
constexpr UINT RANDOM_VERTICES = 4096;
constexpr UINT RANDOM_ROWS = 64;
constexpr UINT RECORDED_ROWS = 512;
constexpr UINT STREAM_BYTES = 64u << 20;
constexpr std::array<UINT, 2> STRIDES = {28, 32};

void Require(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL %s: %08lx\n", what, static_cast<unsigned long>(result));
  std::exit(3);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT size, UINT bind, UINT misc = 0, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u), .MiscFlags = misc};
  const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Require(device->CreateBuffer(&desc, (data != nullptr ? &start : nullptr), buffer.GetAddressOf()), "a buffer");
  return buffer;
}

ComPtr<ID3D11ShaderResourceView> MakeBufferView(ID3D11Buffer* buffer, DXGI_FORMAT format, UINT first, UINT count, bool raw = false) {
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX};
  desc.BufferEx = {.FirstElement = first, .NumElements = count, .Flags = (raw ? static_cast<UINT>(D3D11_BUFFEREX_SRV_FLAG_RAW) : 0u)};
  ComPtr<ID3D11ShaderResourceView> view;
  Require(device->CreateShaderResourceView(buffer, &desc, view.GetAddressOf()), "a buffer's view");
  return view;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

Texture MakeTarget(DXGI_FORMAT format, DXGI_FORMAT target_format, DXGI_FORMAT view_format) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = PICTURE_SIZE, .Height = PICTURE_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Require(device->CreateTexture2D(&desc, nullptr, made.texture.GetAddressOf()), "a target");
  const D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = target_format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
  Require(device->CreateRenderTargetView(made.texture.Get(), &target, made.target.GetAddressOf()), "a target's view");
  const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  Require(device->CreateShaderResourceView(made.texture.Get(), &view, made.view.GetAddressOf()), "a target read");
  return made;
}

// What one draw writes: the game's targets (their formats; read back as bits), the numbers, the mark, depth and stencil.
struct Picture {
  std::array<Texture, TARGETS> targets;
  Texture numbers;
  Texture mark;
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> stencil_view;
};

Picture MakePicture() {
  Picture picture;
  for (UINT target = 0; target < 3; ++target) picture.targets[target] = MakeTarget(DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UINT);
  picture.targets[3] = MakeTarget(DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_UINT);
  picture.targets[4] = MakeTarget(DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT);
  picture.numbers = MakeTarget(DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT);
  picture.mark = MakeTarget(DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT);
  const D3D11_TEXTURE2D_DESC desc = {.Width = PICTURE_SIZE, .Height = PICTURE_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  Require(device->CreateTexture2D(&desc, nullptr, picture.depth_texture.GetAddressOf()), "a depth");
  const D3D11_DEPTH_STENCIL_VIEW_DESC depth = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  Require(device->CreateDepthStencilView(picture.depth_texture.Get(), &depth, picture.depth.GetAddressOf()), "a depth's view");
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  Require(device->CreateShaderResourceView(picture.depth_texture.Get(), &view, picture.depth_view.GetAddressOf()), "a depth read");
  view.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
  Require(device->CreateShaderResourceView(picture.depth_texture.Get(), &view, picture.stencil_view.GetAddressOf()), "a stencil read");
  return picture;
}

// The game's vertex of 28 bytes; the one of 32 has another four bytes before the texture's place.
struct Vertex {
  std::array<uint16_t, 4> place = {};  // halves
  uint32_t bones = 0;                  // B8G8R8A8_UNORM, as the next ones
  uint32_t weights = 0;
  std::array<uint16_t, 2> uv = {};
  uint32_t normal = 0;
  uint32_t tangent = 0;
};
static_assert(sizeof(Vertex) == STRIDES[0]);

struct Mesh {
  UINT first_index = 0;
  UINT index_count = 0;
  INT base_vertex = 0;
  UINT vertex_count = 0;
};

// What target 6.y must hold (compare.cs_5_0.hlsl's number_kind).
enum class NumberKind : uint32_t { NONE, TRIANGLE, VERTEX };

// How many pixels of a draw (compare.cs_5_0.hlsl).
struct Counts {
  uint32_t drawn = 0;
  uint32_t different = 0;
  uint32_t wrong = 0;
  uint32_t mark_wrong = 0;
  uint32_t instances = 0;
  uint32_t last_triangle = 0;
  uint32_t first_triangle = ~0u;
  uint32_t targets = 0;
  std::array<uint32_t, 4> unused = {};
};

// A recorded draw (recorded_draws.py).
struct PlacedDraw {
  uint32_t recording = 0;
  uint32_t shader = 0;
  uint32_t vertex_buffer = 0;
  uint32_t vertex_offset = 0;
  uint32_t vertex_stride = 0;
  uint32_t row_buffer = 0;
  uint32_t row_offset = 0;
  uint32_t row_stride = 0;
  uint32_t indices = 0;
  uint32_t instances = 0;
  int32_t base_vertex = 0;
  uint32_t first_instance = 0;
};
static_assert(sizeof(PlacedDraw) == 48);

// What the stream outputs of two draws have (STREAM_COMPARE).
struct StreamCounts {
  uint32_t different = 0;
  uint32_t filled = 0;  // the game's words that are not 0
  uint32_t steps = 0;   // the largest difference of two words as whole numbers
  uint32_t picture = 0;  // different, of the outputs before the motion's
};
constexpr const char* STREAM_COMPARE = R"(
Buffer<uint> game : register(t0);
Buffer<uint> ours : register(t1);
RWByteAddressBuffer counts : register(u0);
cbuffer constants : register(b0) { uint row; uint words; uint stride; uint picture; };
[numthreads(256, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= words) return;
  const uint a = game[id.x];
  const uint b = ours[id.x];
  if (a != 0 && a != 0xDEADBEEF) counts.InterlockedAdd(row * 16 + 4, 1);
  if (a == b) return;
  counts.InterlockedAdd(row * 16, 1);
  if (id.x % stride < picture) counts.InterlockedAdd(row * 16 + 12, 1);
  counts.InterlockedMax(row * 16 + 8, (uint)abs((int)a - (int)b));
}
)";

struct Row {
  std::string arm;
  std::string name;
  NumberKind kind = NumberKind::NONE;
  bool made_up = true;  // the two balls: their far ends must be seen
};

// nvapi.h (R620) 13744-13771: NvAPI_D3D11_CREATE_FASTGS_EXPLICIT_DESC_V1.
struct ExplicitArguments {
  UINT version = static_cast<UINT>(sizeof(ExplicitArguments)) | (1u << 16);
  UINT flags = 0;
  void* swizzle = nullptr;
};

// `code` with its program changed by `change`.
Bytes Changed(const Bytes& code, const auto& change) {
  dxbc::Program program = dxbc::Read(code);
  if (program.tokens.empty()) return {};
  change(&program.tokens);
  program.tokens[1] = static_cast<uint32_t>(program.tokens.size());
  return dxbc::Write(code, program);
}

std::string Disassemble(const Bytes& code) {
  ComPtr<ID3DBlob> text;
  if (code.empty() || FAILED(D3DDisassemble(code.data(), code.size(), D3D_DISASM_DISABLE_DEBUG_INFO, nullptr, text.GetAddressOf()))) return {};
  return {static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()};
}

// The game's input layout of a soldier's draw: two bones a vertex (28 bytes) or four (32).
std::vector<D3D11_INPUT_ELEMENT_DESC> GameLayout(size_t four_bones) {
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  const UINT positions = (four_bones != 0 ? 7 : 6);
  const UINT uv = (four_bones != 0 ? 4 : 3);
  for (UINT index = 0; index < positions; ++index) {
    const DXGI_FORMAT format = (index == 0 ? DXGI_FORMAT_R16G16B16A16_FLOAT : (index == uv ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM));
    elements.push_back({.SemanticName = "POSITION", .SemanticIndex = index, .Format = format, .AlignedByteOffset = (index == 0 ? 0 : 4 + (index * 4)), .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA});
  }
  for (UINT index = 0; index < 8; ++index) {
    elements.push_back({.SemanticName = "TEXCOORD", .SemanticIndex = index, .Format = (index < 7 ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32_FLOAT), .InputSlot = 1, .AlignedByteOffset = index * 16, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1});
  }
  return elements;
}

uint16_t Half(float value) {
  // Rounded down to a half: only what the meshes here hold (no infinity).
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  const auto exponent = static_cast<int32_t>((bits >> 23) & 0xFF) - 127 + 15;
  const uint32_t sign = (bits >> 16) & 0x8000;
  if (exponent <= 0) return static_cast<uint16_t>(sign);
  return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exponent) << 10) | ((bits >> 13) & 0x3FF));
}

uint32_t Bgra(float x, float y, float z, float w) {
  const auto byte = [](float value) { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255.f)); };
  return byte(z) | (byte(y) << 8) | (byte(x) << 16) | (byte(w) << 24);
}

}  // namespace

// tests.exe <shaders.bin> <tw_soldier_numbers' folder> <scene2.bin> <parts, comma separated: bytes,out,old,real,pictures,recorded,back,ring,way,faults> [draws=recorded_draws.bin] [pairs=N] [pixels=N] [export=folder] [debug]
int main(int argc, char** argv) {
  if (argc < 5) return 3;
  const std::string folder = argv[2];
  renodx_test::PartNames(argv[4], {"bytes", "out", "real", "pictures", "recorded", "back", "ring", "way", "faults"});
  const std::string wanted = "," + std::string(argv[4]) + ",";
  const auto wants = [&wanted](const std::string& part) { return wanted.find("," + part + ",") != std::string::npos; };
  size_t most_pairs = SIZE_MAX;
  size_t most_pixel_shaders = SIZE_MAX;
  std::string export_folder;  // the patched shaders as files, whole and with the record, for the timing of the recorded frame
  std::string draws_file;
  bool debug = false;
  for (int argument = 5; argument < argc; ++argument) {
    const std::string text = argv[argument];
    if (text.starts_with("pairs=")) most_pairs = std::stoul(text.substr(6));
    if (text.starts_with("pixels=")) most_pixel_shaders = std::stoul(text.substr(7));
    if (text.starts_with("export=")) export_folder = text.substr(7);
    if (text.starts_with("draws=")) draws_file = text.substr(6);
    debug = debug || text == "debug";
  }
  int failures = 0;
  const auto say = [&failures](bool good, const std::string& text) {
    std::printf("%s %s\n", good ? "PASS" : "FAIL", text.c_str());
    failures += (good ? 0 : 1);
  };
  if (tw_test::Warp()) {
    std::printf("FAIL the processor is not allowed here\n");
    return 3;
  }

  const Shaders shaders = Load(argv[1]);
  std::printf("%zu vertex shaders, %zu pixel shaders, %zu patterns, %zu pairs\n", shaders.vertex.size(), shaders.pixel.size(), shaders.patterns.size(), shaders.pairs.size());
  if (shaders.vertex.size() != 8 || (shaders.pixel.size() != 216 && shaders.pixel.size() != 231) || shaders.patterns.size() != 43 || shaders.pairs.size() != 344) {
    std::printf("FAIL the list of the game's shaders is not the census's (8, 216 or the mod's 231, 43, 344)\n");
    return 3;
  }
  const std::array<std::vector<D3D11_INPUT_ELEMENT_DESC>, 2> elements = {GameLayout(0), GameLayout(1)};
  std::vector<size_t> kind_of;  // of each vertex shader: 0 two bones, 1 four
  for (const Shader& vertex : shaders.vertex) {
    kind_of.push_back(std::ranges::any_of(Signature(vertex.code, "ISGN"), [](const auto& input) { return input.name == "POSITION" && input.index == 6; }) ? 1 : 0);
  }
  const auto fetch = [&](size_t vertex, const Bytes& code) { return vertex_fetch::FetchInputs(code, elements[kind_of[vertex]], STRIDES[kind_of[vertex]], ROW_BYTES); };

  for (size_t vertex = 0; !export_folder.empty() && vertex < shaders.vertex.size(); ++vertex) {
    const Shader& game = shaders.vertex[vertex];
    for (const auto& [name, code] : {std::pair{"_form2.cso", fetch(vertex, game.code)}, std::pair{"_number1.cso", fetch(vertex, dxbc::AddDrawNumbers(game.code, false))}}) {
      std::ofstream(export_folder + "\\vs_" + game.name + name, std::ios::binary).write(reinterpret_cast<const char*>(code.data()), static_cast<std::streamsize>(code.size()));
    }
  }
  if (wants("bytes")) {
    for (size_t vertex = 0; vertex < shaders.vertex.size(); ++vertex) {
      const Bytes& game = shaders.vertex[vertex].code;
      const Bytes ours = fetch(vertex, game);
      const std::string text = Disassemble(ours);
      const auto has = [&text](const char* line) { return text.find(line) != std::string::npos; };
      dxbc::internal::OpenShader before;
      dxbc::internal::OpenShader after;
      bool same = dxbc::internal::Open(game, dxbc::internal::VERTEX_PROGRAM, &before) && dxbc::internal::Open(ours, dxbc::internal::VERTEX_PROGRAM, &after);
      size_t reads = 0;
      if (same) {
        // The program's tail against the game's instructions: only an operand that reads an input, and its register, may differ.
        const auto& old_tokens = before.program.tokens;
        const auto& new_tokens = after.program.tokens;
        const size_t body = old_tokens.size() - before.first_instruction;
        for (size_t token = 0; token < body; ++token) {
          const uint32_t was = old_tokens[before.first_instruction + token];
          const uint32_t is = new_tokens[new_tokens.size() - body + token];
          if (was == is) continue;
          const auto reads_input = [](uint32_t value) { return ((value >> 12) & 0xFF) == dxbc::internal::OPERAND_INPUT && ((value >> 20) & 3) == 1; };
          const bool operand = reads_input(was) && (is & ~(0xFFu << 12)) == (was & ~(0xFFu << 12));
          const bool reg = token > 0 && (reads_input(old_tokens[before.first_instruction + token - 1]) || (token > 1 && reads_input(old_tokens[before.first_instruction + token - 2])));
          same = same && (operand || reg);
          reads += (operand ? 1 : 0);
        }
        same = same && after.program.tokens[after.temps_at] == before.program.tokens[before.temps_at] + 14 + kind_of[vertex] + 2;
        const uint32_t old_flags = (old_tokens[2] & 0x7FF) == dxbc::OP_DCL_GLOBAL_FLAGS ? old_tokens[2] : 0;
        const uint32_t new_flags = (new_tokens[2] & 0x7FF) == dxbc::OP_DCL_GLOBAL_FLAGS ? new_tokens[2] : 0;
        same = same && old_flags == new_flags && after.inputs.size() == 4;
      }
      const bool declared = has("vs_5_0") && has("dcl_resource_raw t100") && has("dcl_resource_buffer (float,float,float,float) t101") && has("dcl_resource_raw t102") && has("dcl_input v0.x") && has("dcl_input v1.x")
                            && has("dcl_input_sgv v2.x, instance_id") && has("dcl_input_sgv v3.x, vertex_id") && !has("dcl_input v2") && !has("dcl_input v3") && !has("dcl_input v4") && has("FIRST ");
      say(same && declared && reads > 20, "bytes " + shaders.vertex[vertex].name + ": " + std::to_string(game.size()) + " -> " + std::to_string(ours.size()) + ", " + std::to_string(reads) + " reads of an input moved, every other instruction the game's");
      if (vertex == 0) std::printf("%s\n", text.substr(text.find("vs_5_0"), 5200).c_str());
    }
    size_t made = 0;
    size_t asked = 0;
    for (const Pair& pair : shaders.pairs) {
      const Bytes trimmed = dxbc::TrimOutputs(shaders.vertex[pair.vertex].code, Masks(shaders.patterns[pair.pattern]));
      for (const Bytes& code : {trimmed, dxbc::AddDrawNumbers(trimmed, false), dxbc::AddDrawNumbers(trimmed, true)}) {
        ++asked;
        const Bytes ours = fetch(pair.vertex, code);
        made += (!ours.empty() && !Disassemble(ours).empty() ? 1 : 0);
      }
    }
    say(made == asked && asked == 3 * shaders.pairs.size(), "bytes: every combination of R-2397 patched and read back: " + std::to_string(made) + " of " + std::to_string(asked));

    const Bytes& game = shaders.vertex[0].code;
    const size_t kind = kind_of[0];
    const auto refused = [&](const char* what, const std::function<void(std::vector<D3D11_INPUT_ELEMENT_DESC>*)>& change) {
      std::vector<D3D11_INPUT_ELEMENT_DESC> layout = elements[kind];
      change(&layout);
      say(vertex_fetch::FetchInputs(game, layout, STRIDES[kind], ROW_BYTES).empty(), std::string("refused: ") + what);
    };
    refused("an input the layout lacks", [](auto* layout) { layout->erase(layout->begin() + 2); });
    refused("an input from slot 15 (the game's zeros)", [](auto* layout) { (*layout)[2] = {.SemanticName = "POSITION", .SemanticIndex = 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 15}; });
    refused("a format not listed", [](auto* layout) { (*layout)[1].Format = DXGI_FORMAT_R8G8B8A8_SNORM; });
    refused("a format with fewer parts than are read", [](auto* layout) { (*layout)[0].Format = DXGI_FORMAT_R16G16_FLOAT; });
    refused("a place no multiple of four", [](auto* layout) { (*layout)[1].AlignedByteOffset = 9; });
    refused("a place past the stride", [](auto* layout) { (*layout)[1].AlignedByteOffset = 28; });
    refused("a place left to the runtime", [](auto* layout) { (*layout)[1].AlignedByteOffset = D3D11_APPEND_ALIGNED_ELEMENT; });
    refused("a row every second instance", [](auto* layout) { layout->back().InstanceDataStepRate = 2; });
    refused("four bytes in a row", [](auto* layout) { layout->back().Format = DXGI_FORMAT_B8G8R8A8_UNORM; });
    say(vertex_fetch::FetchInputs(game, elements[kind], 30, ROW_BYTES).empty() && vertex_fetch::FetchInputs(game, elements[kind], 24, ROW_BYTES).empty() && vertex_fetch::FetchInputs(game, elements[kind], 0, ROW_BYTES).empty(),
        "refused: a stride no multiple of four, one the inputs do not fit in, none");
    say(vertex_fetch::FetchInputs(shaders.pixel[0].code, elements[kind], STRIDES[kind], ROW_BYTES).empty() && vertex_fetch::FetchInputs(fetch(0, game), elements[kind], STRIDES[kind], ROW_BYTES).empty()
            && vertex_fetch::FetchInputs({}, elements[kind], STRIDES[kind], ROW_BYTES).empty(),
        "refused: a pixel shader, a shader that loads its inputs already, no bytes");
    const Bytes undeclared = Changed(game, [](std::vector<uint32_t>* tokens) {
      for (size_t at = 2; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
        if (((*tokens)[at] & 0x7FF) != dxbc::OP_DCL_INPUT_SGV) continue;
        const auto first = tokens->begin() + static_cast<std::ptrdiff_t>(at);
        tokens->erase(first, first + static_cast<std::ptrdiff_t>(dxbc::Length(*tokens, at)));
        return;
      }
    });
    say(!undeclared.empty() && undeclared.size() < game.size() && vertex_fetch::FetchInputs(undeclared, elements[kind], STRIDES[kind], ROW_BYTES).empty(), "refused: SV_InstanceID in the signature alone (the game's shadow shaders)");
    const auto places = [](const vertex_fetch::Draw& draw, UINT numbers) { return vertex_fetch::PlaceNumbers(draw, numbers); };
    constexpr vertex_fetch::Draw DRAW = {.vertex_offset = 5938944, .vertex_stride = 28, .base_vertex = -4, .row_offset = 2784};  // offsets of a recorded draw
    vertex_fetch::Draw draw = DRAW;
    say(places(draw, 1484709) == std::array<UINT, 2>{5938944 - 112, 2784} && !places(draw, 1484708), "places: a recorded draw's, four vertices back, the last number needed the buffer's last");
    draw.vertex_offset += 2;
    bool none = !places(draw, 2000000);
    draw = DRAW;
    draw.row_offset += 2;
    none = none && !places(draw, 2000000);
    draw = DRAW;
    draw.first_instance = 5;
    none = none && !places(draw, 2000000);
    draw = DRAW;
    draw.base_vertex = -212106;
    none = none && !places(draw, 2000000);
    say(none, "places: none for an offset that is no multiple of four, a first instance, a vertex before the buffer");
  }
  if (wanted == ",bytes,") return (failures == 0 ? 0 : 1);

  const auto adapter = tw_test::Adapter();
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  Require(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (debug ? D3D11_CREATE_DEVICE_DEBUG : 0), &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()), "the device");
  ComPtr<ID3D11InfoQueue> messages;
  if (debug) {
    Require(device.As(&messages), "the debug layer");
    Require(messages->SetMessageCountLimit(100000), "the debug layer's room");
  }
  D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
  Require(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options)), "the device's options");
  say(options.MapNoOverwriteOnDynamicBufferSRV != FALSE, "the card lets a dynamic buffer that shaders read be written on (MapNoOverwriteOnDynamicBufferSRV)");

  // The vertices, both kinds in one buffer, each kind: some never drawn (the binding's offset), two balls of 320 triangles, one of them with a base vertex and one with
  // indices from 30,000 on, then random bits, then the recorded meshes.
  constexpr UINT AROUND = 16;
  constexpr UINT ALONG = 10;
  constexpr UINT FIRST_VERTEX = 30000;
  constexpr UINT BASE_VERTEX = 1000;
  constexpr UINT RANDOM_BASE = FIRST_VERTEX + 1000;
  std::mt19937 random(2603);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::vector<Vertex> vertices(RANDOM_BASE + RANDOM_VERTICES);
  std::vector<uint16_t> indices;
  std::vector<Mesh> meshes;
  for (UINT mesh = 0; mesh < 2; ++mesh) {
    const UINT first = (mesh == 0 ? 0 : FIRST_VERTEX);
    const UINT base = (mesh == 0 ? BASE_VERTEX : 0);
    const auto first_index = static_cast<UINT>(indices.size());
    for (UINT along = 0; along <= ALONG; ++along) {
      for (UINT around = 0; around <= AROUND; ++around) {
        const float up = 3.14159265f * float(along) / float(ALONG);
        const float turn = 6.2831853f * float(around) / float(AROUND);
        const std::array<float, 3> normal = {std::sin(up) * std::cos(turn), std::cos(up), std::sin(up) * std::sin(turn)};
        const float size = 0.55f + (0.15f * std::sin(5.f * turn + 3.f * up));
        const float bone = float((around + along) % 20) / 255.f;
        vertices[base + first + along * (AROUND + 1) + around] = {
            .place = {Half(normal[0] * size), Half(normal[1] * size * 1.4f), Half(normal[2] * size), Half(1.f)},
            .bones = Bgra(bone, float(along) / 255.f, float(around) / 255.f, bone),
            .weights = Bgra(0.4f, 0.3f, 0.2f, 1.f),
            .uv = {Half(float(around) / float(AROUND)), Half(float(along) / float(ALONG))},
            .normal = Bgra(normal[0] * 0.5f + 0.5f, normal[1] * 0.5f + 0.5f, normal[2] * 0.5f + 0.5f, 1.f),
            .tangent = Bgra(0.5f - std::sin(turn) * 0.5f, 0.5f, 0.5f + std::cos(turn) * 0.5f, 1.f),
        };
        if (along == ALONG || around == AROUND) continue;
        const UINT corner = first + along * (AROUND + 1) + around;
        for (const UINT index : {corner, corner + 1, corner + AROUND + 1, corner + AROUND + 2, corner + AROUND + 1, corner + 1}) indices.push_back(static_cast<uint16_t>(index));
      }
    }
    meshes.push_back({.first_index = first_index, .index_count = static_cast<UINT>(indices.size()) - first_index, .base_vertex = static_cast<INT>(base)});
  }
  for (UINT vertex = 0; vertex < RANDOM_VERTICES; ++vertex) {
    Vertex& made = vertices[RANDOM_BASE + vertex];
    const auto half = [&random] {
      const auto bits = static_cast<uint16_t>(random());
      return static_cast<uint16_t>((bits & 0x7C00) == 0x7C00 ? bits & 0x83FF : bits);  // no infinity: a denormal instead
    };
    made = {.place = {half(), half(), half(), half()}, .bones = random(), .weights = random(), .uv = {half(), half()}, .normal = random(), .tangent = random()};
  }
  std::vector<Mesh> recorded;
  std::vector<std::array<float, 4>> places;  // the recorded soldiers': x, y, z, the way they look
  {
    // two_draws\prep.py's file: 8 numbers (mark, meshes, draws, parts, soldiers, textures, pairs), the camera (80 bytes), the meshes, the draws (15 numbers each), the textures (3), who, the soldiers.
    std::ifstream stream(argv[3], std::ios::binary);
    const Bytes scene((std::istreambuf_iterator<char>(stream)), {});
    size_t at = 0;
    const auto take = [&](void* to, size_t size) {
      if (size > scene.size() - at) {
        std::printf("FAIL the recorded soldiers (%s) are missing or short\n", argv[3]);
        std::exit(3);
      }
      std::memcpy(to, scene.data() + at, size);
      at += size;
    };
    std::array<uint32_t, 8> head;
    take(head.data(), 32);
    if (head[0] != 0x1591) return 3;
    at += 80;
    for (uint32_t mesh = 0; mesh < head[1]; ++mesh) {
      std::array<uint32_t, 6> sizes;  // vertices, strip indices, pieces, spheres, spheres of the whole mesh, indices
      take(sizes.data(), 24);
      const size_t first_vertex = vertices.size();
      vertices.resize(first_vertex + sizes[0]);
      take(&vertices[first_vertex], size_t{sizes[0]} * STRIDES[0]);
      at += size_t{sizes[1]} * 2;
      const size_t first_index = indices.size();
      indices.resize(first_index + sizes[5]);
      take(&indices[first_index], size_t{sizes[5]} * 2);
      at += (size_t{sizes[2]} * 132) + ((size_t{sizes[3]} + sizes[4]) * 20);
      recorded.push_back({.first_index = static_cast<UINT>(first_index), .index_count = sizes[5], .base_vertex = static_cast<INT>(first_vertex), .vertex_count = sizes[0]});
    }
    at += (size_t{head[2]} * 60) + (size_t{head[5]} * 12) + (size_t{head[3]} * 4);
    for (uint32_t soldier = 0; soldier < std::min(head[4], RECORDED_ROWS); ++soldier) {
      std::array<float, 5> values;
      take(values.data(), 20);
      places.push_back({values[0], values[1], values[2], values[3]});
    }
  }
  const size_t vertex_count = vertices.size();
  const std::array<UINT, 2> vertex_places = {SKIPPED_VERTICES * PACKING, ((SKIPPED_VERTICES * PACKING) + (static_cast<UINT>(vertex_count) * STRIDES[0]) + (2 * PACKING)) / PACKING * PACKING};  // the first between two of 28 bytes
  std::vector<uint8_t> vertex_bytes(vertex_places[1] + (vertex_count * STRIDES[1]), 0xA7);
  for (size_t kind = 0; kind < 2; ++kind) {
    for (size_t vertex = 0; vertex < vertex_count; ++vertex) {
      uint8_t* to = &vertex_bytes[vertex_places[kind] + (vertex * STRIDES[kind])];
      const auto* from = reinterpret_cast<const uint8_t*>(&vertices[vertex]);
      if (kind == 0) {
        std::memcpy(to, from, STRIDES[0]);
      } else {
        const uint32_t more = (vertex >= RANDOM_BASE && vertex < RANDOM_BASE + RANDOM_VERTICES ? random() : vertices[vertex].normal);
        std::memcpy(to, from, offsetof(Vertex, uv));
        std::memcpy(to + offsetof(Vertex, uv), &more, 4);
        std::memcpy(to + offsetof(Vertex, uv) + 4, from + offsetof(Vertex, uv), STRIDES[0] - offsetof(Vertex, uv));
      }
    }
  }
  constexpr UINT READ = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE;
  const auto make_vertex_views = [](ID3D11Buffer* buffer, UINT size) {  // raw, bytes
    return std::array{MakeBufferView(buffer, DXGI_FORMAT_R32_TYPELESS, 0, size / 4, true), MakeBufferView(buffer, DXGI_FORMAT_R8G8B8A8_UNORM, 0, size / 4)};
  };
  const auto vertex_buffer = MakeBuffer(vertex_bytes.data(), static_cast<UINT>(vertex_bytes.size()), READ, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
  const auto vertex_views = make_vertex_views(vertex_buffer.Get(), static_cast<UINT>(vertex_bytes.size()));
  const auto index_buffer = MakeBuffer(indices.data(), static_cast<UINT>(indices.size() * 2), D3D11_BIND_INDEX_BUFFER | D3D11_BIND_SHADER_RESOURCE);
  constexpr UINT GAME_BUFFER_BYTES = 10485760;  // the game's buffers of vertices
  std::vector<uint32_t> numbers(std::max<size_t>(vertex_bytes.size(), GAME_BUFFER_BYTES) / 4);  // more than the rows' bytes / 4
  for (size_t number = 0; number < numbers.size(); ++number) numbers[number] = static_cast<uint32_t>(number);
  const auto number_buffer = MakeBuffer(numbers.data(), static_cast<UINT>(numbers.size() * 4), D3D11_BIND_VERTEX_BUFFER, 0, D3D11_USAGE_IMMUTABLE);
  const auto every_vertex = MakeBuffer(numbers.data(), static_cast<UINT>(numbers.size() * 4), D3D11_BIND_INDEX_BUFFER, 0, D3D11_USAGE_IMMUTABLE);
  constexpr std::array<uint32_t, 16> ZEROS = {};
  const std::vector<float> one_values(numbers.size(), 1.f);
  const auto ones = MakeBuffer(one_values.data(), static_cast<UINT>(one_values.size() * 4), D3D11_BIND_VERTEX_BUFFER);
  const auto zeros = MakeBuffer(ZEROS.data(), sizeof(ZEROS), D3D11_BIND_VERTEX_BUFFER);

  // The rows: three soldiers over each other, random ones, recorded places. The buffer is dynamic, as the game's, and filled in two steps: thrown away and
  // written, then written on while the card draws. The other one holds the fill before (the same soldiers turned and moved).
  const size_t row_count = size_t{SKIPPED_ROWS} + INSTANCES + 8 + RANDOM_ROWS + RECORDED_ROWS;
  constexpr UINT RANDOM_FIRST = SKIPPED_ROWS + INSTANCES + 8;
  constexpr UINT RECORDED_FIRST = RANDOM_FIRST + RANDOM_ROWS;
  std::array<std::vector<float>, 2> rows_data;
  for (size_t fill = 0; fill < 2; ++fill) {
    std::vector<float>& data = rows_data[fill];
    data.resize(row_count * ROW_FLOATS);
    for (float& value : data) value = unit(random);
    const auto put = [&data](size_t row, float x, float y, float z, float yaw, float bones, float cut, const std::array<float, 14>& rest) {
      const std::array<float, 16> head = {std::cos(yaw), 0, std::sin(yaw), x, 0, 1, 0, y, -std::sin(yaw), 0, std::cos(yaw), z, bones, 0.5f, 0.3f, 0.6f};
      std::ranges::copy(head, data.begin() + static_cast<std::ptrdiff_t>(row * ROW_FLOATS));
      std::ranges::copy(rest, data.begin() + static_cast<std::ptrdiff_t>((row * ROW_FLOATS) + 16));
      data[(row * ROW_FLOATS) + 20] = cut;
    };
    for (UINT instance = 0; instance < INSTANCES + 8; ++instance) {
      put(SKIPPED_ROWS + instance, -0.55f + (0.55f * float(instance)) + (0.1f * float(fill)), 0.12f * float(instance), 0.25f * float(instance), (0.7f * float(instance)) + (0.4f * float(fill)), float(60 * (instance % 4)),
          (instance == 1 ? 40.f : 0.f), {0, 0, 0.2f, 0.9f, 0, 1, 0.3f, 0.7f, 1, 0.5f, 0.2f, 1, 0, 0});
    }
    for (UINT row = 0; row < RANDOM_ROWS; ++row) {
      for (UINT value = 0; value < ROW_FLOATS; ++value) {
        // Any float the game could hold: signs, small and large ones, zeros of both signs, numbers below the smallest normal one.
        const uint32_t what = random() % 16;
        const float sign = ((random() & 1) != 0 ? -1.f : 1.f);
        data[(size_t{RANDOM_FIRST + row} * ROW_FLOATS) + value] = sign * (what == 0 ? 0.f : (what == 1 ? 1e-41f * unit(random) : unit(random) * std::exp2(float(random() % 24) - 12.f)));
      }
      data[(size_t{RANDOM_FIRST + row} * ROW_FLOATS) + 12] = float(random() % 3000);  // the bones' place in their texture
    }
    for (size_t soldier = 0; soldier < RECORDED_ROWS; ++soldier) {
      const auto& [x, y, z, yaw] = places[soldier % places.size()];
      put(RECORDED_FIRST + soldier, x, y, z, yaw, float((soldier % 1000) * 120), 0.f, {0, 0, unit(random), unit(random), 1, 1, 0.3f, 0.7f, unit(random), unit(random), unit(random), float(random() % 4), 0, 0});
    }
  }
  std::array<ComPtr<ID3D11Buffer>, 2> row_buffers;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> row_views;
  const auto row_bytes = static_cast<UINT>(ROW_PLACE + (row_count * ROW_BYTES));
  const auto write_rows = [&](size_t buffer, size_t fill, size_t first, size_t count, D3D11_MAP how) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(context->Map(row_buffers[buffer].Get(), 0, how, 0, &mapped), "the rows mapped");
    std::memcpy(static_cast<uint8_t*>(mapped.pData) + ROW_PLACE + (first * ROW_BYTES), &rows_data[fill][first * ROW_FLOATS], count * ROW_BYTES);
    context->Unmap(row_buffers[buffer].Get(), 0);
  };
  for (size_t fill = 0; fill < 2; ++fill) {
    row_buffers[fill] = MakeBuffer(nullptr, row_bytes, READ, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, D3D11_USAGE_DYNAMIC);
    row_views[fill] = MakeBufferView(row_buffers[fill].Get(), DXGI_FORMAT_R32_TYPELESS, 0, row_bytes / 4, true);
    write_rows(fill, fill, 0, row_count, D3D11_MAP_WRITE_DISCARD);
  }

  // Constants, textures and states as tw_soldier_numbers has them.
  std::array<float, size_t{64} * 4> camera;
  for (float& value : camera) value = 0.1f + (0.9f * unit(random));
  const std::array<float, 16> projection = {1.6f, 0, 0, 0, 0, 1.6f, 0, 0, 0, 0, 1.002f, 2.9f, 0, 0, 1, 3};
  std::ranges::copy(projection, camera.begin() + 36);
  const uint32_t samples = 2;  // cb0[35].x: 23 of the pixel shaders cover the only sample here at 2
  std::memcpy(&camera[size_t{35} * 4], &samples, sizeof(samples));
  std::array<float, size_t{64} * 4> plain = camera;
  std::fill(plain.begin(), plain.begin() + 8, 0.f);
  plain[19] = 0.f;
  const std::array<float, 4> width = {512, 512, 768, 768};
  const std::array<ComPtr<ID3D11Buffer>, 3> constants = {MakeBuffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER), MakeBuffer(plain.data(), sizeof(plain), D3D11_BIND_CONSTANT_BUFFER),
                                                         MakeBuffer(width.data(), sizeof(width), D3D11_BIND_CONSTANT_BUFFER)};
  const std::array<uint32_t, 4> first_record = {FIRST_RECORD, 77, 78, 79};
  const auto record_constants = MakeBuffer(first_record.data(), sizeof(first_record), D3D11_BIND_CONSTANT_BUFFER);
  const auto make_texture = [](UINT texture_width, UINT height, UINT layers, DXGI_FORMAT format, UINT texel, const void* data, bool array) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = texture_width, .Height = height, .MipLevels = 1, .ArraySize = layers, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const std::vector<D3D11_SUBRESOURCE_DATA> start(layers, {.pSysMem = data, .SysMemPitch = texture_width * texel});
    ComPtr<ID3D11Texture2D> texture;
    Require(device->CreateTexture2D(&desc, start.data(), texture.GetAddressOf()), "a texture");
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    if (array) {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
      view_desc.Texture2DArray = {.MipLevels = 1, .ArraySize = layers};
    }
    ComPtr<ID3D11ShaderResourceView> view;
    Require(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()), "a texture's view");
    return view;
  };
  std::vector<float> bones(size_t{768} * 512 * 4);
  for (size_t value = 0; value < bones.size(); ++value) bones[value] = ((value % 4) == (value / 4) % 3 ? 1.f : 0.f) + (0.03f * (unit(random) - 0.5f));
  for (size_t bone = 0; bone < 20; ++bone) bones[((60 + (40 * 3)) * 4) + bone] = (bone == 3 || bone == 13 ? 0.f : 1.f);  // the second soldier's limbs
  const auto bone_view = make_texture(768, 512, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, bones.data(), false);
  const std::vector<uint32_t> ids(4096, 7);
  const auto id_view = make_texture(4096, 1, 1, DXGI_FORMAT_R32_UINT, 4, ids.data(), false);
  std::vector<uint32_t> noise(size_t{64} * 64);
  for (uint32_t& texel : noise) texel = (random() & 0x00FFFFFFu) | ((random() % 8 == 0 ? 20u : 236u + random() % 20) << 24);
  const auto noise_view = make_texture(64, 64, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 4, noise.data(), false);
  const auto noise_layers = make_texture(64, 64, 4, DXGI_FORMAT_R8G8B8A8_UNORM, 4, noise.data(), true);
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Require(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "the sampler");
  ComPtr<ID3D11DepthStencilState> depth_state;
  const D3D11_DEPTH_STENCILOP_DESC replace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_REPLACE, .StencilFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF, .FrontFace = replace, .BackFace = replace};
  Require(device->CreateDepthStencilState(&depth_desc, depth_state.GetAddressOf()), "the depth state");
  ComPtr<ID3D11RasterizerState> rasterizer;
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  Require(device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()), "the rasterizer state");

  // The layouts: the game's two; the same with the last input of a vertex from slot 15's zeros (what the 64-bit game does for an input its description lacks); ours.
  const auto make_layout = [](std::span<const D3D11_INPUT_ELEMENT_DESC> description, const Bytes& code) {
    ComPtr<ID3D11InputLayout> layout;
    Require(device->CreateInputLayout(description.data(), static_cast<UINT>(description.size()), code.data(), code.size(), layout.GetAddressOf()), "an input layout");
    return layout;
  };
  std::array<ComPtr<ID3D11InputLayout>, 2> game_layouts;
  std::array<ComPtr<ID3D11InputLayout>, 2> lacking_layouts;
  for (size_t kind = 0; kind < 2; ++kind) {
    const Bytes& code = shaders.vertex[static_cast<size_t>(std::ranges::find(kind_of, kind) - kind_of.begin())].code;
    game_layouts[kind] = make_layout(elements[kind], code);
    auto lacking = elements[kind];
    lacking[2] = {.SemanticName = "POSITION", .SemanticIndex = 2, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 15, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA};
    lacking_layouts[kind] = make_layout(lacking, code);
  }
  const auto number_layout = make_layout(vertex_fetch::NUMBER_LAYOUT, fetch(0, shaders.vertex[0].code));

  const auto compile = [](const std::string& text, const char* name) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(text.data(), text.size(), name, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_IEEE_STRICTNESS, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("FAIL %s: %s\n", name, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      std::exit(3);
    }
    ComPtr<ID3D11ComputeShader> shader;
    Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()), name);
    return shader;
  };
  std::ifstream compare_file(folder + "\\compare.cs_5_0.hlsl");
  const auto compare = compile(std::string((std::istreambuf_iterator<char>(compare_file)), {}), "compare.cs_5_0.hlsl");
  const auto compare_streams = compile(STREAM_COMPARE, "the outputs' comparison");
  constexpr std::array<uint32_t, 4> NO_ROW = {};
  const auto compare_constants = MakeBuffer(NO_ROW.data(), sizeof(NO_ROW), D3D11_BIND_CONSTANT_BUFFER);
  const auto make_counts = [](const void* start, UINT size, ComPtr<ID3D11UnorderedAccessView>* view) {
    const auto buffer = MakeBuffer(start, size, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = size / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    Require(device->CreateUnorderedAccessView(buffer.Get(), &desc, view->GetAddressOf()), "the counts' view");
    return buffer;
  };
  const auto read_counts = [](ID3D11Buffer* buffer, void* to) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> read;
    Require(device->CreateBuffer(&desc, nullptr, read.GetAddressOf()), "the counts read");
    context->CopyResource(read.Get(), buffer);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the counts mapped");
    std::memcpy(to, mapped.pData, desc.ByteWidth);
    context->Unmap(read.Get(), 0);
  };
  const auto make_vertex = [](const Bytes& code) {
    ComPtr<ID3D11VertexShader> shader;
    Require(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "a vertex shader");
    return shader;
  };
  const auto make_pixel = [](const Bytes& code) {
    ComPtr<ID3D11PixelShader> shader;
    Require(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "a pixel shader");
    return shader;
  };

  // How a draw gets its vertices and rows. `ours`: by the numbers' stream; what a planted fault does to it stands behind.
  struct Source {
    bool ours = false;
    size_t kind = 0;
    UINT first_row = SKIPPED_ROWS;     // in the binding's offset
    UINT instances = INSTANCES;
    INT base_vertex = 0;
    UINT vertex_shift = 0;             // more bytes in the bindings' offsets, a first instance: B-WAY
    UINT row_shift = 0;
    UINT first_instance = 0;
    bool lacking = false;              // an input from slot 15
    INT number_error = 0;              // the first vertex and the first row this many too far
    INT row_error = 0;
    size_t fill = 0;                   // the rows our shader sees
    bool forced = false;               // the shifted offset rounded down to a whole vertex or row, a first instance not told
  };
  size_t refusals = 0;
  bool rows_bound = false;  // the first rows' view stays bound while they are thrown away and written, as the game's will be
  // Binds it as the game does, and ours over that. False: refused, the game's shader has to draw.
  const auto bind = [&](const Source& source) {
    context->IASetInputLayout((source.lacking ? lacking_layouts : game_layouts)[source.kind].Get());
    const UINT vertex_stride = STRIDES[source.kind];
    const std::array<ID3D11Buffer*, 2> buffers = {vertex_buffer.Get(), row_buffers[0].Get()};
    const std::array<UINT, 2> strides = {vertex_stride, ROW_BYTES};
    const std::array<UINT, 2> offsets = {vertex_places[source.kind] + source.vertex_shift, ROW_PLACE + (source.first_row * ROW_BYTES) + source.row_shift};
    context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), offsets.data());
    constexpr UINT NONE = 0;
    context->IASetVertexBuffers(15, 1, zeros.GetAddressOf(), &NONE, &NONE);
    if (!source.ours) return false;
    vertex_fetch::Draw draw = {.vertex_offset = offsets[0], .vertex_stride = vertex_stride, .base_vertex = source.base_vertex, .row_offset = offsets[1], .first_instance = source.first_instance};
    if (source.forced) {
      if (source.vertex_shift != 0) draw.vertex_offset -= draw.vertex_offset % vertex_stride;
      if (source.row_shift != 0) draw.row_offset -= draw.row_offset % ROW_BYTES;
      draw.first_instance = 0;
    }
    auto numbers_at = vertex_fetch::PlaceNumbers(draw, static_cast<UINT>(numbers.size()));
    if (!numbers_at) {
      ++refusals;
      return false;
    }
    (*numbers_at)[0] += static_cast<UINT>(source.number_error * static_cast<INT>(vertex_stride));
    (*numbers_at)[1] += static_cast<UINT>(source.row_error * static_cast<INT>(ROW_BYTES));
    const std::array<ID3D11Buffer*, 2> streams = {number_buffer.Get(), number_buffer.Get()};
    constexpr std::array<UINT, 2> NUMBER_STRIDES = {vertex_fetch::NUMBER_BYTES, vertex_fetch::NUMBER_BYTES};
    context->IASetVertexBuffers(vertex_fetch::FIRST_VERTEX_SLOT, 2, streams.data(), NUMBER_STRIDES.data(), numbers_at->data());
    context->IASetInputLayout(number_layout.Get());
    const std::array<ID3D11ShaderResourceView*, 3> views = {vertex_views[0].Get(), vertex_views[1].Get(), row_views[source.fill].Get()};
    context->VSSetShaderResources(vertex_fetch::RAW_VERTICES, (rows_bound && source.fill == 0 ? 2 : 3), views.data());
    return true;
  };
  const auto bind_vertex_stage = [&] {
    const std::array<ID3D11Buffer*, 3> vertex_constants = {constants[0].Get(), constants[1].Get(), constants[2].Get()};
    context->VSSetConstantBuffers(0, 3, vertex_constants.data());
    context->VSSetConstantBuffers(dxbc::RECORD_BUFFER, 1, record_constants.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> views = {bone_view.Get(), id_view.Get()};
    context->VSSetShaderResources(0, 2, views.data());
  };
  const auto lost = [](const std::string& where) {
    const HRESULT reason = device->GetDeviceRemovedReason();
    if (reason == S_OK) return false;
    std::printf("FAIL the device is gone (%08lx) after %s: STOP, no second run\n", static_cast<unsigned long>(reason), where.c_str());
    return true;
  };

  const ULONGLONG start = GetTickCount64();
  if (wants("out") || wants("old") || wants("real")) {
    // Each vertex once as a point, in order, for each instance.
    ComPtr<ID3D11UnorderedAccessView> counts_view;
    std::vector<StreamCounts> counts(8192);
    const auto counts_buffer = make_counts(counts.data(), static_cast<UINT>(counts.size() * sizeof(StreamCounts)), &counts_view);
    const std::vector<uint32_t> poison(STREAM_BYTES / 4, 0xDEADBEEF);
    const auto poison_buffer = MakeBuffer(poison.data(), STREAM_BYTES, D3D11_BIND_SHADER_RESOURCE);
    std::array<ComPtr<ID3D11Buffer>, 2> streams;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> stream_views;
    for (size_t side = 0; side < 2; ++side) {
      streams[side] = MakeBuffer(nullptr, STREAM_BYTES, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE);
      stream_views[side] = MakeBufferView(streams[side].Get(), DXGI_FORMAT_R32_UINT, 0, STREAM_BYTES / 4);
    }
    struct StreamRow {
      size_t arm = 0;
      size_t vertex = 0;
      std::string name;
      uint64_t words = 0;
      UINT stride = 1;
      UINT picture = 1;  // a vertex' words before its motion
    };
    std::vector<StreamRow> stream_rows;
    constexpr size_t FIRST_REAL_ARM = 4;
    constexpr size_t FIRST_OLD_ARM = 6;
    constexpr std::array<const char*, 9> ARMS = {"out, made-up", "out, recorded", "out, both numbers, made-up", "CONTROL out, the byte order turned round", "real, batches", "CONTROL real, offsets rounded down to whole vertices and rows, batches",
                                                 "old, made-up", "old, recorded", "CONTROL old, the byte order turned round"};
    // `code`, a form of the vertex shader `vertex`, with all of the game's outputs recorded.
    struct Stage {
      ComPtr<ID3D11VertexShader> shader;
      ComPtr<ID3D11GeometryShader> recorder;
      UINT words = 0;    // a vertex
      UINT picture = 0;  // those before its motion
    };
    const auto make_stage = [&](const Bytes& whole, const Bytes& code) {
      Stage stage = {.shader = make_vertex(code)};
      const auto outputs = Signature(whole, "OSGN");
      std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
      for (const auto& output : outputs) {
        const auto parts = static_cast<BYTE>(std::popcount(output.mask));
        entries.push_back({.SemanticName = output.name.c_str(), .SemanticIndex = output.index, .StartComponent = 0, .ComponentCount = parts});
        stage.words += parts;
        stage.picture += (output.name == "MOTION" ? 0u : parts);
        if (output.mask != (((1u << parts) - 1) << std::countr_zero(output.mask))) Require(E_UNEXPECTED, "an output with a gap");
      }
      const UINT stride = stage.words * 4;
      Require(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), static_cast<UINT>(entries.size()), &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, stage.recorder.GetAddressOf()), "a stream output");
      return stage;
    };
    const auto begin_stream = [&](size_t side, const Stage& stage) {
      context->CopyResource(streams[side].Get(), poison_buffer.Get());
      context->ClearState();
      bind_vertex_stage();
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      context->IASetIndexBuffer(every_vertex.Get(), DXGI_FORMAT_R32_UINT, 0);
      context->VSSetShader(stage.shader.Get(), nullptr, 0);
      context->GSSetShader(stage.recorder.Get(), nullptr, 0);
      constexpr UINT FROM_START = 0;
      context->SOSetTargets(1, streams[side].GetAddressOf(), &FROM_START);
    };
    const auto compare_sides = [&](const StreamRow& row) {
      if (stream_rows.size() >= counts.size()) Require(E_BOUNDS, "the outputs' rows");
      context->SOSetTargets(0, nullptr, nullptr);
      const std::array<uint32_t, 4> values = {static_cast<uint32_t>(stream_rows.size()), static_cast<uint32_t>(row.words), row.stride, row.picture};
      context->UpdateSubresource(compare_constants.Get(), 0, nullptr, values.data(), 0, 0);
      const std::array<ID3D11ShaderResourceView*, 2> views = {stream_views[0].Get(), stream_views[1].Get()};
      context->CSSetShader(compare_streams.Get(), nullptr, 0);
      context->CSSetConstantBuffers(0, 1, compare_constants.GetAddressOf());
      context->CSSetShaderResources(0, 2, views.data());
      context->CSSetUnorderedAccessViews(0, 1, counts_view.GetAddressOf(), nullptr);
      context->Dispatch(static_cast<UINT>((row.words + 255) / 256), 1, 1);
      context->ClearState();
      context->Flush();
      stream_rows.push_back(row);
    };
    // The game's shaders, then ours of the old way: compiled as the add-on's are, last frame's tables empty, both cameras made up.
    std::vector<Shader> streamed;
    std::vector<std::string> old_names;
    if (wants("out")) streamed = shaders.vertex;
    std::vector<size_t> kinds = (wants("out") ? kind_of : std::vector<size_t>{});
    const size_t first_old = streamed.size();
    if (wants("old")) {
      const std::string sources = folder + "\\..\\..\\src\\games\\twattila\\";
      for (const char* bones : {"", "_4_bones"}) {
        for (const char* cut : {"", "_dismember"}) {
          for (const char* model : {"3", "41"}) {
            for (const char* past : {"", "_past"}) {
              const std::string target = (std::string_view(model) == "3" ? "vs_4_0" : "vs_4_1");
              const std::string name = std::string("motion_draw_unit") + bones + cut + "_sm" + model + past;
              const std::string path = sources + name + "." + target + ".hlsl";
              ComPtr<ID3DBlob> code;
              ComPtr<ID3DBlob> errors;
              if (FAILED(D3DCompileFromFile(std::wstring(path.begin(), path.end()).c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target.c_str(), D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
                std::printf("FAIL %s: %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not found");
                return 3;
              }
              const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
              streamed.push_back({.name = name, .code = Bytes(bytes, bytes + code->GetBufferSize())});
              kinds.push_back(*bones != 0 ? 1 : 0);
              old_names.push_back(name);
              const Bytes ours = vertex_fetch::FetchInputs(streamed.back().code, elements[kinds.back()], STRIDES[kinds.back()], ROW_BYTES);
              say(!ours.empty() && !Disassemble(ours).empty(), "old " + name + ": patched and read back");
              if (ours.empty()) return 1;
            }
          }
        }
      }
    }
    constexpr std::array<float, 48> MOTION = {1.1f, 0.2f, 0.1f, 3.f, 0.05f, 1.7f, -0.3f, 1.f, 0.f, 0.1f, 1.f, -0.5f, 0.1f, -0.2f, 0.9f, 40.f,  // the camera's rows now
                                              1.f, 0.25f, 0.1f, 3.5f, 0.02f, 1.75f, -0.25f, 1.5f, 0.f, 0.15f, 1.f, -0.5f, 0.15f, -0.2f, 0.85f, 41.f,  // and last frame's
                                              0.9f, 1.f, 3840.f, 2160.f};
    const auto motion_constants = MakeBuffer(MOTION.data(), sizeof(MOTION), D3D11_BIND_CONSTANT_BUFFER);
    for (size_t vertex = 0; vertex < streamed.size(); ++vertex) {
      const Bytes& game = streamed[vertex].code;
      const size_t kind = kinds[vertex];
      const bool old = vertex >= first_old;
      const auto fetched = [&](const Bytes& code) { return vertex_fetch::FetchInputs(code, elements[kind], STRIDES[kind], ROW_BYTES); };
      auto turned = elements[kind];
      for (auto& element : turned) {
        if (element.Format == DXGI_FORMAT_B8G8R8A8_UNORM) element.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      }
      const std::array<Bytes, 4> codes = {game, fetched(game), fetched(old ? game : dxbc::AddDrawNumbers(game, true)), vertex_fetch::FetchInputs(game, turned, STRIDES[kind], ROW_BYTES)};
      std::array<Stage, 4> stages;
      for (size_t code = 0; code < codes.size(); ++code) stages[code] = make_stage(game, codes[code]);
      const UINT stream_stride = stages[0].words * 4;
      const auto stream = [&](size_t side, size_t code, const Source& source, UINT vertex_total) {
        begin_stream(side, stages[code]);
        if (old) context->VSSetConstantBuffers(12, 1, motion_constants.GetAddressOf());
        bind(source);
        context->DrawIndexedInstanced(vertex_total, source.instances, 0, source.base_vertex, 0);
        context->SOSetTargets(0, nullptr, nullptr);
      };
      const auto compare_with = [&](size_t arm, size_t code, Source source, UINT vertex_total, const std::string& name) {
        source.ours = true;
        stream(1, code, source, vertex_total);
        compare_sides({.arm = arm, .vertex = (old ? vertex - first_old + shaders.vertex.size() : vertex), .name = name, .words = uint64_t{vertex_total} * source.instances * stages[0].words, .stride = stages[0].words, .picture = stages[0].picture});
      };
      Source source = {.kind = kind, .first_row = RANDOM_FIRST, .instances = RANDOM_ROWS / 2, .base_vertex = RANDOM_BASE};
      for (const UINT first : {0u, RANDOM_ROWS / 2}) {
        source.first_row = RANDOM_FIRST + first;
        if (uint64_t{RANDOM_VERTICES} * source.instances * stream_stride > STREAM_BYTES) return 3;
        source.ours = false;
        stream(0, 0, source, RANDOM_VERTICES);
        const std::string name = streamed[vertex].name + " rows " + std::to_string(first);
        compare_with((old ? FIRST_OLD_ARM : 0), 1, source, RANDOM_VERTICES, name);
        if (!old) compare_with(2, 2, source, RANDOM_VERTICES, name);
        compare_with((old ? FIRST_OLD_ARM + 2 : 3), 3, source, RANDOM_VERTICES, name);
      }
      for (size_t mesh = 0; mesh < recorded.size(); ++mesh) {
        source = {.kind = kind, .first_row = RECORDED_FIRST + static_cast<UINT>((mesh * 2) % (RECORDED_ROWS - 2)), .instances = 2, .base_vertex = recorded[mesh].base_vertex};
        if (uint64_t{recorded[mesh].vertex_count} * source.instances * stream_stride > STREAM_BYTES) return 3;
        stream(0, 0, source, recorded[mesh].vertex_count);
        compare_with((old ? FIRST_OLD_ARM + 1 : 1), 1, source, recorded[mesh].vertex_count, streamed[vertex].name + " mesh " + std::to_string(mesh));
      }
      if (lost("the outputs of " + streamed[vertex].name)) return 4;
    }
    if (wants("real")) {
      std::ifstream file(draws_file, std::ios::binary);
      const Bytes data((std::istreambuf_iterator<char>(file)), {});
      std::array<uint32_t, 2> head = {};
      if (data.size() >= sizeof(head)) std::memcpy(head.data(), data.data(), sizeof(head));
      if (head[0] != 0x2603 || head[1] == 0 || data.size() != sizeof(head) + (size_t{head[1]} * sizeof(PlacedDraw))) {
        std::printf("FAIL the recorded draws (%s) are missing or short\n", draws_file.c_str());
        return 3;
      }
      std::vector<PlacedDraw> draws(head[1]);
      std::memcpy(draws.data(), data.data() + sizeof(head), draws.size() * sizeof(PlacedDraw));
      constexpr UINT GAME_ROW_BYTES = 8388480;  // the game's buffers of rows: 69,904
      constexpr UINT MOST_VERTICES = 512;
      constexpr UINT ROWS_UNIT = 8;

      // Which way they go, with as many numbers as the add-on will have for buffers of this size.
      std::vector<std::array<UINT, 2>> numbers_at;
      std::vector<std::array<UINT, 2>> rounded_at;
      size_t whole = 0;
      for (const PlacedDraw& draw : draws) {
        vertex_fetch::Draw place = {.vertex_offset = draw.vertex_offset, .vertex_stride = draw.vertex_stride, .base_vertex = draw.base_vertex, .row_offset = draw.row_offset, .first_instance = draw.first_instance};
        const auto placed = vertex_fetch::PlaceNumbers(place, GAME_BUFFER_BYTES / 4);
        if (!placed || (draw.vertex_stride != STRIDES[0] && draw.vertex_stride != STRIDES[1]) || draw.row_stride != ROW_BYTES) continue;
        place.vertex_offset -= place.vertex_offset % place.vertex_stride;
        place.row_offset -= place.row_offset % ROW_BYTES;
        numbers_at.push_back(*placed);
        rounded_at.push_back(vertex_fetch::PlaceNumbers(place, GAME_BUFFER_BYTES / 4).value());
        whole += (numbers_at.back() == rounded_at.back() ? 1 : 0);
      }
      say(numbers_at.size() == draws.size(), "real: " + std::to_string(numbers_at.size()) + " of " + std::to_string(draws.size()) + " recorded soldier draws go our way (" + std::to_string(whole) + " of them begin at a whole vertex and row)");
      if (numbers_at.size() != draws.size()) return 1;

      // The recording's own shader; a list without it takes its shaders of that stride in turn.
      std::vector<size_t> shader_of;
      for (size_t index = 0; index < draws.size(); ++index) {
        const size_t kind = (draws[index].vertex_stride == STRIDES[1] ? 1 : 0);
        std::vector<size_t> fitting;
        for (size_t vertex = 0; vertex < shaders.vertex.size(); ++vertex) {
          if (kind_of[vertex] == kind) fitting.push_back(vertex);
        }
        const auto own = std::ranges::find_if(fitting, [&](size_t vertex) { return std::stoul(shaders.vertex[vertex].name, nullptr, 16) == draws[index].shader; });
        shader_of.push_back(own != fitting.end() ? *own : fitting[index % fitting.size()]);
      }
      std::vector<size_t> order(draws.size());
      for (size_t index = 0; index < order.size(); ++index) order[index] = index;
      std::ranges::stable_sort(order, {}, [&](size_t index) { return std::tuple(draws[index].recording, draws[index].vertex_buffer, shader_of[index]); });

      std::vector<std::array<Stage, 2>> stages;
      for (size_t vertex = 0; vertex < shaders.vertex.size(); ++vertex) stages.push_back({make_stage(shaders.vertex[vertex].code, shaders.vertex[vertex].code), make_stage(shaders.vertex[vertex].code, fetch(vertex, shaders.vertex[vertex].code))});
      const auto pool = MakeBuffer(nullptr, GAME_BUFFER_BYTES, READ, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
      const auto pool_views = make_vertex_views(pool.Get(), GAME_BUFFER_BYTES);
      const auto ring = MakeBuffer(nullptr, GAME_ROW_BYTES, READ, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, D3D11_USAGE_DYNAMIC);
      const auto ring_view = MakeBufferView(ring.Get(), DXGI_FORMAT_R32_TYPELESS, 0, GAME_ROW_BYTES / 4, true);

      // A batch: draws of one shader and one buffer of vertices whose rows do not overlap at another place in the row. A row's content follows from its place, so
      // rows written twice stay the same and the card may still read them.
      struct Played {
        size_t draw = 0;
        UINT vertices = 0;
        UINT instances = 0;
      };
      std::vector<Played> batch;
      uint64_t batch_vertices = 0;
      std::vector<uint8_t> written_as(GAME_ROW_BYTES / ROWS_UNIT);  // 1 + where in its rows a unit of the ring lies
      std::optional<uint32_t> ring_of;
      bool thrown_away = true;
      size_t throws = 0;
      size_t played = 0;
      const auto play = [&](size_t side, const Stage& stage, const std::vector<std::array<UINT, 2>>* places_of) {
        begin_stream(side, stage);
        const std::array<ID3D11Buffer*, 2> number_streams = {number_buffer.Get(), number_buffer.Get()};
        constexpr std::array<UINT, 2> NUMBER_STRIDES = {vertex_fetch::NUMBER_BYTES, vertex_fetch::NUMBER_BYTES};
        const std::array<ID3D11Buffer*, 2> buffers = {pool.Get(), ring.Get()};
        const ComPtr<ID3D11InputLayout>& game_layout = game_layouts[draws[batch[0].draw].vertex_stride == STRIDES[1] ? 1 : 0];
        context->IASetInputLayout(places_of != nullptr ? number_layout.Get() : game_layout.Get());
        const std::array<ID3D11ShaderResourceView*, 3> views = {pool_views[0].Get(), pool_views[1].Get(), ring_view.Get()};
        if (places_of != nullptr) context->VSSetShaderResources(vertex_fetch::RAW_VERTICES, 3, views.data());
        for (const Played& one : batch) {
          const PlacedDraw& draw = draws[one.draw];
          const std::array<UINT, 2> strides = {draw.vertex_stride, draw.row_stride};
          const std::array<UINT, 2> offsets = {draw.vertex_offset, draw.row_offset};
          context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), offsets.data());
          if (places_of != nullptr) context->IASetVertexBuffers(vertex_fetch::FIRST_VERTEX_SLOT, 2, number_streams.data(), NUMBER_STRIDES.data(), (*places_of)[one.draw].data());
          context->DrawIndexedInstanced(one.vertices, one.instances, 0, draw.base_vertex, draw.first_instance);
        }
        context->SOSetTargets(0, nullptr, nullptr);
      };
      const auto finish = [&] {
        if (batch.empty()) return;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Require(context->Map(ring.Get(), 0, (thrown_away ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE), 0, &mapped), "the ring mapped");
        auto* to = static_cast<uint8_t*>(mapped.pData);
        if (thrown_away) std::memset(to, 0xA7, GAME_ROW_BYTES);
        throws += (thrown_away ? 1 : 0);
        thrown_away = false;
        for (const Played& one : batch) {
          const UINT offset = draws[one.draw].row_offset;
          for (UINT row = 0; row < one.instances; ++row) {
            std::memcpy(to + offset + (row * ROW_BYTES), &rows_data[0][(RECORDED_FIRST + (((offset / ROW_BYTES) + row) % RECORDED_ROWS)) * ROW_FLOATS], ROW_BYTES);
          }
        }
        context->Unmap(ring.Get(), 0);
        const size_t vertex = shader_of[batch[0].draw];
        const auto& [game_stage, our_stage] = stages[vertex];
        const StreamRow row = {.arm = FIRST_REAL_ARM, .vertex = vertex, .name = shaders.vertex[vertex].name + " from draw " + std::to_string(batch[0].draw), .words = batch_vertices * game_stage.words};
        play(0, game_stage, nullptr);
        play(1, our_stage, &numbers_at);
        compare_sides(row);
        if (std::ranges::any_of(batch, [&](const Played& one) { return numbers_at[one.draw] != rounded_at[one.draw]; })) {
          StreamRow rounded = row;
          rounded.arm = FIRST_REAL_ARM + 1;
          play(1, our_stage, &rounded_at);
          compare_sides(rounded);
        }
        batch.clear();
        batch_vertices = 0;
      };
      std::vector<uint8_t> content(GAME_BUFFER_BYTES);
      std::map<UINT, UINT> vertices_at;  // how many lie at an offset
      std::array<size_t, 2> next_vertex = {};
      const size_t recorded_vertices = vertex_count - static_cast<size_t>(recorded[0].base_vertex);
      for (size_t at = 0; at < order.size(); ++at) {
        const PlacedDraw& draw = draws[order[at]];
        const auto same_buffer = [&](size_t other) { return draws[other].recording == draw.recording && draws[other].vertex_buffer == draw.vertex_buffer; };
        const bool new_buffer = at == 0 || !same_buffer(order[at - 1]);
        if (new_buffer) {
          // The buffer as the recording has it: at each place recorded meshes' vertices of that stride, up to the next place; anything between them.
          finish();
          std::map<UINT, UINT> stride_at;
          for (size_t other = at; other < order.size() && same_buffer(order[other]); ++other) stride_at[draws[order[other]].vertex_offset] = draws[order[other]].vertex_stride;
          for (uint8_t& byte : content) byte = static_cast<uint8_t>(random());
          vertices_at.clear();
          for (auto place = stride_at.begin(); place != stride_at.end(); ++place) {
            const auto& [offset, stride] = *place;
            const size_t kind = (stride == STRIDES[1] ? 1 : 0);
            const UINT end = (std::next(place) == stride_at.end() ? GAME_BUFFER_BYTES : std::next(place)->first);
            const UINT count = std::min((end - offset) / stride, MOST_VERTICES);
            if (count == 0) Require(E_UNEXPECTED, "two recorded places closer than a vertex");
            vertices_at[offset] = count;
            for (UINT vertex = 0; vertex < count; ++vertex) {
              const size_t from = static_cast<size_t>(recorded[0].base_vertex) + (next_vertex[kind]++ % recorded_vertices);
              std::memcpy(&content[offset + (vertex * stride)], &vertex_bytes[vertex_places[kind] + (from * stride)], stride);
            }
          }
          context->UpdateSubresource(pool.Get(), 0, nullptr, content.data(), 0, 0);
        }
        if (draw.base_vertex != 0 || draw.first_instance != 0 || draw.row_offset + (uint64_t{draw.instances} * ROW_BYTES) > GAME_ROW_BYTES) Require(E_UNEXPECTED, "a recorded draw the ring does not hold");
        // The mesh with two soldiers, its first vertex with all of them.
        const std::array<Played, 2> parts = {{{.draw = order[at], .vertices = vertices_at.at(draw.vertex_offset), .instances = std::min(draw.instances, 2u)}, {.draw = order[at], .vertices = 1, .instances = draw.instances}}};
        const uint64_t more = (uint64_t{parts[0].vertices} * parts[0].instances) + parts[1].instances;
        const std::span<uint8_t> units(&written_as[draw.row_offset / ROWS_UNIT], size_t{draw.instances} * (ROW_BYTES / ROWS_UNIT));
        constexpr UINT UNITS = ROW_BYTES / ROWS_UNIT;
        const auto first_unit = draw.row_offset / ROWS_UNIT;
        const auto as = static_cast<uint8_t>(1 + (first_unit % UNITS));
        const bool overlaps = ring_of != draw.row_buffer || new_buffer || std::ranges::any_of(units, [as](uint8_t unit) { return unit != 0 && unit != as; });
        const bool other_shader = !batch.empty() && shader_of[batch[0].draw] != shader_of[order[at]];
        if (overlaps || other_shader || (batch_vertices + more) * stages[shader_of[order[at]]][0].words * 4 > STREAM_BYTES) finish();
        if (overlaps) {
          std::ranges::fill(written_as, uint8_t{0});
          ring_of = draw.row_buffer;
          thrown_away = true;
        }
        std::ranges::fill(units, as);
        batch.insert(batch.end(), parts.begin(), parts.end());
        batch_vertices += more;
        ++played;
        if (at % 4096 == 0 && lost("the recorded places")) return 4;
      }
      finish();
      if (lost("the recorded places")) return 4;
      say(played == draws.size(), "real: " + std::to_string(played) + " recorded draws played, the rows thrown away " + std::to_string(throws) + " times");
    }
    read_counts(counts_buffer.Get(), counts.data());
    for (size_t arm = 0; arm < ARMS.size(); ++arm) {
      if (!wants(arm < FIRST_REAL_ARM ? "out" : (arm < FIRST_OLD_ARM ? "real" : "old"))) continue;
      uint64_t words = 0;
      uint64_t different = 0;
      uint64_t picture = 0;
      uint32_t steps = 0;
      size_t draws = 0;
      size_t bad = 0;
      size_t empty = 0;
      std::map<size_t, uint64_t> by_shader;
      for (size_t row = 0; row < stream_rows.size(); ++row) {
        if (stream_rows[row].arm != arm) continue;
        ++draws;
        words += stream_rows[row].words;
        different += counts[row].different;
        steps = std::max(steps, counts[row].steps);
        picture += counts[row].picture;
        bad += (counts[row].different != 0 ? 1 : 0);
        empty += (counts[row].filled * uint64_t{4} < stream_rows[row].words ? 1 : 0);  // a quarter of the words must say something
        by_shader[stream_rows[row].vertex] += counts[row].different;
      }
      std::string text = std::string(ARMS[arm]) + ": " + std::to_string(draws) + " draws, " + std::to_string(words) + " words; different " + std::to_string(different) + " in " + std::to_string(bad) + " draws (at most " + std::to_string(steps) + " steps" + (arm < FIRST_OLD_ARM ? "" : "; " + std::to_string(picture) + " of them no motion") + "); by shader";
      for (const auto& [vertex, count] : by_shader) text += " " + (vertex < shaders.vertex.size() ? shaders.vertex[vertex].name : old_names[vertex - shaders.vertex.size()]) + ":" + std::to_string(count);
      const bool control = std::string_view(ARMS[arm]).starts_with("CONTROL");
      say((control ? bad == draws : different == 0) && draws != 0 && empty == 0, text + (empty != 0 ? "; " + std::to_string(empty) + " draws say too little" : ""));
    }
    std::printf("the outputs: %llu ms\n", GetTickCount64() - start);
  }

  // The pictures.
  ComPtr<ID3D11UnorderedAccessView> counts_view;
  std::vector<Counts> counts(MAX_ROWS);
  const auto counts_buffer = make_counts(counts.data(), static_cast<UINT>(MAX_ROWS * sizeof(Counts)), &counts_view);
  for (Mesh& mesh : recorded) meshes.push_back(mesh);
  std::vector<ComPtr<ID3D11ShaderResourceView>> index_views;
  for (const Mesh& mesh : meshes) index_views.push_back(MakeBufferView(index_buffer.Get(), DXGI_FORMAT_R16_UINT, mesh.first_index, mesh.index_count));
  const Picture game = MakePicture();
  const Picture one_by_one = MakePicture();
  const Picture reference = MakePicture();  // SV_PrimitiveID's
  const Picture drawn = MakePicture();
  std::vector<Row> rows;

  struct Draw {
    ID3D11VertexShader* vertex = nullptr;
    ID3D11VertexShader* fetching = nullptr;  // ours, for source.ours
    ID3D11GeometryShader* geometry = nullptr;
    ID3D11PixelShader* pixel = nullptr;
    size_t pixel_index = 0;  // of the game's: its textures
    size_t mesh = 0;
    Source source;
    bool instances_apart = false;
  };
  const auto targets_of = [](const Picture& picture) {
    std::array<ID3D11RenderTargetView*, 8> targets = {};
    for (UINT target = 0; target < TARGETS; ++target) targets[target] = picture.targets[target].target.Get();
    targets[dxbc::MOTION_TARGET] = picture.numbers.target.Get();
    targets[dxbc::MOTION_DEPTH_TARGET] = picture.mark.target.Get();
    return targets;
  };
  size_t written = 0;     // the rows' buffer: thrown away and half written, or written on, turn by turn
  bool keep_old = false;  // planted: the other fill is still in it
  // A draw into `picture` as it is.
  const auto add_draw = [&](const Picture& picture, Draw draw) {
    const std::array<ID3D11RenderTargetView*, 8> targets = targets_of(picture);
    context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), picture.depth.Get());
    const D3D11_VIEWPORT viewport = {.Width = float(PICTURE_SIZE), .Height = float(PICTURE_SIZE), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->RSSetState(rasterizer.Get());
    const Mesh& mesh = meshes[draw.mesh];
    draw.source.base_vertex = mesh.base_vertex;
    const bool ours = bind(draw.source);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader((ours ? draw.fetching : draw.vertex), nullptr, 0);
    context->GSSetShader(draw.geometry, nullptr, 0);
    context->PSSetShader(draw.pixel, nullptr, 0);
    bind_vertex_stage();
    const std::array<ID3D11Buffer*, 3> pixel_constants = {constants[0].Get(), constants[1].Get(), constants[0].Get()};
    context->PSSetConstantBuffers(0, 3, pixel_constants.data());
    std::array<ID3D11SamplerState*, 11> samplers;
    samplers.fill(sampler.Get());
    context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    std::array<ID3D11ShaderResourceView*, 11> views;
    views.fill(noise_view.Get());
    const dxbc::Program program = dxbc::Read(shaders.pixel[draw.pixel_index].code);
    for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
      constexpr uint32_t TEXTURE_2D_ARRAY = 8;
      if ((program.tokens[at] & 0x7FF) == dxbc::OP_DCL_RESOURCE && ((program.tokens[at] >> 11) & 0x1F) == TEXTURE_2D_ARRAY) views[program.tokens[at + 2]] = noise_layers.Get();
    }
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    if (draw.instances_apart) {
      // The game's way: one row bound after the other, so that SV_InstanceID alone is another.
      for (UINT instance = 0; instance < INSTANCES; ++instance) {
        context->OMSetDepthStencilState(depth_state.Get(), instance + 1);
        context->DrawIndexedInstanced(mesh.index_count, 1, mesh.first_index, mesh.base_vertex, draw.source.first_instance + instance);
      }
    } else {
      context->OMSetDepthStencilState(depth_state.Get(), DRAWN);
      context->DrawIndexedInstanced(mesh.index_count, draw.source.instances, mesh.first_index, mesh.base_vertex, draw.source.first_instance);
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
  };
  const auto clear = [&](const Picture& picture) {
    constexpr std::array<float, 4> CLEAR = {};
    for (ID3D11RenderTargetView* target : targets_of(picture)) {
      if (target != nullptr) context->ClearRenderTargetView(target, CLEAR.data());
    }
    context->ClearDepthStencilView(picture.depth.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  };
  const auto draw_into = [&](const Picture& picture, const Draw& draw) {
    clear(picture);
    // The rows' view is bound before they are thrown away and written, and every draw first finds the other fill there.
    context->VSSetShaderResources(vertex_fetch::RAW_ROWS, 1, row_views[0].GetAddressOf());
    rows_bound = true;
    constexpr size_t HALF = SKIPPED_ROWS + 1;
    write_rows(0, 1, 0, row_count, D3D11_MAP_WRITE_DISCARD);
    if (!keep_old && written++ % 2 == 0) {
      write_rows(0, 0, 0, HALF, D3D11_MAP_WRITE_DISCARD);
      write_rows(0, 0, HALF, row_count - HALF, D3D11_MAP_WRITE_NO_OVERWRITE);
    } else if (!keep_old) {
      write_rows(0, 0, 0, row_count, D3D11_MAP_WRITE_NO_OVERWRITE);
    }
    add_draw(picture, draw);
    context->Flush();  // one picture a submission (tw_soldier_numbers: "order")
  };
  const auto judge = [&](const Picture& picture, size_t mesh, const Row& row) {
    if (rows.size() >= MAX_ROWS) {
      std::printf("FAIL more than %u rows\n", MAX_ROWS);
      std::exit(3);
    }
    const std::array<uint32_t, 4> values = {static_cast<uint32_t>(rows.size()), FIRST_RECORD, static_cast<uint32_t>(row.kind), meshes[mesh].index_count / 3};
    context->UpdateSubresource(compare_constants.Get(), 0, nullptr, values.data(), 0, 0);
    std::array<ID3D11ShaderResourceView*, 19> views = {};
    for (UINT target = 0; target < TARGETS; ++target) {
      views[target] = game.targets[target].view.Get();
      views[7 + target] = picture.targets[target].view.Get();
    }
    views[5] = game.depth_view.Get();
    views[6] = game.stencil_view.Get();
    views[12] = picture.depth_view.Get();
    views[13] = picture.stencil_view.Get();
    views[14] = picture.numbers.view.Get();
    views[15] = picture.mark.view.Get();
    views[16] = reference.numbers.view.Get();
    views[17] = one_by_one.stencil_view.Get();
    views[18] = index_views[mesh].Get();
    context->CSSetShader(compare.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, compare_constants.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetUnorderedAccessViews(0, 1, counts_view.GetAddressOf(), nullptr);
    context->Dispatch(PICTURE_SIZE / 8, PICTURE_SIZE / 8, 1);
    views = {};
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    ID3D11UnorderedAccessView* none = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    rows.push_back(row);
  };

  // A pair of the game's shaders in all their forms.
  struct Job {
    size_t vertex = 0;
    std::vector<size_t> pixels;
    std::string name;
    ComPtr<ID3D11VertexShader> game;
    ComPtr<ID3D11VertexShader> record;       // the game's with the record: for the references
    ComPtr<ID3D11VertexShader> whole;        // ours, from here on
    ComPtr<ID3D11VertexShader> trimmed;
    ComPtr<ID3D11VertexShader> with_record;
    ComPtr<ID3D11VertexShader> with_numbers;
    ComPtr<ID3D11GeometryShader> fast;
  };
  using Explicit = int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const ExplicitArguments*, ID3D11GeometryShader**);
  using Supported = int(__cdecl*)(IUnknown*, uint32_t, bool*);
  const auto make_fast = reinterpret_cast<Explicit>(twattila::nvapi::Function(0x71AB7C9C));     // nvapi.h:13780-13822
  const auto ask_support = reinterpret_cast<Supported>(twattila::nvapi::Function(0x5F68DA40));  // nvapi.h:11615
  constexpr uint32_t FP16_ATOMIC = 12;  // nvShaderExtnEnums.h:63
  bool fast_supported = false;
  if (make_fast == nullptr || ask_support == nullptr || ask_support(device.Get(), FP16_ATOMIC, &fast_supported) != 0) fast_supported = false;
  std::printf("NVIDIA's fast geometry shaders: %s\n", fast_supported ? "yes" : "no");
  const auto make_job = [&](size_t pair_index) {
    const Pair& pair = shaders.pairs[pair_index];
    const Bytes& code = shaders.vertex[pair.vertex].code;
    const Bytes trimmed = dxbc::TrimOutputs(code, Masks(shaders.patterns[pair.pattern]));
    const Bytes record = dxbc::AddDrawNumbers(trimmed, false);
    Job job = {.vertex = pair.vertex, .pixels = shaders.fits[pair_index], .name = shaders.vertex[pair.vertex].name + " pattern " + std::to_string(pair.pattern), .game = make_vertex(code), .record = make_vertex(record), .whole = make_vertex(fetch(pair.vertex, code)),
               .trimmed = make_vertex(fetch(pair.vertex, trimmed)), .with_record = make_vertex(fetch(pair.vertex, record)), .with_numbers = make_vertex(fetch(pair.vertex, dxbc::AddDrawNumbers(trimmed, true)))};
    // From our finished bytes: the parts they write are the record's.
    const Bytes geometry = dxbc::FastGeometryShader(fetch(pair.vertex, record), dxbc::FastGeometryForm::ONE_VERTEX);
    if (fast_supported && dxbc::IsFastGeometryShader(geometry) && geometry == dxbc::FastGeometryShader(record, dxbc::FastGeometryForm::ONE_VERTEX)) {
      const ExplicitArguments arguments;
      if (make_fast(device.Get(), geometry.data(), geometry.size(), nullptr, &arguments, job.fast.GetAddressOf()) != 0) job.fast.Reset();
    }
    return job;
  };
  struct PixelShaders {
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> by_register;
    ComPtr<ID3D11PixelShader> by_primitive;
  };
  std::map<size_t, PixelShaders> pixel_shaders;
  const auto pixels_of = [&](size_t pixel) -> const PixelShaders& {
    PixelShaders& made = pixel_shaders[pixel];
    if (!made.game) {
      const Bytes& code = shaders.pixel[pixel].code;
      made = {.game = make_pixel(code),
              .by_register = make_pixel(dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::REGISTER)),
              .by_primitive = make_pixel(dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::PRIMITIVE_ID))};
    }
    return made;
  };
  // The game's pictures that the next draws are judged by; returns those draws' start.
  const auto draw_references = [&](const Job& job, size_t pixel, size_t mesh) {
    const PixelShaders& pixels = pixels_of(pixel);
    Draw draw = {.vertex = job.game.Get(), .pixel = pixels.game.Get(), .pixel_index = pixel, .mesh = mesh, .source = {.kind = kind_of[job.vertex]}};
    draw_into(game, draw);
    draw.instances_apart = true;
    draw_into(one_by_one, draw);
    draw.instances_apart = false;
    draw.vertex = job.record.Get();
    draw.pixel = pixels.by_primitive.Get();
    draw_into(reference, draw);
    draw.vertex = job.game.Get();
    draw.source.ours = true;
    return draw;
  };
  size_t without_fast = 0;
  const auto draw_arms = [&](const Job& job, size_t pixel, size_t mesh, const std::string& before) {
    const PixelShaders& pixels = pixels_of(pixel);
    Draw draw = draw_references(job, pixel, mesh);
    Row row = {.name = job.name + " x " + shaders.pixel[pixel].name + (mesh < 2 ? "" : " mesh " + std::to_string(mesh - 2)), .made_up = mesh < 2};
    const auto arm = [&](const char* name, ID3D11VertexShader* fetching, ID3D11PixelShader* pixel_shader, ID3D11GeometryShader* geometry, NumberKind kind) {
      draw.fetching = fetching;
      draw.pixel = pixel_shader;
      draw.geometry = geometry;
      draw_into(drawn, draw);
      row.arm = before + name;
      row.kind = kind;
      judge(drawn, mesh, row);
    };
    arm("whole", job.whole.Get(), pixels.game.Get(), nullptr, NumberKind::NONE);
    arm("trim", job.trimmed.Get(), pixels.game.Get(), nullptr, NumberKind::NONE);
    arm("vertex", job.with_numbers.Get(), pixels.by_register.Get(), nullptr, NumberKind::VERTEX);
    if (job.fast) {
      arm("explicit", job.with_record.Get(), pixels.by_register.Get(), job.fast.Get(), NumberKind::TRIANGLE);
    } else {
      ++without_fast;
    }
  };
  if (wants("pictures")) {
    for (size_t index = 0; index < std::min(shaders.pairs.size(), most_pairs); ++index) {
      const Job job = make_job(index);
      for (size_t pixel = 0; pixel < std::min(job.pixels.size(), most_pixel_shaders); ++pixel) draw_arms(job, job.pixels[pixel], (job.vertex + job.pixels[pixel]) % 2, "");
      if (index % 8 == 0 && lost(job.name)) return 4;
    }
  }
  // The pair of each vertex shader that reads the most registers.
  std::vector<size_t> richest(shaders.vertex.size(), SIZE_MAX);
  for (size_t index = 0; index < shaders.pairs.size(); ++index) {
    size_t& best = richest[shaders.pairs[index].vertex];
    const auto read = [&](size_t pair) { return shaders.patterns[shaders.pairs[pair].pattern].size(); };
    if (best == SIZE_MAX || read(index) > read(best)) best = index;
  }
  if (wants("recorded")) {
    for (const size_t index : richest) {
      const Job job = make_job(index);
      // A quarter of the meshes a shader, every mesh behind two of the eight; B-OUT has every mesh with every shader.
      for (size_t mesh = 2 + (job.vertex % 4); mesh < meshes.size(); mesh += 4) draw_arms(job, job.pixels.front(), mesh, "recorded, ");
      if (lost(job.name + " recorded")) return 4;
    }
  }
  if (wants("back")) {
    for (const size_t index : richest) {
      const Job job = make_job(index);
      const size_t pixel = job.pixels.front();
      Draw first = draw_references(job, pixel, 0);
      Draw second = first;
      first.pixel = second.pixel = pixels_of(pixel).game.Get();
      first.fetching = job.whole.Get();
      first.source.instances = 1;
      second.mesh = 1;
      second.source.ours = false;
      second.source.lacking = true;
      second.source.first_row = SKIPPED_ROWS + 1;
      second.source.instances = 2;
      const auto both = [&](const Picture& picture, bool ours) {
        first.source.ours = ours;
        clear(picture);
        add_draw(picture, first);
        add_draw(picture, second);
        context->Flush();
      };
      both(game, false);
      both(drawn, true);
      judge(drawn, 1, {.arm = "back", .name = job.name});
      // Planted: ones in slot 15 (the game's draw reads it), and our layout kept. Ours are slots of their own: nothing of the game's is overwritten.
      const auto keep = [&](ID3D11Buffer* slot_15, bool layout) {
        clear(drawn);
        add_draw(drawn, first);
        const std::array<ID3D11RenderTargetView*, 8> targets = targets_of(drawn);
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), drawn.depth.Get());
        second.source.base_vertex = meshes[1].base_vertex;
        bind(second.source);
        constexpr UINT FOUR = 4;
        constexpr UINT FROM = 40;
        context->IASetVertexBuffers(15, 1, &slot_15, &FOUR, &FROM);
        if (layout) context->IASetInputLayout(number_layout.Get());
        context->VSSetShader(second.vertex, nullptr, 0);
        context->DrawIndexedInstanced(meshes[1].index_count, second.source.instances, meshes[1].first_index, meshes[1].base_vertex, 0);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        context->Flush();
      };
      keep(ones.Get(), false);
      judge(drawn, 1, {.arm = "CONTROL ones in slot 15", .name = job.name});
      if (!debug) {  // a linkage error in the debug layer, as it has to be
        keep(number_buffer.Get(), true);
        judge(drawn, 1, {.arm = "CONTROL the layout not put back", .name = job.name});
      }
    }
  }
  if (wants("ring")) {
    ComPtr<ID3D11Query> done;
    constexpr D3D11_QUERY_DESC EVENT = {.Query = D3D11_QUERY_EVENT};
    Require(device->CreateQuery(&EVENT, done.GetAddressOf()), "a query");
    for (const size_t index : richest) {
      const Job job = make_job(index);
      const size_t pixel = job.pixels.front();
      Draw first = draw_references(job, pixel, 0);
      first.pixel = pixels_of(pixel).game.Get();
      first.fetching = job.whole.Get();
      Draw second = first;
      first.source.instances = 1;
      second.source.first_row = SKIPPED_ROWS + 1;
      second.source.instances = 2;
      const auto both = [&](const Picture& picture, bool ours, bool wait, bool written_on) {
        first.source.ours = second.source.ours = ours;
        clear(picture);
        write_rows(0, 1, 0, row_count, D3D11_MAP_WRITE_DISCARD);
        add_draw(picture, first);
        if (wait) {
          context->End(done.Get());
          context->Flush();
          while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) Sleep(0);
        }
        if (written_on) write_rows(0, 0, SKIPPED_ROWS + 1, 2, D3D11_MAP_WRITE_NO_OVERWRITE);
        add_draw(picture, second);
        context->Flush();
      };
      for (const bool wait : {false, true}) {
        both(game, false, wait, true);
        both(drawn, true, wait, true);
        judge(drawn, 0, {.arm = (wait ? "ring, the row beside one the card has read" : "ring, written between two draws"), .name = job.name});
        both(drawn, true, wait, false);
        judge(drawn, 0, {.arm = "CONTROL ring, the second write left out", .name = job.name});
      }
    }
  }
  if (wants("way")) {
    const size_t refused_before = refusals;
    for (const size_t index : richest) {
      const Job job = make_job(index);
      const size_t pixel = job.pixels.front();
      struct Case {
        const char* name = nullptr;
        UINT vertex_shift = 0;
        UINT row_shift = 0;
        UINT first_instance = 0;
      };
      for (const Case& way : {Case{.name = "an offset between two vertices", .vertex_shift = 20}, Case{.name = "an offset between two rows", .row_shift = 12}, Case{.name = "first instance 5", .first_instance = 5}}) {
        Draw draw = draw_references(job, pixel, 0);
        draw.pixel = pixels_of(pixel).game.Get();
        draw.fetching = job.whole.Get();
        draw.source.vertex_shift = way.vertex_shift;
        draw.source.row_shift = way.row_shift;
        draw.source.first_instance = way.first_instance;
        draw.source.ours = false;
        draw_into(game, draw);
        draw.source.ours = true;
        draw_into(drawn, draw);
        judge(drawn, 0, {.arm = std::string("way: ") + way.name, .name = job.name, .made_up = false});
        draw.source.forced = true;
        draw_into(drawn, draw);
        judge(drawn, 0, {.arm = std::string("CONTROL ours, rounded down or not told: ") + way.name, .name = job.name, .made_up = false});
      }
    }
    say(refusals - refused_before == shaders.vertex.size(), "way: PlaceNumbers refused " + std::to_string(refusals - refused_before) + " draws of " + std::to_string(3 * shaders.vertex.size()) + ", the first instances alone");
  }
  if (wants("faults")) {
    for (const size_t index : richest) {
      const Job job = make_job(index);
      const size_t pixel = job.pixels.front();
      const Bytes& code = shaders.vertex[job.vertex].code;
      const size_t kind = kind_of[job.vertex];
      Draw draw = draw_references(job, pixel, 0);
      draw.pixel = pixels_of(pixel).game.Get();
      const auto control = [&](const char* name, const Bytes& fetching, const Source& source) {
        const auto shader = (fetching.empty() ? job.whole : make_vertex(fetching));
        Draw wrong = draw;
        wrong.fetching = shader.Get();
        wrong.source = source;
        draw_into(drawn, wrong);
        judge(drawn, wrong.mesh, {.arm = std::string("CONTROL ") + name, .name = job.name + " x " + shaders.pixel[pixel].name});
      };
      auto turned = elements[kind];
      for (auto& element : turned) {
        if (element.Format == DXGI_FORMAT_B8G8R8A8_UNORM) element.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      }
      control("the byte order turned round", vertex_fetch::FetchInputs(code, turned, STRIDES[kind], ROW_BYTES), draw.source);
      control("the halves swapped", Changed(fetch(job.vertex, code), [](std::vector<uint32_t>* tokens) {
                for (size_t at = 2; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
                  if (((*tokens)[at] & 0x7FF) != 131) continue;
                  (*tokens)[at + 3] = ((*tokens)[at + 3] & ~(0xFFu << 4)) | ((2u | (0u << 2) | (3u << 4) | (1u << 6)) << 4);
                }
              }),
              draw.source);
      auto other_stride = elements[kind];
      for (auto& element : other_stride) {
        if (kind == 1 && element.AlignedByteOffset == 28 && element.InputSlot == 0) element.AlignedByteOffset = 24;  // so that 28 bytes hold them
      }
      control("the other kind's stride", vertex_fetch::FetchInputs(code, other_stride, STRIDES[1 - kind], ROW_BYTES), draw.source);
      Source source = draw.source;
      source.number_error = 1;
      control("the first vertex one too far", {}, source);
      source.number_error = -static_cast<INT>(BASE_VERTEX);
      control("the base vertex left out", {}, source);
      source = draw.source;
      source.row_error = 1;
      control("the first row one too far", {}, source);
      source = draw.source;
      source.fill = 1;
      control("the rows of the fill before", {}, source);
      keep_old = true;
      control("the ring's old rows still there", {}, draw.source);
      keep_old = false;
      control("the last input's place four bytes early", [&] {
        auto moved = elements[kind];
        moved[(kind == 0 ? 3 : 4)].AlignedByteOffset -= 4;
        return vertex_fetch::FetchInputs(code, moved, STRIDES[kind], ROW_BYTES);
      }(), draw.source);
    }
  }
  if (lost("the last draw")) return 4;
  read_counts(counts_buffer.Get(), counts.data());
  std::printf("%zu pictures judged, all in %llu ms; pairs without a fast geometry shader: %zu; peak %.2f GB\n", rows.size(), GetTickCount64() - start, without_fast, tw_test::PrivateGb(true));

  struct Sum {
    size_t draws = 0;
    uint64_t pixels = 0;
    uint64_t different = 0;
    uint64_t wrong = 0;
    size_t bad = 0;
    size_t empty = 0;
    uint32_t targets = 0;
    std::string first;
  };
  std::map<std::string, Sum> sums;
  for (size_t index = 0; index < rows.size(); ++index) {
    const Counts& count = counts[index];
    const Row& row = rows[index];
    Sum& sum = sums[row.arm];
    ++sum.draws;
    sum.pixels += count.drawn;
    sum.different += count.different;
    sum.wrong += count.wrong + count.mark_wrong;
    sum.targets |= count.targets;
    const bool bad = count.different + count.wrong + count.mark_wrong != 0;
    sum.bad += (bad ? 1 : 0);
    const bool ends_seen = row.kind == NumberKind::NONE || !row.made_up || (count.instances == (1u << INSTANCES) - 1 && count.last_triangle >= 200 && count.first_triangle <= 60);
    const bool empty = !row.arm.starts_with("way") && !row.arm.starts_with("CONTROL ours,") && (count.drawn < (row.made_up ? PIXELS_NEEDED : 1) || !ends_seen);
    sum.empty += (empty ? 1 : 0);
    const bool control = row.arm.starts_with("CONTROL");
    if (sum.first.empty() && ((control ? !bad : bad) || empty)) {
      sum.first = row.name + " (" + std::to_string(count.drawn) + " pixels, " + std::to_string(count.different) + " different, numbers wrong " + std::to_string(count.wrong) + " + " + std::to_string(count.mark_wrong) + ")";
    }
  }
  for (const auto& [arm, sum] : sums) {
    const bool control = arm.starts_with("CONTROL");
    std::string text = arm + ": " + std::to_string(sum.draws) + " draws, " + std::to_string(sum.pixels) + " pixels; different " + std::to_string(sum.different) + ", numbers wrong " + std::to_string(sum.wrong) + " (" + std::to_string(sum.bad) + " draws)";
    if (sum.targets != 0) text += ", parts " + std::to_string(sum.targets);
    if (sum.empty != 0) text += "; " + std::to_string(sum.empty) + " draws show too little";
    if (!sum.first.empty()) text += "; first: " + sum.first;
    const bool shown = (arm.starts_with("recorded") ? sum.empty * 20 <= sum.draws : sum.empty == 0);  // a small part may lie outside
    say((control ? sum.bad == sum.draws : sum.bad == 0) && shown, (control ? "must fail in every draw: " : "") + text);
  }
  if (fast_supported) say(without_fast == 0, "every pair had its fast geometry shader, the same from our bytes as from the game's");
  if (debug) {
    std::map<std::string, size_t> said;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      if (FAILED(messages->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      ++said[std::string(message->pDescription, std::min<size_t>(message->DescriptionByteLength, 300))];
    }
    say(said.empty(), "debug layer: " + std::to_string(said.size()) + " different errors and warnings");
    for (const auto& [text, times] : said) std::printf("  %zu x %s\n", times, text.c_str());
  }
  std::printf("%s\n", failures == 0 ? "PASS every row" : "FAIL");
  return (failures == 0 ? 0 : 1);
}
