// The terrain's material at ray hits (twattila/rt_terrain_bake.hpp, dlaa_helper/rt_terrain_join.hlsli) with the game's own
// shaders (the packs' .cso) on the graphics card. Made scene: 3 x 3 tiles with a hill, overlapping layer boxes, one tilted
// custom tile, a steep and a flat rock. The "game" picture is the game's own passes at 1280 x 720; join_probe runs the hits' join
// at every terrain pixel's world place against the G-buffer that the game's join wrote.
//
// Bars (written before any run; design T7):
//   (i)  base colour (as stored: its root) mean |d| <= 0.02, 95th <= 0.06; normal median <= 5 degrees; gloss mean <= 0.05; for the
//        ground and for the rocks. Faces over 75 degrees are left out and counted.
//   (ii) after a turn of 30 degrees and a move of 30 m: (i) in view; places that no draw covered: the far form at their own
//        place, each channel within 2 / 255; and that form against the game's join (95th colour, mean gloss and reflectance 2 / 255).
//   height: 99 of 100 ground pixels' level height within 0.05 m of the ground's.
//   state: everything bound after the redraw is what was bound before it; the game's picture is the same bytes with the bake.
//   the third target: mean |d| <= 1 / 255, ground and rocks.
//   the campaign's fog of war (each form of the join, dry and with snow, the custom tile too): the game's picture with it, its map a ramp in
//        x and z, the four edges of its world in view (dry): (i) for tiles, custom tile and rocks each; and the join alone, with the game's own sums
//        in the levels' place, so that no error of the levels stands in the number: each of the three as a twin (below) of the same frame without
//        the fog. Snow lies bright on the fog's dark ground, so a pixel with a little more or less of it is off by more there than without the fog.
//        Its reflectance says how much lies on it: pixels off in it by over the twins' 0.0005 in the frame without the fog are left out in both, at
//        most 1 in 10 of a part. The frame in the fog has no say in it: a fault there could take its own pixels out, and a custom tile's reflectance
//        holds the fog of its sums (the join multiplies it by their brightness). Under snow the forms 03D1BE47, 0E413749, 3C8F0186 and C219B2B6 lie
//        almost whole: these four frames prove the order of the fog and the snow, nothing else.
//   the fog of war in the layers' sums (a custom tile's own; a rock has none there): the levels' colour against the game's, tiles, custom tile and
//        rocks each as a twin of the frame without the fog.
//   twins: a TDD join's colour (mean and 95th), gloss and reflectance at most 1.5 times those of its vanilla twin in the same frame
//        (under 0.0005 counts as 0.0005: an eighth of an 8-bit step). The game's picture is in floats here: its 8 bits alone are off by a
//        quarter of a step on average, twice as much.
//   every join: each material a number and its normal's length 1, in view and where nothing was drawn; the pages' join not black there.
//        Maps that the game's shader does not bind hold no number (NaN) in the probe, so a read of one fails all of it.
//   16 bits of depth over 512 m, at three heights of the range: at most 1 ground pixel in 1000 whose colour error differs by over
//        1 / 255 from the 32-bit depth's (written for the first trial of 12-22).
//   the ground's heights as the bake finds them: within 1 m (its margin) of the drawn ground's lowest and highest place.
//   the number of levels, the last one's half width and the textures' slices: exactly Remix's, for nine maps and an unknown one; the level
//        that a place is read from: exactly Remix's by the distance, nothing outside the last one's square (written before their first run).
// Every planted fault must fail the bar it names.
//
// tests.exe <repository> <vanilla .cso folder> <TDD .cso folder> <level size> <folder of the test's own .cso> <all | bars | debug> [pair: run.ps1 -Old]

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#ifndef TERRAIN_BAKE_HEADER
#define TERRAIN_BAKE_HEADER "../../src/games/twattila/rt_terrain_bake.hpp"
#endif
#include TERRAIN_BAKE_HEADER
#include "../../src/games/twattila/dlaa_bridge.h"

namespace terrain = twattila::rt_terrain;
using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

static void Require(bool good, const char* what) {
  if (good) return;
  std::printf("ERROR: %s\n", what);
  std::exit(2);
}
#define CHECK_HR(expression) Require(SUCCEEDED(expression), #expression)

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11InfoQueue> messages;
static int failures = 0;

// glue_tests.cpp's way in: the game's shaders as they are made and bound, and its draws (true: drawn).
struct Hooks {
  void (*made)(ID3D11DeviceChild* shader, bool is_vertex, std::span<const uint8_t> code) = nullptr;
  void (*bound)(ID3D11DeviceChild* shader, bool is_vertex) = nullptr;
  bool (*draw)(UINT count, bool indexed) = nullptr;
};
static Hooks hooks;

constexpr UINT WIDTH = 1280;
constexpr UINT HEIGHT = 720;
constexpr float PI = 3.14159265f;

// ---- the game's constants, textures and shaders, bound by name ----

static std::map<std::string, ComPtr<ID3D11Buffer>> buffers;
static std::map<std::string, ComPtr<ID3D11ShaderResourceView>> views;
static ComPtr<ID3D11SamplerState> wrapped, clamped, point;

static ComPtr<ID3D11Buffer> MakeBuffer(UINT bytes, UINT bind, const void* data) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  CHECK_HR(device->CreateBuffer(&desc, data != nullptr ? &initial : nullptr, buffer.GetAddressOf()));
  return buffer;
}

static void SetConstants(const std::string& name, const std::vector<Float4>& registers) {
  auto& buffer = buffers[name];
  if (!buffer) {
    buffer = MakeBuffer(static_cast<UINT>(registers.size() * 16), D3D11_BIND_CONSTANT_BUFFER, registers.data());
  } else {
    context->UpdateSubresource(buffer.Get(), 0, nullptr, registers.data(), 0, 0);
  }
}

using Texel = std::function<Float4(float u, float v, UINT slice)>;

static ComPtr<ID3D11ShaderResourceView> MakeTexture(UINT width, UINT height, UINT slices, bool mips, bool array, DXGI_FORMAT format, const Texel& texel) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = (mips ? 0u : 1u),
      .ArraySize = slices,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | (mips ? static_cast<UINT>(D3D11_BIND_RENDER_TARGET) : 0u),
      .MiscFlags = (mips ? static_cast<UINT>(D3D11_RESOURCE_MISC_GENERATE_MIPS) : 0u),
  };
  ComPtr<ID3D11Texture2D> texture;
  CHECK_HR(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()));
  D3D11_TEXTURE2D_DESC made = {};
  texture->GetDesc(&made);
  for (UINT slice = 0; slice < slices; ++slice) {
    std::vector<uint8_t> bytes;
    std::vector<float> floats;
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const Float4 value = texel((static_cast<float>(x) + 0.5f) / static_cast<float>(width), (static_cast<float>(y) + 0.5f) / static_cast<float>(height), slice);
        if (format == DXGI_FORMAT_R32_FLOAT) {
          floats.push_back(value[0]);
        } else {
          for (const float channel : value) bytes.push_back(static_cast<uint8_t>(std::lround(std::clamp(channel, 0.f, 1.f) * 255.f)));
        }
      }
    }
    const void* data = (floats.empty() ? static_cast<const void*>(bytes.data()) : floats.data());
    context->UpdateSubresource(texture.Get(), D3D11CalcSubresource(0, slice, made.MipLevels), nullptr, data, width * 4, 0);
  }
  ComPtr<ID3D11ShaderResourceView> view;
  if (array) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
        .Format = format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
        .Texture2DArray = {.MipLevels = UINT_MAX, .ArraySize = slices},
    };
    CHECK_HR(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()));
  } else {
    CHECK_HR(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()));
  }
  if (mips) context->GenerateMips(view.Get());
  return view;
}

struct Mesh {
  std::vector<std::string> vertex_names;    // each a float4
  std::vector<std::string> instance_names;  // each a float4
  ComPtr<ID3D11Buffer> vertices, indices, instances;
  UINT index_count = 0;
};

struct Program {
  bool is_vertex = false;
  std::vector<uint8_t> code;
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  std::optional<twattila::dxbc::Reflection> reflection;
  terrain::Places places;
  std::map<const Mesh*, ComPtr<ID3D11InputLayout>> layouts;
};

static std::filesystem::path repository, vanilla_folder, tdd_folder;
static std::map<uint32_t, std::unique_ptr<Program>> programs;

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  Require(file.good(), path.string().c_str());
  return {std::istreambuf_iterator<char>(file), {}};
}

static Program& Game(uint32_t hash) {
  auto& program = programs[hash];
  if (program) return *program;
  program = std::make_unique<Program>();
  for (const auto& folder : {vanilla_folder, tdd_folder}) {
    for (const char* target : {"vs_4_0", "vs_4_1", "ps_4_0", "ps_4_1"}) {
      std::array<char, 64> name;
      std::snprintf(name.data(), name.size(), "0x%08X.%s.cso", hash, target);
      if (!program->code.empty() || !std::filesystem::exists(folder / name.data())) continue;
      program->code = ReadFile(folder / name.data());
      program->is_vertex = target[0] == 'v';
    }
  }
  std::array<char, 64> missing;
  std::snprintf(missing.data(), missing.size(), "shader 0x%08X", hash);
  Require(!program->code.empty(), missing.data());
  if (program->is_vertex) {
    CHECK_HR(device->CreateVertexShader(program->code.data(), program->code.size(), nullptr, program->vertex.GetAddressOf()));
  } else {
    CHECK_HR(device->CreatePixelShader(program->code.data(), program->code.size(), nullptr, program->pixel.GetAddressOf()));
  }
  program->reflection = twattila::dxbc::ReadReflection(program->code);
  const auto places = terrain::ReadPlaces(program->code);
  Require(program->reflection && places, missing.data());
  program->places = *places;
  if (hooks.made != nullptr) {
    hooks.made(program->is_vertex ? static_cast<ID3D11DeviceChild*>(program->vertex.Get()) : program->pixel.Get(), program->is_vertex, program->code);
  }
  return *program;
}

// Every buffer, texture and sampler the shader names; `overrides` for a name that means something else in this pass.
static void Bind(Program& program, const Mesh* mesh, const std::map<std::string, ID3D11ShaderResourceView*>& overrides = {}) {
  if (program.is_vertex) {
    context->VSSetShader(program.vertex.Get(), nullptr, 0);
    auto& layout = program.layouts[mesh];
    if (!layout) {
      ComPtr<ID3D11ShaderReflection> reflected;
      CHECK_HR(D3DReflect(program.code.data(), program.code.size(), IID_PPV_ARGS(reflected.GetAddressOf())));
      D3D11_SHADER_DESC desc = {};
      reflected->GetDesc(&desc);
      std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
      for (UINT index = 0; index < desc.InputParameters; ++index) {
        D3D11_SIGNATURE_PARAMETER_DESC input = {};
        reflected->GetInputParameterDesc(index, &input);
        if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
        const std::string name = std::string(input.SemanticName) + std::to_string(input.SemanticIndex);
        const auto vertex = std::ranges::find(mesh->vertex_names, name);
        const auto instance = std::ranges::find(mesh->instance_names, name);
        const bool per_instance = instance != mesh->instance_names.end();
        Require(per_instance || vertex != mesh->vertex_names.end(), name.c_str());
        elements.push_back({
            .SemanticName = input.SemanticName,
            .SemanticIndex = input.SemanticIndex,
            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
            .InputSlot = (per_instance ? 1u : 0u),
            .AlignedByteOffset = static_cast<UINT>(16 * (per_instance ? instance - mesh->instance_names.begin() : vertex - mesh->vertex_names.begin())),
            .InputSlotClass = (per_instance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
            .InstanceDataStepRate = (per_instance ? 1u : 0u),
        });
      }
      CHECK_HR(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), program.code.data(), program.code.size(), layout.GetAddressOf()));
    }
    context->IASetInputLayout(layout.Get());
    const std::array<ID3D11Buffer*, 2> streams = {mesh->vertices.Get(), mesh->instances.Get()};
    const std::array<UINT, 2> strides = {static_cast<UINT>(16 * mesh->vertex_names.size()), static_cast<UINT>(16 * mesh->instance_names.size())};
    const std::array<UINT, 2> offsets = {};
    context->IASetVertexBuffers(0, 2, streams.data(), strides.data(), offsets.data());
    context->IASetIndexBuffer(mesh->indices.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  } else {
    context->PSSetShader(program.pixel.Get(), nullptr, 0);
  }
  for (const auto& binding : program.reflection->bindings) {
    const std::string name(binding.name);
    if (binding.kind == twattila::dxbc::Reflection::KIND_CONSTANT_BUFFER) {
      const auto found = buffers.find(name);
      Require(found != buffers.end(), name.c_str());
      if (program.is_vertex) {
        context->VSSetConstantBuffers(binding.slot, 1, found->second.GetAddressOf());
      } else {
        context->PSSetConstantBuffers(binding.slot, 1, found->second.GetAddressOf());
      }
    } else if (binding.kind == twattila::dxbc::Reflection::KIND_TEXTURE) {
      ID3D11ShaderResourceView* view = nullptr;
      if (const auto override = overrides.find(name); override != overrides.end()) {
        view = override->second;
      } else if (const auto found = views.find(name); found != views.end()) {
        view = found->second.Get();
      } else {
        Require(name == "t_pixel_selection_object_id_texture", name.c_str());
      }
      if (program.is_vertex) {
        context->VSSetShaderResources(binding.slot, 1, &view);
      } else {
        context->PSSetShaderResources(binding.slot, 1, &view);
      }
    } else {
      // Buffers on the screen's places by point; the ground's maps repeat.
      const bool on_screen = name == "s_depth_map" || overrides.contains(name);
      ID3D11SamplerState* sampler = (on_screen ? point.Get() : name == "s_shroud" ? clamped.Get() : wrapped.Get());
      if (program.is_vertex) {
        context->VSSetSamplers(binding.slot, 1, &sampler);
      } else {
        context->PSSetSamplers(binding.slot, 1, &sampler);
      }
    }
  }
  if (hooks.bound != nullptr) {
    hooks.bound(program.is_vertex ? static_cast<ID3D11DeviceChild*>(program.vertex.Get()) : program.pixel.Get(), program.is_vertex);
  }
}

static void IssueDraw(UINT count, bool indexed) {
  if (hooks.draw != nullptr && hooks.draw(count, indexed)) return;
  if (indexed) {
    context->DrawIndexedInstanced(count, 1, 0, 0, 0);
  } else {
    context->Draw(count, 0);
  }
}

// ---- the scene ----

struct Object {
  Mesh mesh;
  std::array<float, 3> low = {}, high = {};  // the instance's box, for the game's culling
};

static std::vector<Object> tiles, boxes, rocks;
static Object custom_tile;
static Mesh screen;

static float GroundHeight(float x, float z) { return 10.f * std::exp(-((x * x) + (z * z)) / (25.f * 25.f)); }

constexpr float MAP_SIZE = 160.f;

static Mesh MakeMesh(std::vector<std::string> vertex_names, std::vector<std::string> instance_names, const std::vector<Float4>& vertices,
                     const std::vector<uint32_t>& indices, const std::vector<Float4>& instances) {
  Mesh mesh = {.vertex_names = std::move(vertex_names), .instance_names = std::move(instance_names)};
  mesh.vertices = MakeBuffer(static_cast<UINT>(vertices.size() * 16), D3D11_BIND_VERTEX_BUFFER, vertices.data());
  mesh.indices = MakeBuffer(static_cast<UINT>(indices.size() * 4), D3D11_BIND_INDEX_BUFFER, indices.data());
  if (!instances.empty()) mesh.instances = MakeBuffer(static_cast<UINT>(instances.size() * 16), D3D11_BIND_VERTEX_BUFFER, instances.data());
  mesh.index_count = static_cast<UINT>(indices.size());
  return mesh;
}

// A square grid's triangles, clockwise seen from above (x right, z up) or the other way round.
static std::vector<uint32_t> GridIndices(uint32_t cells, bool clockwise) {
  std::vector<uint32_t> indices;
  for (uint32_t z = 0; z < cells; ++z) {
    for (uint32_t x = 0; x < cells; ++x) {
      const uint32_t a = (z * (cells + 1)) + x;
      const uint32_t c = a + cells + 1;
      if (clockwise) {
        indices.insert(indices.end(), {a, c, a + 1, a + 1, c, c + 1});
      } else {
        indices.insert(indices.end(), {a, a + 1, c, a + 1, c + 1, c});
      }
    }
  }
  return indices;
}

static std::vector<Float4> PlaceRows(float x, float y, float z) { return {{1.f, 0.f, 0.f, x}, {0.f, 1.f, 0.f, y}, {0.f, 0.f, 1.f, z}}; }

static Float4 EncodeNormal(float x, float y, float z, float w) { return {(x * 0.5f) + 0.5f, (y * 0.5f) + 0.5f, (z * 0.5f) + 0.5f, w}; }

// A cut pyramid: `foot` and `head` half widths, `height`; each side its own normal.
static Object MakeRock(float x, float z, float foot, float head, float height) {
  std::vector<Float4> vertices;
  std::vector<uint32_t> indices;
  const auto face = [&](std::array<std::array<float, 3>, 4> corners, std::array<float, 3> normal) {
    const float length = std::hypot(normal[0], normal[1], normal[2]);
    for (float& axis : normal) axis /= length;
    // A tangent across the slope and the one that completes the frame.
    std::array<float, 3> tangent = {normal[1], -normal[0], 0.f};
    if (std::abs(normal[0]) < 0.01f) tangent = {1.f, 0.f, 0.f};
    const std::array<float, 3> other = {(normal[1] * tangent[2]) - (normal[2] * tangent[1]), (normal[2] * tangent[0]) - (normal[0] * tangent[2]),
                                        (normal[0] * tangent[1]) - (normal[1] * tangent[0])};
    const auto first = static_cast<uint32_t>(vertices.size() / 6);
    for (uint32_t index = 0; index < 4; ++index) {
      const auto& corner = corners[index];
      vertices.push_back({corner[0], corner[1], corner[2], 1.f});
      vertices.push_back({static_cast<float>(index & 1), static_cast<float>(index >> 1), 0.f, 0.f});
      vertices.push_back(EncodeNormal(normal[0], normal[1], normal[2], 0.f));
      vertices.push_back(EncodeNormal(tangent[0], tangent[1], tangent[2], 0.f));
      vertices.push_back(EncodeNormal(other[0], other[1], other[2], 0.f));
      vertices.push_back({1.f, 1.f, 1.f, 1.f});
    }
    for (const uint32_t index : {0u, 1u, 2u, 1u, 3u, 2u}) indices.push_back(first + index);
  };
  const float run = foot - head;
  face({{{-head, height, -head}, {head, height, -head}, {-head, height, head}, {head, height, head}}}, {0.f, 1.f, 0.f});
  face({{{-foot, 0.f, -foot}, {foot, 0.f, -foot}, {-head, height, -head}, {head, height, -head}}}, {0.f, run, -height});
  face({{{-foot, 0.f, foot}, {foot, 0.f, foot}, {-head, height, head}, {head, height, head}}}, {0.f, run, height});
  face({{{-foot, 0.f, -foot}, {-foot, 0.f, foot}, {-head, height, -head}, {-head, height, head}}}, {-height, run, 0.f});
  face({{{foot, 0.f, -foot}, {foot, 0.f, foot}, {head, height, -head}, {head, height, head}}}, {height, run, 0.f});
  const float y = GroundHeight(x, z) - 1.f;
  std::vector<Float4> instance = PlaceRows(x, y, z);
  instance.push_back({0.f, 0.f, 0.f, 0.f});
  instance.push_back({0.f, 0.f, 0.f, 1.f});  // w: it takes snow
  instance.push_back({0.f, 0.f, 0.f, 0.f});
  instance.push_back({0.f, 0.f, 0.f, 0.f});
  return {.mesh = MakeMesh({"POSITION0", "TEXCOORD0", "NORMAL0", "NORMAL1", "NORMAL2", "COLOR0"},
                           {"POSITION1", "POSITION2", "POSITION3", "POSITION4", "POSITION5", "POSITION6", "POSITION7"}, vertices, indices, instance),
          .low = {x - foot, y, z - foot},
          .high = {x + foot, y + height, z + foot}};
}

static void MakeScene() {
  constexpr uint32_t CELLS = 32;
  constexpr float TILE = 40.f;
  std::vector<Float4> tile_vertices;
  for (uint32_t z = 0; z <= CELLS; ++z) {
    for (uint32_t x = 0; x <= CELLS; ++x) {
      const float local_x = TILE * static_cast<float>(x) / CELLS;
      const float local_z = TILE * static_cast<float>(z) / CELLS;
      tile_vertices.push_back({local_x, 0.05f * std::sin(local_x * PI * 0.2f) * std::sin(local_z * PI * 0.2f), local_z, 1.f});
      tile_vertices.push_back({0.f, 1.f, 0.f, 0.f});
    }
  }
  // The game's tiles cull FRONT: seen from above they turn the other way.
  const auto tile_indices = GridIndices(CELLS, false);
  for (int z = -1; z <= 1; ++z) {
    for (int x = -1; x <= 1; ++x) {
      const float at_x = (static_cast<float>(x) * TILE) - (TILE / 2.f);
      const float at_z = (static_cast<float>(z) * TILE) - (TILE / 2.f);
      tiles.push_back({.mesh = MakeMesh({"POSITION0", "NORMAL0"}, {"POSITION1", "POSITION2", "POSITION3"}, tile_vertices, tile_indices, PlaceRows(at_x, 0.f, at_z)),
                       .low = {at_x, -1.f, at_z},
                       .high = {at_x + TILE, 11.f, at_z + TILE}});
    }
  }
  // Layer boxes of 40 m every 30 m: each place under one, two or four. Their top stays under the camera.
  constexpr float BOX_TOP = 11.5f;
  std::vector<Float4> cube;
  for (uint32_t corner = 0; corner < 8; ++corner) {
    cube.push_back({static_cast<float>(corner & 1), static_cast<float>((corner >> 1) & 1), static_cast<float>(corner >> 2), 1.f});
  }
  const std::vector<uint32_t> cube_indices = {0, 2, 1, 1, 2, 3, 5, 7, 4, 4, 7, 6, 4, 6, 0, 0, 6, 2, 1, 3, 5, 5, 3, 7, 2, 6, 3, 3, 6, 7, 4, 0, 5, 5, 0, 1};
  for (int z = 0; z < 4; ++z) {
    for (int x = 0; x < 4; ++x) {
      const float low_x = -65.f + (30.f * static_cast<float>(x));
      const float low_z = -65.f + (30.f * static_cast<float>(z));
      const auto turn = static_cast<float>(x + z);
      const std::vector<Float4> instance = {{std::fmod(turn, 4.f), std::fmod(turn + 1.f, 4.f), std::fmod(turn + 2.f, 4.f), std::fmod(turn + 3.f, 4.f)},
                                            {low_x, -2.f, low_z, 0.f},
                                            {low_x + 40.f, BOX_TOP, low_z + 40.f, 0.f},
                                            {static_cast<float>((x + (2 * z)) % 4), 0.f, 0.f, 0.f}};
      boxes.push_back({.mesh = MakeMesh({"POSITION0"}, {"TEXCOORD0", "TEXCOORD1", "TEXCOORD2", "TEXCOORD3"}, cube, cube_indices, instance),
                       .low = {low_x, -2.f, low_z},
                       .high = {low_x + 40.f, BOX_TOP, low_z + 40.f}});
    }
  }
  // The custom tile: 14 m, one side 0.4 m over the ground, the other 0.2 m under it. Its shader turns z round.
  std::vector<Float4> custom_vertices;
  for (uint32_t z = 0; z <= CELLS; ++z) {
    for (uint32_t x = 0; x <= CELLS; ++x) {
      const float share_x = static_cast<float>(x) / CELLS;
      const float share_z = static_cast<float>(z) / CELLS;
      custom_vertices.push_back({14.f * share_x, (0.4f - (0.6f * share_x)) * 0.5f, -14.f * share_z, 1.f});
      custom_vertices.push_back(EncodeNormal(0.f, 1.f, 0.f, 1.f));
      custom_vertices.push_back(EncodeNormal(1.f, 0.f, 0.f, 0.f));
      custom_vertices.push_back(EncodeNormal(0.f, 0.f, 1.f, 0.f));
      custom_vertices.push_back({share_x, share_z, 0.f, 0.f});
    }
  }
  custom_tile = {.mesh = MakeMesh({"POSITION0", "NORMAL0", "NORMAL1", "NORMAL2", "TEXCOORD0"}, {"POSITION1", "POSITION2", "POSITION3"}, custom_vertices,
                                  GridIndices(CELLS, false), PlaceRows(-18.f, 0.f, -40.f)),
                 .low = {-18.f, -1.f, -40.f},
                 .high = {-4.f, 11.f, -26.f}};
  rocks.push_back(MakeRock(6.f, -34.f, 3.f, 1.5f, 5.f));   // sides of 73 degrees
  rocks.push_back(MakeRock(14.f, -30.f, 4.f, 1.f, 1.6f));  // 28 degrees
  // Two triangles to the picture's corners, not one over them: the join's vertex shader normalizes its ray at each corner, which
  // goes across the picture unbent only between corners equally far from the eye.
  std::vector<Float4> corners;
  for (const auto& [x, y] : {std::pair{-1.f, 1.f}, std::pair{1.f, 1.f}, std::pair{-1.f, -1.f}, std::pair{1.f, -1.f}}) {
    corners.push_back({x, y, 0.f, 1.f});
    corners.push_back({(x * 0.5f) + 0.5f, 0.5f - (y * 0.5f), 0.f, 0.f});
  }
  screen = MakeMesh({"POSITION0", "TEXCOORD0"}, {}, corners, {0, 1, 2, 2, 1, 3}, {});
}

// Where the far maps take over from the layers, metres from the camera.
static void SetFarRange(float from, float to) {
  SetConstants("ps_height_map_cb", {{40.f, 5.f, 0.f, 0.5f}, {12.f, 3.f, 0.4f, 0.f}, {0.4f, 0.6f, 0.f, 0.f}, {}, {1.f, 0.8f, 0.7f, 0.f}, {80.f, from, to, 0.f}, {}, {0.5f, 0.f, 10.f, 0.f}});
}

static void MakeMaterials() {
  const auto wave = [](float u, float v, float turns, float phase) {
    return std::sin(((u * turns) + phase) * 2.f * PI) * std::sin(((v * turns) + (phase * 0.7f)) * 2.f * PI);
  };
  const auto RGBA8 = DXGI_FORMAT_R8G8B8A8_UNORM;
  const auto map = [&](std::initializer_list<const char*> names, UINT size, const Texel& texel, bool mips = true) {
    const auto view = MakeTexture(size, size, 1, mips, false, RGBA8, texel);
    for (const char* name : names) views[name] = view;
  };
  // Normal maps: x in alpha (red too), the second channel in green (blue too).
  const auto bumps = [&](float turns, float strength) {
    return [=](float u, float v, UINT slice) -> Float4 {
      const float x = 0.5f + (strength * wave(u, v, turns, static_cast<float>(slice) * 0.13f));
      const float y = 0.5f + (strength * wave(v, u, turns, 0.4f + (static_cast<float>(slice) * 0.07f)));
      return {x, y, y, x};
    };
  };
  views["t_diffuse_array"] = MakeTexture(256, 256, 20, true, true, RGBA8, [&](float u, float v, UINT slice) -> Float4 {
    const auto id = static_cast<float>(slice);
    const float shade = 1.f + (0.15f * wave(u, v, 4.f, id * 0.21f)) + (0.1f * wave(u, v, 17.f, id * 0.11f));
    return {(0.12f + (0.25f * std::fabs(std::sin(id * 1.3f)))) * shade, (0.15f + (0.2f * std::fabs(std::cos(id * 0.9f)))) * shade,
            (0.06f + (0.12f * std::fabs(std::sin(id * 2.1f)))) * shade, 0.7f};
  });
  views["t_normal_array"] = MakeTexture(256, 256, 20, true, true, RGBA8, bumps(4.f, 0.12f));
  map({"s_alpha_map"}, 128, [](float u, float v, UINT) -> Float4 {
    const float edge = std::clamp(std::min({u, v, 1.f - u, 1.f - v}) * 5.f, 0.f, 1.f);
    return {0.12f + (0.88f * edge * edge * (3.f - (2.f * edge))), 0.f, 0.f, 0.f};
  }, false);
  map({"s_blend_map"}, 64, [&](float u, float v, UINT) -> Float4 {
    return {0.5f + (0.4f * wave(u, v, 1.f, 0.1f)), 0.5f - (0.4f * wave(u, v, 1.f, 0.1f)), 0.3f + (0.2f * wave(u, v, 1.f, 0.4f)), 0.25f};
  }, false);
  map({"s_index_map"}, 64, [&](float u, float v, UINT) -> Float4 {
    return {0.5f + (0.3f * wave(u, v, 1.f, 0.2f)), 0.4f, 0.6f + (0.2f * wave(u, v, 1.f, 0.6f)), 0.2f};
  }, false);
  map({"s_normal_map"}, 128, bumps(2.f, 0.1f));
  map({"s_lf_normal_map", "t_lf_normal_map"}, 128, bumps(3.f, 0.08f));
  views["s_light_params"] = MakeTexture(64, 1, 1, false, false, RGBA8, [](float u, float, UINT) -> Float4 { return {0.15f + (0.3f * u), 0.9f - (0.5f * u), 0.f, 0.f}; });
  map({"s_far_diffuse_map"}, 512, [&](float u, float v, UINT) -> Float4 {
    return {0.5f + (0.08f * wave(u, v, 5.f, 0.f)), 0.48f + (0.08f * wave(u, v, 4.f, 0.3f)), 0.3f, 0.8f};
  });
  // x in alpha and red, up in green; what is left lies towards -z.
  const auto far_normal = [&](float u, float v, UINT) -> Float4 {
    const float x = 0.12f * wave(u, v, 4.f, 0.2f);
    const float z = -0.1f;
    const float y = std::sqrt(1.f - (x * x) - (z * z));
    return {(x * 0.5f) + 0.5f, (y * 0.5f) + 0.5f, (z * 0.5f) + 0.5f, (x * 0.5f) + 0.5f};
  };
  map({"s_far_normal_map", "s_infield_normal_map"}, 512, far_normal);
  map({"s_infield_diffuse_map"}, 512, [&](float u, float v, UINT) -> Float4 { return {0.42f, 0.5f + (0.08f * wave(u, v, 9.f, 0.3f)), 0.3f, 1.f}; });
  map({"s_mask_map", "t_mask_map"}, 512, [&](float u, float v, UINT) -> Float4 {
    return {std::max(0.f, wave(u, v, 2.f, 0.1f) - 0.2f) * 1.2f, std::max(0.f, wave(u, v, 3.f, 0.4f) - 0.2f) * 1.2f, 0.f, 0.f};
  });
  views["t_global_blend"] = MakeTexture(16, 16, 1, false, false, RGBA8, [](float u, float v, UINT) -> Float4 {
    return {static_cast<float>((static_cast<int>(u * 16.f) + (3 * static_cast<int>(v * 16.f))) % 8) / 255.f + 0.0005f, 0.f, 0.f, 0.f};
  });
  map({"s_mid_distance_detail_map_colour", "s_near_distance_detail_map_colour"}, 256, [&](float u, float v, UINT) -> Float4 {
    const float shade = 0.85f + (0.15f * wave(u, v, 3.f, 0.f));
    return {shade, shade, shade, 1.f};
  });
  map({"s_mid_distance_detail_map_normal"}, 256, bumps(3.f, 0.1f));
  map({"s_snow_normals"}, 256, bumps(2.f, 0.1f));
  map({"shroud_dry"}, 64, [](float u, float v, UINT) -> Float4 { return {0.f, 0.f, 0.f, (1.f + (2.f * u) + v) / 4.f}; }, false);
  map({"shroud_snow"}, 64, [](float u, float v, UINT) -> Float4 { return {0.f, 0.f, 0.f, (u + 1.f - v) / 2.f}; }, false);
  map({"s_albedo_map"}, 256, [&](float u, float v, UINT) -> Float4 { return {0.45f + (0.05f * wave(u, v, 3.f, 0.f)), 0.32f, 0.22f, 1.f}; });
  map({"s_diffuse_map"}, 256, [&](float u, float v, UINT) -> Float4 {
    const float shade = 0.3f + (0.05f * wave(u, v, 3.f, 0.f));
    return {shade, shade, shade * 1.1f, 1.f};
  });
  map({"s_colour_mask_map"}, 16, [](float, float, UINT) -> Float4 { return {0.f, 0.f, 0.f, 0.f}; });
  views["t_low_res_height_map"] = MakeTexture(128, 128, 1, false, false, DXGI_FORMAT_R32_FLOAT, [](float u, float v, UINT) -> Float4 {
    return {GroundHeight((u - 0.5f) * MAP_SIZE, (0.5f - v) * MAP_SIZE), 0.f, 0.f, 0.f};
  });

  SetConstants("vs_height_map_cb", {{1.f, 1.f, 0.f, 0.f}, {}, {128.f, 128.f, 1.f / 128.f, 1.f / 128.f}, {MAP_SIZE, MAP_SIZE, 90.f, 90.f}, {0.5f, 2.f, 3.f, 1.f}, {MAP_SIZE, MAP_SIZE, 0.f, 0.f}});
  SetFarRange(45.f, 85.f);
  std::vector<Float4> array_constants(404);
  array_constants[0][0] = 64.f;
  constexpr std::array<float, 5> METRES = {6.f, 9.f, 7.f, 11.f, 8.f};
  for (size_t index = 0; index < METRES.size(); ++index) array_constants[index + 1] = {METRES[index], 0.f, 0.4f + (0.1f * static_cast<float>(index)), 0.f};
  array_constants[403] = {-100.f, -100.f, -100.f, -100.f};
  SetConstants("ps_texture_array_cb", array_constants);
  std::vector<Float4> mapping(2048);
  for (size_t index = 0; index < 4; ++index) mapping[index][0] = static_cast<float>(index);
  SetConstants("ps_mapping_array", mapping);
  std::vector<Float4> global_mapping(32);
  for (size_t index = 0; index < 8; ++index) global_mapping[index][0] = static_cast<float>(index * 2);
  SetConstants("ps_global_blend_mapping_array", global_mapping);
  SetConstants("wind_VS", {{}});
  SetConstants("rigid_config_PS", std::vector<Float4>(8));
  SetConstants("rigid_faction_colours", std::vector<Float4>(4, {0.5f, 0.5f, 0.5f, 1.f}));
}

// The fog of war's: a world whose four edges view_a sees, and how far its map reaches past it. The map (MakeMaterials) rises with z, bright at the far
// edge, which is the thinnest in the picture, and as bright as can be elsewhere: an error on black ground is none. Under snow the far edge lies past the
// ground and the map falls with z: little of the ground is bare there, and the inset's fault shows only on that, at the near edge.
static Float4 ShroudBounds(float snow) { return {-30.f, -40.f, 45.f, snow > 0.f ? 60.f : 30.f}; }
constexpr Float4 SHROUD_INSET = {0.08f, 0.05f, 0.f, 0.f};

static void SetWeather(float snow, bool rain, bool shroud) {
  Float4 fall = {snow, 0.f, 0.f, 0.f};
  const uint32_t type = (rain ? 1 : 0);
  std::memcpy(&fall[1], &type, 4);
  SetConstants("weather_shared", {{0.3f, 0.2f, 0.f, 0.f}, fall, {0.f, 0.f, 0.4f, 0.2f}, {0.3f, 0.f, 0.f, 0.f}});
  SetConstants("shroud_PS", {{shroud ? 1.f : 0.f, 0.f, 0.f, 0.f}, ShroudBounds(snow), {}, {}, SHROUD_INSET});
  views["s_shroud"] = views.at(snow > 0.f ? "shroud_snow" : "shroud_dry");
}

// ---- the camera ----

struct View {
  std::array<float, 3> eye = {};
  float yaw = 0.f;
  float pitch = 0.f;
  bool mirrored = false;
  std::array<float, 16> view_projection = {};
  std::vector<Float4> constants;
};

constexpr float FIELD = 60.f * PI / 180.f;

static std::array<double, 16> Invert(const std::array<float, 16>& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][4 + row] = 1.;
  }
  for (size_t pivot = 0; pivot < 4; ++pivot) {
    size_t best = pivot;
    for (size_t row = pivot; row < 4; ++row) {
      if (std::abs(rows[row][pivot]) > std::abs(rows[best][pivot])) best = row;
    }
    std::swap(rows[pivot], rows[best]);
    const double scale = rows[pivot][pivot];
    for (double& value : rows[pivot]) value /= scale;
    for (size_t row = 0; row < 4; ++row) {
      const double share = rows[row][pivot];
      if (row == pivot || share == 0.) continue;
      for (size_t column = 0; column < 8; ++column) rows[row][column] -= share * rows[pivot][column];
    }
  }
  std::array<double, 16> inverse = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) inverse[(row * 4) + column] = rows[row][4 + column];
  }
  return inverse;
}

static View MakeView(std::array<float, 3> eye, float yaw_degrees, float pitch_degrees, bool mirrored = false) {
  View view = {.eye = eye, .yaw = yaw_degrees * PI / 180.f, .pitch = pitch_degrees * PI / 180.f, .mirrored = mirrored};
  const float sin_yaw = std::sin(view.yaw), cos_yaw = std::cos(view.yaw), sin_pitch = std::sin(view.pitch), cos_pitch = std::cos(view.pitch);
  const std::array<float, 3> right = {cos_yaw, 0.f, -sin_yaw};
  const std::array<float, 3> forward = {sin_yaw * cos_pitch, sin_pitch, cos_yaw * cos_pitch};
  const std::array<float, 3> up = {-sin_yaw * sin_pitch, cos_pitch, -cos_yaw * sin_pitch};
  const auto row = [&](const std::array<float, 3>& axis) -> Float4 {
    return {axis[0], axis[1], axis[2], -((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2]))};
  };
  const std::array<Float4, 4> rows = {row(right), row(up), row(forward), {0.f, 0.f, 0.f, 1.f}};
  constexpr float NEAREST = 0.5f, FARTHEST = 2000.f;
  const float focal = 1.f / std::tan(FIELD / 2.f);
  for (size_t column = 0; column < 4; ++column) {
    view.view_projection[column] = rows[0][column] * focal * HEIGHT / WIDTH * (mirrored ? -1.f : 1.f);
    view.view_projection[4 + column] = rows[1][column] * focal;
    view.view_projection[8 + column] = (rows[2][column] * FARTHEST / (FARTHEST - NEAREST)) - (column == 3 ? NEAREST * FARTHEST / (FARTHEST - NEAREST) : 0.f);
    view.view_projection[12 + column] = rows[2][column];
  }
  view.constants.resize(30);
  view.constants[0] = {eye[0], eye[1], eye[2], 0.f};
  const auto inverse = Invert(view.view_projection);
  for (size_t index = 0; index < 4; ++index) {
    view.constants[1 + index] = rows[index];
    std::memcpy(view.constants[9 + index].data(), &view.view_projection[index * 4], 16);
    if (index < 3) view.constants[13 + index] = {right[index], up[index], forward[index], eye[index]};
    for (size_t column = 0; column < 4; ++column) view.constants[21 + index][column] = static_cast<float>(inverse[(index * 4) + column]);
  }
  view.constants[16] = {0.f, 0.f, 0.f, 1.f};
  constexpr Float4 SIZE = {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
  view.constants[27] = SIZE;
  view.constants[29] = SIZE;
  return view;
}

// The game's culling: a box all outside one of the view's sides is not drawn.
static bool IsInView(const View& view, const Object& object) {
  const auto row = [&](size_t index, size_t column) { return view.view_projection[(index * 4) + column]; };
  for (size_t side = 0; side < 5; ++side) {
    bool all_outside = true;
    for (uint32_t corner = 0; corner < 8; ++corner) {
      const std::array<float, 4> at = {(corner & 1) != 0 ? object.high[0] : object.low[0], (corner & 2) != 0 ? object.high[1] : object.low[1],
                                       (corner & 4) != 0 ? object.high[2] : object.low[2], 1.f};
      std::array<float, 4> clip = {};
      for (size_t index = 0; index < 4; ++index) {
        for (size_t column = 0; column < 4; ++column) clip[index] += row(index, column) * at[column];
      }
      const std::array<float, 5> outside = {-clip[0] - clip[3], clip[0] - clip[3], -clip[1] - clip[3], clip[1] - clip[3], -clip[2]};
      all_outside = all_outside && outside[side] > 0.f;
    }
    if (all_outside) return false;
  }
  return true;
}

// ---- the game's frame ----

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

static Target MakeTarget(DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  Target target;
  CHECK_HR(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()));
  CHECK_HR(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.target.GetAddressOf()));
  CHECK_HR(device->CreateShaderResourceView(target.texture.Get(), nullptr, target.view.GetAddressOf()));
  return target;
}

struct Frame {
  std::array<Target, 3> sums, gbuffer, rock_targets;
  Target spare, projected_depth, linear, surfaces;
  ComPtr<ID3D11DepthStencilView> depth, surface_depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
};
static Frame frame;

static ComPtr<ID3D11DepthStencilView> MakeDepth(UINT width, UINT height, ComPtr<ID3D11ShaderResourceView>* view) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL};
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> target;
  CHECK_HR(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()));
  CHECK_HR(device->CreateDepthStencilView(texture.Get(), &target_desc, target.GetAddressOf()));
  if (view != nullptr) CHECK_HR(device->CreateShaderResourceView(texture.Get(), &view_desc, view->ReleaseAndGetAddressOf()));
  return target;
}

constexpr uint32_t ALL_ADD = 0b001001001001001001;
static std::map<uint32_t, ComPtr<ID3D11BlendState>> rock_states;  // by its blends word
static ComPtr<ID3D11BlendState> add_state, unweighted_state;
static ComPtr<ID3D11DepthStencilState> depth_state, no_depth_state;
static std::array<ComPtr<ID3D11RasterizerState>, 3> rasterizers;  // cull none, front, back
static ComPtr<ID3D11PixelShader> surface_shader;
static ComPtr<ID3D11VertexShader> global_vertex_shader;
static ComPtr<ID3D11Buffer> class_buffer;

static ComPtr<ID3D11BlendState> MakeBlend(D3D11_BLEND source, D3D11_BLEND destination, D3D11_BLEND_OP colour_operation, D3D11_BLEND_OP alpha_operation, bool enable = true) {
  D3D11_BLEND_DESC desc = {};
  desc.RenderTarget[0] = {.BlendEnable = enable, .SrcBlend = source, .DestBlend = destination, .BlendOp = colour_operation, .SrcBlendAlpha = source,
                          .DestBlendAlpha = destination, .BlendOpAlpha = alpha_operation, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> state;
  CHECK_HR(device->CreateBlendState(&desc, state.GetAddressOf()));
  return state;
}

static std::vector<uint8_t> ReadTexture(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const UINT texel = (desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4));
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  CHECK_HR(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  CHECK_HR(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
  std::vector<uint8_t> bytes(size_t{desc.Width} * desc.Height * texel);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(bytes.data() + (size_t{row} * desc.Width * texel), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * texel);
  }
  context->Unmap(staging.Get(), 0);
  return bytes;
}

// Three pixels' values, to read a failure by.
static void Print(const char* name, ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const auto bytes = ReadTexture(texture);
  const size_t texel = bytes.size() / (size_t{desc.Width} * desc.Height);
  std::printf("  %-14s", name);
  for (const auto& [x, y] : {std::pair{0.3, 0.55}, std::pair{0.6, 0.7}, std::pair{0.45, 0.9}}) {
    const uint8_t* at = bytes.data() + (((static_cast<size_t>(y * desc.Height) * desc.Width) + static_cast<size_t>(x * desc.Width)) * texel);
    std::printf(" |");
    for (size_t channel = 0; channel < 4 && channel < texel; ++channel) {
      if (texel == 16) {
        std::printf(" %.3f", reinterpret_cast<const float*>(at)[channel]);
      } else if (texel == 8) {
        const uint16_t half = reinterpret_cast<const uint16_t*>(at)[channel];
        const float value = ((half >> 10) & 31) == 0 ? 0.f : std::ldexp(1.f + (static_cast<float>(half & 1023) / 1024.f), ((half >> 10) & 31) - 15);
        std::printf(" %.3f", ((half >> 10) & 31) == 31 ? NAN : ((half & 0x8000) != 0 ? -value : value));
      } else {
        std::printf(" %d", at[channel]);
      }
    }
  }
  std::printf("\n");
}

// A float target beside the exe as a picture, times `scale`: its colours, or its red as grey.
static void Save(const char* name, ID3D11Texture2D* texture, bool is_grey, float scale) {
  const auto bytes = ReadTexture(texture);
  std::vector<uint8_t> file(54 + (size_t{WIDTH} * HEIGHT * 3));
  const auto word = [&](size_t at, uint32_t value) { std::memcpy(file.data() + at, &value, 4); };
  file[0] = 'B';
  file[1] = 'M';
  word(2, static_cast<uint32_t>(file.size()));
  word(10, 54);
  word(14, 40);
  word(18, WIDTH);
  word(22, static_cast<uint32_t>(-static_cast<int32_t>(HEIGHT)));
  word(26, 1 | (24 << 16));
  const std::span values(reinterpret_cast<const Float4*>(bytes.data()), size_t{WIDTH} * HEIGHT);
  for (size_t index = 0; index < values.size(); ++index) {
    for (size_t channel = 0; channel < 3; ++channel) {
      file[54 + (index * 3) + channel] = static_cast<uint8_t>(std::clamp(values[index][is_grey ? 0 : 2 - channel] * scale, 0.f, 1.f) * 255.f);
    }
  }
  std::ofstream(name, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

static void MakeStates() {
  add_state = MakeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_ADD);
  unweighted_state = MakeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_MAX);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  CHECK_HR(device->CreateDepthStencilState(&depth_desc, depth_state.GetAddressOf()));
  depth_desc.DepthEnable = FALSE;
  CHECK_HR(device->CreateDepthStencilState(&depth_desc, no_depth_state.GetAddressOf()));
  for (const D3D11_CULL_MODE cull : {D3D11_CULL_NONE, D3D11_CULL_FRONT, D3D11_CULL_BACK}) {
    const D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = cull, .DepthClipEnable = TRUE};
    CHECK_HR(device->CreateRasterizerState(&desc, rasterizers[cull - D3D11_CULL_NONE].GetAddressOf()));
  }
  D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1, .MaxLOD = D3D11_FLOAT32_MAX};
  CHECK_HR(device->CreateSamplerState(&sampler, wrapped.GetAddressOf()));
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  CHECK_HR(device->CreateSamplerState(&sampler, clamped.GetAddressOf()));
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  CHECK_HR(device->CreateSamplerState(&sampler, point.GetAddressOf()));

  const auto compile = [](const char* source, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(result) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    CHECK_HR(result);
    return code;
  };
  const auto surface = compile(
      "cbuffer Class : register(b0) { float kind; }\n"
      "float4 main(float4 at : SV_Position, float4 world : TEXCOORD0) : SV_Target {\n"
      "  float3 normal = normalize(cross(ddy(world.xyz), ddx(world.xyz)));\n"
      "  return float4(normal.y < 0.f ? -normal : normal, kind);\n"
      "}\n", "ps_5_0");
  CHECK_HR(device->CreatePixelShader(surface->GetBufferPointer(), surface->GetBufferSize(), nullptr, surface_shader.GetAddressOf()));
  // The whole-map draws' own vertex shader is not in the dumps' lists: its outputs, by what their pixel shaders read.
  const auto global = compile(
      "cbuffer Camera : register(b0) { float4 camera[30]; }\n"
      "void main(uint id : SV_VertexID, out float4 at : SV_Position, out float2 uv : TEXCOORD0, out float3 unused : TEXCOORD1, out float3 ray : TEXCOORD2) {\n"
      "  uv = float2((id << 1) & 2, id & 2);\n"
      "  at = float4((uv * float2(2.f, -2.f)) + float2(-1.f, 1.f), 1.f, 1.f);\n"
      "  float4 corner = float4(at.xy, 1.f, 1.f);\n"
      "  ray = (float3(dot(camera[21], corner), dot(camera[22], corner), dot(camera[23], corner)) / dot(camera[24], corner)) - camera[0].xyz;\n"
      "  ray /= dot(ray, float3(camera[13].z, camera[14].z, camera[15].z));\n"
      "  unused = 0.f;\n"
      "}\n", "vs_5_0");
  CHECK_HR(device->CreateVertexShader(global->GetBufferPointer(), global->GetBufferSize(), nullptr, global_vertex_shader.GetAddressOf()));
  if (hooks.made != nullptr) {
    hooks.made(global_vertex_shader.Get(), true, {static_cast<const uint8_t*>(global->GetBufferPointer()), global->GetBufferSize()});
  }
  class_buffer = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr);

  constexpr auto SUM = DXGI_FORMAT_R16G16B16A16_FLOAT;
  for (size_t index = 0; index < 3; ++index) {
    frame.sums[index] = MakeTarget(SUM);
    frame.rock_targets[index] = MakeTarget(SUM);
    frame.gbuffer[index] = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT);  // (B8G8R8A8_UNORM in the game)
  }
  frame.projected_depth = MakeTarget(DXGI_FORMAT_R32_FLOAT);
  frame.spare = MakeTarget(DXGI_FORMAT_R8_UNORM);
  frame.linear = MakeTarget(DXGI_FORMAT_R32_FLOAT);
  frame.surfaces = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT);
  frame.depth = MakeDepth(WIDTH, HEIGHT, &frame.depth_view);
  frame.surface_depth = MakeDepth(WIDTH, HEIGHT, nullptr);
}

// Everything the redraw could touch.
struct Snapshot {
  std::vector<uint64_t> values;
  bool operator==(const Snapshot&) const = default;
};

static Snapshot TakeSnapshot() {
  Snapshot snapshot;
  const auto keep = [&](IUnknown* object) {
    snapshot.values.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) object->Release();
  };
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargets(8, targets.data(), &depth);
  for (auto* target : targets) keep(target);
  keep(depth);
  std::array<D3D11_VIEWPORT, 16> viewports = {};
  UINT count = 16;
  context->RSGetViewports(&count, viewports.data());
  snapshot.values.push_back(count);
  const auto* bytes = reinterpret_cast<const uint64_t*>(viewports.data());
  snapshot.values.insert(snapshot.values.end(), bytes, bytes + (sizeof(viewports) / 8));
  std::array<D3D11_RECT, 16> scissors = {};
  count = 16;
  context->RSGetScissorRects(&count, scissors.data());
  snapshot.values.push_back(count);
  bytes = reinterpret_cast<const uint64_t*>(scissors.data());
  snapshot.values.insert(snapshot.values.end(), bytes, bytes + (sizeof(scissors) / 8));
  std::array<ID3D11Buffer*, 14> constants = {};
  context->VSGetConstantBuffers(0, 14, constants.data());
  for (auto* buffer : constants) keep(buffer);
  context->PSGetConstantBuffers(0, 14, constants.data());
  for (auto* buffer : constants) keep(buffer);
  std::array<ID3D11ShaderResourceView*, 32> resources = {};
  context->VSGetShaderResources(0, 32, resources.data());
  for (auto* view : resources) keep(view);
  context->PSGetShaderResources(0, 32, resources.data());
  for (auto* view : resources) keep(view);
  std::array<ID3D11SamplerState*, 16> samplers = {};
  context->PSGetSamplers(0, 16, samplers.data());
  for (auto* sampler : samplers) keep(sampler);
  ID3D11VertexShader* vertex = nullptr;
  context->VSGetShader(&vertex, nullptr, nullptr);
  keep(vertex);
  ID3D11PixelShader* pixel = nullptr;
  context->PSGetShader(&pixel, nullptr, nullptr);
  keep(pixel);
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  keep(rasterizer);
  ID3D11BlendState* blend = nullptr;
  std::array<float, 4> factor = {};
  UINT mask = 0;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  keep(blend);
  snapshot.values.push_back(mask);
  for (const float value : factor) snapshot.values.push_back(std::bit_cast<uint32_t>(value));
  ID3D11DepthStencilState* depth_stencil = nullptr;
  UINT reference = 0;
  context->OMGetDepthStencilState(&depth_stencil, &reference);
  keep(depth_stencil);
  snapshot.values.push_back(reference);
  std::array<ID3D11Buffer*, 4> streams = {};
  std::array<UINT, 4> strides = {}, offsets = {};
  context->IAGetVertexBuffers(0, 4, streams.data(), strides.data(), offsets.data());
  for (size_t index = 0; index < 4; ++index) {
    keep(streams[index]);
    snapshot.values.push_back(strides[index]);
    snapshot.values.push_back(offsets[index]);
  }
  ID3D11InputLayout* layout = nullptr;
  context->IAGetInputLayout(&layout);
  keep(layout);
  ID3D11ComputeShader* compute = nullptr;
  context->CSGetShader(&compute, nullptr, nullptr);
  keep(compute);
  context->CSGetShaderResources(0, 32, resources.data());
  for (auto* view : resources) keep(view);
  std::array<ID3D11UnorderedAccessView*, 8> writes = {};
  context->CSGetUnorderedAccessViews(0, 8, writes.data());
  for (auto* view : writes) keep(view);
  // Slot 7 alone: a slot that a target may hold is not asked for.
  ID3D11UnorderedAccessView* output = nullptr;
  context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 7, 1, &output);
  keep(output);
  ID3D11Predicate* predicate = nullptr;
  BOOL predicate_value = FALSE;
  context->GetPredication(&predicate, &predicate_value);
  keep(predicate);
  snapshot.values.push_back(static_cast<uint64_t>(predicate_value));
  return snapshot;
}

struct Options {
  terrain::Bake* bake = nullptr;
  uint32_t join = 0x4EF8E3EA;
  uint32_t layer = 0x60A41D54;
  uint32_t rock = 0x17F0F5DC;
  bool global_layer = false;  // 78D5A2EC below the boxes
  uint32_t rock_blends = 0b001001001001001001;
  // Planted faults, all in the test's own driving of the bake.
  int box_left_out = -1;
  bool unweighted = false;
  bool depth_by_game = false;
  bool no_begin = false;  // the caller set the levels
};

static std::vector<uint8_t> heights_code;
static ComPtr<ID3D11ComputeShader> probe, points_probe;
static std::array<ComPtr<ID3D11UnorderedAccessView>, 2> probe_output_views;
static std::vector<terrain::RockKey> captured_rocks;  // the last frame's
static uint32_t global_blends_read = terrain::NO_LAYER;
static uint32_t rock_blends_read = 0;
static uint32_t rock_depth_blends_read = 0;
static bool rock_keys_matched = true;
static int state_changes = 0;

static void DrawGame(const View& view, const Options& options) {
  SetConstants("camera_VS_PS", view.constants);
  if (options.bake != nullptr) {
    terrain::OnConstantsWritten(buffers["camera_VS_PS"].Get(), options.bake);
    if (!options.no_begin) {
      // The game's compute stage in the middle of something: a texture, an output.
      context->ClearState();
      context->CSSetShader(probe.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 1, views.at("s_far_diffuse_map").GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, probe_output_views[0].GetAddressOf(), nullptr);
      const Snapshot before = TakeSnapshot();
      Require(terrain::BeginFrame(context.Get(), view.eye, view.view_projection, options.bake), "the depths' memory");
      if (TakeSnapshot() != before) ++state_changes;
    }
  }
  context->ClearState();
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
  constexpr std::array<float, 4> ZERO = {};
  for (const auto& group : {&frame.sums, &frame.gbuffer, &frame.rock_targets}) {
    for (const auto& target : *group) context->ClearRenderTargetView(target.target.Get(), ZERO.data());
  }
  for (const auto* target : {&frame.linear, &frame.surfaces}) context->ClearRenderTargetView(target->target.Get(), ZERO.data());
  for (const auto& depth : {frame.depth, frame.surface_depth}) context->ClearDepthStencilView(depth.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  context->RSSetViewports(1, &VIEWPORT);

  const auto cull = [&](D3D11_CULL_MODE mode) {
    if (view.mirrored && mode != D3D11_CULL_NONE) mode = (mode == D3D11_CULL_FRONT ? D3D11_CULL_BACK : D3D11_CULL_FRONT);
    context->RSSetState(rasterizers[mode - D3D11_CULL_NONE].Get());
  };
  const auto draw = [&](Program& vertex, Program& pixel, const Object& object, terrain::Pass pass, bool bake = true) {
    const auto again = [&]() { context->DrawIndexedInstanced(object.mesh.index_count, 1, 0, 0, 0); };
    IssueDraw(object.mesh.index_count, true);
    if (options.bake == nullptr || !bake || !terrain::IsBaked(pass, vertex.places)) return;
    const Snapshot before = TakeSnapshot();
    terrain::Places vertex_places = vertex.places;
    terrain::Places pixel_places = pixel.places;
    ComPtr<ID3D11BlendState> blend;
    std::array<float, 4> factor = {};
    UINT mask = 0;
    context->OMGetBlendState(blend.GetAddressOf(), factor.data(), &mask);
    if (options.unweighted && pass == terrain::Pass::LAYER) context->OMSetBlendState(unweighted_state.Get(), nullptr, UINT_MAX);
    // On the game's camera: its own constants are put back before each level's draw.
    const auto on_game_camera = [&]() {
      context->VSSetConstantBuffers(vertex.places.camera, 1, buffers["camera_VS_PS"].GetAddressOf());
      again();
    };
    const bool drawn = (options.depth_by_game && pass == terrain::Pass::DEPTH
                            ? terrain::DrawIntoLevels(device.Get(), context.Get(), pass, vertex_places, pixel_places, options.bake, on_game_camera)
                            : terrain::DrawIntoLevels(device.Get(), context.Get(), pass, vertex_places, pixel_places, options.bake, again));
    Require(drawn, "the levels' constants");
    context->OMSetBlendState(blend.Get(), factor.data(), mask);
    if (TakeSnapshot() != before) ++state_changes;
  };

  // 1. The depth pass.
  context->OMSetDepthStencilState(depth_state.Get(), 0);
  context->OMSetRenderTargets(1, frame.linear.target.GetAddressOf(), frame.depth.Get());
  cull(D3D11_CULL_FRONT);
  for (const auto& tile : tiles) {
    if (!IsInView(view, tile)) continue;
    Bind(Game(0x6ECB6C09), &tile.mesh);
    Bind(Game(0xF0B084E0), nullptr);
    draw(Game(0x6ECB6C09), Game(0xF0B084E0), tile, terrain::Pass::DEPTH);
  }
  // Front too, as the traces have it; the colour pass draws them from both sides.
  const bool draws_custom = IsInView(view, custom_tile);
  if (draws_custom) {
    Bind(Game(0x829CDC4F), &custom_tile.mesh);
    Bind(Game(0xF0B084E0), nullptr);
    draw(Game(0x829CDC4F), Game(0xF0B084E0), custom_tile, terrain::Pass::DEPTH);
  }
  const auto rock_key = [&](const Object& rock) {
    return terrain::ReadRockKey(context.Get(), {.first = 0, .count = rock.mesh.index_count, .base_vertex = 0, .first_instance = 0, .instances = 1});
  };
  cull(D3D11_CULL_NONE);
  captured_rocks.clear();
  for (const auto& rock : rocks) {
    Bind(Game(0xE03E161C), &rock.mesh);
    Bind(Game(0xB26788DA), nullptr);
    IssueDraw(rock.mesh.index_count, true);
    captured_rocks.push_back(rock_key(rock));
    rock_depth_blends_read = terrain::ReadBlends(context.Get());
  }

  // 2. The layers.
  std::array<ID3D11RenderTargetView*, 3> sums = {frame.sums[0].target.Get(), frame.sums[1].target.Get(), frame.sums[2].target.Get()};
  const std::map<std::string, ID3D11ShaderResourceView*> linear_depth = {{"s_depth_map", frame.linear.view.Get()}};
  const std::map<std::string, ID3D11ShaderResourceView*> device_depth = {{"s_depth_map", frame.depth_view.Get()}};
  context->OMSetRenderTargets(3, sums.data(), nullptr);
  context->OMSetDepthStencilState(no_depth_state.Get(), 0);
  context->OMSetBlendState(add_state.Get(), nullptr, UINT_MAX);
  global_blends_read = terrain::NO_LAYER;
  if (options.global_layer) {
    global_blends_read = terrain::ReadBlends(context.Get());
    Bind(Game(0x78D5A2EC), nullptr, linear_depth);
    context->VSSetShader(global_vertex_shader.Get(), nullptr, 0);
    if (hooks.bound != nullptr) hooks.bound(global_vertex_shader.Get(), true);
    context->VSSetConstantBuffers(0, 1, buffers["camera_VS_PS"].GetAddressOf());
    context->IASetInputLayout(nullptr);
    cull(D3D11_CULL_NONE);
    IssueDraw(3, false);
  }
  cull(D3D11_CULL_BACK);
  for (size_t index = 0; index < boxes.size(); ++index) {
    if (!IsInView(view, boxes[index])) continue;
    Bind(Game(0x80022DC1), &boxes[index].mesh);
    Bind(Game(options.layer), nullptr, device_depth);
    draw(Game(0x80022DC1), Game(options.layer), boxes[index], terrain::Pass::LAYER, static_cast<int>(index) != options.box_left_out);
  }

  // 3. The rocks; then alone, for the hits' own targets.
  cull(D3D11_CULL_NONE);
  context->OMSetDepthStencilState(depth_state.Get(), 0);
  std::vector<terrain::Rock> drawn_rocks;
  for (const bool alone : {false, true}) {
    if (alone) sums = {frame.rock_targets[0].target.Get(), frame.rock_targets[1].target.Get(), frame.rock_targets[2].target.Get()};
    context->PSSetShaderResources(0, 1, std::array<ID3D11ShaderResourceView*, 1>{}.data());
    context->OMSetRenderTargets(3, sums.data(), frame.depth.Get());
    context->OMSetBlendState(alone ? nullptr : rock_states.at(options.rock_blends).Get(), nullptr, UINT_MAX);
    for (const auto& rock : rocks) {
      Bind(Game(0x758C250B), &rock.mesh);
      Bind(Game(options.rock), nullptr);
      IssueDraw(rock.mesh.index_count, true);
      if (!alone) drawn_rocks.push_back({.key = rock_key(rock), .blend = terrain::ReadBlends(context.Get())});
    }
  }
  {
    const auto pairs = [&](const terrain::RockKey& key, uint32_t blends, bool by_mesh) {
      bool found_by_mesh = false;
      rock_blends_read = terrain::FindRockBlends(drawn_rocks, key, &found_by_mesh);
      rock_keys_matched = rock_keys_matched && rock_blends_read == blends && found_by_mesh == by_mesh;
    };
    terrain::RockKey other = captured_rocks[0];
    other.first = 3;
    pairs(other, terrain::BLENDS_UNKNOWN, false);
    // Its instances filled again for the material pass: another place of another buffer.
    other = captured_rocks[1];
    other.vertex_buffers[1] = nullptr;
    other.offsets[1] = 64;
    other.first_instance = 7;
    pairs(other, options.rock_blends, true);
    pairs(captured_rocks[1], options.rock_blends, false);
    pairs(captured_rocks[0], options.rock_blends, false);
  }

  // 4. The custom tile.
  sums = {frame.sums[0].target.Get(), frame.sums[1].target.Get(), frame.sums[2].target.Get()};
  context->OMSetRenderTargets(3, sums.data(), frame.depth.Get());
  context->OMSetBlendState(add_state.Get(), nullptr, UINT_MAX);
  if (draws_custom) {
    Bind(Game(0xD8DA0B13), &custom_tile.mesh);
    Bind(Game(0x315E9639), nullptr);
    draw(Game(0xD8DA0B13), Game(0x315E9639), custom_tile, terrain::Pass::LAYER);
  }

  // 5. The join.
  const std::map<std::string, ID3D11ShaderResourceView*> join_inputs = {{"s_albedo_map", frame.sums[0].view.Get()},
                                                                       {"s_terrain_normal_map", frame.sums[1].view.Get()},
                                                                       {"s_terrain_gloss_map", frame.sums[2].view.Get()},
                                                                       {"s_depth_map", frame.linear.view.Get()}};
  const std::array<ID3D11RenderTargetView*, 5> gbuffer = {frame.gbuffer[0].target.Get(), frame.gbuffer[1].target.Get(), frame.gbuffer[2].target.Get(),
                                                          frame.projected_depth.target.Get(), frame.spare.target.Get()};
  context->OMSetRenderTargets(5, gbuffer.data(), nullptr);
  context->OMSetBlendState(nullptr, nullptr, UINT_MAX);
  context->OMSetDepthStencilState(no_depth_state.Get(), 0);
  Bind(Game(0xB7DA3BEC), &screen);
  Bind(Game(options.join), nullptr, join_inputs);
  if (options.join == 0xC4631712) {
    context->VSSetShader(global_vertex_shader.Get(), nullptr, 0);
    if (hooks.bound != nullptr) hooks.bound(global_vertex_shader.Get(), true);
    context->IASetInputLayout(nullptr);
    IssueDraw(3, false);
  } else {
    IssueDraw(screen.index_count, true);
  }

  // The test's own: each pixel's class and geometric normal.
  context->ClearState();
  context->RSSetViewports(1, &VIEWPORT);
  context->RSSetState(rasterizers[0].Get());
  context->OMSetDepthStencilState(depth_state.Get(), 0);
  context->OMSetRenderTargets(1, frame.surfaces.target.GetAddressOf(), frame.surface_depth.Get());
  const auto classify = [&](uint32_t hash, const Object& object, float kind) {
    Bind(Game(hash), &object.mesh);
    const Float4 value = {kind, 0.f, 0.f, 0.f};
    context->UpdateSubresource(class_buffer.Get(), 0, nullptr, value.data(), 0, 0);
    context->PSSetConstantBuffers(0, 1, class_buffer.GetAddressOf());
    context->PSSetShader(surface_shader.Get(), nullptr, 0);
    context->DrawIndexedInstanced(object.mesh.index_count, 1, 0, 0, 0);
  };
  for (const auto& tile : tiles) {
    if (IsInView(view, tile)) classify(0x6ECB6C09, tile, 1.f);
  }
  if (draws_custom) classify(0xD8DA0B13, custom_tile, 2.f);
  for (const auto& rock : rocks) classify(0x758C250B, rock, 3.f);
  context->ClearState();
}

// ---- the hits ----

struct ProbeConstants {
  std::array<terrain::Level, terrain::LEVELS> levels;
  std::array<Float4, terrain::LEVELS> ranges = {};
  std::array<uint32_t, 2> size = {WIDTH, HEIGHT};
  float sum_size = 0.f;
  uint32_t join = 0;
  uint32_t rock_blends = 0;
  uint32_t global_blends = terrain::NO_LAYER;
  uint32_t flags = 0;
  float spread = 2.f * 0.57735f / HEIGHT;
};
constexpr uint32_t FLAG_ROCK_NORMAL_WEIGHTED = 1;
constexpr uint32_t FLAG_EMPTY_THROUGH_SUMS = 2;
constexpr uint32_t FLAG_GAME_SUMS = 8;
constexpr uint32_t FLAG_SUMS_ALONE = 16;

static ComPtr<ID3D11Buffer> probe_buffer;
static std::array<Target, 2> probe_outputs;
static ComPtr<ID3D11ShaderResourceView> no_number;  // what the game's join does not bind

constexpr double LEAST = 0.0005;  // an eighth of an 8-bit step: less counts as this much

struct Share {
  size_t count = 0;
  size_t left_out = 0;
  size_t not_numbers = 0;
  double colour_mean = 0., colour_95 = 0., normal_median = 0., gloss_mean = 0., reflectance_mean = 0., specular_mean = 0.;
  [[nodiscard]] bool Passes() const { return count > 0 && colour_mean <= 0.02 && colour_95 <= 0.06 && normal_median <= 5. && gloss_mean <= 0.05; }
  [[nodiscard]] bool ColourPasses() const { return count > 0 && colour_mean <= 0.02 && colour_95 <= 0.06; }
  // Against the vanilla twin's in the same frame.
  [[nodiscard]] bool IsTwinOf(const Share& vanilla) const {
    const auto is_close = [](double value, double twin) { return value <= std::max(1.5 * twin, LEAST); };
    return is_close(colour_mean, vanilla.colour_mean) && is_close(colour_95, vanilla.colour_95) && is_close(gloss_mean, vanilla.gloss_mean)
           && is_close(reflectance_mean, vanilla.reflectance_mean);
  }
};
struct Result {
  Share ground, custom, rock, all_ground;
  std::vector<bool> other_snow;  // each pixel: whether another amount of snow lies on it than in the game's picture
  size_t steep = 0;
  double height_99 = 0.;
};
constexpr std::array PARTS = {std::pair{"tiles", &Result::ground}, std::pair{"custom", &Result::custom}, std::pair{"rocks", &Result::rock}};

// What the add-on's part handed over of the join's, in the place of the scene's own (glue_tests.cpp).
static const terrain::JoinInputs* handed_inputs = nullptr;

// `join`: only its maps are bound, and the whole-map layer's where it is asked for.
static void BindHits(const terrain::Bake& bake, uint32_t join, const ProbeConstants& constants) {
  if (!probe_buffer) probe_buffer = MakeBuffer(sizeof(ProbeConstants), D3D11_BIND_CONSTANT_BUFFER, nullptr);
  context->UpdateSubresource(probe_buffer.Get(), 0, nullptr, &constants, 0, 0);
  UINT slot = 0;
  for (const auto name : terrain::JOIN_CONSTANTS) {
    context->CSSetConstantBuffers(slot, 1, (handed_inputs != nullptr ? handed_inputs->constants[slot] : buffers.at(std::string(name))).GetAddressOf());
    ++slot;
  }
  context->CSSetConstantBuffers(slot, 1, probe_buffer.GetAddressOf());
  std::vector<ID3D11ShaderResourceView*> resources;
  for (const auto& view : bake.sum_views) resources.push_back(view.Get());
  for (const char* name : {"s_far_diffuse_map", "s_far_normal_map", "s_infield_diffuse_map", "s_infield_normal_map", "s_mask_map", "s_mid_distance_detail_map_colour",
                           "s_mid_distance_detail_map_normal", "s_near_distance_detail_map_colour", "s_snow_normals", "t_diffuse_array", "t_normal_array", "t_lf_normal_map",
                           "t_global_blend"}) {
    const auto reads = [&](uint32_t hash) {
      return std::ranges::any_of(Game(hash).reflection->bindings, [&](const auto& binding) {
        return binding.kind == twattila::dxbc::Reflection::KIND_TEXTURE && std::string_view(binding.name).substr(1) == std::string_view(name).substr(1);
      });
    };
    const bool is_bound = reads(join) || (constants.global_blends != terrain::NO_LAYER && reads(0x78D5A2EC));
    ID3D11ShaderResourceView* map = (is_bound ? views.at(name).Get() : nullptr);
    if (handed_inputs != nullptr) map = handed_inputs->maps[resources.size() - terrain::SUMS].Get();
    resources.push_back(map != nullptr ? map : no_number.Get());
  }
  for (const auto& view : bake.depth_views) resources.push_back(view.Get());
  for (const auto& target : frame.gbuffer) resources.push_back(target.view.Get());
  resources.push_back(frame.linear.view.Get());
  resources.push_back(frame.surfaces.view.Get());
  for (const auto& target : frame.rock_targets) resources.push_back(target.view.Get());
  context->CSSetShaderResources(0, static_cast<UINT>(resources.size()), resources.data());
  context->CSSetShaderResources(33, 1, (handed_inputs != nullptr ? handed_inputs->maps.back() : views.at("s_shroud")).GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, terrain::SUMS> game_sums = {frame.sums[0].view.Get(), frame.sums[1].view.Get(), frame.sums[2].view.Get()};
  context->CSSetShaderResources(34, terrain::SUMS, game_sums.data());
  const std::array<ID3D11SamplerState*, 2> samplers = {wrapped.Get(), clamped.Get()};
  context->CSSetSamplers(0, 2, samplers.data());
}

static ProbeConstants HitConstants(const terrain::Bake& bake, uint32_t join) {
  const auto shader = std::ranges::find(terrain::SHADERS, join, &terrain::Shader::hash);
  ProbeConstants constants = {.levels = bake.levels, .sum_size = static_cast<float>(bake.size), .join = shader->join, .rock_blends = rock_blends_read, .global_blends = global_blends_read};
  std::ranges::transform(bake.ranges, constants.ranges.begin(), [](const terrain::DepthRange& range) { return Float4{range.top, range.height}; });
  return constants;
}

// `left_out`: the pixels that no share holds (empty: none).
static Result Hits(const terrain::Bake& bake, const ProbeConstants& constants, uint32_t join = 0x4EF8E3EA, const std::vector<bool>& left_out = {}) {
  BindHits(bake, join, constants);
  const std::array<ID3D11UnorderedAccessView*, 2> outputs = {probe_output_views[0].Get(), probe_output_views[1].Get()};
  context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
  context->CSSetShader(probe.Get(), nullptr, 0);
  context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  context->ClearState();
  const auto difference_bytes = ReadTexture(probe_outputs[0].texture.Get());
  const auto note_bytes = ReadTexture(probe_outputs[1].texture.Get());
  const std::span differences(reinterpret_cast<const Float4*>(difference_bytes.data()), size_t{WIDTH} * HEIGHT);
  const std::span notes(reinterpret_cast<const Float4*>(note_bytes.data()), size_t{WIDTH} * HEIGHT);
  Result result;
  for (const auto& difference : differences) result.other_snow.push_back(difference[3] > LEAST);
  std::vector<float> heights;
  const auto share = [&](std::initializer_list<float> kinds) {
    Share values;
    std::vector<float> colours, normals;
    for (size_t index = 0; index < notes.size(); ++index) {
      if (std::ranges::find(kinds, notes[index][0]) == kinds.end() || notes[index][2] < 0.2588f) continue;
      if (!left_out.empty() && left_out[index]) {
        ++values.left_out;
        continue;
      }
      // A number that is none counts as the worst.
      const auto whole = [](float value) { return std::isfinite(value) ? value : 180.f; };
      colours.push_back(whole(differences[index][0]));
      normals.push_back(whole(differences[index][1]));
      values.colour_mean += whole(differences[index][0]);
      values.gloss_mean += whole(differences[index][2]);
      values.reflectance_mean += whole(differences[index][3]);
      values.specular_mean += whole(notes[index][3]);
      values.not_numbers += (std::ranges::all_of(differences[index], [](float value) { return std::isfinite(value); }) ? 0 : 1);
    }
    values.count = colours.size();
    if (values.count == 0) return values;
    values.colour_mean /= static_cast<double>(values.count);
    values.gloss_mean /= static_cast<double>(values.count);
    values.reflectance_mean /= static_cast<double>(values.count);
    values.specular_mean /= static_cast<double>(values.count);
    std::ranges::nth_element(colours, colours.begin() + static_cast<ptrdiff_t>(values.count * 95 / 100));
    values.colour_95 = colours[values.count * 95 / 100];
    std::ranges::nth_element(normals, normals.begin() + static_cast<ptrdiff_t>(values.count / 2));
    values.normal_median = normals[values.count / 2];
    return values;
  };
  result.ground = share({1.f});
  result.custom = share({2.f});
  result.rock = share({3.f});
  result.all_ground = share({1.f, 2.f});
  for (const auto& note : notes) {
    if (note[0] == 0.f) continue;
    if (note[2] < 0.2588f) {
      ++result.steep;
    } else if (note[0] < 3.f) {
      heights.push_back(note[1]);
    }
  }
  if (!heights.empty()) {
    std::ranges::nth_element(heights, heights.begin() + static_cast<ptrdiff_t>(heights.size() * 99 / 100));
    result.height_99 = heights[heights.size() * 99 / 100];
  }
  return result;
}

struct Empty {
  size_t count = 0;
  float worst = 0.f;
  size_t with_weight = 0;
  size_t not_whole = 0;  // a part of the material that is no number, or a normal of another length than 1
  float darkest = 1.f;   // mean of the channels
  std::vector<std::pair<Float4, float>> weights;  // every place and the layers' weight read there
};

// Places on the ground that no drawn box covers, a texel of the coarse levels away from its edge: behind the camera and past the
// outermost boxes.
static Empty EmptyPlaces(const terrain::Bake& bake, const ProbeConstants& constants, const View& view, uint32_t join = 0x4EF8E3EA) {
  std::vector<Float4> places;
  for (float z = -99.f; z < 100.f; z += 1.3f) {
    for (float x = -99.f; x < 100.f; x += 1.3f) {
      const bool covered = std::ranges::any_of(boxes, [&](const Object& box) {
        return IsInView(view, box) && x > box.low[0] - 1.f && x < box.high[0] + 1.f && z > box.low[2] - 1.f && z < box.high[2] + 1.f;
      });
      const bool custom = x > custom_tile.low[0] - 1.f && x < custom_tile.high[0] + 1.f && z > custom_tile.low[2] - 1.f && z < custom_tile.high[2] + 1.f;
      if (!covered && !custom) places.push_back({x, GroundHeight(x, z), z, 1.f});
    }
  }
  Empty empty = {.count = places.size()};
  if (places.empty()) return empty;
  const auto bytes = static_cast<UINT>(places.size() * 16);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = places.data()};
  ComPtr<ID3D11Buffer> input, output, staging;
  CHECK_HR(device->CreateBuffer(&desc, &initial, input.GetAddressOf()));
  CHECK_HR(device->CreateBuffer(&desc, nullptr, output.GetAddressOf()));
  ComPtr<ID3D11ShaderResourceView> input_view;
  ComPtr<ID3D11UnorderedAccessView> output_view;
  CHECK_HR(device->CreateShaderResourceView(input.Get(), nullptr, input_view.GetAddressOf()));
  CHECK_HR(device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf()));
  BindHits(bake, join, constants);
  context->CSSetShaderResources(32, 1, input_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(2, 1, output_view.GetAddressOf(), nullptr);
  context->CSSetShader(points_probe.Get(), nullptr, 0);
  context->Dispatch(static_cast<UINT>((places.size() + 63) / 64), 1, 1);
  context->ClearState();
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  CHECK_HR(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf()));
  context->CopyResource(staging.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  CHECK_HR(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
  for (const auto& value : std::span(static_cast<const Float4*>(mapped.pData), places.size())) {
    empty.weights.emplace_back(places[empty.weights.size()], value[1]);
    empty.worst = std::max(empty.worst, std::isfinite(value[0]) ? value[0] : 1.f);
    empty.with_weight += (value[1] != 0.f ? 1 : 0);
    empty.not_whole += (value[2] == 1.f ? 0 : 1);
    empty.darkest = std::min(empty.darkest, std::isfinite(value[3]) ? value[3] : 0.f);
  }
  context->Unmap(staging.Get(), 0);
  return empty;
}

// ---- the cells ----

static void Say(const char* cell, const char* part, const Share& share) {
  std::printf("  %-34s %-7s %7zu px  colour %.4f / 95th %.4f  normal %.2f deg  gloss %.4f  refl %.4f  third %.4f\n", cell, part, share.count, share.colour_mean,
              share.colour_95, share.normal_median, share.gloss_mean, share.reflectance_mean, share.specular_mean);
}

static void Bar(const char* cell, bool passes) {
  std::printf("%s %s\n", passes ? "PASS" : "FAIL", cell);
  failures += (passes ? 0 : 1);
}

static void Control(const char* cell, bool bar_failed) {
  std::printf("%s control: %s\n", bar_failed ? "CAUGHT" : "MISSED", cell);
  failures += (bar_failed ? 0 : 1);
}

// The device, the scene and the probes, for both test programs; the arguments as above.
static void SetUp(int count, char** arguments, bool debug) {
  Require(count >= 6, "arguments");
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // The run's hard limit, over twice what it is expected to take.
  std::thread([] {
    Sleep(120000);
    std::printf("ERROR: over two minutes\n");
    TerminateProcess(GetCurrentProcess(), 3);
  }).detach();
  repository = arguments[1];
  vanilla_folder = arguments[2];
  tdd_folder = arguments[3];
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  CHECK_HR(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, debug ? D3D11_CREATE_DEVICE_DEBUG : 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                             context.GetAddressOf()));
  if (debug) {
    CHECK_HR(device.As(&messages));
    // The depth draws have no colour target in a level; the join's fifth output is an integer.
    std::array<D3D11_MESSAGE_ID, 2> expected = {D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET, D3D11_MESSAGE_ID_DEVICE_DRAW_PS_OUTPUT_TYPE_MISMATCH};
    D3D11_INFO_QUEUE_FILTER filter = {.DenyList = {.NumIDs = static_cast<UINT>(expected.size()), .pIDList = expected.data()}};
    CHECK_HR(messages->AddStorageFilterEntries(&filter));
  }
  const std::filesystem::path own = arguments[5];
  const auto load = [&](const char* name) {
    const auto code = ReadFile(own / name);
    ComPtr<ID3D11ComputeShader> shader;
    CHECK_HR(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()));
    return shader;
  };
  heights_code = ReadFile(own / "rt_terrain_heights.cso");
  probe = load("join_probe.cso");
  points_probe = load("join_probe_points.cso");
  for (size_t index = 0; index < 2; ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    CHECK_HR(device->CreateTexture2D(&desc, nullptr, probe_outputs[index].texture.GetAddressOf()));
    CHECK_HR(device->CreateUnorderedAccessView(probe_outputs[index].texture.Get(), nullptr, probe_output_views[index].GetAddressOf()));
  }
  {
    constexpr Float4 NONE = {NAN, NAN, NAN, NAN};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = NONE.data(), .SysMemPitch = 16};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    CHECK_HR(device->CreateTexture2D(&desc, &initial, texture.GetAddressOf()));
    CHECK_HR(device->CreateShaderResourceView(texture.Get(), nullptr, no_number.GetAddressOf()));
  }
  MakeStates();
  MakeMaterials();
  MakeScene();
  rock_states[ALL_ADD] = add_state;
  rock_states[ALL_ADD * terrain::BLEND_ALPHA_ADD] = MakeBlend(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_ADD);
  rock_states[ALL_ADD * terrain::BLEND_ALPHA] = MakeBlend(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_ADD);
  rock_states[0] = MakeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_ADD, false);
  rock_states[terrain::BLENDS_UNKNOWN] = MakeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MAX, D3D11_BLEND_OP_MAX);
}

static uint64_t UsedMemory() {
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIAdapter3> adapter3;
  CHECK_HR(device.As(&dxgi_device));
  CHECK_HR(dxgi_device->GetAdapter(adapter.GetAddressOf()));
  CHECK_HR(adapter.As(&adapter3));
  DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
  CHECK_HR(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info));
  return info.CurrentUsage;
}

#ifndef TERRAIN_GLUE
int main(int count, char** arguments) {
  const std::string mode = (count > 6 ? arguments[6] : "all");
  const bool debug = mode == "debug";
  SetUp(count, arguments, debug);
  const auto size = static_cast<uint32_t>(std::atoi(arguments[4]));
  std::printf("Levels of %u\n", size);

  // The join in another form: with the faults of its first one (run.ps1's $Planted), or the test's arm.
  const auto planted = [&](const char* name) {
    const auto code = ReadFile(std::filesystem::path(arguments[5]) / name);
    ComPtr<ID3D11ComputeShader> shader;
    CHECK_HR(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()));
    return shader;
  };
  const View view_a = MakeView({0.f, 14.f, -58.f}, 0.f, -22.f);
  const View view_b = MakeView({22.f, 14.f, -38.f}, -30.f, -22.f);
  // The test's arm: a hit's level by its square.
  ComPtr<ID3D11ComputeShader> square_probe = planted("join_probe_square.cso");
  ComPtr<ID3D11ComputeShader> square_points = planted("join_probe_points_square.cso");
  std::printf("The bars: colour 0.02 / 0.06, normal 5 deg, gloss 0.05, third target 1 / 255, twins 1.5 x, height 0.05 m, empty places 2 / 255\n");

  // The interface's own cells: no draw needed.
  Bar("the far map's and pages' box shaders are not baked", !terrain::IsBaked(terrain::Pass::LAYER, Game(0x17EF129B).places)
                                                            && !terrain::IsBaked(terrain::Pass::LAYER, Game(0xE37E887B).places)
                                                            && !terrain::IsBaked(terrain::Pass::DEPTH, Game(0xE03E161C).places)
                                                            && terrain::IsBaked(terrain::Pass::LAYER, Game(0x80022DC1).places));
  {
    bool all = true;
    for (const uint32_t hash : {0x6ECB6C09u, 0x51FCE4CCu, 0x2FF76986u, 0x28399869u, 0x829CDC4Fu, 0xF1C6020Eu, 0x289AC6F1u, 0x958620C8u, 0xBFD9331Au, 0xC56F019Bu, 0x0BF40414u, 0x7E9E7121u}) {
      all = all && terrain::IsBaked(terrain::Pass::DEPTH, Game(hash).places);
    }
    for (const uint32_t hash : {0xD8DA0B13u, 0x6A0D0455u}) all = all && terrain::IsBaked(terrain::Pass::LAYER, Game(hash).places);
    for (const auto& shader : terrain::SHADERS) Game(shader.hash);
    Bar("every tile's and custom tile's vertex shader is baked; every listed shader loads", all);
  }

  {
    // Shared with the helper's device: one NT handle for each sum.
    terrain::Bake shared;
    bool made = terrain::CreateTargets(device.Get(), 64, true, heights_code, &shared);
    for (const auto& sum : shared.sums) {
      ComPtr<IDXGIResource1> resource;
      HANDLE handle = nullptr;
      made = made && SUCCEEDED(sum.As(&resource)) && SUCCEEDED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle));
      if (handle != nullptr) CloseHandle(handle);
    }
    Bar("the sums can be shared", made);
  }
  {
    // Remix's numbers (rtx_terrain_baker.cpp:1078-1139), worked out by hand for a camera in a square map's middle.
    struct Expected {
      float half_map = 0.f;  // 0: not known
      uint32_t levels = 0;
      float last_half_width = 0.f;
      uint32_t slices = 0;
    };
    constexpr auto CASES = std::to_array<Expected>({{0.f, 8, 1280.f, 8}, {5.f, 2, 20.f, 2}, {30.f, 3, 40.f, 4}, {70.f, 4, 80.f, 4}, {71.f, 5, 160.f, 6}, {310.f, 6, 320.f, 6},
                                                    {630.f, 7, 640.f, 8}, {631.f, 8, 1280.f, 8}, {1270.f, 8, 1280.f, 8}, {2000.f, 8, 2010.f, 8}});
    terrain::Bake little;
    Require(terrain::CreateTargets(device.Get(), 64, false, heights_code, &little), "small levels");
    constexpr std::array<float, 3> EYE = {100.f, 20.f, -300.f};
    bool all = true;
    for (const auto& expected : CASES) {
      const float half = expected.half_map;
      little.map.reset();
      if (half != 0.f) little.map = {{{EYE[0] - half, EYE[0] + half}, {EYE[2] - half, EYE[2] + half}}};
      Require(terrain::BeginFrame(context.Get(), EYE, view_a.view_projection, &little), "small levels");
      const auto there = static_cast<uint32_t>(std::ranges::count_if(little.levels, [](const auto& level) { return level.half_width > 0.f; }));
      D3D11_TEXTURE2D_DESC desc = {};
      little.sums[0]->GetDesc(&desc);
      const float last = little.levels[little.level_count - 1].half_width;
      const bool same = little.level_count == expected.levels && there == expected.levels && last == expected.last_half_width && desc.ArraySize == expected.slices;
      if (!same) std::printf("  a map of 2 x %.0f m: %u levels, the last %.0f m, %u slices\n", half, little.level_count, last, desc.ArraySize);
      all = all && same;
    }
    Bar("as many levels as Remix, as wide, in as many slices", all);
  }
  const uint64_t before = UsedMemory();
  terrain::Bake bake;
  Require(terrain::CreateTargets(device.Get(), size, false, heights_code, &bake), "the levels' memory");

  // A frame of the game's with the bake, then the picture that the hits must equal. `shroud`: both in the campaign's fog of war.
  const auto bake_and_draw = [&](const View& view, Options options, float snow, bool rain, bool shroud = false) {
    options.bake = &bake;
    SetWeather(snow, rain, shroud);
    DrawGame(view, options);
    options.bake = nullptr;
    DrawGame(view, options);
  };
  const auto messages_left = [&]() {
    if (!messages) return;
    for (UINT64 index = 0; index < std::min<UINT64>(messages->GetNumStoredMessages(), 12); ++index) {
      SIZE_T length = 0;
      messages->GetMessage(index, nullptr, &length);
      std::vector<uint8_t> bytes(length);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      messages->GetMessage(index, message, &length);
      std::printf("D3D11: %s\n", message->pDescription);
    }
    Bar("no message of the debug layer", messages->GetNumStoredMessages() == 0);
  };

  // The first frame reads the map's width back and its ground's heights; the last level is widened from the one, the depths span the other.
  bake_and_draw(view_a, {}, 0.f, false);
  context->Flush();
  const auto levels_mib = [&](double bytes) { return 8. * bytes * size * size / 1048576.; };
  std::printf("The levels: sums %.0f MiB, depth %.0f MiB in 16 bits, %.0f in 32; measured with the first frame, %d bits: %.0f MiB\n", levels_mib(24.), levels_mib(2.),
              levels_mib(4.), bake.whole_depth ? 32 : 16, static_cast<double>(UsedMemory() - before) / 1048576.);
  Bar("before the heights are known: 16 bits over the search range", !bake.whole_depth && bake.ranges[0].height == 2.f * terrain::SEARCH_HEIGHT);
  for (int tries = 0; tries < 200 && !(bake.map && bake.heights); ++tries) {
    Sleep(5);
    Require(terrain::BeginFrame(context.Get(), view_a.eye, view_a.view_projection, &bake), "the depths' memory");
  }
  Bar("the map's ends come from its constants", bake.map && std::abs((*bake.map)[0][0] + 80.f) < 1e-3f && std::abs((*bake.map)[1][1] - 80.f) < 1e-3f);
  if (bake.heights) {
    // Flat ground at 0 with waves of 0.1 m, a hill of 10 m, the custom tile up to 0.4 m over it.
    std::printf("  the ground's heights %.2f to %.2f m\n", bake.heights->low, bake.heights->high);
  }
  Bar("the ground's heights are found", bake.heights && std::abs(bake.heights->low) <= 1.f && std::abs(bake.heights->high - 10.f) <= 1.f);
  bake_and_draw(view_a, {}, 0.f, false);
  Bar("the depths span the ground's heights, the last level the search range",
      bake.heights && bake.ranges[0].top > bake.heights->high && bake.ranges[0].top - bake.ranges[0].height < bake.heights->low && bake.ranges[0].height < 20.f
          && bake.ranges[bake.level_count - 1].height == 2.f * terrain::SEARCH_HEIGHT);
  // The ground reaches 138 m from the camera: 5 levels.
  std::printf("  %u levels in %u slices: %.0f MiB measured\n", bake.level_count, bake.slices, static_cast<double>(UsedMemory() - before) / 1048576.);
  Bar("no more levels than the map needs", bake.level_count == 5 && bake.slices == 6);
  {
    const Result result = Hits(bake, HitConstants(bake, 0x4EF8E3EA));
    std::printf("  redraws %u, steep faces left out %zu px\n", bake.draws, result.steep);
    Say("4EF8E3EA", "tiles", result.ground);
    Say("4EF8E3EA", "custom", result.custom);
    Say("4EF8E3EA", "rocks", result.rock);
    std::printf("  height 99th %.4f m\n", result.height_99);
    Bar("(i) 4EF8E3EA, ground", result.all_ground.Passes());
    Bar("(i) 4EF8E3EA, rocks", result.rock.Passes());
    Bar("height of the levels", result.height_99 <= 0.05);
    Bar("what is bound after the redraw is what was before", state_changes == 0);
    Bar("the rocks' two draws pair up; another draw does not", rock_keys_matched);
  }
  if (debug) {
    for (size_t index = 0; index < 3; ++index) {
      Print("game sum", frame.sums[index].texture.Get());
      Print("game G-buffer", frame.gbuffer[index].texture.Get());
    }
    for (size_t index = 0; index < 2; ++index) Print("hits", probe_outputs[index].texture.Get());
    Save("game_colour.bmp", frame.gbuffer[1].texture.Get(), false, 1.f);
    Save("colour_error.bmp", probe_outputs[0].texture.Get(), true, 5.f);
  }
  messages_left();
  if (debug) return (failures == 0 ? 0 : 1);

  // The game's picture with and without the bake.
  {
    Options options = {.bake = &bake};
    SetWeather(0.f, false, true);
    DrawGame(view_a, options);
    std::vector<std::vector<uint8_t>> with;
    for (const auto* target : {&frame.gbuffer[0], &frame.gbuffer[1], &frame.gbuffer[2], &frame.linear, &frame.sums[0], &frame.sums[1], &frame.sums[2]}) with.push_back(ReadTexture(target->texture.Get()));
    options.bake = nullptr;
    DrawGame(view_a, options);
    size_t index = 0;
    bool same = true;
    for (const auto* target : {&frame.gbuffer[0], &frame.gbuffer[1], &frame.gbuffer[2], &frame.linear, &frame.sums[0], &frame.sums[1], &frame.sums[2]}) same = same && with[index++] == ReadTexture(target->texture.Get());
    Bar("the game's picture is the same bytes with the bake", same);
  }

  if (mode != "bars") {
    // The other joins, dry and in rain and snow; the TDD mod's after their vanilla twins.
    const std::map<uint32_t, uint32_t> twins = {{0x9F311B72u, 0x4EF8E3EAu}, {0x0E413749u, 0x03D1BE47u}, {0x3C8F0186u, 0xC219B2B6u}, {0xDB48F972u, 0xF300474Du}};
    std::map<std::pair<uint32_t, bool>, Share> grounds;
    std::map<std::pair<uint32_t, bool>, Result> clear;  // each without the fog of war, at the game's own sums
    const auto join_alone = [&](uint32_t join, const std::vector<bool>& left_out) {
      ProbeConstants constants = HitConstants(bake, join);
      constants.flags = FLAG_GAME_SUMS;
      return Hits(bake, constants, join, left_out);
    };
    const auto old_join = planted("join_probe_planted.cso");
    const auto old_points = planted("join_probe_points_planted.cso");
    // The join of another commit and this one's, at every pixel and at every place without a layer: the same numbers.
    const bool has_pair = count > 7;
    std::array<std::array<ComPtr<ID3D11ComputeShader>, 2>, 3> pair;
    if (has_pair) pair = {{{planted("pair_old.cso"), planted("pair_old_points.cso")}, {planted("pair_new.cso"), planted("pair_new_points.cso")},
                           {planted("pair_empty.cso"), planted("pair_empty_points.cso")}}};
    size_t compared = 0;
    size_t other = 0;
    size_t caught = 0;
    std::array<size_t, 3> ranges = {};  // pixels nearer than the far maps' fade, in it, past it
    const auto compare_pair = [&](uint32_t join) {
      std::array<std::vector<uint8_t>, 3> pictures;
      std::array<Empty, 3> places;
      for (size_t arm = 0; arm < pair.size(); ++arm) {
        const auto kept = std::pair{std::exchange(probe, pair[arm][0]), std::exchange(points_probe, pair[arm][1])};
        Hits(bake, HitConstants(bake, join), join);
        pictures[arm] = ReadTexture(probe_outputs[0].texture.Get());
        places[arm] = EmptyPlaces(bake, HitConstants(bake, join), view_a, join);
        std::tie(probe, points_probe) = kept;
      }
      const std::span old_picture(reinterpret_cast<const Float4*>(pictures[0].data()), size_t{WIDTH} * HEIGHT);
      const std::span new_picture(reinterpret_cast<const Float4*>(pictures[1].data()), size_t{WIDTH} * HEIGHT);
      for (size_t index = 0; index < old_picture.size(); ++index) {
        if (old_picture[index][0] == 0.f && old_picture[index][1] == 0.f) continue;
        ++compared;
        other += (old_picture[index][0] == new_picture[index][0] && old_picture[index][1] == new_picture[index][1] ? 0 : 1);
      }
      for (size_t index = 0; index < places[0].weights.size(); ++index) {
        const auto& [place, hash] = places[0].weights[index];
        const float distance = std::hypot(place[0] - view_a.eye[0], place[1] - view_a.eye[1], place[2] - view_a.eye[2]);
        ++ranges[distance < 45.f ? 0 : distance < 85.f ? 1 : 2];
        ++compared;
        other += (hash == places[1].weights[index].second ? 0 : 1);
        caught += (hash == places[2].weights[index].second ? 0 : 1);
      }
    };
    for (const uint32_t join : {0x4EF8E3EAu, 0x03D1BE47u, 0xC219B2B6u, 0xF300474Du, 0x9F311B72u, 0x0E413749u, 0x3C8F0186u, 0xDB48F972u, 0x7A90748Au, 0xC4631712u}) {
      for (const bool weather : {false, true}) {
        std::array<char, 64> name;
        std::snprintf(name.data(), name.size(), "%08X%s", join, weather ? ", rain and snow" : "");
        bake_and_draw(view_a, {.join = join, .layer = (join == 0x9F311B72u ? 0x9AE10D4Fu : 0x60A41D54u), .rock = (join == 0x9F311B72u ? 0x41741DC5u : 0x17F0F5DCu)},
                      weather ? 0.7f : 0.f, weather);
        const Result result = Hits(bake, HitConstants(bake, join), join);
        Say(name.data(), "ground", result.all_ground);
        Say(name.data(), "rocks", result.rock);
        Bar(name.data(), result.all_ground.Passes() && result.rock.Passes() && result.all_ground.specular_mean <= 1. / 255. && result.rock.specular_mean <= 1. / 255.
                             && result.all_ground.not_numbers + result.rock.not_numbers == 0);
        const Empty empty = EmptyPlaces(bake, HitConstants(bake, join), view_a, join);
        std::printf("  %-34s where nothing was drawn: %zu places, not whole %zu, the darkest %.3f\n", name.data(), empty.count, empty.not_whole, empty.darkest);
        Bar("  each of its materials is whole where nothing was drawn", empty.count > 0 && empty.not_whole == 0 && empty.darkest > 0.05f);
        if (has_pair) compare_pair(join);
        grounds[{join, weather}] = result.all_ground;
        clear[{join, weather}] = join_alone(join, join_alone(join, {}).other_snow);
        const auto twin = twins.find(join);
        // The first form: the far maps by the distance, a smooth edge of the snow, no form for the pages' empty places.
        if (join == 0xF300474Du || join == 0xDB48F972u) {
          const auto kept = std::exchange(points_probe, old_points);
          const Empty broken = EmptyPlaces(bake, HitConstants(bake, join), view_a, join);
          points_probe = kept;
          Control("the pages' join without a form of its own: whole materials", broken.not_whole > 0);
        }
        if (twin == twins.end()) continue;
        const Share& vanilla = grounds.at({twin->second, weather});
        Bar("  as near as its vanilla twin", result.all_ground.IsTwinOf(vanilla));
        // Dry the snow says nothing, and only the full join fades by a distance. The pages' join is off by more than the snow's edge
        // makes, so its twin's bar can not see that edge; the other three share its code.
        if (join == 0xDB48F972u || (!weather && join != 0x9F311B72u)) continue;
        const auto kept = std::exchange(probe, old_join);
        const Share fault = Hits(bake, HitConstants(bake, join), join).all_ground;
        probe = kept;
        Say("  the first form of it", "ground", fault);
        Control("a TDD join with vanilla's fade and snow edge: its twin", !fault.IsTwinOf(vanilla));
      }
    }
    if (has_pair) {
      std::printf("  empty places before, in and past the far maps' fade: %zu, %zu, %zu\n", ranges[0], ranges[1], ranges[2]);
      std::printf("  %zu materials against the other tree's: %zu differ\n", compared, other);
      Bar("the join of the other tree, to the bit", compared > 0 && other == 0 && std::ranges::all_of(ranges, [](size_t number) { return number > 0; }));
      Control("no far maps at an empty place near the camera: the other tree's join", caught > 0);
    }
    // In the fog of war: the game puts it on a custom tile twice, in the layers' sums and in the join.
    const auto late = planted("join_probe_late.cso");
    for (const auto& [frame_of, without] : clear) {
      const auto& [join, weather] = frame_of;
      std::array<char, 64> name;
      std::snprintf(name.data(), name.size(), "%08X, fog of war%s", join, weather ? ", rain and snow" : "");
      bake_and_draw(view_a, {.join = join, .layer = (join == 0x9F311B72u ? 0x9AE10D4Fu : 0x60A41D54u), .rock = (join == 0x9F311B72u ? 0x41741DC5u : 0x17F0F5DCu)}, weather ? 0.7f : 0.f,
                    weather, true);
      const auto is_near = [&](const char* cell) {
        const Result whole = Hits(bake, HitConstants(bake, join), join);
        const Result alone = join_alone(join, without.other_snow);
        bool passes = true;
        for (const auto& [part, share] : PARTS) {
          const Share& twin = without.*share;
          Say(cell, part, whole.*share);
          Say("    the join alone", part, alone.*share);
          std::printf("      without the fog: colour %.4f / 95th %.4f  refl %.4f; left out of both for their snow %zu px\n", twin.colour_mean, twin.colour_95, twin.reflectance_mean,
                      twin.left_out);
          passes = passes && (whole.*share).Passes() && (alone.*share).IsTwinOf(twin) && twin.count >= 9 * twin.left_out;
        }
        return passes;
      };
      Bar(name.data(), is_near(name.data()));
      if (weather && join != 0xC4631712u) {  // (that one has no snow)
        const auto kept = std::exchange(probe, late);
        Control("the fog of war over the snow", !is_near("  over the snow"));
        probe = kept;
      }
      SetConstants("shroud_PS", {{1.f, 0.f, 0.f, 0.f}, ShroudBounds(weather ? 0.7f : 0.f), {}, {}, {}});
      Control("the fog of war without its inset", !is_near("  without the inset"));
      SetWeather(weather ? 0.7f : 0.f, weather, false);
      Control("no fog of war at the hits", !is_near("  without it"));
    }
    {
      const auto sums_alone = [&](const char* cell) {
        ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
        constants.flags = FLAG_SUMS_ALONE;
        const Result result = Hits(bake, constants);
        for (const auto& [part, share] : PARTS) Say(cell, part, result.*share);
        return result;
      };
      bake_and_draw(view_a, {}, 0.f, false);
      const Result without = sums_alone("the sums");
      const auto is_near = [&](const char* cell) {
        const Result result = sums_alone(cell);
        return std::ranges::all_of(PARTS, [&](const auto& part) { return (result.*part.second).IsTwinOf(without.*part.second); });
      };
      bake_and_draw(view_a, {}, 0.f, false, true);
      Bar("the sums in the fog of war", is_near("the sums in the fog of war"));
      // The levels as they were when the bake took the fog out of its draws.
      SetWeather(0.f, false, false);
      DrawGame(view_a, {.bake = &bake});
      SetWeather(0.f, false, true);
      DrawGame(view_a, {});
      Control("a custom tile baked without the fog of war", !is_near("  baked without it"));
    }
    {
      // No layer box in the frame: the infield's join has the game's form for it.
      const auto kept = std::exchange(boxes, {});
      for (const uint32_t join : {0x03D1BE47u, 0x0E413749u}) {
        bake_and_draw(view_a, {.join = join}, 0.f, false);
        const Result result = Hits(bake, HitConstants(bake, join), join);
        std::array<char, 64> name;
        std::snprintf(name.data(), name.size(), "%08X without a box", join);
        Say(name.data(), "tiles", result.ground);
        Bar(name.data(), result.ground.Passes());
      }
      boxes = kept;
    }
    bake_and_draw(view_a, {.join = 0x7A90748A, .global_layer = true}, 0.f, false);
    {
      ProbeConstants constants = HitConstants(bake, 0x7A90748A);
      const Result result = Hits(bake, constants, 0x7A90748A);
      constants.global_blends = terrain::NO_LAYER;
      const Result without = Hits(bake, constants, 0x7A90748A);
      Say("78D5A2EC below 7A90748A", "ground", result.all_ground);
      Say("78D5A2EC below 7A90748A", "rocks", result.rock);
      Bar("78D5A2EC below 7A90748A", result.all_ground.Passes() && result.rock.Passes());
      Say("  without it", "ground", without.all_ground);
      Control("78D5A2EC forgotten: colour", !without.all_ground.ColourPasses());
    }
  }
  for (const auto& [blends, state] : rock_states) {
    std::array<char, 64> name;
    std::snprintf(name.data(), name.size(), "rocks, blend %u", blends & 7);
    bake_and_draw(view_a, {.rock_blends = blends}, 0.f, false);
    ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
    const Result result = Hits(bake, constants);
    Say(name.data(), "rocks", result.rock);
    if (blends == terrain::BLENDS_UNKNOWN) {
      Bar("an unknown blend state is read as one", rock_blends_read == terrain::BLENDS_UNKNOWN);
      continue;
    }
    Bar(name.data(), result.rock.Passes());
    if (blends != ALL_ADD) continue;
    constants.flags = FLAG_ROCK_NORMAL_WEIGHTED;
    const Result weighted = Hits(bake, constants);
    Say("  its normal weighted", "rocks", weighted.rock);
    Control("a rock's normal weighted: rocks' normal", weighted.rock.normal_median > 5.);
    constants.flags = 0;
    constants.rock_blends = rock_depth_blends_read;
    const Result depth_draw = Hits(bake, constants);
    Say("  the depth draw's state", "rocks", depth_draw.rock);
    Control("the depth draw's blend state: rocks", !depth_draw.rock.Passes());
    constants.rock_blends = ALL_ADD * terrain::BLEND_ALPHA;
    const Result draw_before = Hits(bake, constants);
    Say("  another draw's state", "rocks", draw_before.rock);
    Control("the blend state of another draw: rocks", !draw_before.rock.Passes());
  }

  // (ii): the camera turned and moved.
  const auto say_empty = [](const char* cell, const Empty& empty) {
    std::printf("  %-34s empty places %zu, worst %.4f (%.1f / 255), with a weight %zu\n", cell, empty.count, empty.worst, empty.worst * 255.f, empty.with_weight);
  };
  const auto second = [&](const char* cell, const ProbeConstants& constants) {
    const Result result = Hits(bake, constants);
    const Empty empty = EmptyPlaces(bake, constants, view_b);
    Say(cell, "ground", result.all_ground);
    Say(cell, "rocks", result.rock);
    say_empty(cell, empty);
    return result.all_ground.Passes() && result.rock.Passes() && empty.count > 0 && empty.worst <= 2.f / 255.f;
  };
  {
    // Which level a place is read from: each filled with its own number for a weight. The last one's square ends within the grid.
    for (uint32_t level = 0; level < bake.level_count; ++level) {
      const std::array<float, 4> number = {0.f, 0.f, 0.f, static_cast<float>(level + 1)};
      context->ClearRenderTargetView(bake.targets[level][0].Get(), number.data());
    }
    ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
    constexpr uint32_t COUNT = 3;
    std::fill(constants.levels.begin() + COUNT, constants.levels.end(), terrain::Level{});
    const auto wrong = [&]() {
      std::array<size_t, COUNT + 1> read = {};
      size_t others = 0;
      for (const auto& [place, weight] : EmptyPlaces(bake, constants, view_b).weights) {
        const float x = std::abs(place[0] - constants.levels[0].centre_x);
        const float z = std::abs(place[2] - constants.levels[0].centre_z);
        const float distance = std::hypot(x, z) / terrain::FIRST_HALF_WIDTH;
        const uint32_t level = (distance >= 1.f ? std::min(static_cast<uint32_t>(std::ceil(std::log2(distance))), COUNT - 1) : 0);
        const uint32_t expected = (std::max(x, z) <= constants.levels[COUNT - 1].half_width ? level + 1 : 0);
        ++read[expected];
        others += (weight == static_cast<float>(expected) ? 0 : 1);
      }
      std::printf("  places by level %zu %zu %zu, outside %zu; read from another level %zu\n", read[1], read[2], read[3], read[0], others);
      Require(std::ranges::all_of(read, [](size_t places) { return places != 0; }), "places in every level");
      return others;
    };
    Bar("a place is read from Remix's level", wrong() == 0);
    points_probe.Swap(square_points);
    Control("the level by its square", wrong() != 0);
    points_probe.Swap(square_points);
  }
  bake_and_draw(view_a, {}, 0.f, false);
  const auto old_levels = bake.levels;
  bake_and_draw(view_b, {}, 0.f, false);
  Bar("(ii) turned 30 degrees, moved 30 m", second("(ii)", HitConstants(bake, 0x4EF8E3EA)));
  const auto by_square = [&]() {
    probe.Swap(square_probe);
    points_probe.Swap(square_points);
  };
  by_square();
  second("  the test's arm: level by its square", HitConstants(bake, 0x4EF8E3EA));
  by_square();
  {
    // The far form against the game's own: its join with the far maps taking over before the camera, the hits with empty levels and the
    // true range. All of the material; the tiles alone (rocks and custom tiles keep their own).
    SetWeather(0.f, false, false);
    SetFarRange(-2.f, -1.f);
    DrawGame(view_b, {});
    SetFarRange(45.f, 85.f);
    constexpr std::array<float, 4> ZERO = {};
    for (const auto& level : std::span(bake.targets).first(bake.level_count)) {
      for (const auto& target : level) context->ClearRenderTargetView(target.Get(), ZERO.data());
    }
    ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
    const auto is_far_form = [&](const char* cell) {
      const Share tiles_share = Hits(bake, constants).ground;
      Say(cell, "tiles", tiles_share);
      return tiles_share.Passes() && tiles_share.colour_95 <= 2. / 255. && tiles_share.gloss_mean <= 2. / 255. && tiles_share.reflectance_mean <= 2. / 255.;
    };
    Bar("(ii) empty levels give the game's own far form", is_far_form("empty levels"));
    constants.flags = FLAG_EMPTY_THROUGH_SUMS;
    Control("empty levels through the join's formula", !is_far_form("  through the sums"));
    bake_and_draw(view_b, {}, 0.f, false);
  }
  {
    ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
    constants.flags = FLAG_EMPTY_THROUGH_SUMS;
    const Empty empty = EmptyPlaces(bake, constants, view_b);
    say_empty("  weight 0 through the sums", empty);
    Control("weight 0 through the join's formula", empty.worst > 2.f / 255.f);
    constants.flags = 0;
    constants.levels = old_levels;
    const bool passes = second("  levels of the camera before", constants);
    Control("drawn round one camera, read round another", !passes);
  }
  {
    // Not cleared: the frame before's sums stay below.
    SetWeather(0.f, false, false);
    DrawGame(view_a, {.bake = &bake});
    Require(terrain::BeginFrame(context.Get(), view_b.eye, view_b.view_projection, &bake), "the depths' memory");
    bake.cleared = true;
    DrawGame(view_b, {.bake = &bake, .no_begin = true});
    Control("levels not cleared: (ii)", !second("  not cleared", HitConstants(bake, 0x4EF8E3EA)));
  }
  if (mode != "bars") {
    // Arm T-W (measured only): levels that stay where they are in the world until the camera leaves their middle half; what
    // stays is neither moved nor cleared, the draws add to it. Read by their squares: they have no middle in common.
    by_square();
    SetWeather(0.f, false, false);
    DrawGame(view_a, {.bake = &bake});
    const auto anchored = bake.levels;
    Require(terrain::BeginFrame(context.Get(), view_b.eye, view_b.view_projection, &bake), "the depths' memory");
    uint32_t moved = 0;
    for (uint32_t level = 0; level < bake.level_count; ++level) {
      const auto& old = anchored[level];
      if (std::max(std::abs(old.centre_x - view_b.eye[0]), std::abs(old.centre_z - view_b.eye[2])) <= old.half_width / 2.f) {
        bake.levels[level] = old;
        continue;
      }
      ++moved;
      constexpr std::array<float, 4> ZERO = {};
      for (const auto& target : bake.targets[level]) context->ClearRenderTargetView(target.Get(), ZERO.data());
      context->ClearDepthStencilView(bake.depth_targets[level].Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    }
    const auto anchored_again = bake.levels;
    bake.cleared = true;
    DrawGame(view_b, {.bake = &bake, .no_begin = true});
    std::printf("  T-W: %u of %u levels anchored again\n", moved, bake.level_count);
    second("T-W (measured only)", HitConstants(bake, 0x4EF8E3EA));
    // Its fault: the hits read round the new anchors, the draws went round the old ones.
    DrawGame(view_a, {.bake = &bake});
    Require(terrain::BeginFrame(context.Get(), view_b.eye, view_b.view_projection, &bake), "the depths' memory");
    bake.levels = anchored;
    bake.cleared = true;
    DrawGame(view_b, {.bake = &bake, .no_begin = true});
    ProbeConstants constants = HitConstants(bake, 0x4EF8E3EA);
    constants.levels = anchored_again;
    Control("T-W not anchored again: (ii)", !second("  T-W not anchored again", constants));
    by_square();
  }

  // The other planted faults.
  const auto faulty = [&](const char* cell, const Options& options) {
    bake_and_draw(view_a, options, 0.f, false);
    const Result result = Hits(bake, HitConstants(bake, 0x4EF8E3EA));
    Say(cell, "tiles", result.ground);
    Say(cell, "custom", result.custom);
    std::printf("  height 99th %.4f m\n", result.height_99);
    return result;
  };
  Control("one layer box left out: colour", !faulty("one box left out", {.box_left_out = 1}).all_ground.ColourPasses());
  Control("layers summed without their weights: colour", !faulty("no weights", {.unweighted = true}).all_ground.ColourPasses());
  Control("depth left on the game's camera: height", faulty("depth on the game's camera", {.depth_by_game = true}).height_99 > 0.05);
  {
    Require(terrain::BeginFrame(context.Get(), view_a.eye, view_a.view_projection, &bake), "the depths' memory");
    for (auto& level : bake.levels) level.sign = -level.sign;
    const Result result = faulty("sign turned round", {.no_begin = true});
    // Only the tiles are culled (front) and vanish. The boxes are closed, so their other side covers the same ground, and the game
    // draws the custom tiles without culling: the colours cannot fail.
    Control("the sign turned round: height", result.height_99 > 0.05);
  }
  {
    // A game whose view is mirrored: its culled sides swap, the sign follows.
    const View mirrored = MakeView(view_a.eye, 0.f, -22.f, true);
    bake_and_draw(mirrored, {}, 0.f, false);
    const Result result = Hits(bake, HitConstants(bake, 0x4EF8E3EA));
    Say("mirrored view", "ground", result.all_ground);
    Bar("a mirrored view", bake.levels[0].sign < 0.f && result.all_ground.Passes() && result.rock.Passes() && result.height_99 <= 0.05);
  }
  Bar("what is bound after every redraw of every frame is what was before", state_changes == 0);
  {
    // The depths' bits. The ground's heights told to the bake: a map with that range, the test's ground somewhere in it.
    const auto over = [&](std::optional<terrain::Heights> heights) {
      bake.heights = heights;
      // Nothing asked and nothing to ask of: what is told stays.
      bake.heights_asked.reset();
      bake.cleared = false;
      bake_and_draw(view_a, {}, 0.f, false);
      const Result result = Hits(bake, HitConstants(bake, 0x4EF8E3EA));
      const auto bytes = ReadTexture(probe_outputs[0].texture.Get());
      std::vector<float> colours;
      for (size_t at = 0; at < bytes.size(); at += sizeof(Float4)) colours.push_back(*reinterpret_cast<const float*>(bytes.data() + at));
      return std::pair{result, colours};
    };
    // The heights that a range with its margins comes from.
    const auto heights_of = [](float range, float middle) {
      const float half = (range - (2.f * terrain::HEIGHT_MARGIN)) / (1.f + (2.f * terrain::HEIGHT_MARGIN_SHARE)) / 2.f;
      return terrain::Heights{.low = middle - half, .high = middle + half};
    };
    const auto [whole, reference] = over(heights_of(1000.f, 0.f));
    Bar("a map of 1000 m has 32-bit depths", bake.whole_depth);
    // What the room question counts (dlaa_bridge.h GroundLevelBytes) against the textures' own descriptions.
    uint64_t standing = 0;
    const auto add = [&](ID3D11Texture2D* texture, uint64_t texel_bytes) {
      D3D11_TEXTURE2D_DESC desc = {};
      texture->GetDesc(&desc);
      standing += uint64_t{desc.Width} * desc.Height * desc.ArraySize * texel_bytes;
    };
    for (const auto& sum : bake.sums) add(sum.Get(), 8);
    for (const auto& view : std::span(bake.depth_views).first(bake.slices)) {
      ComPtr<ID3D11Resource> resource;
      ComPtr<ID3D11Texture2D> depth;
      view->GetResource(resource.GetAddressOf());
      if (SUCCEEDED(resource.As(&depth))) add(depth.Get(), 4);
    }
    Bar("the room question counts what stands", twattila::dlaa_bridge::GroundLevelBytes(bake.size, bake.slices) == standing);
    Bar("  planted fault: counted with 16 bits of depth, it does not", uint64_t{bake.size} * bake.size * bake.slices * ((8 * terrain::SUMS) + 2) != standing);
    std::printf("  with 32-bit depths: %.0f MiB measured\n", static_cast<double>(UsedMemory() - before) / 1048576.);
    const auto differs = [&](const char* cell, const Result& result, const std::vector<float>& colours) {
      size_t changed = 0;
      float worst = 0.f;
      for (size_t index = 0; index < colours.size(); ++index) {
        const float difference = std::abs(colours[index] - reference[index]);
        worst = std::max(worst, difference);
        changed += (difference > 1.f / 255.f ? 1 : 0);
      }
      std::printf("  %s: %.0f m in %d bits, height 99th %.4f m, colour off by over 1 / 255 at %zu of %zu px, worst %.4f\n", cell, bake.ranges[0].height, bake.whole_depth ? 32 : 16,
                  result.height_99, changed, whole.all_ground.count, worst);
      return changed * 1000 > whole.all_ground.count;
    };
    for (const float middle : {0.f, 137.3f, -181.7f}) {
      // A hair under the limit: the margins' rounding.
      const auto [half, colours] = over(heights_of(terrain::HALF_DEPTH_HEIGHT - 0.01f, middle));
      const bool is_half = !bake.whole_depth;
      Bar("16 bits over the longest range that gets them", !differs("the limit", half, colours) && is_half && half.all_ground.Passes() && half.height_99 <= 0.05);
    }
    const auto [search, colours] = over({});
    Control("16 bits over the search range, a new map's first frames: 1 pixel in 1000", differs("the search range", search, colours) && !bake.whole_depth);
  }
  std::printf("%s: %d\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
  return (failures == 0 ? 0 : 1);
}
#endif
