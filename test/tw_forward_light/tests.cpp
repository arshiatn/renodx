// Attila's forward shaders whose light is ours to give (forward_rows.h), on the card, each its own program with made-up inputs (R-3372,
// bars L0 and L4). forward_light.exe <folder of the programs, HASH.cso> [plant]. Every SOLID and BLENDED row, 128 x 128 pixels in 64 flat tiles:
// (a) what surface_export.hpp's build writes, read back by forward_surface.hlsli's sums = the same registers cut out of the game's own
//     program (the program up to the record's token, then `mov o0, value; ret`: no line of the build under test), within 1 step;
//     the alpha = the game's own SV_Target0.w, the depth = SV_Position.z bit for bit;
// (b) the game's target byte for byte the same;
// (c) the triangle's normal within 0.1 degrees of the tile's, 1500 m from the origin;
// (d) refused records 0, (e) rows not run 0, each named; a row with under 200 drawn pixels counts as not run;
// (f) the table is the one TABLE_SUM names: (a) cuts the program at the record's own place, so a wrong place would pass it.
// The leaves have no target: only their record is held against the program (its checksum).
// L6 (`borrowed` behind the plant), every BLENDED and LEAF row with borrowed_light.hpp's build: where no pixel fits or none may be asked for the
// game's own bytes; with a light of 0 the game's picture without sun, cube and environment, with the cube's own light the one with the cube
// alone, with any light the thing's own colour x it + the shine, each within 1e-5, and in the fog behind the game's own fog; the pixel it borrows
// from is the one of RTX Remix's search worked out here with the same random numbers, our white noise and her blue one. The thing's normal counts on
// the side of the triangle that is seen: most of the made-up ones look away. Then the search alone: a coat on a shadow's edge has
// the ground's light pixel by pixel, with its normal to the eye and away from it; a plate 10 m before a wall of its own normal, both nearly edge-on, none of the wall's. No value of a record
// stands inside a branch: a draw that does not take it would have none, and the program cut there is no whole one (the driver's compiler falls over it).
// L4, every SOLID row, with its fog and without: lit x v + dark x (1 - v) (late_combine.ps_5_0.hlsl) = the game's own program with v of
// its sun, the fog in front keeping its own, v 0, 1/4, 1/2 and 1, within 1e-5 (of the light, where that is above 1). `dark` is the build
// late_light.hpp draws with t49 = 1, made by the add-on's own hook while the game creates the shader; the surface it writes is (a)'s.
// L3, every SOLID row: drawn with the game's lighting less its ambient cube (rt_scene.hpp WithoutAmbientCube's constants) the pair loses
// what PatchAmbient, the ground's patch at the cube's read, takes away, and that is the diffuse colour without the metal's share x the
// cube at the row's normal x the fog's share, within 1e-5, in both draws. Then late_combine.ps_5_0.hlsl itself on that pair: without an
// answer the game's own light again (within the written colours' steps), with one the rays' light in the cube's place.
// The reflection (dlaa_bridge.h rt_late_reflection), every SOLID row: with the environment's number in that lighting at 0 (rt_scene.hpp
// WithoutEnvironment's constants) both draws lose the environment's picture along the mirror's way, at the level the game's roughness
// names, x the game's own Fresnel form x the fog's share, worked out here in doubles from the cut registers, within FILTER_STEPS of the
// picture and 1e-5; 96FA7D8D reads none and loses 0. Then the mix on the pair without both, an answer of each kind in turn: none = the
// game's own light again, light and a distance = that light under the thing's own fog as it is, no ray left = nothing.
// The torches (rt_late_torches) beside that reflection: their light more under the thing's own fog, whole, where the answer has w 1, and
// nothing where it has w 0.
// L7: without the switch the fading rigid material's shaders alone take part.
// The draws (`draws` behind the plant), every BLENDED and LEAF row through borrowed_draws.hpp and borrowed_ground.hpp as the add-on runs them, the ground's
// light from its own pass. Bars, written before the first run:
// D1 The creation hook leaves the game's bytes and its shader as they are and makes a build of ours for every row, none for a SOLID one. The render
//    scale's constants (b12) and the grass's (b8) are read at as many places in it as in the game's patched shader, b13 by the search alone. The
//    search stands outside every branch, as its ddx and ddy ask. addon.cpp installs the hook before those two, the ground's callback behind the
//    shadows' and before the bounce's, and all of it by its own word alone.
// D2 During the draw exactly our build, the five lent views and the constants stand in place of the game's; behind it every binding (all stages'
//    views, constants, samplers and shaders, targets, depth view, lists, states, predicate) is what it was. A motion's build of the shader comes back
//    too, and keeps a draw that writes its motion.
// D3 A thing on a shadow's edge (L6 (a) with the add-on's own pictures): byte for byte the picture under the open sun before the edge and the one in
//    full shadow behind it; its light = its own colour x the lent diffuse light + the lent shine within 1e-5. A coat 1 cm above the ground, where its
//    own pixel never lies in its plane: what the search worked out here finds on the lent pictures, with the white noise under Ray Reconstruction
//    and the blue one without, and at least 80 % of its pixels find some.
// D4 The 20 leaf programs with lists of nodes, as the frame's first draw that asks, so the pass runs between their binding and their draw: as many
//    nodes behind the same first one as the game's own draw lays, the same alphas and depths, other light.
// D5 No sun draw in the frame, the game's own shadow, its MSAA, a view of another size (known to the add-on or not) or behind the tone mapper, a
//    deferred context: nothing is bound, the picture is the game's byte for byte.
// D6 A draw before the game's reflection pass gets the ground's light without it, the first one behind it the whole; a frame has one pass for each.
// D7 A draw behind the first asks the host nothing and allocates nothing.
// D8 Two threads make all builds at once while a thing is drawn. It has no planted fault: without the lock two threads that never meet pass it too.
// Then each planted fault (FAULTS) must break its bar.
// Plants, each must turn the run red: 1 the normal's register one too high, 2 the normal's token one instruction early, 3 the two
// normals exchanged by the reader, 4 a record with another row's checksum, 5 the fog's share left out (wiring), 6 the rows of the
// triangle's normal of a view half as wide (wiring), 7 the fog's sun shadowed too, 8 the dark draw without its t49 (wiring), 10 the
// thing's fog left out of what the mix adds (wiring), 11 the cube's two sides exchanged, 12 the lighting taken from another slot (wiring),
// 13 the environment left in the pair (wiring), 14 the mix without the game's lighting (wiring), 15 its view's rows of a view half as wide
// (wiring), 16 an answer without a ray handed on as none (wiring), 17 the game's reflection put back without its grazing part, 18 the
// torches' answer handed over without their flag (wiring), 19 without its w looked at (as from a texture nobody cleared). For L6: 21 the
// normal's register one too high, 22 another value for the reflectance, 24 the plane's test without the fifth of the distance, 25 both the plane
// and the nearness asked, 26 the view's rows of a view half as wide (wiring), 27 the frame's number not handed over (wiring), 28 the ground's
// shine not bound (wiring), 29 the colour taken inside the last branch before it, 30 the thing's normal not turned to the side that is seen, 31 the
// blue noise not asked for (wiring).

#define RENODX_TW_TRACED_GI_FORM  // as 64-bit Attila
#define ImTextureID ImU64

#include <windows.h>

#include <DirectXPackedVector.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <new>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/games/twattila/borrowed_draws.hpp"
#include "../../src/games/twattila/borrowed_light.hpp"
#include "../../src/games/twattila/late_light.hpp"
#include "../../src/games/twattila/screen_space_shadows.hpp"
#include "../../src/games/twattila/surface_export.hpp"
#include "../tw_forward_surface.hpp"
#include "../tw_particle_history/mock_reshade.hpp"

// What an add-on names itself (utils/settings.hpp).
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Forward Light Test";
// ReShade's part: the module it looks for by its first two exports, and the add-on's log lines.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

// Every allocation of the program's own code (D7).
static std::atomic<size_t> allocations = 0;
void* operator new(size_t size) {
  ++allocations;
  if (void* memory = std::malloc(size); memory != nullptr) return memory;
  throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, size_t) noexcept { std::free(memory); }

namespace {

using Microsoft::WRL::ComPtr;
namespace se = twattila::surface_export;
namespace fr = twattila::forward_rows;
namespace bd = twattila::borrowed_draws;
namespace bg = twattila::borrowed_ground;
namespace bl = twattila::borrowed_light;

constexpr UINT SIDE = 128;
constexpr UINT TILES = 8;
constexpr UINT TILE = SIDE / TILES;
constexpr size_t PIXELS = size_t{SIDE} * SIDE;
constexpr std::array<float, 3> EYE = {1060.66f, 40.f, 1060.66f};
constexpr float FOCAL = 1.7f;  // clip x and y = FOCAL x the view's
constexpr float NEAR_PLANE = 0.5f;
// forward_rows.h as it was held against the shaders' own pictures on the CPU: DF98CBDF's lighting, fed with nothing but a solid row's
// recorded values, gave that row's picture (240 rows; 96FA7D8D by hand). Another table: hold it again, then its sum here. Since then only leaves'
// records have moved, out of a branch to its end.
constexpr uint32_t TABLE_SUM = 0xB212DB23u;
using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;
// How far two reads of the noise at one place can be apart: 8 bits between two texels along each side and between two levels, whose
// colours are at most 0.8 apart, and a way 2e-4 off (places kept 1.2e-4 m fine, 2.5 m away) over texels 1/16 wide.
constexpr double FILTER_STEPS = 0.8 * ((3. / 256.) + (2e-4 * 16.));

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int plant = 0;

uint32_t Hash(uint32_t value) {
  value = (value ^ (value >> 16)) * 0x45D9F3Bu;
  value = (value ^ (value >> 16)) * 0x45D9F3Bu;
  return value ^ (value >> 16);
}
float Random(uint32_t seed) { return static_cast<float>(Hash(seed) & 0xFFFFFFu) / 16777216.f; }

[[noreturn]] void Stop(const std::string& what) {
  std::printf("FAIL %s\n", what.c_str());
  std::exit(1);
}
void Require(HRESULT result, const char* what) {
  if (FAILED(result)) Stop(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result)));
}

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> view;
};
Target MakeTarget(DXGI_FORMAT format) {
  Target target;
  D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Require(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()), "a target");
  Require(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.view.GetAddressOf()), "a target's view");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Require(device->CreateTexture2D(&desc, nullptr, target.staging.GetAddressOf()), "a staging texture");
  return target;
}
template <typename T>
std::vector<T> Read(const Target& target) {
  context->CopyResource(target.staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(target.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read back");
  std::vector<T> values(PIXELS);
  for (UINT row = 0; row < SIDE; ++row) std::memcpy(values.data() + size_t{row} * SIDE, static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, SIDE * sizeof(T));
  context->Unmap(target.staging.Get(), 0);
  return values;
}

ComPtr<ID3D11Buffer> MakeBuffer(std::span<const float> values, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  Require(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()), "a buffer");
  return buffer;
}

// A picture of noise, one for each kind the shaders read: smooth enough that a value moves over a tile, never flat.
ComPtr<ID3D11ShaderResourceView> Noise(D3D_SRV_DIMENSION dimension) {
  static std::map<D3D_SRV_DIMENSION, ComPtr<ID3D11ShaderResourceView>> made;
  auto& view = made[dimension];
  if (view) return view;
  constexpr UINT EDGE = 32;
  constexpr UINT MIPS = 6;
  const UINT slices = (dimension == D3D_SRV_DIMENSION_TEXTURECUBE ? 6 : (dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY || dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY ? 6 : 1));
  std::vector<std::vector<float>> texels;
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (UINT slice = 0; slice < slices; ++slice) {
    for (UINT mip = 0; mip < MIPS; ++mip) {
      const UINT edge = EDGE >> mip;
      auto& level = texels.emplace_back(size_t{edge} * edge * 4);
      for (size_t at = 0; at < level.size(); ++at) level[at] = 0.15f + (0.8f * Random(static_cast<uint32_t>(at) + (mip * 7919u) + (slice * 104729u) + 1u));
    }
  }
  for (size_t at = 0; at < texels.size(); ++at) data.push_back({.pSysMem = texels[at].data(), .SysMemPitch = static_cast<UINT>((EDGE >> (at % MIPS)) * sizeof(Float4))});
  if (dimension == D3D_SRV_DIMENSION_TEXTURE3D) Stop("a volume texture is read, the test has none");
  const D3D11_TEXTURE2D_DESC desc = {.Width = EDGE, .Height = EDGE, .MipLevels = MIPS, .ArraySize = slices, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                     .MiscFlags = (dimension == D3D_SRV_DIMENSION_TEXTURECUBE ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
  ComPtr<ID3D11Texture2D> texture;
  Require(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "a noise texture");
  Require(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "its view");
  return view;
}
ComPtr<ID3D11ShaderResourceView> ShadowMap() {
  static ComPtr<ID3D11ShaderResourceView> view;
  if (view) return view;
  std::vector<float> texels(32 * 32);
  for (size_t at = 0; at < texels.size(); ++at) texels[at] = Random(static_cast<uint32_t>(at) + 55u);
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 32 * sizeof(float)};
  const D3D11_TEXTURE2D_DESC desc = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11Texture2D> texture;
  Require(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()), "the shadow map");
  Require(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()), "its view");
  return view;
}

// A tile's plane: through a point on its middle ray, its normal at most 60 degrees off the view's axis.
struct Plane {
  std::array<double, 3> normal = {};
  double along = 0.;  // normal . (point - eye)
};
Plane TilePlane(UINT tile) {
  const double angle = 2. * std::numbers::pi * Random(tile + 900u);
  const double tilt = 1.0 * Random(tile + 1900u);
  Plane plane = {.normal = {std::sin(tilt) * std::cos(angle), std::sin(tilt) * std::sin(angle), -std::cos(tilt)}};
  const double far_away = 2.5 + (12. * Random(tile + 2900u));
  const std::array<double, 2> middle = {((tile % TILES) + 0.5) / TILES, ((tile / TILES) + 0.5) / TILES};
  const std::array<double, 3> way = {((middle[0] * 2.) - 1.) / FOCAL, (1. - (middle[1] * 2.)) / FOCAL, 1.};
  plane.along = far_away * ((plane.normal[0] * way[0]) + (plane.normal[1] * way[1]) + (plane.normal[2] * way[2]));
  return plane;
}

// The tiles' corners: the place from the eye in xyz, a number in w.
ComPtr<ID3D11ShaderResourceView> corners;
void MakeCorners() {
  std::vector<float> values;
  for (UINT tile = 0; tile < TILES * TILES; ++tile) {
    const Plane plane = TilePlane(tile);
    constexpr std::array<std::array<UINT, 2>, 6> CORNERS = {{{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}}};
    for (const auto& corner : CORNERS) {
      const double x = static_cast<double>((tile % TILES) + corner[0]) / TILES;
      const double y = static_cast<double>((tile / TILES) + corner[1]) / TILES;
      const std::array<double, 3> way = {((x * 2.) - 1.) / FOCAL, (1. - (y * 2.)) / FOCAL, 1.};
      const double depth = plane.along / ((plane.normal[0] * way[0]) + (plane.normal[1] * way[1]) + (plane.normal[2] * way[2]));
      for (const double part : way) values.push_back(static_cast<float>(part * depth));
      values.push_back(static_cast<float>((tile * 4) + corner[0] + (2 * corner[1])));
    }
  }
  const auto buffer = MakeBuffer(values, D3D11_BIND_SHADER_RESOURCE, sizeof(Float4));
  Require(device->CreateShaderResourceView(buffer.Get(), nullptr, corners.GetAddressOf()), "the corners' view");
}

// The vertex shader whose output is this pixel shader's input: its place input the world position, the rest noise by corner. Two inputs
// can share a register (a texture coordinate and a whole number): the compiler packs only outputs of one interpolation together, so both
// are marked. Null: an input the test does not make, or one the compiler laid elsewhere than the pixel shader reads it.
ComPtr<ID3D11VertexShader> VertexShader(ID3D11ShaderReflection* reflection, const fr::Row& row) {
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> inputs(desc.InputParameters);
  for (UINT at = 0; at < inputs.size(); ++at) Require(reflection->GetInputParameterDesc(at, &inputs[at]), "an input");
  std::string outputs;
  std::string code;
  for (size_t at = 0; at < inputs.size(); ++at) {
    const D3D11_SIGNATURE_PARAMETER_DESC& input = inputs[at];
    if (input.SystemValueType == D3D_NAME_POSITION) continue;
    if (input.SystemValueType != D3D_NAME_UNDEFINED) return nullptr;
    const bool whole_number = std::ranges::any_of(inputs, [&](const auto& other) { return other.Register == input.Register && other.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32; });
    const std::string type = std::format("{}{}", (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? "uint" : (input.ComponentType == D3D_REGISTER_COMPONENT_SINT32 ? "int" : "float")), std::popcount(static_cast<uint32_t>(input.Mask)));
    const std::string name = std::format("v{}_{}", input.Register, at);
    outputs += std::format("  {}{} {} : {}{};\n", (whole_number ? "nointerpolation " : ""), type, name, input.SemanticName, input.SemanticIndex);
    code += (input.Register == row.place && (input.Mask & 1) != 0) ? std::format("  drawn.{} = ({})float4(corner.xyz + float3({}, {}, {}), 1.f);\n", name, type, EYE[0], EYE[1], EYE[2])
                                                                   : std::format("  drawn.{} = ({})Noise(uint(corner.w), {}u);\n", name, type, at);
  }
  static std::map<std::string, ComPtr<ID3D11VertexShader>> made;
  auto& shader = made[outputs + code];
  if (shader) return shader;
  const std::string source = std::format(R"(StructuredBuffer<float4> corners : register(t0);
struct Drawn {{
  float4 position : SV_Position;
{}}};
float Part(uint value) {{ value = (value ^ (value >> 16)) * 0x45D9F3Bu; value = (value ^ (value >> 16)) * 0x45D9F3Bu; return float((value ^ (value >> 16)) & 0xFFFFFFu) / 16777216.f; }}
// Near one value a tile, so that no texture coordinate jumps and a normal stays a direction.
float4 Noise(uint corner, uint input) {{
  const uint tile = (corner >> 2) * 4u;
  float4 value;
  [unroll] for (uint part = 0; part < 4; ++part) value[part] = 0.2f + 0.7f * Part(tile * 64u + input * 4u + part + 1u) + 0.1f * Part(corner * 977u + input * 4u + part + 77u);
  return value;
}}
Drawn main(uint id : SV_VertexID) {{
  const float4 corner = corners[id];
  Drawn drawn;
  drawn.position = float4(corner.xy * {}, corner.z - {}, corner.z);
{}  return drawn;
}}
)", outputs, FOCAL, NEAR_PLANE, code);
  ComPtr<ID3DBlob> compiled;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, compiled.GetAddressOf(), errors.GetAddressOf()))) {
    Stop(std::format("a vertex shader: {}\n{}", (errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""), source));
  }
  ComPtr<ID3D11ShaderReflection> packed;
  Require(D3DReflect(compiled->GetBufferPointer(), compiled->GetBufferSize(), IID_PPV_ARGS(packed.GetAddressOf())), "a vertex shader's reflection");
  packed->GetDesc(&desc);
  for (const auto& input : inputs) {
    bool placed = false;
    for (UINT at = 0; at < desc.OutputParameters; ++at) {
      D3D11_SIGNATURE_PARAMETER_DESC output = {};
      Require(packed->GetOutputParameterDesc(at, &output), "an output");
      placed = placed || (_stricmp(output.SemanticName, input.SemanticName) == 0 && output.SemanticIndex == input.SemanticIndex && output.Register == input.Register && output.Mask == input.Mask);
    }
    if (!placed) {
      std::printf("  %08X: %s%u is not where the pixel shader reads it\n", row.hash, input.SemanticName, input.SemanticIndex);
      return nullptr;
    }
  }
  Require(device->CreateVertexShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, shader.GetAddressOf()), "a vertex shader");
  return shader;
}

ComPtr<ID3D11PixelShader> PixelShader(std::span<const uint8_t> code) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return nullptr;
  return shader;
}

// dxbc.hpp FACE_ROWS_SLOT: place = (dot(row.xyz, (pixel.xy, 1))) x the view depth.
constexpr std::array<float, 12> FaceRows(float width) {
  return {2.f / (width * FOCAL), 0.f, -1.f / FOCAL, 0.f, 0.f, -2.f / (SIDE * FOCAL), 1.f / FOCAL, 0.f, 0.f, 0.f, 1.f, 0.f};
}

// The game's program cut at `value`'s token, its register handed out. No part of the build under test.
std::vector<uint8_t> CutAt(std::span<const uint8_t> code, const fr::Value& value) {
  twattila::dxbc::Program program = twattila::dxbc::Read(code);
  program.tokens.resize(value.token);
  program.tokens.insert(program.tokens.end(), {54u | (5u << 24), 2u | (0xFu << 4) | (2u << 12) | (1u << 20), 0u, 2u | (1u << 2) | (uint32_t{value.swizzle} << 4) | (1u << 20), value.reg, 62u | (1u << 24)});
  program.tokens[1] = static_cast<uint32_t>(program.tokens.size());
  return twattila::dxbc::Write(code, program);
}

// late_light.hpp's dark build of a row, as the add-on makes it while the game creates the shader (screen_space_shadows KeepWholeLight).
std::vector<uint8_t> DarkBuild(const std::vector<uint8_t>& code, uint32_t hash) {
  mock::Device game_device;
  reshade::api::shader_desc shader = {};
  shader.code = code.data();
  shader.code_size = code.size();
  const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &shader};
  twattila::screen_space_shadows::internal::OnCreatePipeline(&game_device, {0}, 1, &subobject);
  const auto made = twattila::screen_space_shadows::WholeLight(hash);
  return {made.begin(), made.end()};
}

// `sun`: so much of the sun's colour (lighting_VS_PS's second row). Without `fog` the two numbers that bring it are 0, without `cube` the
// ambient cube's six colours, without `environment` the number that asks for its reflection.
void Bind(ID3D11ShaderReflection* reflection, float sun = 1.f, bool fog = true, bool cube = true, bool environment = true) {
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  const bool leaf = desc.OutputParameters == 0;
  static std::map<std::tuple<UINT, UINT, float, bool, bool, bool, bool, bool>, ComPtr<ID3D11Buffer>> buffers;
  static ComPtr<ID3D11SamplerState> smooth;
  static ComPtr<ID3D11SamplerState> compared;
  if (!smooth) {
    D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
    Require(device->CreateSamplerState(&sampler, smooth.GetAddressOf()), "a sampler");
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    Require(device->CreateSamplerState(&sampler, compared.GetAddressOf()), "a comparing sampler");
  }
  for (UINT at = 0; at < desc.BoundResources; ++at) {
    D3D11_SHADER_INPUT_BIND_DESC bound = {};
    reflection->GetResourceBindingDesc(at, &bound);
    if (bound.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC size = {};
      reflection->GetConstantBufferByName(bound.Name)->GetDesc(&size);
      const UINT rows = (size.Size + 15) / 16;
      const bool light = std::string_view(bound.Name) == "lighting_VS_PS";
      const bool no_fog = std::string_view(bound.Name) == "fog_VS_PS" && !fog;
      auto& buffer = buffers[{bound.BindPoint, rows, (light ? sun : -1.f), light, no_fog, light && !cube, light && !environment, leaf}];
      if (!buffer) {
        std::vector<float> values(size_t{rows} * 4);
        for (size_t value = 0; value < values.size(); ++value) values[value] = 0.05f + (0.9f * Random(static_cast<uint32_t>(value) + (bound.BindPoint * 4096u) + 31u));
        if (bound.BindPoint == 0) {
          // The eye, and the camera's rectangle wide open (cb0[34]).
          std::ranges::copy(EYE, values.begin());
          if (rows > 34) std::ranges::copy(std::array{-1e9f, -1e9f, 1e9f, 1e9f}, values.begin() + 136);
          // The view's depth axis (cb0[3]), of all the rows read by 96FA7D8D alone: turned round it is that shader's normal, so its parts
          // are above 0 as the other normals'.
          if (rows > 3) {
            for (size_t axis = 12; axis < 15; ++axis) values[axis] = -values[axis];
          }
          // The picture's size (cb0[27]): 8 of a leaf's list entries a pixel; under one in all, half of the leaves leave out their light.
          if (leaf && rows > 27) values[108] = values[109] = static_cast<float>(SIDE);
        }
        if (light) {
          // The way of the sun's light, against the made-up normals, whose parts are above 0.
          for (size_t axis = 1; axis < 4; ++axis) values[axis] = -values[axis];
          for (size_t channel = 4; channel < 7; ++channel) values[channel] *= sun;
          if (!cube) std::ranges::fill(std::span(values).subspan(8, 24), 0.f);
          if (!environment) values[0] = 0.f;
        }
        if (no_fog) values[5] = values[8] = 0.f;
        buffer = MakeBuffer(values, D3D11_BIND_CONSTANT_BUFFER);
      }
      context->PSSetConstantBuffers(bound.BindPoint, 1, buffer.GetAddressOf());
    } else if (bound.Type == D3D_SIT_SAMPLER) {
      const auto& sampler = ((bound.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0 ? compared : smooth);
      for (UINT slot = 0; slot < bound.BindCount; ++slot) context->PSSetSamplers(bound.BindPoint + slot, 1, sampler.GetAddressOf());
    } else if (bound.Type == D3D_SIT_TEXTURE) {
      const bool depth = std::string_view(bound.Name).find("shadow") != std::string_view::npos && bound.Dimension == D3D_SRV_DIMENSION_TEXTURE2D;
      const auto view = (depth ? ShadowMap() : Noise(bound.Dimension));
      for (UINT slot = 0; slot < bound.BindCount; ++slot) context->PSSetShaderResources(bound.BindPoint + slot, 1, view.GetAddressOf());
    } else if (bound.Type != D3D_SIT_UAV_RWTYPED && bound.Type != D3D_SIT_UAV_RWSTRUCTURED && bound.Type != D3D_SIT_UAV_RWBYTEADDRESS && bound.Type != D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER) {  // a leaf's lists (LeafLight)
      Stop(std::format("{} has a kind of input the test does not make ({})", bound.Name, static_cast<int>(bound.Type)));
    }
  }
}

// The lighting `Bind` made last, at its slot.
std::vector<float> BoundLighting(UINT slot) {
  ComPtr<ID3D11Buffer> bound;
  context->PSGetConstantBuffers(slot, 1, bound.GetAddressOf());
  if (!bound) return {};
  D3D11_BUFFER_DESC desc = {};
  bound->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> copy;
  Require(device->CreateBuffer(&desc, nullptr, copy.GetAddressOf()), "a buffer to read");
  context->CopyResource(copy.Get(), bound.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a buffer's bytes");
  std::vector<float> values(desc.ByteWidth / sizeof(float));
  std::memcpy(values.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(copy.Get(), 0);
  return values;
}

// As the add-on finds it at a solid draw: by the shader.
std::vector<float> Lighting(uint32_t shader) { return BoundLighting(se::LightingSlot(shader)); }

template <typename T>
ComPtr<ID3D11ShaderResourceView> Texture(DXGI_FORMAT format, UINT width, UINT height, std::span<const T> texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(width * sizeof(T))};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Require(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()), "a texture");
  Require(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "a texture's view");
  return view;
}

// Plant 17: the mix from its source, `ForwardGameShine` answered with the F0 alone.
ComPtr<ID3D11PixelShader> MixWithoutGrazing() {
  const std::string path = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/late_combine.ps_5_0.hlsl").lexically_normal().string();
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  constexpr std::string_view FROM = "ForwardGameShine(own, way)";
  const size_t from = text.find(FROM);
  if (from == std::string::npos || text.find(FROM, from + 1) != std::string::npos) Stop("plant 17's place in the mix changed");
  text.replace(from, FROM.size(), "ForwardF0(own)");
  ComPtr<ID3DBlob> compiled;
  ComPtr<ID3DBlob> errors;
  ComPtr<ID3D11PixelShader> shader;
  Require(D3DCompile(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_5_0", D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0,
                     compiled.GetAddressOf(), errors.GetAddressOf()), "plant 17's mix");
  Require(device->CreatePixelShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, shader.GetAddressOf()), "plant 17's shader");
  return shader;
}

// late_combine.ps_5_0.hlsl over a pair, as late_light.hpp's Resolve binds it for a solid group, all of the sun let through. `reflection`,
// `torches`: the rays' answers; empty: they were not asked for it.
std::vector<Float4> Mix(const Target& into, std::span<const Float4> lit, std::span<const Float4> dark, std::span<const std::array<uint32_t, 4>> packed,
                        std::span<const std::array<uint32_t, 2>> depth, std::span<const float> lighting, const Float4& bounce, std::span<const Float4> reflection = {},
                        std::span<const Float4> torches = {}) {
  static ComPtr<ID3D11VertexShader> full_screen;
  static ComPtr<ID3D11PixelShader> combine;
  static ComPtr<ID3D11SamplerState> trilinear;
  if (!combine) {
    Require(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, full_screen.GetAddressOf()), "the full-screen shader");
    if (plant == 17) {
      combine = MixWithoutGrazing();
    } else {
      Require(device->CreatePixelShader(__late_combine.data(), __late_combine.size(), nullptr, combine.GetAddressOf()), "the mix");
    }
    const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    Require(device->CreateSamplerState(&sampler, trilinear.GetAddressOf()), "the mix's sampler");
  }
  // rt_sun.cs_5_0.hlsl's row: the cube from its fourth texel on, the scale in the second colour's w.
  std::array<Float4, 9> sun = {};
  const float scale = (lighting[44] > 0.f ? 1.44f : 1.f);
  for (size_t side = 0; side < 6; ++side) {
    const size_t from = 8 + (4 * (plant == 11 ? side ^ 1u : side));
    sun[3 + side] = {lighting[from], lighting[from + 1], lighting[from + 2], (side == 1 ? scale : 1.f)};
  }
  std::vector<std::array<uint32_t, 2>> own(depth.begin(), depth.end());
  std::vector<float> places(PIXELS);
  std::vector<Float4> surfaces(PIXELS);
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    places[pixel] = std::bit_cast<float>(own[pixel][0]);
    surfaces[pixel] = {0.f, 1.f, 0.f, (own[pixel][0] != 0 ? 1.f : 0.f)};
    if (plant == 10) own[pixel][1] |= 0xFFFFu;
  }
  const auto place = Texture<float>(DXGI_FORMAT_R32_FLOAT, SIDE, SIDE, places);
  const std::vector<float> all_sun(PIXELS, 1.f);
  const std::vector<Float4> answered(PIXELS, Float4{0.f, 0.f, 0.f, 1.f});
  const std::vector<Float4> bounced(PIXELS, bounce);
  const std::array<ComPtr<ID3D11ShaderResourceView>, 17> views = {
      Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, lit), nullptr, nullptr, Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, surfaces), place, place,
      Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, dark), Texture<float>(DXGI_FORMAT_R32_FLOAT, SIDE, SIDE, all_sun),
      Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, answered), nullptr, Texture<std::array<uint32_t, 4>>(DXGI_FORMAT_R32G32B32A32_UINT, SIDE, SIDE, packed),
      Texture<std::array<uint32_t, 2>>(DXGI_FORMAT_R32G32_UINT, SIDE, SIDE, own), Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, bounced),
      Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, static_cast<UINT>(sun.size()), 1, sun),
      (reflection.empty() ? nullptr : Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, reflection)), Noise(D3D_SRV_DIMENSION_TEXTURECUBE),
      (torches.empty() ? nullptr : Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, torches))};
  const twattila::late_light::internal::Constants constants = {
      .flags = twattila::late_light::internal::SOLID | twattila::late_light::internal::BOUNCE | twattila::late_light::internal::NO_AMBIENT
               | (reflection.empty() ? 0u : twattila::late_light::internal::REFLECTION)
               | ((torches.empty() || plant == 18) ? 0u : twattila::late_light::internal::TORCHES),
      .bounce_strength = 0.75f};
  std::array<float, sizeof(constants) / sizeof(float)> numbers = {};
  std::memcpy(numbers.data(), &constants, sizeof(constants));
  const auto buffer = MakeBuffer(numbers, D3D11_BIND_CONSTANT_BUFFER);
  ComPtr<ID3D11VertexShader> before;
  context->VSGetShader(before.GetAddressOf(), nullptr, nullptr);
  constexpr Float4 MARK = {-7.f, -7.f, -7.f, -7.f};
  context->ClearRenderTargetView(into.view.Get(), MARK.data());
  context->OMSetRenderTargets(1, into.view.GetAddressOf(), nullptr);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(combine.Get(), nullptr, 0);
  context->PSSetConstantBuffers(twattila::late_light::internal::CONSTANTS_SLOT, 1, buffer.GetAddressOf());
  const auto game_lighting = (plant == 14 ? nullptr : MakeBuffer(lighting, D3D11_BIND_CONSTANT_BUFFER));
  context->PSSetConstantBuffers(twattila::late_light::internal::LIGHTING_SLOT, 1, game_lighting.GetAddressOf());
  ComPtr<ID3D11Buffer> rows;
  context->PSGetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, rows.GetAddressOf());
  if (plant == 15) context->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, MakeBuffer(FaceRows(SIDE / 2.f), D3D11_BIND_CONSTANT_BUFFER).GetAddressOf());
  ComPtr<ID3D11SamplerState> sampler_before;
  context->PSGetSamplers(twattila::late_light::internal::SAMPLER_SLOT, 1, sampler_before.GetAddressOf());
  context->PSSetSamplers(twattila::late_light::internal::SAMPLER_SLOT, 1, trilinear.GetAddressOf());
  context->PSSetShaderResources(twattila::late_light::internal::COMBINE_VIEWS_SLOT, static_cast<UINT>(views.size()), views[0].GetAddressOf());
  context->Draw(3, 0);
  const std::array<ID3D11ShaderResourceView*, views.size()> none = {};
  context->PSSetShaderResources(twattila::late_light::internal::COMBINE_VIEWS_SLOT, static_cast<UINT>(none.size()), none.data());
  context->PSSetSamplers(twattila::late_light::internal::SAMPLER_SLOT, 1, sampler_before.GetAddressOf());
  context->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, rows.GetAddressOf());
  context->VSSetShader(before.Get(), nullptr, 0);
  return Read<Float4>(into);
}

double Angle(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  const std::array<double, 3> across = {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  const double sine = std::sqrt((across[0] * across[0]) + (across[1] * across[1]) + (across[2] * across[2]));
  return std::atan2(sine, (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2])) * 180. / std::numbers::pi;
}

// The environment's picture as the game reads it: along the mirror's way of `ways` (xyz, the roughness in w) about `normal`; in w the
// mirror's way . the way.
std::vector<Float4> Mirrored(const Target& into, std::span<const Float4> ways, std::span<const Float4> normal) {
  static ComPtr<ID3D11VertexShader> full_screen;
  static ComPtr<ID3D11PixelShader> shader;
  if (!shader) {
    constexpr std::string_view SOURCE = R"(Texture2D<float4> ways : register(t0);
Texture2D<float4> normals : register(t1);
TextureCube<float4> environment : register(t2);
SamplerState trilinear : register(s0);
float4 main(float4 position : SV_Position) : SV_Target0 {
  const float4 way = ways.Load(int3(position.xy, 0));
  const float3 mirrored = reflect(way.xyz, normalize(normals.Load(int3(position.xy, 0)).xyz));
  return float4(environment.SampleLevel(trilinear, mirrored, way.w * 8.f).rgb, dot(mirrored, way.xyz));
}
)";
    ComPtr<ID3DBlob> compiled;
    ComPtr<ID3DBlob> errors;
    Require(D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, compiled.GetAddressOf(), errors.GetAddressOf()), "the environment's own reader");
    Require(device->CreatePixelShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, shader.GetAddressOf()), "its shader");
    Require(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, full_screen.GetAddressOf()), "the full-screen shader");
  }
  const std::array<ComPtr<ID3D11ShaderResourceView>, 3> views = {Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, ways),
                                                                 Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, normal), Noise(D3D_SRV_DIMENSION_TEXTURECUBE)};
  ComPtr<ID3D11VertexShader> before;
  context->VSGetShader(before.GetAddressOf(), nullptr, nullptr);
  context->OMSetRenderTargets(1, into.view.GetAddressOf(), nullptr);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views[0].GetAddressOf());
  context->Draw(3, 0);
  context->VSSetShader(before.Get(), nullptr, 0);
  return Read<Float4>(into);
}

// The share of the environment's light the game's solid shaders reflect, without the specular colour. `facing`: Mirrored's w.
double GameShine(double reflectance, double roughness, double facing) {
  const double grazing = std::pow(std::max(facing, 0.), 10.) * std::sqrt(std::cos(1.53938 * roughness));
  return reflectance + ((std::clamp(60. * reflectance, 0., 1.) - reflectance) * grazing);
}

// How far apart in steps of the packed form, over the drawn pixels; and how much the value moves (a flat one proves nothing).
struct Bar {
  double apart = 0.;
  double low = 1e30;
  double high = -1e30;
  void Add(double got, double want, double steps) {
    if (!std::isfinite(want)) return;
    const double clamped = std::clamp(want, 0., 1.);
    apart = std::max(apart, std::abs(got - clamped) * steps);
    low = std::min(low, clamped);
    high = std::max(high, clamped);
  }
};

// The blended things' borrowed light (borrowed_light.hpp, bar L6), every BLENDED and LEAF row. A leaf's program lays its light into lists; here
// it ends behind the sum of its light, handed out as a colour, the game's and ours alike.
// `normal` on the side of the tile that is seen. No number where the two are nearly at right angles, so that the card may see either side, and
// where the program throws its pixel away (-7): no pixel may borrow there.
std::vector<Float4> Turned(std::vector<Float4> normal) {
  constexpr float NONE = std::numeric_limits<float>::quiet_NaN();
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const Plane plane = TilePlane(static_cast<UINT>((((pixel / SIDE) / TILE) * TILES) + ((pixel % SIDE) / TILE)));
    auto& way = normal[pixel];
    const double side = ((plane.normal[0] * way[0]) + (plane.normal[1] * way[1]) + (plane.normal[2] * way[2])) * (plane.along > 0. ? -1. : 1.);
    if (way[3] == -7.f || !(std::abs(side) > 0.005)) {
      way = {NONE, NONE, NONE, 0.f};
    } else if (side < 0.) {
      way = {-way[0], -way[1], -way[2], 0.f};
    }
  }
  return normal;
}

// Whether `token` stands inside a branch or a loop.
bool InsideBranch(const std::vector<uint32_t>& tokens, size_t token) {
  constexpr uint32_t OP_LOOP = 48;
  constexpr uint32_t OP_ENDLOOP = 22;
  int open = 0;
  for (size_t at = 2; at < token; at += twattila::dxbc::Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    open += (opcode == twattila::dxbc::OP_IF || opcode == OP_LOOP ? 1 : 0);
    open -= (opcode == twattila::dxbc::OP_ENDIF || opcode == OP_ENDLOOP ? 1 : 0);
  }
  return open != 0;
}

struct Ground {
  std::vector<float> depth;
  std::vector<Float4> normal;
  std::vector<Float4> diffuse;
  std::vector<Float4> shine;
};
enum class NoiseKind : uint8_t { WHITE, BLUE };
// RTX Remix's masks as the search reads them.
ComPtr<ID3D11ShaderResourceView> BlueNoise() {
  static ComPtr<ID3D11ShaderResourceView> view;
  if (view) return view;
  const D3D11_TEXTURE2D_DESC desc = {.Width = bg::internal::NOISE_SIDE, .Height = bg::internal::NOISE_SIDE, .MipLevels = 1, .ArraySize = bg::internal::NOISE_SLICES, .Format = DXGI_FORMAT_R8G8_UNORM,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  constexpr UINT PITCH = 2 * bg::internal::NOISE_SIDE;
  std::vector<D3D11_SUBRESOURCE_DATA> slices;
  for (size_t slice = 0; slice < bg::internal::NOISE_SLICES; ++slice) slices.push_back({.pSysMem = bg::internal::NOISE + (slice * PITCH * bg::internal::NOISE_SIDE), .SysMemPitch = PITCH});
  ComPtr<ID3D11Texture2D> texture;
  Require(device->CreateTexture2D(&desc, slices.data(), texture.GetAddressOf()), "the blue noise");
  Require(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "its view");
  return view;
}
void BindGround(const Ground& ground, uint32_t frame, bool asked, NoiseKind noise = NoiseKind::WHITE) {
  const std::array<ComPtr<ID3D11ShaderResourceView>, bl::VIEWS> views = {
      Texture<float>(DXGI_FORMAT_R32_FLOAT, SIDE, SIDE, ground.depth), Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, ground.normal),
      Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, ground.diffuse), (plant == 28 ? nullptr : Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, ground.shine)), BlueNoise()};
  context->PSSetShaderResources(bl::VIEWS_SLOT, static_cast<UINT>(views.size()), views[0].GetAddressOf());
  bl::Constants constants = {.view_depth = {NEAR_PLANE, 1.f}, .frame = (plant == 27 ? 0u : frame), .asks_blue_noise = (noise == NoiseKind::BLUE && plant != 31 ? 1u : 0u)};
  const auto rows = FaceRows(plant == 26 ? SIDE / 2.f : static_cast<float>(SIDE));
  std::memcpy(constants.pixel_ways.data(), rows.data(), sizeof(rows));
  if (asked) constants.view_size = {SIDE, SIDE};
  std::array<float, sizeof(constants) / sizeof(float)> numbers = {};
  std::memcpy(numbers.data(), &constants, sizeof(constants));
  context->PSSetConstantBuffers(bl::CONSTANTS_SLOT, 1, MakeBuffer(numbers, D3D11_BIND_CONSTANT_BUFFER).GetAddressOf());
}

// The `number`th of RTX Remix's numbers for a pixel (noise.slangh:149-157, :173-180, :227-242); her masks lie as rtx_resources.cpp:854-897 has them,
// two in a texel. `close` as Choice's.
float BlueNumber(const std::array<uint32_t, 2>& pixel, uint32_t frame, uint32_t number, bool* close) {
  constexpr double G = 1.32471795724474602596;
  constexpr uint32_t SIDE_OF_MASK = bg::internal::NOISE_SIDE;
  const uint32_t seed = (frame / 64) + 4 + number;
  std::array<uint32_t, 2> at = {};
  for (size_t axis = 0; axis < 2; ++axis) {
    const double moved = std::fmod(seed / (axis == 0 ? G : G * G), 1.) * SIDE_OF_MASK;
    *close = *close || std::abs(moved - std::round(moved)) < 1e-3;
    at[axis] = (pixel[axis] + static_cast<uint32_t>(moved)) % SIDE_OF_MASK;
  }
  const uint32_t mask = frame % 64;
  const uint8_t value = bg::internal::NOISE[(((((size_t{mask % 32} * SIDE_OF_MASK) + at[1]) * SIDE_OF_MASK) + at[0]) * 2) + (mask / 32)];
  return static_cast<float>(value) / 255.f * (255.f / 256.f);
}

// RTX Remix's search (composite_alpha_blend.comp.slang:114-258) in doubles, with our white noise's numbers or her blue ones. `close`: a test so near its limit that the
// card's floats may answer it the other way.
struct Choice {
  int pixel = -1;  // none
  uint32_t attempt = 0;
  bool close = false;
};
Choice Search(const Ground& ground, size_t own, float own_depth, const Float4& own_normal, uint32_t frame, NoiseKind noise = NoiseKind::WHITE) {
  using Place = std::array<double, 3>;
  const auto length = [](const Place& of) { return std::sqrt((of[0] * of[0]) + (of[1] * of[1]) + (of[2] * of[2])); };
  const auto place_of = [](size_t pixel, double depth) {
    const double view_depth = NEAR_PLANE / (1. - depth);
    return Place{((((pixel % SIDE) + 0.5) / SIDE * 2.) - 1.) / FOCAL * view_depth, (1. - (((pixel / SIDE) + 0.5) / SIDE * 2.)) / FOCAL * view_depth, view_depth};
  };
  Choice choice;
  const Place place = place_of(own, own_depth);
  const double hit_distance = length(place);
  const std::array<uint32_t, 2> centre = {static_cast<uint32_t>(own % SIDE), static_cast<uint32_t>(own / SIDE)};
  size_t pixel = own;
  float radius = 10.f;
  for (; choice.attempt < 6; ++choice.attempt) {
    if (ground.depth[pixel] < 1.f && ground.diffuse[pixel][3] > 0.f) {
      const Place found = place_of(pixel, ground.depth[pixel]);
      const Place apart = {found[0] - place[0], found[1] - place[1], found[2] - place[2]};
      const double apart_length = length(apart);
      const double off_plane = std::abs((apart[0] * own_normal[0]) + (apart[1] * own_normal[1]) + (apart[2] * own_normal[2])) / apart_length;  // of 0: no number, not in the plane
      const double deeper = std::abs(length(found) - hit_distance) - (hit_distance * 0.2);
      const double alike = (double{ground.normal[pixel][0]} * own_normal[0]) + (double{ground.normal[pixel][1]} * own_normal[1]) + (double{ground.normal[pixel][2]} * own_normal[2]);
      const bool beside = apart_length < 0.001;
      choice.close = choice.close || std::abs(alike - 0.9) < 1e-3 || std::abs(apart_length - 0.001) < 1e-4
                     || (!beside && (std::abs(off_plane - 0.2) < 1e-3 + (5e-5 / apart_length) || std::abs(deeper) < 1e-3 * hit_distance));
      if (alike > 0.9 && (beside || (off_plane < 0.2 && deeper < 0.))) {
        choice.pixel = static_cast<int>(pixel);
        return choice;
      }
    }
    radius *= 1.6f;
    std::array<uint32_t, 3> value = {centre[0], centre[1], (frame * 6u) + choice.attempt};  // noise.hlsli Pcg3d
    for (auto& part : value) part = (part * 1664525u) + 1013904223u;
    const auto stir = [&value] {
      value[0] += value[1] * value[2];
      value[1] += value[2] * value[0];
      value[2] += value[0] * value[1];
    };
    stir();
    for (auto& part : value) part ^= part >> 16;
    stir();
    std::array<size_t, 2> next = {};
    for (size_t axis = 0; axis < 2; ++axis) {
      if (noise == NoiseKind::BLUE) {
        // Her 256 values often lead to a pixel's very edge: in the card's own floats, close where its two ways to add a product part.
        const float offset = (BlueNumber(centre, frame, (choice.attempt * 2) + static_cast<uint32_t>(axis), &choice.close) * 2.f) - 1.f;
        const float to = std::clamp(static_cast<float>(centre[axis]) + (offset * radius), 0.f, SIDE - 1.f);
        choice.close = choice.close || std::floor(to) != std::floor(std::clamp(std::fma(offset, radius, static_cast<float>(centre[axis])), 0.f, SIDE - 1.f));
        next[axis] = static_cast<size_t>(to);
        continue;
      }
      const double offset = ((value[axis] >> 8) * std::exp2(-24.) * 2.) - 1.;
      const double to = std::clamp(centre[axis] + (offset * radius), 0., SIDE - 1.);
      choice.close = choice.close || (std::abs(to - std::round(to)) < 1e-4 && to > 0. && to < SIDE - 1.);
      next[axis] = static_cast<size_t>(to);
    }
    pixel = (next[1] * SIDE) + next[0];
    radius = std::clamp(radius, 2.f, 200.f);
  }
  return choice;
}

// A leaf's program ended behind the sum of its light, that sum as its colour; its lists gone. `of`: the game's own program.
std::vector<uint8_t> LeafLight(std::span<const uint8_t> code, std::span<const uint8_t> of, const fr::Row& row) {
  namespace dx = twattila::dxbc::internal;
  using twattila::dxbc::Length;
  dx::OpenShader shader;
  if (!dx::Open(code, dx::PIXEL_PROGRAM, &shader)) return {};
  const auto games = twattila::dxbc::Read(of).tokens;
  const size_t sum = row.sun[1] + Length(games, row.sun[1]);  // the instruction behind the second read of the sun's colour
  const auto wanted = std::span(games).subspan(sum, Length(games, sum));
  auto& tokens = shader.program.tokens;
  const auto place = std::ranges::find_end(tokens, wanted);
  if (place.empty()) return {};
  const auto stop = static_cast<size_t>(place.end() - tokens.begin());
  twattila::dxbc::Operand light;
  twattila::dxbc::ParseOperand(tokens, dx::FirstOperand(tokens, stop - wanted.size()), stop, &light);
  std::vector<uint32_t> kept(tokens.begin(), tokens.begin() + 2);
  size_t branches = 0;
  for (size_t at = 2; at < stop; at += Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode >= 156 && opcode <= 158) continue;  // its lists' declarations
    if (at == shader.first_instruction) kept.insert(kept.end(), {twattila::dxbc::OP_DCL_OUTPUT | (3u << 24), dx::MaskedOperand(dx::OPERAND_OUTPUT, 0xF), 0u});
    if (opcode == 178) {  // imm_atomic_alloc: its number
      kept.insert(kept.end(), {twattila::dxbc::OP_MOV | (5u << 24), tokens[at + 1], tokens[at + 2], twattila::dxbc::IMMEDIATE_SCALAR, 0u});
      continue;
    }
    if (opcode > 162) return {};
    branches += (opcode == twattila::dxbc::OP_IF ? 1 : 0);
    branches -= (opcode == twattila::dxbc::OP_ENDIF ? 1 : 0);
    kept.insert(kept.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at), tokens.begin() + static_cast<std::ptrdiff_t>(at + Length(tokens, at)));
  }
  dx::Instructions out;
  out.Emit(twattila::dxbc::OP_MOV, {dx::MaskedOperand(dx::OPERAND_OUTPUT, 0xF), 0u}, {dx::Temporary(light.index[0], dx::XYZ)});
  kept.insert(kept.end(), out.code.begin(), out.code.end());
  kept.insert(kept.end(), branches, twattila::dxbc::OP_ENDIF | (1u << 24));
  kept.push_back(twattila::dxbc::OP_RET | (1u << 24));
  kept[1] = static_cast<uint32_t>(kept.size());
  tokens = std::move(kept);
  return dx::ReplaceChunks(code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, {{.name = "SV_Target", .component_type = dx::TYPE_FLOAT, .mask = 0xF}});
}

// borrowed_light.ps_4_0.hlsl alone over the whole picture, on a plane `along` its normal from the eye, with what is bound: SV_Target0, and SV_Target1
// into `shine`. `faces`: -1 for a thing whose normal looks to the other side.
std::vector<Float4> Alone(const Target& into, const Plane& plane, const Target* shine = nullptr, float faces = 1.f) {
  static ComPtr<ID3D11VertexShader> vertex_shader;
  static ComPtr<ID3D11PixelShader> search;
  static ComPtr<ID3D11RasterizerState> unclipped;
  if (!search) {
    constexpr std::string_view SOURCE = R"(cbuffer plane : register(b0) { float4 corners[3]; float4 normal; }
void main(uint id : SV_VertexID, out float4 position : SV_Position, out float3 thing : NORMAL) { position = corners[id]; thing = normal.xyz; }
)";
    ComPtr<ID3DBlob> compiled;
    ComPtr<ID3DBlob> errors;
    Require(D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, compiled.GetAddressOf(), errors.GetAddressOf()), "the plane's vertex shader");
    Require(device->CreateVertexShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()), "the plane's shader");
    if (plant == 24 || plant == 25 || plant == 30) {
      struct Change {
        std::string_view from;
        std::string_view to;
      };
      const Change change = (plant == 24 ? Change{" && abs(length(found) - distance) < distance * 0.2f", ""}
                                         : (plant == 25 ? Change{"in_plane || length(apart)", "in_plane && length(apart)"} : Change{"(dot(side, seen) * dot(side, normal) > 0.f) ? -normal : normal", "normal"}));
      const std::string path = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/borrowed_light.ps_4_0.hlsl").lexically_normal().string();
      std::ifstream file(path, std::ios::binary);
      std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      const size_t at = text.find(change.from);
      if (at == std::string::npos || text.find(change.from, at + 1) != std::string::npos) Stop("the planted fault's place in the search changed");
      text.replace(at, change.from.size(), change.to);
      Require(D3DCompile(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_4_0", 0, 0, compiled.ReleaseAndGetAddressOf(), errors.ReleaseAndGetAddressOf()), "the planted search");
      search = PixelShader({static_cast<const uint8_t*>(compiled->GetBufferPointer()), compiled->GetBufferSize()});
    } else {
      search = PixelShader(__borrowed_light);
    }
    if (!search) Stop("the search is no shader of its own");
    constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = FALSE};
    Require(device->CreateRasterizerState(&RASTERIZER, unclipped.GetAddressOf()), "a rasterizer");
  }
  // 1 / depth is even over the picture, so three corners hold the plane.
  std::array<float, 16> corners_of = {-1.f, 1.f, 0.f, 1.f, 3.f, 1.f, 0.f, 1.f, -1.f, -3.f, 0.f, 1.f, faces * static_cast<float>(plane.normal[0]), faces * static_cast<float>(plane.normal[1]), faces * static_cast<float>(plane.normal[2]), 0.f};
  for (size_t corner = 0; corner < 3; ++corner) {
    const double across = ((plane.normal[0] * corners_of[corner * 4]) + (plane.normal[1] * corners_of[(corner * 4) + 1])) / FOCAL;
    corners_of[(corner * 4) + 2] = static_cast<float>(1. - (NEAR_PLANE * (across + plane.normal[2]) / plane.along));
  }
  ComPtr<ID3D11RasterizerState> before;
  context->RSGetState(before.GetAddressOf());
  context->RSSetState(unclipped.Get());
  context->VSSetConstantBuffers(0, 1, MakeBuffer(corners_of, D3D11_BIND_CONSTANT_BUFFER).GetAddressOf());
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(search.Get(), nullptr, 0);
  constexpr Float4 MARK = {-7.f, -7.f, -7.f, -7.f};
  context->ClearRenderTargetView(into.view.Get(), MARK.data());
  const std::array<ID3D11RenderTargetView*, 2> targets = {into.view.Get(), (shine != nullptr ? shine->view.Get() : nullptr)};
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->Draw(3, 0);
  context->RSSetState(before.Get());
  return Read<Float4>(into);
}
// A plane's ground: lit but where `shaded`.
Ground PlaneGround(const Plane& plane, const auto& shaded) {
  Ground ground = {.shine = std::vector<Float4>(PIXELS)};
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const double way_x = ((((pixel % SIDE) + 0.5) / SIDE * 2.) - 1.) / FOCAL;
    const double way_y = (1. - (((pixel / SIDE) + 0.5) / SIDE * 2.)) / FOCAL;
    const double view_depth = plane.along / ((plane.normal[0] * way_x) + (plane.normal[1] * way_y) + plane.normal[2]);
    ground.depth.push_back(static_cast<float>(1. - (NEAR_PLANE / view_depth)));
    ground.normal.push_back({static_cast<float>(plane.normal[0]), static_cast<float>(plane.normal[1]), static_cast<float>(plane.normal[2]), 0.f});
    const float light = shaded(pixel % SIDE, pixel / SIDE) ? 0.f : 1.f;
    ground.diffuse.push_back({light, light, light, 1.f});
  }
  return ground;
}

// The tiles drawn by `shader` with what is bound; -7 where it draws nothing.
std::vector<Float4> DrawTiles(const Target& into, ID3D11PixelShader* shader) {
  constexpr Float4 MARK = {-7.f, -7.f, -7.f, -7.f};
  context->ClearRenderTargetView(into.view.Get(), MARK.data());
  context->OMSetRenderTargets(1, into.view.GetAddressOf(), nullptr);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(TILES * TILES * 6, 0);
  return Read<Float4>(into);
}

// A draw's own depth as its colour.
ID3D11PixelShader* OwnDepth() {
  static const auto shader = [] {
    constexpr std::string_view SOURCE = "float4 main(float4 position : SV_Position) : SV_Target0 { return position.z; }";
    ComPtr<ID3DBlob> compiled;
    Require(D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, compiled.GetAddressOf(), nullptr), "the depth's shader");
    return PixelShader({static_cast<const uint8_t*>(compiled->GetBufferPointer()), compiled->GetBufferSize()});
  }();
  return shader.Get();
}

// The game's program cut at `value` (CutAt), a leaf's without its lists and with LeafLight's output: its program has none.
ComPtr<ID3D11PixelShader> CutShader(const std::vector<uint8_t>& code, const fr::Row& row, const fr::Value& value) {
  std::vector<uint8_t> cut_code = CutAt(code, value);
  if (row.row_class == fr::RowClass::LEAF) {
    namespace dx = twattila::dxbc::internal;
    dx::OpenShader shader;
    if (!dx::Open(cut_code, dx::PIXEL_PROGRAM, &shader)) Stop("a leaf's cut");
    auto& tokens = shader.program.tokens;
    std::vector<uint32_t> kept(tokens.begin(), tokens.begin() + 2);
    for (size_t token = 2; token < tokens.size(); token += twattila::dxbc::Length(tokens, token)) {
      if ((tokens[token] & 0x7FF) >= 156 && (tokens[token] & 0x7FF) <= 158) continue;
      if (token == shader.first_instruction) kept.insert(kept.end(), {twattila::dxbc::OP_DCL_OUTPUT | (3u << 24), dx::MaskedOperand(dx::OPERAND_OUTPUT, 0xF), 0u});
      kept.insert(kept.end(), tokens.begin() + static_cast<std::ptrdiff_t>(token), tokens.begin() + static_cast<std::ptrdiff_t>(token + twattila::dxbc::Length(tokens, token)));
    }
    kept[1] = static_cast<uint32_t>(kept.size());
    tokens = std::move(kept);
    cut_code = dx::ReplaceChunks(cut_code, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, {{.name = "SV_Target", .component_type = dx::TYPE_FLOAT, .mask = 0xF}});
  }
  auto shader = PixelShader(cut_code);
  if (!shader) Stop(std::format("{:08X}: the program cut at {} was refused", row.hash, value.token));
  return shader;
}

int Borrowed(const char* programs, const Target& target) {
  UINT failed = 0;
  // (a) A coat on a shadow's edge: its light is the ground's, pixel by pixel. The plane fills the picture: its horizon lies above the first row
  // (78 degrees had it at row 40, and behind it there is no ground to borrow from).
  const double steep = 57. * std::numbers::pi / 180.;
  const Plane floor = {.normal = {0., std::sin(steep), -std::cos(steep)}, .along = -2. * std::cos(steep)};
  const auto edge = [](size_t x, size_t y) { return x > 40 + (y / 3); };
  BindGround(PlaneGround(floor, edge), 5, true);
  std::array<UINT, 2> coat_off = {};
  for (size_t away = 0; away < coat_off.size(); ++away) {
    const auto coat = Alone(target, floor, nullptr, (away != 0 ? -1.f : 1.f));
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) coat_off[away] += (coat[pixel][3] != 1.f || coat[pixel][0] != (edge(pixel % SIDE, pixel / SIDE) ? 0.f : 1.f)) ? 1 : 0;
  }
  // (b) A plate of one normal with the wall 10 m behind it, nearly edge-on in the upper rows: nothing fits. The wall is six times as far away, so no
  // place of it at a fifth of the plate's distance is so far aside that it lies in the plate's plane by RTX Remix's rule (30 m and 20 m had some).
  const Plane wall = {.normal = floor.normal, .along = -12. * std::cos(steep)};
  BindGround(PlaneGround(wall, edge), 5, true);
  const auto plate = Alone(target, floor);
  const auto plate_lit = std::ranges::count_if(plate, [](const Float4& pixel) { return pixel[3] != 0.f; });
  std::printf("%s a coat on a shadow's edge: %u pixels with other light than the ground's, %u with its normal away from the eye\n%s a plate 10 m before a wall: %lld pixels with the wall's light\n",
              (coat_off[0] + coat_off[1] == 0 ? "ok  " : "RED "), coat_off[0], coat_off[1], (plate_lit == 0 ? "ok  " : "RED "), static_cast<long long>(plate_lit));
  failed += (coat_off[0] + coat_off[1] != 0 ? 1 : 0) + (plate_lit != 0 ? 1 : 0);

  std::array<UINT, 3> run = {};
  UINT wrong = 0;
  std::map<std::string, double> worst;
  size_t later_finds = 0;
  size_t least_judged = PIXELS;
  for (const fr::Row& row : fr::ROWS) {
    if (row.row_class == fr::RowClass::SOLID) continue;
    const bool leaf = row.row_class == fr::RowClass::LEAF;
    std::ifstream file(std::format("{}/{:08X}.cso", programs, row.hash), std::ios::binary);
    const std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    fr::Row used = row;
    if (plant == 21) ++used.normal.reg;
    if (plant == 22) used.reflectance = row.roughness;
    const auto tokens = twattila::dxbc::Read(code).tokens;
    if (plant == 29) {
      for (size_t token = 2; token < row.albedo.token; token += twattila::dxbc::Length(tokens, token)) {
        if ((tokens[token] & 0x7FF) == twattila::dxbc::OP_ENDIF) used.albedo.token = static_cast<uint16_t>(token);
      }
    }
    if (std::ranges::any_of(std::array{used.normal, used.albedo, used.reflectance}, [&tokens](const fr::Value& value) { return InsideBranch(tokens, value.token); })) {
      ++wrong;
      std::printf("  %08X (%s) wrong: its record takes a value inside a branch\n", row.hash, (leaf ? "leaf" : "blended"));
      continue;
    }
    std::vector<uint8_t> ours = bl::AddBorrowedLight(code, used);
    std::vector<uint8_t> game_code = code;
    if (leaf) {
      if (!ours.empty()) ours = LeafLight(ours, code, row);
      game_code = LeafLight(code, code, row);
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    Require(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())), "a reflection");
    const auto vertex_shader = VertexShader(reflection.Get(), row);
    const auto game = PixelShader(game_code);
    const auto borrowing = PixelShader(ours);
    if (!vertex_shader || !game || !borrowing) {
      std::printf("  %08X not run: %s\n", row.hash, (!vertex_shader ? "an input" : (!game ? "the game's shader" : "our build")));
      continue;
    }
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    const auto draw = [&target](ID3D11PixelShader* shader) { return DrawTiles(target, shader); };
    const auto cut = [&](const fr::Value& value) { return DrawTiles(target, CutShader(code, row, value).Get()); };
    // The game's own pictures: with all its light, and less the sun, the cube, the environment, the fog.
    Bind(reflection.Get());
    const auto whole = draw(game.Get());
    D3D11_SHADER_INPUT_BIND_DESC lighting_at = {};
    Require(reflection->GetResourceBindingDescByName("lighting_VS_PS", &lighting_at), "its lighting");
    const auto lighting = BoundLighting(lighting_at.BindPoint);
    const auto own_depth = draw(OwnDepth());
    const auto normal = cut(row.normal);
    const auto albedo = cut(row.albedo);
    const auto reflectance = cut(row.reflectance);
    const auto seen_normal = Turned(normal);
    Ground same = {.depth = std::vector<float>(PIXELS), .normal = seen_normal, .diffuse = std::vector<Float4>(PIXELS, Float4{0.f, 0.f, 0.f, 1.f}), .shine = std::vector<Float4>(PIXELS)};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) same.depth[pixel] = own_depth[pixel][0];
    BindGround(same, 0, false);
    const auto not_asked = draw(borrowing.Get());
    // Just short of the 0.9 that a normal's likeness has to be above, whatever way it looks.
    Ground unlike = same;
    for (auto& way : unlike.normal) way = {way[0] * 0.89f, way[1] * 0.89f, way[2] * 0.89f, 0.f};
    BindGround(unlike, 0, true);
    const auto none_fits = draw(borrowing.Get());
    Bind(reflection.Get(), 0.f, false, false, false);
    const auto no_light = draw(game.Get());
    Bind(reflection.Get(), 0.f, false, true, false);
    const auto cube_light = draw(game.Get());
    Bind(reflection.Get(), 1.f, true, true, true);
    const auto in_fog = draw(game.Get());
    Bind(reflection.Get(), 1.f, true, false, true);
    const auto in_fog_no_cube = draw(game.Get());
    Bind(reflection.Get(), 1.f, false, true, true);
    const auto no_fog = draw(game.Get());
    // The borrowed light at its two ends, none and the cube's own, then any, without the fog and in it.
    BindGround(same, 0, true);
    const auto dark_end = draw(borrowing.Get());
    Ground lit = same;
    const double scale = (lighting[44] > 0.f ? 1.44 : 1.);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      std::array<double, 3> way = {normal[pixel][0], 4. * normal[pixel][1], normal[pixel][2]};
      const double squared = (way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]);
      for (size_t channel = 0; channel < 3; ++channel) {
        double light = 0.;
        for (size_t axis = 0; axis < 3; ++axis) light += way[axis] * way[axis] / squared * lighting[8 + (((axis * 2) + (way[axis] < 0. ? 1 : 0)) * 4) + channel];
        lit.diffuse[pixel][channel] = static_cast<float>(light * scale);
      }
    }
    BindGround(lit, 0, true);
    const auto cube_end = draw(borrowing.Get());
    Ground any = same;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      for (uint32_t channel = 0; channel < 3; ++channel) {
        any.diffuse[pixel][channel] = 2.f * Random(static_cast<uint32_t>(pixel * 8) + channel + 5u);
        any.shine[pixel][channel] = 2.f * Random(static_cast<uint32_t>(pixel * 8) + channel + 13u);
      }
    }
    BindGround(any, 0, true);
    const auto any_light = draw(borrowing.Get());
    Bind(reflection.Get(), 1.f, true, true, true);
    const auto any_in_fog = draw(borrowing.Get());
    // A ground beside the thing: each tile's a plane of its own, its normal the thing's there, off it by a tile's own way; each pixel's shine its number.
    Ground beside = same;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const size_t tile = (((pixel / SIDE) / TILE) * TILES) + ((pixel % SIDE) / TILE);
      const size_t middle = ((((tile / TILES) * TILE) + (TILE / 2)) * SIDE) + ((tile % TILES) * TILE) + (TILE / 2);
      constexpr std::array<double, 5> OFF = {0.0004, 0.004, 0.03, 0.2, 1.5};
      const auto way = [](size_t at) { return std::array<double, 3>{((((at % SIDE) + 0.5) / SIDE * 2.) - 1.) / FOCAL, (1. - (((at / SIDE) + 0.5) / SIDE * 2.)) / FOCAL, 1.}; };
      const auto facing = [&](size_t at) {
        const auto on = way(at);
        return (on[0] * seen_normal[middle][0]) + (on[1] * seen_normal[middle][1]) + (on[2] * seen_normal[middle][2]);
      };
      const double middle_depth = NEAR_PLANE / (1. - double{own_depth[middle][0]});
      const double view_depth = ((facing(middle) * middle_depth) + OFF[tile % OFF.size()]) / facing(pixel);
      beside.depth[pixel] = (view_depth > NEAR_PLANE * 1.01 && view_depth < 1e4 ? static_cast<float>(1. - (NEAR_PLANE / view_depth)) : 1.f);
      beside.normal[pixel] = seen_normal[middle];
      beside.diffuse[pixel] = {0.f, 0.f, 0.f, (tile % 7 == 3 ? 0.f : 1.f)};
      beside.shine[pixel] = {static_cast<float>((pixel % SIDE) + 1), static_cast<float>((pixel / SIDE) + 1), 0.f, 0.f};
    }
    // White noise under Ray Reconstruction; RTX Remix's blue one from either half of her masks, the second in another run of 64 frames.
    constexpr std::array<std::pair<uint32_t, NoiseKind>, 3> SEARCHES = {{{41, NoiseKind::WHITE}, {41, NoiseKind::BLUE}, {201, NoiseKind::BLUE}}};
    Bind(reflection.Get(), 0.f, false, false, false);
    std::array<std::vector<Float4>, SEARCHES.size()> chosen;
    for (size_t search = 0; search < SEARCHES.size(); ++search) {
      BindGround(beside, SEARCHES[search].first, true, SEARCHES[search].second);
      chosen[search] = draw(borrowing.Get());
    }

    const auto changed = [&whole](const std::vector<Float4>& picture) {
      size_t pixels = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) pixels += (std::memcmp(&whole[pixel], &picture[pixel], sizeof(Float4)) != 0 ? 1 : 0);
      return pixels;
    };
    const size_t changed_not_asked = changed(not_asked);
    const size_t changed_none_fits = changed(none_fits);
    std::map<std::string, double> apart;
    const auto note = [&apart](const char* name, double off, double most) { apart[name] = std::max(apart[name], std::isfinite(off) ? off / most : 1e9); };
    UINT pixels = 0;
    std::array<size_t, SEARCHES.size()> judged = {};
    size_t other_choice = 0;
    double brightest = 0.;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (whole[pixel][3] == -7.f) continue;
      const bool number = std::ranges::all_of(std::span(seen_normal[pixel]).first(3), [](float part) { return std::isfinite(part); })
                          && std::ranges::all_of(std::span(no_fog[pixel]).first(3), [](float part) { return std::isfinite(part); });
      if (!number) continue;
      ++pixels;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double none = no_light[pixel][channel];
        const double cube = cube_light[pixel][channel];
        const double colour = double{albedo[pixel][channel]} * (1. - double{reflectance[pixel][0]});
        const double wanted = none + (colour * any.diffuse[pixel][channel]) + any.shine[pixel][channel];
        note("no light", std::abs(dark_end[pixel][channel] - none), 1e-5 * std::max(1., std::abs(none)));
        note("the cube's light", std::abs(cube_end[pixel][channel] - cube), 1e-5 * std::max(1., std::abs(cube)));
        note("any light", std::abs(any_light[pixel][channel] - wanted), 1e-5 * std::max(1., std::abs(wanted)));
        brightest = std::max(brightest, cube - none);
        // What the fog lets through, by what it leaves of the cube's light.
        const double part = cube - none;
        if (leaf || part < 0.05) continue;
        const double share = (double{in_fog[pixel][channel]} - in_fog_no_cube[pixel][channel]) / part;
        const double fog_light = in_fog[pixel][channel] - (share * no_fog[pixel][channel]);
        note("any light in the fog", std::abs(any_in_fog[pixel][channel] - ((wanted * share) + fog_light)), 2e-4 * std::max(1., std::abs(wanted)));
      }
      for (size_t search = 0; search < SEARCHES.size(); ++search) {
        const Choice choice = Search(beside, pixel, own_depth[pixel][0], seen_normal[pixel], SEARCHES[search].first, SEARCHES[search].second);
        if (choice.close) continue;
        ++judged[search];
        const std::array<float, 2> want = {(choice.pixel < 0 ? 0.f : beside.shine[choice.pixel][0]), (choice.pixel < 0 ? 0.f : beside.shine[choice.pixel][1])};
        // The game's own picture there holds no light at all, so where none is found the two are 0 too.
        const auto& found = chosen[search][pixel];
        other_choice += (std::abs(found[0] - no_light[pixel][0] - want[0]) > 0.01f || std::abs(found[1] - no_light[pixel][1] - want[1]) > 0.01f) ? 1 : 0;
        later_finds += (choice.pixel >= 0 && choice.attempt > 0) ? 1 : 0;
      }
    }
    std::string line;
    for (const auto& [name, off] : apart) {
      worst[name] = std::max(worst[name], off);
      if (off > 1.) line += std::format(" {} {:.2f} x its bar;", name, off);
    }
    least_judged = std::min(least_judged, std::ranges::min(judged) * PIXELS / std::max(pixels, 1u));
    if (changed_not_asked != 0) line += std::format(" {} pixels are not the game's own though no light may be borrowed;", changed_not_asked);
    if (changed_none_fits != 0) line += std::format(" {} pixels are not the game's own though nothing fits;", changed_none_fits);
    if (other_choice != 0) line += std::format(" {} pixels borrow from another pixel than RTX Remix's search;", other_choice);
    if (pixels < 200) line += std::format(" {} pixels drawn;", pixels);
    if (brightest < 0.05) line += std::format(" the cube brings {:.3f} at most;", brightest);
    if (std::ranges::min(judged) * 5 < size_t{pixels} * 4) line += std::format(" only {} pixels judged;", std::ranges::min(judged));
    ++run[static_cast<size_t>(row.row_class)];
    if (!line.empty()) {
      ++wrong;
      std::printf("  %08X (%s) wrong:%s\n", row.hash, (leaf ? "leaf" : "blended"), line.c_str());
    }
  }
  for (const auto& [name, off] : worst) std::printf("worst %s: %.4f of its bar\n", name.c_str(), off);
  std::printf("rows: blended %u of 123, leaves %u of 40, wrong %u; %zu finds behind the first try; at least %.1f %% of a row's pixels judged\n", run[1], run[2], wrong, later_finds,
              static_cast<double>(least_judged) * 100. / PIXELS);
  const bool passed = failed == 0 && wrong == 0 && run[1] == 123 && run[2] == 40 && later_finds > 10000;
  std::printf("%s L6\n", (passed ? "PASS" : "FAIL"));
  return (passed ? 0 : 1);
}

// The draws of the half see-through things (borrowed_draws.hpp) by the module's own calls: its creation hook, its callback around the game's draw, and the
// ground's pass (borrowed_ground.hpp) that the frame's first of them runs. The ground lies at the thing's own place with its normal, white, in the
// sunlight up to a shadow's edge, and mirrors another colour at each pixel.
enum class Fault : uint8_t {
  NONE,
  SCALE_FIRST,
  NO_FADE,
  VIEW_LEFT,
  CONSTANTS_LEFT,
  SHADER_LEFT,
  MOTION_UNTOLD,
  VIEWS_EXCHANGED,
  FACES_UNTOLD,
  LAST_FRAMES_GROUND,
  NOISE_UNTOLD,
  LISTS_FROM_ZERO,
  OWN_SHADOW_UNTOLD,
  CONTEXT_NOT_ASKED,
  REFLECTION_UNTOLD,
  ALLOCATES
};
struct PlantedFault {
  Fault fault = Fault::NONE;
  size_t bar = 0;
  const char* name = nullptr;
};
constexpr std::array<PlantedFault, 15> FAULTS = {{
    {Fault::SCALE_FIRST, 1, "the hook behind the render scale's"},
    {Fault::NO_FADE, 1, "our build without the grass's fade"},
    {Fault::VIEW_LEFT, 2, "one of the lent views' places not put back"},
    {Fault::CONSTANTS_LEFT, 2, "the constants not put back"},
    {Fault::SHADER_LEFT, 2, "the shader not put back"},
    {Fault::MOTION_UNTOLD, 2, "not told that the bound shader is the motion's"},
    {Fault::VIEWS_EXCHANGED, 3, "the diffuse light's view and the shine's exchanged"},
    {Fault::FACES_UNTOLD, 3, "the drawn triangles' normals not handed over, where the picture has holes"},
    {Fault::LAST_FRAMES_GROUND, 3, "the last frame's light lent once more"},
    {Fault::NOISE_UNTOLD, 3, "not told that Ray Reconstruction cleans the picture"},
    {Fault::LISTS_FROM_ZERO, 4, "the lists bound again behind the pass with their number at 0"},
    {Fault::OWN_SHADOW_UNTOLD, 5, "not told that the game's own shadow stands"},
    {Fault::CONTEXT_NOT_ASKED, 5, "the context's kind not asked"},
    {Fault::REFLECTION_UNTOLD, 6, "not told that the reflection pass has drawn"},
    {Fault::ALLOCATES, 7, "a vector made at each draw"},
}};

struct DrawBars {
  std::array<size_t, 9> broken = {};
  std::array<std::string, 9> first = {};
  void Expect(bool holds, size_t bar, const std::string& what) {
    if (!holds && broken[bar]++ == 0) first[bar] = what;
  }
};

bg::Frame handed;
size_t host_calls = 0;
std::vector<uint64_t> kept_away;  // Fault::ALLOCATES
bg::Frame Hand() {
  ++host_calls;
  return handed;
}

size_t PlaceOf(const fr::Row& row) { return static_cast<size_t>(&row - fr::ROWS.data()); }
ComPtr<ID3D11PixelShader>& BuildOf(const fr::Row& row) { return bd::internal::runtime.builds[PlaceOf(row)]; }

std::vector<uint8_t> Program(const char* programs, const fr::Row& row) {
  std::ifstream file(std::format("{}/{:08X}.cso", programs, row.hash), std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The game creates `code`: the add-on's hooks in their order, each given what the one before left. Returns what the game's pipeline gets.
using Hook = bool (*)(reshade::api::device*, reshade::api::pipeline_layout, uint32_t, const reshade::api::pipeline_subobject*);
std::vector<uint8_t> Create(std::span<const uint8_t> code, std::initializer_list<Hook> hooks) {
  mock::Device game_device;
  game_device.native = device;
  reshade::api::shader_desc shader = {};
  shader.code = code.data();
  shader.code_size = code.size();
  const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &shader};
  for (const Hook hook : hooks) hook(&game_device, {0}, 1, &subobject);
  const std::span<const uint8_t> made(static_cast<const uint8_t*>(shader.code), shader.code_size);
  return {made.begin(), made.end()};
}

// How many instructions' operands read the constants at `slot`.
size_t ReadsOf(std::span<const uint8_t> code, uint32_t slot) {
  constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
  const auto tokens = twattila::dxbc::Read(code).tokens;
  size_t reads = 0;
  for (size_t at = 2; at < tokens.size() && twattila::dxbc::Length(tokens, at) != 0; at += twattila::dxbc::Length(tokens, at)) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode == twattila::dxbc::OP_CUSTOMDATA || twattila::view_share::internal::IsDeclaration(opcode, tokens[at])) continue;
    const size_t end = at + twattila::dxbc::Length(tokens, at);
    twattila::dxbc::Operand operand;
    for (size_t next = twattila::dxbc::internal::FirstOperand(tokens, at); next < end && twattila::dxbc::ParseOperand(tokens, next, end, &operand) != 0; next += operand.length) {
      reads += (operand.type == OPERAND_CONSTANT_BUFFER && operand.index[0] == slot) ? 1 : 0;
    }
  }
  return reads;
}

// D1.
void JudgeBuild(const fr::Row& row, const std::vector<uint8_t>& code, Fault fault, DrawBars* bars, std::array<size_t, 2>* patched) {
  const Hook scale = twattila::view_share::internal::OnCreatePipeline;
  const Hook fade = twattila::grass_fade::internal::OnCreatePipeline;
  BuildOf(row).Reset();
  const auto after_ours = Create(code, {bd::internal::OnCreatePipeline});
  bars->Expect(after_ours == code, 1, std::format("{:08X}: the hook changed the game's bytes", row.hash));
  BuildOf(row).Reset();
  const auto game = (fault == Fault::SCALE_FIRST ? Create(code, {scale, fade, bd::internal::OnCreatePipeline}) : Create(code, {bd::internal::OnCreatePipeline, scale, fade}));
  bars->Expect(BuildOf(row) != nullptr, 1, std::format("{:08X}: no build of ours", row.hash));
  bars->Expect(game == Create(code, {scale, fade}), 1, std::format("{:08X}: the game's own shader is another with our hook", row.hash));
  bars->Expect(!InsideBranch(twattila::dxbc::Read(code).tokens, row.ambient), 1, std::format("{:08X}: the search stands inside a branch", row.hash));
  auto& grass = twattila::grass_fade::internal::runtime.hashes;
  const auto all_grass = grass;
  if (fault == Fault::NO_FADE) grass = {};
  const std::vector<uint8_t> ours = bd::internal::BorrowingProgram(code, row);
  grass = all_grass;
  const size_t search_reads = ReadsOf(bl::AddBorrowedLight(code, row), bl::CONSTANTS_SLOT);
  const std::array<uint32_t, 2> slots = {twattila::view_share::internal::SLOT, twattila::grass_fade::SLOT};
  for (size_t part = 0; part < slots.size(); ++part) {
    const size_t wanted = ReadsOf(game, slots[part]);
    (*patched)[part] += (wanted != 0 ? 1 : 0);
    bars->Expect(ReadsOf(ours, slots[part]) == wanted, 1, std::format("{:08X}: our build reads b{} at {} places, the game's shader at {}", row.hash, slots[part], ReadsOf(ours, slots[part]), wanted));
  }
  bars->Expect(search_reads == ReadsOf(__borrowed_light, bl::CONSTANTS_SLOT) && ReadsOf(ours, bl::CONSTANTS_SLOT) == search_reads && ReadsOf(code, bl::CONSTANTS_SLOT) == 0, 1,
               std::format("{:08X}: b{} is not the search's alone", row.hash, bl::CONSTANTS_SLOT));
}

// All that a draw or a dispatch on `on` finds bound, by its address: first the pixel stage's views, constants and shader.
constexpr size_t FIRST_CONSTANTS = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
constexpr size_t BOUND_SHADER = FIRST_CONSTANTS + D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
std::vector<uint64_t> Bound(ID3D11DeviceContext* on) {
  std::vector<uint64_t> bound;
  const auto take = [&bound](const auto& slots) {
    for (const auto* object : slots) bound.push_back(reinterpret_cast<uint64_t>(object));
  };
  const auto take_one = [&bound](const auto& object) { bound.push_back(reinterpret_cast<uint64_t>(object.Get())); };
  using Views = twattila::BoundSlots<ID3D11ShaderResourceView, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT>;
  using Buffers = twattila::BoundSlots<ID3D11Buffer, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT>;
  using Samplers = twattila::BoundSlots<ID3D11SamplerState, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT>;
  {
    Views views;
    Buffers buffers;
    Samplers samplers;
    ComPtr<ID3D11PixelShader> shader;
    on->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    on->PSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    on->PSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    on->PSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    take(views);
    take(buffers);
    take_one(shader);
    take(samplers);
  }
  {
    Views views;
    Buffers buffers;
    Samplers samplers;
    twattila::BoundSlots<ID3D11UnorderedAccessView, D3D11_PS_CS_UAV_REGISTER_COUNT> writes;
    ComPtr<ID3D11ComputeShader> shader;
    on->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    on->CSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    on->CSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    on->CSGetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data());
    on->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    take(views);
    take(buffers);
    take(samplers);
    take(writes);
    take_one(shader);
  }
  Views views;
  Buffers buffers;
  twattila::BoundSlots<ID3D11RenderTargetView, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  twattila::BoundSlots<ID3D11UnorderedAccessView, D3D11_PS_CS_UAV_REGISTER_COUNT> writes;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Predicate> predicate;
  std::array<float, 4> factor = {};
  std::array<UINT, 3> numbers = {};
  BOOL value = FALSE;
  D3D11_PRIMITIVE_TOPOLOGY topology = {};
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  on->VSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  on->VSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  on->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
  on->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
  on->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.GetAddressOf());
  on->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(writes.size()), writes.data());
  on->OMGetBlendState(blend.GetAddressOf(), factor.data(), &numbers[0]);
  on->OMGetDepthStencilState(depth_state.GetAddressOf(), &numbers[1]);
  on->RSGetState(rasterizer.GetAddressOf());
  on->RSGetViewports(&viewports, &viewport);
  on->IAGetInputLayout(layout.GetAddressOf());
  on->IAGetPrimitiveTopology(&topology);
  on->GetPredication(predicate.GetAddressOf(), &value);
  take(views);
  take(buffers);
  take(targets);
  take(writes);
  take_one(vertex_shader);
  take_one(geometry_shader);
  take_one(depth);
  take_one(blend);
  take_one(depth_state);
  take_one(rasterizer);
  take_one(layout);
  take_one(predicate);
  numbers[2] = topology;
  bound.insert(bound.end(), numbers.begin(), numbers.end());
  for (const float part : {factor[0], factor[1], factor[2], factor[3], viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height, viewport.MinDepth, viewport.MaxDepth}) bound.push_back(std::bit_cast<uint32_t>(part));
  bound.push_back(static_cast<uint64_t>(value));
  return bound;
}

// The add-on's callback around a draw on `on`, whose bound pixel shader stands for the game's `game_shader`. False: it leaves the draw to the game.
using Command = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments>;
template <typename Between>
bool Through(ID3D11DeviceContext* on, const fr::Row& row, ID3D11PixelShader* game_shader, const Between& between) {
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList list;
  list.owner = &game_device;
  list.native = on;
  Command command = {.cmd_list = &list, .arguments = {.vertex_count = TILES * TILES * 6, .instance_count = 1}, .callback_data = &row,
                     .matched_stage_state = renodx::utils::shader::StageState{.stage = reshade::api::pipeline_stage::pixel_shader, .applied_stage = reshade::api::pipeline_stage::pixel_shader,
                                                                              .pipeline = {reinterpret_cast<uint64_t>(game_shader)}}};
  const auto result = bd::OnBorrowingDraw.template operator()<fr::Row>(command);
  between();
  if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
  return result.finalize_callback != nullptr;
}

// The ground under a thing: the game's G-buffer and what the rays bring.
struct FlatGround {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;  // normal, colour, constants, depth
  ComPtr<ID3D11ShaderResourceView> places;
  ComPtr<ID3D11ShaderResourceView> faces;  // the drawn triangles' own normals; null: none, the places tell the side
  ComPtr<ID3D11ShaderResourceView> sun;
  ComPtr<ID3D11ShaderResourceView> reflection;
  std::vector<bool> lends;
  std::vector<bool> sunny;  // looks to the sun, which stands where most of the ground does
};
// `sides`: each pixel's drawn triangle's normal towards the eye; empty: the ground has none.
FlatGround MakeFlatGround(const std::vector<Float4>& normal, const std::vector<Float4>& own_depth, const std::vector<std::array<double, 3>>& sides) {
  FlatGround ground;
  // So much towards that side that the G-buffer's 8 bits (0.007 at most) can not lay a normal that Turned let pass (0.005) on the other one.
  constexpr double LEAN = 0.01;
  std::vector<uint32_t> faces;
  std::vector<std::array<uint8_t, 4>> normals;
  std::vector<uint32_t> depth_stencil;
  std::vector<Float4> places;
  std::vector<Float4> mirrored;
  std::array<double, 3> to_sun = {};
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const bool drawn = own_depth[pixel][0] > 0.f && std::ranges::all_of(std::span(normal[pixel]).first(3), [](float part) { return std::isfinite(part) && std::abs(part) <= 1.01f; });
    const auto byte = [&](size_t part) { return static_cast<uint8_t>(std::lround(std::clamp(((drawn ? normal[pixel][part] + (sides.empty() ? 0.f : static_cast<float>(LEAN * sides[pixel][part])) : 0.6f) * 0.5f) + 0.5f, 0.f, 1.f) * 255.f)); };
    normals.push_back({byte(0), byte(1), byte(2), 128});
    const uint32_t depth = (drawn ? static_cast<uint32_t>(std::lround(double{own_depth[pixel][0]} * 16777215.)) : 0xFFFFFFu);
    depth_stencil.push_back((1u << 24) | depth);  // the standard model
    const double view_depth = NEAR_PLANE / (1. - (depth / 16777215.));
    const std::array<double, 2> way = {((((pixel % SIDE) + 0.5) / SIDE * 2.) - 1.) / FOCAL, (1. - (((pixel / SIDE) + 0.5) / SIDE * 2.)) / FOCAL};
    places.push_back(drawn ? Float4{static_cast<float>(way[0] * view_depth), static_cast<float>(way[1] * view_depth), static_cast<float>(view_depth), static_cast<float>(std::hypot(way[0], way[1], 1.) * view_depth)} : Float4{});
    mirrored.push_back({Random(static_cast<uint32_t>(pixel * 4) + 3u), Random(static_cast<uint32_t>(pixel * 4) + 4u), Random(static_cast<uint32_t>(pixel * 4) + 5u), 2.f});  // the material is in it
    faces.push_back(drawn && !sides.empty() ? tw_test::PackForwardOctahedron(sides[pixel]) : 0u);
    ground.lends.push_back(drawn);
    for (size_t axis = 0; drawn && axis < to_sun.size(); ++axis) to_sun[axis] += normal[pixel][axis];
  }
  const double sum = std::hypot(to_sun[0], to_sun[1], to_sun[2]);
  std::ranges::for_each(to_sun, [sum](double& part) { part /= sum; });
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    ground.sunny.push_back(ground.lends[pixel] && (normal[pixel][0] * to_sun[0]) + (normal[pixel][1] * to_sun[1]) + (normal[pixel][2] * to_sun[2]) > 0.05);
  }
  constexpr std::array<uint8_t, 4> WHITE = {255, 255, 255, 0};
  ground.gbuffer[0] = Texture<std::array<uint8_t, 4>>(DXGI_FORMAT_R8G8B8A8_UNORM, SIDE, SIDE, normals);
  ground.gbuffer[1] = Texture<std::array<uint8_t, 4>>(DXGI_FORMAT_R8G8B8A8_UNORM, SIDE, SIDE, std::vector(PIXELS, WHITE));
  ground.gbuffer[2] = Texture<std::array<uint8_t, 4>>(DXGI_FORMAT_R8G8B8A8_UNORM, SIDE, SIDE, std::vector(PIXELS, std::array<uint8_t, 4>{}));
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = depth_stencil.data(), .SysMemPitch = SIDE * sizeof(uint32_t)};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11Texture2D> depth_texture;
  Require(device->CreateTexture2D(&desc, &data, depth_texture.GetAddressOf()), "the ground's depth");
  Require(device->CreateShaderResourceView(depth_texture.Get(), &VIEW, ground.gbuffer[3].GetAddressOf()), "its view");
  ground.places = Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, places);
  if (!sides.empty()) ground.faces = Texture<uint32_t>(DXGI_FORMAT_R32_UINT, SIDE, SIDE, faces);
  ground.reflection = Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, SIDE, SIDE, mirrored);
  // rt_sun.cs_5_0.hlsl's texels: the way to the sun, its colour, the ambient cube's six.
  std::array<Float4, 16> sun = {};
  sun[0] = {static_cast<float>(to_sun[0]), static_cast<float>(to_sun[1]), static_cast<float>(to_sun[2]), 1.f};
  sun[2] = {3.6f, 3.f, 2.4f, 0.004f};
  constexpr std::array<float, 6> SHARES = {1.f, 1.44f, 0.6f, 1.f, 1.f, 1.f};
  for (size_t side = 0; side < SHARES.size(); ++side) sun[3 + side] = {0.2f, 0.25f, 0.3f, SHARES[side]};
  ground.sun = Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 1, sun);
  return ground;
}

// A shadow's edge across the picture, drawn as t49 has it: 1 in the shadow.
bool InShadow(size_t pixel) { return pixel % SIDE > 40 + ((pixel / SIDE) / 3); }
enum class Shadow : uint8_t { EDGE, NOWHERE, EVERYWHERE };

// A frame's start up to behind the ground's sun draw, and what the add-on's other modules know of it.
void SunDrawOf(const FlatGround& ground, Shadow shadow) {
  static std::map<Shadow, ComPtr<ID3D11ShaderResourceView>> visibilities;
  auto& visibility = visibilities[shadow];
  if (!visibility) {
    std::vector<float> texels;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) texels.push_back((shadow == Shadow::EVERYWHERE || (shadow == Shadow::EDGE && InShadow(pixel))) ? 1.f : 0.f);
    visibility = Texture<float>(DXGI_FORMAT_R32_FLOAT, SIDE, SIDE, texels);
  }
  static const auto open = Texture<float>(DXGI_FORMAT_R32_FLOAT, 1, 1, std::array{1.f});
  twattila::material_id::Update();
  context->OMSetRenderTargets(0, nullptr, nullptr);
  constexpr twattila::light_bounce::SunDraw SUN = {.shader_hash = 0xC64DB947, .standard = true, .ao_slot = 4};
  const std::array<ID3D11ShaderResourceView*, 6> views = {ground.gbuffer[0].Get(), ground.gbuffer[1].Get(), ground.gbuffer[2].Get(), ground.gbuffer[3].Get(), open.Get(), nullptr};
  const std::array<ID3D11ShaderResourceView*, 3> ours = {visibility.Get(), nullptr, nullptr};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetShaderResources(twattila::screen_space_shadows::internal::MASK_SLOT, static_cast<UINT>(ours.size()), ours.data());
  // Its lighting with the environment's number at 0: the game's reflection pass brings that (what comes without it: tw_borrowed_ground B1).
  static const auto lighting = MakeBuffer(std::array<float, 48>{}, D3D11_BIND_CONSTANT_BUFFER);
  context->PSSetConstantBuffers(SUN.lighting_slot, 1, lighting.GetAddressOf());
  bg::internal::KeepGround(context.Get(), SUN);
  handed = {.sun_from_rays = true, .view_size = {SIDE, SIDE}, .places = ground.places.Get(), .faces = ground.faces.Get(), .sun = ground.sun.Get(), .reflection = ground.reflection.Get(), .reflection_whole = true};
  // (ndc.xy, depth - 1, 1) to (the place from the eye, 1) / view depth, rows.
  handed.clip_to_eye = {1.f / FOCAL, 0.f, 0.f, 0.f, 0.f, 1.f / FOCAL, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, -1.f / NEAR_PLANE, 0.f};
}

template <typename T>
std::vector<T> ReadView(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  Target target;
  Require(resource.As(&target.texture), "a view's texture");
  D3D11_TEXTURE2D_DESC desc = {};
  target.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Require(device->CreateTexture2D(&desc, nullptr, target.staging.GetAddressOf()), "a texture to read");
  return Read<T>(target);
}

// One thing before the ground, ready to be drawn: its shaders, its own pictures, what else the game has bound.
struct Thing {
  const fr::Row* row = nullptr;
  std::vector<uint8_t> code;  // the game's, whole
  ComPtr<ID3D11ShaderReflection> reflection;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> game;  // a leaf's: LeafLight's
  std::vector<Float4> normal;
  FlatGround ground;
};
Thing MakeThing(const fr::Row& row, const std::vector<uint8_t>& code, const Target& target) {
  Thing thing = {.row = &row, .code = code};
  Require(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(thing.reflection.GetAddressOf())), "a reflection");
  thing.vertex_shader = VertexShader(thing.reflection.Get(), row);
  thing.game = PixelShader(row.row_class == fr::RowClass::LEAF ? LeafLight(code, code, row) : code);
  if (!thing.vertex_shader || !thing.game) Stop(std::format("{:08X}: its shaders", row.hash));
  context->VSSetShader(thing.vertex_shader.Get(), nullptr, 0);
  Bind(thing.reflection.Get());
  thing.normal = DrawTiles(target, CutShader(code, row, row.normal).Get());
  std::vector<std::array<double, 3>> sides;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const Plane plane = TilePlane(static_cast<UINT>((((pixel / SIDE) / TILE) * TILES) + ((pixel % SIDE) / TILE)));
    const double turn = (plane.along > 0. ? -1. : 1.);
    sides.push_back({plane.normal[0] * turn, plane.normal[1] * turn, plane.normal[2] * turn});
  }
  thing.ground = MakeFlatGround(Turned(thing.normal), DrawTiles(target, OwnDepth()), sides);
  return thing;
}
// The state at the thing's draw: the game's bindings, without the light that no ground lends, and others' at the places we take.
void BindThing(const Thing& thing, const Target& target) {
  static const auto other = MakeBuffer(std::array<float, 32>{}, D3D11_BIND_CONSTANT_BUFFER);
  constexpr Float4 MARK = {-7.f, -7.f, -7.f, -7.f};
  context->VSSetShader(thing.vertex_shader.Get(), nullptr, 0);
  Bind(thing.reflection.Get(), 0.f, false, false, false);
  for (UINT view = 0; view < bl::VIEWS; ++view) context->PSSetShaderResources(bl::VIEWS_SLOT + view, 1, Noise(D3D_SRV_DIMENSION_TEXTURE2D).GetAddressOf());
  context->PSSetConstantBuffers(bl::CONSTANTS_SLOT, 1, other.GetAddressOf());
  context->ClearRenderTargetView(target.view.Get(), MARK.data());
  context->OMSetRenderTargets(1, target.view.GetAddressOf(), nullptr);
  context->PSSetShader(thing.game.Get(), nullptr, 0);
}

// D3's coat 1 cm above the ground: the light of the pixel that the search worked out here finds on the lent pictures.
void JudgeCoat(const Target& target, Fault fault, DrawBars* bars) {
  static const Target shine_target = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const double steep = std::numbers::pi / 6.;
  const Plane floor = {.normal = {0., std::sin(steep), -std::cos(steep)}, .along = -2. * std::cos(steep)};
  const Plane coat = {.normal = floor.normal, .along = floor.along + 0.01};
  const auto depths = [](const Plane& plane) { return PlaneGround(plane, [](size_t, size_t) { return false; }).depth; };
  std::vector<Float4> floor_depth;
  std::ranges::transform(depths(floor), std::back_inserter(floor_depth), [](float depth) { return Float4{depth}; });
  const Float4 normal = {static_cast<float>(floor.normal[0]), static_cast<float>(floor.normal[1]), static_cast<float>(floor.normal[2]), 0.f};
  const FlatGround ground = MakeFlatGround(std::vector(PIXELS, normal), floor_depth, {});
  const auto coat_depth = depths(coat);
  for (const bool cleaned : {true, false}) {
    const std::string name = std::format("a coat 1 cm above the ground {} Ray Reconstruction", (cleaned ? "under" : "without"));
    bg::OnPresent();
    SunDrawOf(ground, Shadow::EDGE);
    handed.ray_reconstruction = cleaned && fault != Fault::NOISE_UNTOLD;
    const bg::Loan loan = bg::Lend(context.Get());
    bars->Expect(loan.constants != nullptr, 3, name + ": nothing was lent");
    if (loan.constants == nullptr) return;
    Ground lent = {.depth = ReadView<float>(loan.views[0])};
    const auto normals = ReadView<std::array<int8_t, 4>>(loan.views[1]);
    const auto diffuse = ReadView<Half4>(loan.views[2]);
    const auto shine = ReadView<Half4>(loan.views[3]);
    const auto whole = [](const Half4& half) {
      Float4 value = {};
      std::ranges::transform(half, value.begin(), [](uint16_t part) { return DirectX::PackedVector::XMConvertHalfToFloat(part); });
      return value;
    };
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      lent.normal.push_back({normals[pixel][0] / 127.f, normals[pixel][1] / 127.f, normals[pixel][2] / 127.f, 0.f});
      lent.diffuse.push_back(whole(diffuse[pixel]));
      lent.shine.push_back(whole(shine[pixel]));
    }
    context->PSSetShaderResources(bl::VIEWS_SLOT, static_cast<UINT>(loan.views.size()), loan.views.data());
    context->PSSetConstantBuffers(bl::CONSTANTS_SLOT, 1, &loan.constants);
    const auto got = Alone(target, coat, &shine_target);
    const auto got_shine = Read<Float4>(shine_target);
    size_t judged = 0;
    size_t finds = 0;
    size_t own = 0;
    size_t wrong = 0;
    size_t other_light = 0;
    double away = 0.;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const Choice choice = Search(lent, pixel, coat_depth[pixel], normal, static_cast<uint32_t>(bg::internal::frame_number), (cleaned ? NoiseKind::WHITE : NoiseKind::BLUE));
      if (choice.close) continue;
      ++judged;
      if (choice.pixel < 0) {
        wrong += (got[pixel][3] != 0.f ? 1 : 0);
        continue;
      }
      ++finds;
      const auto from = static_cast<size_t>(choice.pixel);
      own += (from == pixel ? 1 : 0);
      const auto same = [](const Float4& a, const Float4& b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; };
      wrong += (got[pixel][3] == 1.f && same(got[pixel], lent.diffuse[from]) && same(got_shine[pixel], lent.shine[from]) ? 0 : 1);
      other_light += (InShadow(pixel) != InShadow(from) ? 1 : 0);
      away += std::hypot(static_cast<double>(pixel % SIDE) - static_cast<double>(from % SIDE), static_cast<double>(pixel / SIDE) - static_cast<double>(from / SIDE));
    }
    if (fault == Fault::NONE) {
      std::printf("%s: %.1f %% of its pixels find a lender, %.1f pixels away on average, %.1f %% of them on the other side of the shadow's edge\n", name.c_str(),
                  static_cast<double>(finds) * 100. / static_cast<double>(judged), away / static_cast<double>(finds), static_cast<double>(other_light) * 100. / static_cast<double>(finds));
    }
    bars->Expect(wrong == 0, 3, std::format("{}: {} of {} pixels have another light than the search's", name, wrong, judged));
    bars->Expect(judged * 10 > PIXELS * 9 && finds * 10 >= judged * 8 && own == 0, 3, std::format("{}: {} pixels judged, {} find a lender, {} their own", name, judged, finds, own));
  }
}

// D2 and D3.
void JudgeDraw(const Thing& thing, const Target& target, Fault fault, DrawBars* bars) {
  const fr::Row& row = *thing.row;
  const bool leaf = row.row_class == fr::RowClass::LEAF;
  const std::string name = std::format("{:08X} ({})", row.hash, (leaf ? "leaf" : "blended"));
  if (leaf) {
    BuildOf(row) = PixelShader(LeafLight(bl::AddBorrowedLight(thing.code, row), thing.code, row));  // its light as a colour
  } else {
    BuildOf(row).Reset();
    Create(thing.code, {bd::internal::OnCreatePipeline});
  }
  const auto picture = [&](Shadow shadow) {
    if (fault != Fault::LAST_FRAMES_GROUND) bg::OnPresent();
    SunDrawOf(thing.ground, shadow);
    if (fault == Fault::FACES_UNTOLD) handed.faces = nullptr;
    BindThing(thing, target);
    const auto before = Bound(context.Get());
    std::vector<uint64_t> during;
    const bool lent = Through(context.Get(), row, thing.game.Get(), [&] {
      during = Bound(context.Get());
      if (fault == Fault::VIEWS_EXCHANGED) {
        const std::array<ID3D11ShaderResourceView*, 2> exchanged = {bg::internal::loan.views[3], bg::internal::loan.views[2]};
        context->PSSetShaderResources(bl::VIEWS_SLOT + 2, 2, exchanged.data());
      }
      context->Draw(TILES * TILES * 6, 0);
      if (fault == Fault::VIEW_LEFT) bd::internal::kept.views[2].Reset();
      if (fault == Fault::CONSTANTS_LEFT) bd::internal::kept.constants.Reset();
      if (fault == Fault::SHADER_LEFT) bd::internal::kept.shader = BuildOf(row);
    });
    const auto after = Bound(context.Get());
    bars->Expect(lent, 2, name + ": nothing was lent");
    bars->Expect(before == after, 2, name + ": a binding of the game's is not back");
    std::vector<uint64_t> wanted = before;
    std::ranges::transform(bg::internal::loan.views, wanted.begin() + bl::VIEWS_SLOT, [](const auto* view) { return reinterpret_cast<uint64_t>(view); });
    wanted[FIRST_CONSTANTS + bl::CONSTANTS_SLOT] = reinterpret_cast<uint64_t>(bg::internal::loan.constants);
    wanted[BOUND_SHADER] = reinterpret_cast<uint64_t>(BuildOf(row).Get());
    bars->Expect(during == wanted, 2, name + ": the draw has another binding than our build and the lent ones");
    return Read<Float4>(target);
  };
  const auto lit = picture(Shadow::NOWHERE);
  const auto shaded = picture(Shadow::EVERYWHERE);
  const auto edge = picture(Shadow::EDGE);
  if (bg::internal::loan.constants == nullptr) return;
  const auto diffuse = ReadView<Half4>(bg::internal::loan.views[2]);
  const auto shine = ReadView<Half4>(bg::internal::loan.views[3]);
  BindThing(thing, target);
  const auto none = DrawTiles(target, thing.game.Get());
  const auto albedo = DrawTiles(target, CutShader(thing.code, row, row.albedo).Get());
  const auto reflectance = DrawTiles(target, CutShader(thing.code, row, row.reflectance).Get());
  size_t drawn = 0;
  size_t sunny = 0;
  size_t seen = 0;
  size_t off_edge = 0;
  size_t off_light = 0;
  double worst = 0.;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    if (none[pixel][3] == -7.f || !thing.ground.lends[pixel]) continue;
    ++drawn;
    sunny += (thing.ground.sunny[pixel] ? 1 : 0);
    const auto& side = (InShadow(pixel) ? shaded : lit)[pixel];
    seen += (std::memcmp(&lit[pixel], &shaded[pixel], sizeof(Float4)) != 0 ? 1 : 0);
    off_edge += (std::memcmp(&edge[pixel], &side, sizeof(Float4)) != 0 ? 1 : 0);
    double off = 0.;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double light = DirectX::PackedVector::XMConvertHalfToFloat(diffuse[pixel][channel]);
      const double wanted = none[pixel][channel] + (double{albedo[pixel][channel]} * (1. - double{reflectance[pixel][0]}) * light) + DirectX::PackedVector::XMConvertHalfToFloat(shine[pixel][channel]);
      off = std::max(off, std::abs(edge[pixel][channel] - wanted) / (1e-5 * std::max(1., std::abs(wanted))));
    }
    off_light += (off <= 1. ? 0 : 1);
    worst = std::max(worst, off);
  }
  bars->Expect(drawn >= 200 && sunny * 2 > drawn && seen * 10 > sunny * 9, 3, std::format("{}: {} pixels drawn, {} on ground that looks to the sun, the shadow shows on {}", name, drawn, sunny, seen));
  bars->Expect(off_edge == 0, 3, std::format("{}: {} of {} pixels beside the ground's edge", name, off_edge, drawn));
  bars->Expect(worst <= 1., 3, std::format("{}: the light is {:.1f} x the bar off the lent one, {} of {} pixels are off", name, worst, off_light, drawn));
  if (leaf) return;

  // The motion's own shader bound for the draw (object_motion.hpp): put back as it was, and left alone where the draw writes its motion.
  const auto motion = PixelShader(thing.code);
  for (const D3D11_DEPTH_STENCIL_DESC desc : {D3D11_DEPTH_STENCIL_DESC{.DepthEnable = TRUE, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL},
                                              D3D11_DEPTH_STENCIL_DESC{.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL},
                                              D3D11_DEPTH_STENCIL_DESC{.DepthEnable = TRUE, .DepthFunc = D3D11_COMPARISON_EQUAL}}) {
    const bool behind = desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO && desc.DepthFunc != D3D11_COMPARISON_EQUAL;
    ComPtr<ID3D11DepthStencilState> state;
    Require(device->CreateDepthStencilState(&desc, state.GetAddressOf()), "a depth state");
    BindThing(thing, target);
    context->OMSetDepthStencilState(state.Get(), 0);
    context->PSSetShader(motion.Get(), nullptr, 0);
    const auto before = Bound(context.Get());
    const bool lent = Through(context.Get(), row, (fault == Fault::MOTION_UNTOLD ? motion : thing.game).Get(), [] {});
    bars->Expect(lent == behind && before == Bound(context.Get()), 2, name + ": the motion's shader is not treated as it should be");
    context->OMSetDepthStencilState(nullptr, 0);
  }
}

// D4: a leaf's own program and its lists of nodes, drawn as the frame's first that asks.
struct Lists {
  uint32_t number = 0;
  std::array<std::vector<uint32_t>, 2> parts;  // the nodes' packed light, their alpha and depth, in order of size
};
void JudgeLists(const Thing& thing, const Target& target, Fault fault, DrawBars* bars) {
  constexpr UINT FIRST = 1000;
  constexpr UINT NODES = (8 * SIDE * SIDE) + FIRST;
  constexpr UINT NODE = 3 * sizeof(uint32_t);
  const fr::Row& row = *thing.row;
  const auto game = PixelShader(thing.code);
  if (!game) Stop(std::format("{:08X}: a leaf's whole program was refused", row.hash));
  BuildOf(row).Reset();
  Create(thing.code, {bd::internal::OnCreatePipeline});
  const auto run = [&](bool ours) {
    const D3D11_BUFFER_DESC heads = {.ByteWidth = SIDE * SIDE * sizeof(uint32_t), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_BUFFER_DESC nodes = {.ByteWidth = NODES * NODE, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = NODE};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC heads_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = SIDE * SIDE, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC nodes_view = {.ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = NODES, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
    std::array<ComPtr<ID3D11Buffer>, 2> buffers;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 2> views;
    Require(device->CreateBuffer(&heads, nullptr, buffers[0].GetAddressOf()), "the lists' heads");
    Require(device->CreateBuffer(&nodes, nullptr, buffers[1].GetAddressOf()), "the lists' nodes");
    Require(device->CreateUnorderedAccessView(buffers[0].Get(), &heads_view, views[0].GetAddressOf()), "the heads' view");
    Require(device->CreateUnorderedAccessView(buffers[1].Get(), &nodes_view, views[1].GetAddressOf()), "the nodes' view");
    bg::OnPresent();
    SunDrawOf(thing.ground, Shadow::EDGE);
    BindThing(thing, target);
    context->PSSetShader(game.Get(), nullptr, 0);
    const auto bind_lists = [&](UINT number) {
      const std::array<UINT, 2> numbers = {0, number};
      context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, 2, views[0].GetAddressOf(), numbers.data());
    };
    bind_lists(FIRST);
    if (ours) {
      const auto before = Bound(context.Get());
      const bool lent = Through(context.Get(), row, game.Get(), [&] {
        if (fault == Fault::LISTS_FROM_ZERO) bind_lists(0);
        context->Draw(TILES * TILES * 6, 0);
      });
      bars->Expect(lent && before == Bound(context.Get()), 4, std::format("{:08X}: nothing lent, or the lists are not back", row.hash));
    } else {
      context->Draw(TILES * TILES * 6, 0);
    }
    const auto read = [&](ID3D11Buffer* buffer) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Buffer> copy;
      Require(device->CreateBuffer(&desc, nullptr, copy.GetAddressOf()), "a buffer to read");
      context->CopyResource(copy.Get(), buffer);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Require(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a buffer's bytes");
      std::vector<uint32_t> values(desc.ByteWidth / sizeof(uint32_t));
      std::memcpy(values.data(), mapped.pData, desc.ByteWidth);
      context->Unmap(copy.Get(), 0);
      return values;
    };
    const D3D11_BUFFER_DESC count_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> count;
    Require(device->CreateBuffer(&count_desc, nullptr, count.GetAddressOf()), "a count");
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CopyStructureCount(count.Get(), 0, views[1].Get());
    Lists lists = {.number = read(count.Get())[0]};
    const auto values = read(buffers[1].Get());
    for (size_t node = FIRST; node < std::min(lists.number, NODES); ++node) {
      for (size_t part = 0; part < lists.parts.size(); ++part) lists.parts[part].push_back(values[(node * 3) + part]);
    }
    std::ranges::for_each(lists.parts, [](auto& part) { std::ranges::sort(part); });
    return lists;
  };
  const Lists games = run(false);
  const Lists ours = run(true);
  bars->Expect(games.number > FIRST + 200 && ours.number == games.number, 4, std::format("{:08X}: the lists end at {}, the game's at {}", row.hash, ours.number, games.number));
  bars->Expect(ours.parts[1] == games.parts[1], 4, std::format("{:08X}: other alphas or depths in the lists than the game's", row.hash));
  bars->Expect(ours.parts[0] != games.parts[0], 4, std::format("{:08X}: no borrowed light in the lists", row.hash));
}

// D5: the game's own draw, whatever stands in the way of a loan.
void JudgeNothing(const Thing& thing, const Target& target, Fault fault, DrawBars* bars) {
  const fr::Row& row = *thing.row;
  if (row.row_class == fr::RowClass::LEAF) {
    BuildOf(row) = PixelShader(LeafLight(bl::AddBorrowedLight(thing.code, row), thing.code, row));
  } else {
    BuildOf(row).Reset();
    Create(thing.code, {bd::internal::OnCreatePipeline});
  }
  constexpr D3D11_VIEWPORT WHOLE = {.Width = SIDE, .Height = SIDE, .MaxDepth = 1.f};
  constexpr D3D11_VIEWPORT HALF = {.Width = SIDE / 2, .Height = SIDE / 2, .MaxDepth = 1.f};
  BindThing(thing, target);
  const auto whole = DrawTiles(target, thing.game.Get());
  context->RSSetViewports(1, &HALF);
  const auto half = DrawTiles(target, thing.game.Get());
  context->RSSetViewports(1, &WHOLE);
  const auto stays = [&](const char* when, const auto& prepare, const std::vector<Float4>& game) {
    bg::OnPresent();
    prepare();
    BindThing(thing, target);
    const auto before = Bound(context.Get());
    bool untouched = false;
    const bool lent = Through(context.Get(), row, thing.game.Get(), [&] {
      untouched = before == Bound(context.Get());
      context->Draw(TILES * TILES * 6, 0);
    });
    const auto picture = Read<Float4>(target);
    bars->Expect(!lent && untouched && std::memcmp(picture.data(), game.data(), PIXELS * sizeof(Float4)) == 0, 5, std::format("{:08X}: {}, and the draw is not the game's own", row.hash, when));
  };
  stays("no sun draw in the frame", [] {}, whole);
  stays("the game's own shadow (Ray-Traced Shadows off)", [&] {
    SunDrawOf(thing.ground, Shadow::EDGE);
    handed.sun_from_rays = fault == Fault::OWN_SHADOW_UNTOLD;
  }, whole);
  stays("the game's MSAA", [&] {
    const D3D11_TEXTURE2D_DESC four = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture;
    FlatGround sampled = thing.ground;
    Require(device->CreateTexture2D(&four, nullptr, texture.GetAddressOf()), "a texture with samples");
    Require(device->CreateShaderResourceView(texture.Get(), nullptr, sampled.gbuffer[0].ReleaseAndGetAddressOf()), "its view");
    SunDrawOf(sampled, Shadow::EDGE);
  }, whole);
  namespace history = twattila::frame_history;
  history::render_width = SIDE / 2;
  history::render_height = SIDE / 2;
  stays("another view's size", [&] { SunDrawOf(thing.ground, Shadow::EDGE); }, whole);
  history::render_width = 0;
  history::render_height = 0;
  // Without a render scale the add-on knows of no size: the ground's own tells the views apart.
  stays("another view's size, no render scale", [&] {
    SunDrawOf(thing.ground, Shadow::EDGE);
    context->RSSetViewports(1, &HALF);
  }, half);
  context->RSSetViewports(1, &WHOLE);
  history::tonemapped = true;
  stays("a view behind the tone mapper", [&] { SunDrawOf(thing.ground, Shadow::EDGE); }, whole);
  history::tonemapped = false;

  // A list recorded on another thread's context.
  bg::OnPresent();
  SunDrawOf(thing.ground, Shadow::EDGE);
  ComPtr<ID3D11DeviceContext> deferred;
  Require(device->CreateDeferredContext(0, deferred.GetAddressOf()), "a deferred context");
  deferred->PSSetShader(thing.game.Get(), nullptr, 0);
  const auto before = Bound(deferred.Get());
  const size_t asked = host_calls;
  const bool lent = (fault == Fault::CONTEXT_NOT_ASKED ? bd::internal::BeforeDraw(deferred.Get(), row, reinterpret_cast<uint64_t>(thing.game.Get()))
                                                       : Through(deferred.Get(), row, thing.game.Get(), [] {}));
  bars->Expect(!lent && before == Bound(deferred.Get()) && host_calls == asked, 5, std::format("{:08X}: a draw on a deferred context is not left alone", row.hash));
  bd::internal::kept = {};
}

// D6: a draw before the game's reflection pass, then one behind it.
void JudgeReflection(const Thing& thing, const Target& target, Fault fault, DrawBars* bars) {
  const auto ask = [&] {
    BindThing(thing, target);
    Through(context.Get(), *thing.row, thing.game.Get(), [] {});
    return std::pair{ReadView<Half4>(bg::internal::loan.views[2]), ReadView<Half4>(bg::internal::loan.views[3])};
  };
  bg::OnPresent();
  SunDrawOf(thing.ground, Shadow::EDGE);
  const auto whole = ask();
  bg::OnPresent();
  SunDrawOf(thing.ground, Shadow::EDGE);
  handed.reflection = nullptr;
  host_calls = 0;
  const auto early = ask();
  const auto still_early = ask();
  bars->Expect(host_calls == 1 && early == still_early && early.first == whole.first && early.second != whole.second, 6, "a draw before the reflection pass has other light than the ground's then");
  handed.reflection = thing.ground.reflection.Get();
  if (fault != Fault::REFLECTION_UNTOLD) {
    // The rays have the reflection at every pixel; what it reads of the game's own pass: tw_borrowed_ground B1.
    constexpr std::array<ID3D11Buffer*, 2> NONE = {};
    context->PSSetConstantBuffers(1, static_cast<UINT>(NONE.size()), NONE.data());
    bg::OnGroundLight(context.Get());
  }
  const auto late = ask();
  const auto later = ask();
  bars->Expect(host_calls == 2 && late == whole && later == whole, 6, std::format("behind the reflection pass the whole light is not lent ({} passes)", host_calls));
}

// D7: what a draw costs the processor.
void JudgeWork(const Thing& thing, const Target& target, Fault fault, DrawBars* bars) {
  constexpr size_t DRAWS = 20000;
  bg::OnPresent();
  SunDrawOf(thing.ground, Shadow::EDGE);
  BindThing(thing, target);
  Through(context.Get(), *thing.row, thing.game.Get(), [] {});
  host_calls = 0;
  size_t lent = 0;
  const size_t before = allocations;
  const auto start = std::chrono::steady_clock::now();
  for (size_t draw = 0; draw < DRAWS; ++draw) {
    lent += Through(context.Get(), *thing.row, thing.game.Get(), [&] {
      if (fault == Fault::ALLOCATES) std::vector<uint64_t>(1 + (draw % 2)).swap(kept_away);
    }) ? 1 : 0;
  }
  const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
  const size_t made = allocations - before;
  if (fault == Fault::NONE) std::printf("work a draw: %.0f ns with other work on the machine, %zu allocations in %zu draws\n", took.count() / DRAWS, made, DRAWS);
  bars->Expect(lent == DRAWS && made == 0 && host_calls == 0, 7, std::format("{} of {} draws lent, {} allocations, {} questions to the host", lent, DRAWS, made, host_calls));
}

// D8: the game creates its shaders on two threads while it draws.
void JudgeThreads(const Thing& thing, const Target& target, const std::vector<std::vector<uint8_t>>& codes, DrawBars* bars) {
  bd::Release();
  std::atomic<int> running = 2;
  std::array<std::thread, 2> makers;
  for (auto& maker : makers) {
    maker = std::thread([&codes, &running] {
      for (const auto& code : codes) Create(code, {bd::internal::OnCreatePipeline});
      --running;
    });
  }
  size_t lent = 0;
  size_t draws = 0;
  for (bool last = false; !last; ++draws) {
    last = running == 0;
    if (draws % 64 == 0) {
      bg::OnPresent();
      SunDrawOf(thing.ground, Shadow::EDGE);
      BindThing(thing, target);
    }
    lent += Through(context.Get(), *thing.row, thing.game.Get(), [] {}) ? 1 : 0;
  }
  std::ranges::for_each(makers, &std::thread::join);
  const auto made = std::ranges::count_if(bd::internal::runtime.builds, [](const auto& build) { return build != nullptr; });
  bars->Expect(made == 163 && lent != 0, 8, std::format("{} builds of 163, {} of {} draws lent", made, lent, draws));
}

int Draws(const char* programs, const Target& target) {
  bg::internal::host = &Hand;
  {
    auto& scale = twattila::view_share::internal::runtime;
    scale.whole_textures.assign(twattila::view_share::WHOLE_TEXTURES.begin(), twattila::view_share::WHOLE_TEXTURES.end());
    twattila::view_share::SetTargetSizes(std::array<const char*, 1>{"g_page_touch_constants"});  // addon.cpp AttachAddon
  }
  std::vector<const fr::Row*> rows;
  std::vector<std::vector<uint8_t>> codes;
  static std::vector<uint32_t> grass;  // addon.cpp GRASS_FADE_SHADERS: the game's, and their twins by the same names
  for (const fr::Row& row : fr::ROWS) {
    if (row.row_class == fr::RowClass::SOLID) continue;
    rows.push_back(&row);
    codes.push_back(Program(programs, row));
    if (!twattila::grass_fade::internal::Patch(codes.back(), false).empty()) grass.push_back(row.hash);
  }
  twattila::grass_fade::internal::runtime.hashes = grass;

  DrawBars bars;
  bars.Expect(grass.size() == 20 && std::ranges::count_if(twattila::grass_fade::HASHES, [](uint32_t hash) { return std::ranges::find(grass, hash) != grass.end(); }) == 10, 1,
              std::format("{} grass shaders among the leaves, not 20", grass.size()));
  for (const fr::Row& row : fr::ROWS) {
    if (row.row_class != fr::RowClass::SOLID) continue;
    Create(Program(programs, row), {bd::internal::OnCreatePipeline});
    bars.Expect(!BuildOf(row), 1, std::format("{:08X}: a build for a solid thing", row.hash));
  }
  // Without the switch the add-on installs none of it (addon.cpp).
  for (const char* solid : {"1", "0"}) {
    for (const auto& [value, asked] : {std::pair<const char*, bool>{nullptr, false}, {"0", false}, {"1", true}}) {
      SetEnvironmentVariableA("RENODX_TW_FORWARD_LIGHT", solid);
      SetEnvironmentVariableA("RENODX_TW_BORROWED_LIGHT", value);
      bars.Expect(se::BorrowAsked() == asked && se::Asked() == (*solid == '1'), 1, "the borrowed light does not follow its own word alone");
    }
  }
  SetEnvironmentVariableA("RENODX_TW_FORWARD_LIGHT", "1");
  {
    std::ifstream file(std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/addon.cpp", std::ios::binary);
    const std::string addon((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    size_t from = 0;
    // In the order of the file, which is the one they run in.
    for (const std::string_view part : {"surface_export::BorrowAsked()", "borrowed_ground::OnGroundLight(", "borrowed_ground::OnPresent()", "surface_export::BorrowAsked()", "borrowed_draws::Install()",
                                        "anti_aliasing::Install(", "screen_space_shadows::Install(", "grass_fade::Install(", "surface_export::BorrowAsked()", "borrowed_ground::Install(",
                                        "light_bounce::Install(LIGHT_BOUNCE_DRAWS)"}) {
      from = addon.find(part, from);
      bars.Expect(from != std::string::npos, 1, std::format("addon.cpp: {} does not stand where it should", part));
      if (from == std::string::npos) break;
    }
  }
  std::array<size_t, 2> patched = {};
  std::array<size_t, 2> run = {};
  // One of each kind stays for the other bars and the planted faults: a blended thing, and a grass leaf with lists.
  std::optional<Thing> blended;
  std::optional<Thing> leaf;
  for (size_t at = 0; at < rows.size(); ++at) {
    const fr::Row& row = *rows[at];
    JudgeBuild(row, codes[at], Fault::NONE, &bars, &patched);
    Thing thing = MakeThing(row, codes[at], target);
    JudgeDraw(thing, target, Fault::NONE, &bars);
    D3D11_SHADER_INPUT_BIND_DESC lists = {};
    const bool has_lists = SUCCEEDED(thing.reflection->GetResourceBindingDescByName("g_fragment_linked_list_UAV", &lists));
    if (has_lists) {
      JudgeLists(thing, target, Fault::NONE, &bars);
      ++run[1];
    }
    ++run[0];
    if (row.row_class == fr::RowClass::BLENDED && !blended) blended = std::move(thing);
    if (has_lists && !leaf && std::ranges::find(grass, row.hash) != grass.end()) leaf = std::move(thing);
  }
  if (!blended || !leaf) Stop("a blended thing and a grass leaf with lists are not among the rows");
  JudgeCoat(target, Fault::NONE, &bars);
  JudgeNothing(*leaf, target, Fault::NONE, &bars);
  JudgeNothing(*blended, target, Fault::NONE, &bars);
  JudgeReflection(*blended, target, Fault::NONE, &bars);
  JudgeWork(*blended, target, Fault::NONE, &bars);
  JudgeThreads(*blended, target, codes, &bars);
  std::printf("rows: %zu of 163 drawn, %zu of 20 with lists; the render scale patches %zu, the grass's fade %zu\n", run[0], run[1], patched[0], patched[1]);
  bars.Expect(run[0] == 163 && run[1] == 20 && patched[0] != 0 && patched[1] == 20, 1, "rows not run, or no patch met");
  size_t broken = 0;
  for (size_t bar = 1; bar < bars.broken.size(); ++bar) {
    std::printf("%s D%zu%s%s\n", (bars.broken[bar] == 0 ? "PASS" : "FAIL"), bar, (bars.broken[bar] == 0 ? "" : std::format(" ({}): ", bars.broken[bar]).c_str()), bars.first[bar].c_str());
    broken += bars.broken[bar];
  }

  size_t missed = 0;
  for (const PlantedFault& planted : FAULTS) {
    DrawBars red;
    const bool at_leaf = planted.fault == Fault::NO_FADE || planted.fault == Fault::SCALE_FIRST || planted.bar == 4;
    const Thing& thing = (at_leaf ? *leaf : *blended);
    if (planted.bar == 1) JudgeBuild(*thing.row, thing.code, planted.fault, &red, &patched);
    if (planted.fault == Fault::NOISE_UNTOLD) JudgeCoat(target, planted.fault, &red);
    if (planted.bar == 2 || planted.bar == 3) JudgeDraw(thing, target, planted.fault, &red);
    if (planted.bar == 4) JudgeLists(thing, target, planted.fault, &red);
    if (planted.bar == 5) JudgeNothing(thing, target, planted.fault, &red);
    if (planted.bar == 6) JudgeReflection(thing, target, planted.fault, &red);
    if (planted.bar == 7) JudgeWork(thing, target, planted.fault, &red);
    const bool caught = red.broken[planted.bar] != 0;
    missed += caught ? 0 : 1;
    std::printf("%s %s: D%zu%s%s\n", (caught ? "CAUGHT" : "MISSED"), planted.name, planted.bar, (caught ? ", first " : ""), red.first[planted.bar].c_str());
    BuildOf(*blended->row).Reset();
    Create(blended->code, {bd::internal::OnCreatePipeline});
  }
  const bool passed = broken == 0 && missed == 0;
  std::printf("%s DRAWS\n", (passed ? "PASS" : "FAIL"));
  return passed ? 0 : 1;
}

}  // namespace

int main(int count, char** words) {
  if (count < 2) Stop("the folder of the programs is missing");
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps what was said before it
  plant = (count > 2 ? std::atoi(words[2]) : 0);
  if (!std::ranges::is_permutation(se::Shaders(), se::FADING_RIGID)) Stop("L7: without the switch other shaders than the fading rigid ones take part");
  SetEnvironmentVariableA("RENODX_TW_FORWARD_LIGHT", "1");
  twattila::screen_space_shadows::KeepWholeLight(se::Shaders());
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  Require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()), "the card");
  MakeCorners();
  const Target game_target = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Target material = MakeTarget(se::FORMATS[se::MATERIAL]);
  const Target drawn = MakeTarget(se::FORMATS[se::DRAWN]);
  const Target all_shadow = MakeTarget(DXGI_FORMAT_R8_UNORM);
  ComPtr<ID3D11ShaderResourceView> all_shadow_view;
  Require(device->CreateShaderResourceView(all_shadow.texture.Get(), nullptr, all_shadow_view.GetAddressOf()), "the full shadow's view");
  constexpr Float4 ALL_SHADOW = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(all_shadow.view.Get(), ALL_SHADOW.data());
  const D3D11_VIEWPORT viewport = {.Width = SIDE, .Height = SIDE, .MaxDepth = 1.f};
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  Require(device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()), "the rasterizer");
  const auto face_buffer = MakeBuffer(FaceRows(plant == 6 ? SIDE / 2.f : static_cast<float>(SIDE)), D3D11_BIND_CONSTANT_BUFFER);
  context->RSSetViewports(1, &viewport);
  context->RSSetState(rasterizer.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShaderResources(0, 1, corners.GetAddressOf());
  if (count > 3 && std::string_view(words[3]) == "borrowed") return Borrowed(words[1], game_target);
  if (count > 3 && std::string_view(words[3]) == "draws") return Draws(words[1], game_target);

  uint32_t table_sum = 0x811C9DC5u;  // FNV-1a over each row's numbers
  for (const fr::Row& row : fr::ROWS) {
    const auto add = [&](uint32_t value) { table_sum = (table_sum ^ value) * 0x01000193u; };
    add(row.hash);
    std::ranges::for_each(row.checksum, add);
    add(static_cast<uint32_t>(row.row_class));
    add(row.place);
    for (const fr::Value& value : {row.normal, row.roughness, row.albedo, row.reflectance, row.specular, row.fog}) add(value.token | (uint32_t{value.reg} << 16) | (uint32_t{value.swizzle} << 24));
    add(row.alpha);
    std::ranges::for_each(row.sun, add);
    add(row.ambient);
    add(row.environment);
  }
  if (table_sum != TABLE_SUM) std::printf("another table (0x%08X) than the one held against the pictures (0x%08X)\n", table_sum, TABLE_SUM);

  std::array<UINT, 3> run = {};
  UINT refused = 0;
  UINT not_run = 0;
  UINT failed = 0;
  UINT least_sun_lit = UINT_MAX;
  double least_environment = 1e9;
  std::map<std::string, double> worst;
  std::vector<std::string> flat;
  for (size_t at = 0; at < fr::ROWS.size(); ++at) {
    const fr::Row& row = fr::ROWS[at];
    std::ifstream file(std::format("{}/{:08X}.cso", words[1], row.hash), std::ios::binary);
    const std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (se::FindRow(code) != &row) {
      ++refused;
      std::printf("  %08X refused: another program\n", row.hash);
      continue;
    }
    if (row.row_class == fr::RowClass::LEAF) {
      ++run[2];
      continue;
    }
    fr::Row used = row;
    if (plant == 1) ++used.normal.reg;
    if (plant == 2) {
      size_t before = 2;
      const auto tokens = twattila::dxbc::Read(code).tokens;
      for (size_t token = 2; token < row.normal.token; token += twattila::dxbc::Length(tokens, token)) before = token;
      used.normal.token = static_cast<uint16_t>(before);
    }
    if (plant == 4) used.checksum = fr::ROWS[(at + 1) % fr::ROWS.size()].checksum;
    if (plant == 5) used.fog.token = 0;
    const std::vector<uint8_t> patched = se::AddTargets(code, used);
    if (patched.empty()) {
      ++refused;
      std::printf("  %08X refused: not patched\n", row.hash);
      continue;
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    Require(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())), "a reflection");
    const auto vertex_shader = VertexShader(reflection.Get(), row);
    const auto game = PixelShader(code);
    const auto surface = PixelShader(patched);
    if (!vertex_shader || !game || !surface) {
      ++not_run;
      std::printf("  %08X not run: %s\n", row.hash, (!vertex_shader ? "an input" : (!game ? "the game's shader" : "the patched shader")));
      continue;
    }
    Bind(reflection.Get());
    context->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, face_buffer.GetAddressOf());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    const auto draw = [&](ID3D11PixelShader* shader, bool with_surface) {
      constexpr Float4 NONE = {};
      constexpr Float4 MARK = {-7.f, -7.f, -7.f, -7.f};
      context->ClearRenderTargetView(game_target.view.Get(), MARK.data());
      std::array<ID3D11RenderTargetView*, 3> targets = {game_target.view.Get()};
      if (with_surface) {
        targets[1] = material.view.Get();
        targets[2] = drawn.view.Get();
        context->ClearRenderTargetView(targets[1], NONE.data());
        context->ClearRenderTargetView(targets[2], NONE.data());
      }
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
      context->PSSetShader(shader, nullptr, 0);
      context->Draw(TILES * TILES * 6, 0);
      return Read<Float4>(game_target);
    };
    const auto wanted = draw(game.Get(), false);
    const auto got = draw(surface.Get(), true);
    const auto packed = Read<std::array<uint32_t, 4>>(material);
    const auto depth = Read<std::array<uint32_t, 2>>(drawn);
    // The registers at their tokens, by the game's own code; a value the program does not hold: surface_export.hpp's number.
    const auto cut = [&](const fr::Value& value, float missing) {
      if (value.token == 0) return std::vector<Float4>(PIXELS, Float4{missing, missing, missing, missing});
      const auto shader = PixelShader(CutAt(code, value));
      if (!shader) Stop(std::format("{:08X}: the program cut at {} was refused", row.hash, value.token));
      return draw(shader.Get(), false);
    };
    const auto normal = cut(row.normal, 0.f);
    const auto roughness = cut(row.roughness, 1.f);
    const auto albedo = cut(row.albedo, 0.f);
    const auto reflectance = cut(row.reflectance, 0.f);
    const auto specular = cut(row.specular, 1.f);
    const auto fog = cut(row.fog, 0.f);

    const bool same = std::memcmp(wanted.data(), got.data(), wanted.size() * sizeof(Float4)) == 0;
    std::map<std::string, Bar> bars;
    double normal_apart = 0.;
    double triangle_apart = 0.;
    bool depth_right = true;
    UINT pixels = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const bool there = wanted[pixel][3] != -7.f;
      if (there != (depth[pixel][0] != 0)) depth_right = false;
      if (!there) continue;
      ++pixels;
      std::array<uint32_t, 4> texel = packed[pixel];
      if (plant == 3) std::swap(texel[0], texel[1]);
      const tw_test::ForwardSurface read = tw_test::UnpackForwardSurface(texel, depth[pixel]);
      const std::array<double, 3> normal_now = {normal[pixel][0], normal[pixel][1], normal[pixel][2]};
      if (std::ranges::all_of(normal_now, [](double part) { return std::isfinite(part); }) && std::ranges::any_of(normal_now, [](double part) { return part != 0.; })) {
        normal_apart = std::max(normal_apart, Angle(read.normal, normal_now));
      }
      const UINT x = static_cast<UINT>(pixel % SIDE);
      const UINT y = static_cast<UINT>(pixel / SIDE);
      const Plane plane = TilePlane(((y / TILE) * TILES) + (x / TILE));
      // ddx_coarse and ddy_coarse of a 2 x 2 block, which never lies over a tile's edge.
      triangle_apart = std::max(triangle_apart, Angle(read.triangle_normal, plane.normal));
      const double way_x = (((x + 0.5) / SIDE * 2.) - 1.) / FOCAL;
      const double way_y = (1. - ((y + 0.5) / SIDE * 2.)) / FOCAL;
      const double view_depth = plane.along / ((plane.normal[0] * way_x) + (plane.normal[1] * way_y) + plane.normal[2]);
      if (std::abs(read.depth - (1. - (NEAR_PLANE / view_depth))) > 1e-5) depth_right = false;
      for (size_t part = 0; part < 3; ++part) {
        bars["albedo"].Add(read.albedo[part], albedo[pixel][part], (part == 2 ? 1023. : 2047.));
        bars["specular"].Add(read.coded_specular[part], std::pow(std::clamp(double{specular[pixel][part]}, 0., 1.), 1. / 2.2), 255.);
      }
      bars["roughness"].Add(read.coded_specular[3], std::pow(std::clamp(double{roughness[pixel][0]}, 0., 1.), 1. / 2.2), 255.);
      bars["reflectance"].Add(read.reflectance, reflectance[pixel][0], 255.);
      bars["fog share"].Add(read.fog_share, 1. - std::clamp(double{fog[pixel][0]}, 0., 1.), 65535.);
      bars["alpha"].Add(read.alpha, wanted[pixel][3], 255.);
    }
    bool right = same && depth_right && normal_apart <= 0.01 && triangle_apart <= 0.1;
    std::string line;
    if (row.row_class == fr::RowClass::SOLID) {
      const auto dark_shader = PixelShader(plant == 7 ? twattila::screen_space_shadows::internal::Patch(patched, true, 1, true, false, true) : DarkBuild(code, row.hash));
      if (!dark_shader) {
        ++refused;
        std::printf("  %08X refused: no dark build\n", row.hash);
        continue;
      }
      ID3D11ShaderResourceView* const occlusion = (plant == 8 ? nullptr : all_shadow_view.Get());
      context->PSSetShaderResources(49, 1, &occlusion);
      const auto dark_in_fog = draw(dark_shader.Get(), true);
      const auto dark_packed = Read<std::array<uint32_t, 4>>(material);
      const auto dark_depth = Read<std::array<uint32_t, 2>>(drawn);
      constexpr std::array<float, 4> SHARES = {0.f, 0.25f, 0.5f, 1.f};
      std::array<std::vector<Float4>, SHARES.size()> bare;  // the game's own, no fog, so much sun
      for (size_t share = 0; share < SHARES.size(); ++share) {
        Bind(reflection.Get(), SHARES[share], false);
        bare[share] = draw(game.Get(), false);
      }
      const auto dark_bare = draw(dark_shader.Get(), false);
      const auto left_fog = cut(row.fog, 0.f);
      const bool no_fog_left = std::ranges::all_of(left_fog, [](const Float4& texel) { return texel[0] == 0.f || texel[0] == -7.f || !std::isfinite(texel[0]); });
      // L3.
      Bind(reflection.Get());
      const auto lighting = Lighting(plant == 12 ? se::FLAT_SOLDIER : row.hash);
      if (lighting.size() != 48) {
        ++refused;
        std::printf("  %08X refused: no lighting where the add-on looks for it\n", row.hash);
        continue;
      }
      Bind(reflection.Get(), 1.f, true, false);
      const auto lit_without = draw(game.Get(), false);
      const auto dark_without = draw(dark_shader.Get(), true);
      Bind(reflection.Get());
      bool foliage = false;
      const auto patched_out = PixelShader(twattila::screen_space_shadows::internal::PatchAmbient(code, &foliage));
      constexpr std::array<Float4, 1> ONE = {Float4{1.f, 1.f, 1.f, 1.f}};
      const auto one = Texture<Float4>(DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, ONE);
      context->PSSetShaderResources(twattila::screen_space_shadows::internal::AMBIENT_SLOT, 1, one.GetAddressOf());
      const auto taken_out = (patched_out ? draw(patched_out.Get(), false) : std::vector<Float4>(PIXELS, Float4{1e9f, 1e9f, 1e9f, 1e9f}));
      constexpr Float4 BOUNCE = {0.6f, 1.1f, 0.3f, 1.f};
      constexpr Float4 NO_BOUNCE = {5.f, 5.f, 5.f, 0.f};
      const auto put_back = Mix(game_target, lit_without, dark_without, packed, depth, lighting, NO_BOUNCE);
      const auto bounced = Mix(game_target, lit_without, dark_without, packed, depth, lighting, BOUNCE);
      // The reflection.
      Bind(reflection.Get(), 1.f, true, true, plant == 13);
      context->PSSetShaderResources(49, 1, &occlusion);
      const auto lit_no_shine = draw(game.Get(), false);
      const auto dark_no_shine = draw(dark_shader.Get(), true);
      Bind(reflection.Get(), 1.f, true, false, plant == 13);
      const auto lit_bare = draw(game.Get(), false);
      const auto dark_bare_light = draw(dark_shader.Get(), true);
      constexpr std::array<Float4, 3> ANSWERS = {Float4{5.f, 5.f, 5.f, 0.f}, Float4{0.4f, 0.2f, 0.9f, 12.f}, Float4{0.f, 0.f, 0.f, -1.f}};
      std::vector<Float4> answers(PIXELS);
      std::vector<Float4> ways(PIXELS);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        answers[pixel] = ANSWERS[(pixel + (pixel / SIDE)) % ANSWERS.size()];
        if (plant == 16 && answers[pixel][3] < 0.f) answers[pixel] = ANSWERS[0];
        const double way_x = ((((pixel % SIDE) + 0.5) / SIDE * 2.) - 1.) / FOCAL;
        const double way_y = (1. - (((pixel / SIDE) + 0.5) / SIDE * 2.)) / FOCAL;
        const double length = std::hypot(way_x, way_y, 1.);
        ways[pixel] = {static_cast<float>(way_x / length), static_cast<float>(way_y / length), static_cast<float>(1. / length), roughness[pixel][0]};
      }
      const auto reflected = Mix(game_target, lit_bare, dark_bare_light, packed, depth, lighting, NO_BOUNCE, answers);
      constexpr std::array<Float4, 2> TORCHES = {Float4{5.f, 5.f, 5.f, 0.f}, Float4{0.3f, 0.8f, 0.1f, 1.f}};
      std::vector<Float4> torches(PIXELS);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        torches[pixel] = TORCHES[(pixel + (pixel / SIDE / 2)) % TORCHES.size()];
        if (plant == 19) torches[pixel][3] = 1.f;
      }
      const auto torched = Mix(game_target, lit_bare, dark_bare_light, packed, depth, lighting, NO_BOUNCE, answers, torches);
      double torches_apart = 0.;
      const auto environment = Mirrored(game_target, ways, normal);
      double ambient_apart = 0.;
      double mix_apart = 0.;
      double most_ambient = 0.;
      double environment_apart = 0.;
      double reflection_apart = 0.;
      double most_environment = 0.;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (wanted[pixel][3] == -7.f) continue;
        std::array<double, 3> way = {normal[pixel][0], normal[pixel][1] * 4., normal[pixel][2]};
        const double length = std::hypot(way[0], way[1], way[2]);
        const double behind_fog = 1. - std::clamp(double{fog[pixel][0]}, 0., 1.);
        const double own_share = (1. - reflectance[pixel][0]) * behind_fog;
        const double own_reflectance = reflectance[pixel][0];
        const double own_roughness = roughness[pixel][0];
        const double facing = environment[pixel][3];
        const double shine = (row.environment != 0 ? GameShine(own_reflectance, own_roughness, facing) : 0.);
        // What half a step of the written reflectance and roughness moves of it: that form over the four corners.
        const double coded_roughness = std::pow(std::clamp(own_roughness, 0., 1.), 1. / 2.2);
        double shine_step = 0.;
        double roughness_step = 0.;
        for (const double side : {-0.51 / 255., 0.51 / 255.}) {
          const double near_roughness = std::pow(std::clamp(coded_roughness + side, 0., 1.), 2.2);
          roughness_step = std::max(roughness_step, std::abs(near_roughness - own_roughness));
          for (const double other : {-0.51 / 255., 0.51 / 255.}) {
            shine_step = std::max(shine_step, std::abs(GameShine(std::clamp(own_reflectance + other, 0., 1.), near_roughness, facing) - shine));
          }
        }
        for (size_t channel = 0; channel < 3; ++channel) {
          double cube = 0.;
          for (size_t axis = 0; axis < 3; ++axis) {
            const double along = way[axis] / length;
            cube += along * along * lighting[8 + (8 * axis) + (along < 0. ? 4 : 0) + channel];
          }
          const double share = albedo[pixel][channel] * own_share;
          const double ambient = share * cube * (lighting[44] > 0.f ? 1.44 : 1.);
          const double whole = wanted[pixel][channel];
          if (!std::isfinite(whole) || !std::isfinite(ambient)) continue;
          const double of = std::max(1., std::abs(whole));
          most_ambient = std::max(most_ambient, ambient);
          const double apart = std::max({std::abs(whole - lit_without[pixel][channel] - ambient), std::abs(dark_in_fog[pixel][channel] - dark_without[pixel][channel] - ambient),
                                         std::abs(double{taken_out[pixel][channel]} - lit_without[pixel][channel])}) / of;
          ambient_apart = std::max(ambient_apart, std::isfinite(apart) ? apart : 1e9);
          // The written colours have 10 and 8 bits, the normal's directions 16: half a step of each on what is added.
          const double step = 1.44 * ((0.5 / 1023.) + (0.5 / 255.) + 1e-4) * 1.2;
          const double mixed = std::max(std::abs(put_back[pixel][channel] - whole),
                                        std::abs(bounced[pixel][channel] - lit_without[pixel][channel] - (std::clamp(double{albedo[pixel][channel]}, 0., 1.) * own_share * BOUNCE[channel] * 0.75))) / of;
          if (albedo[pixel][channel] <= 1.f) mix_apart = std::max(mix_apart, std::isfinite(mixed) ? mixed / step : 1e9);
          const Float4& torch = TORCHES[(pixel + (pixel / SIDE / 2)) % TORCHES.size()];
          const double more = std::abs(double{torched[pixel][channel]} - reflected[pixel][channel] - (torch[3] * torch[channel] * behind_fog)) / of;
          torches_apart = std::max(torches_apart, std::isfinite(more) ? more : 1e9);

          const double own_specular = specular[pixel][channel];
          const double from_environment = environment[pixel][channel] * shine * own_specular * behind_fog;
          if (!std::isfinite(from_environment)) continue;
          most_environment = std::max(most_environment, from_environment);
          const double lost = std::max(std::abs(whole - lit_no_shine[pixel][channel] - from_environment),
                                       std::abs(dark_in_fog[pixel][channel] - dark_no_shine[pixel][channel] - from_environment))
                              / ((1e-5 * of) + (shine * std::abs(own_specular) * behind_fog * FILTER_STEPS));
          environment_apart = std::max(environment_apart, std::isfinite(lost) ? lost : 1e9);
          if (albedo[pixel][channel] > 1.f || own_specular > 1. || own_specular < 0. || own_reflectance < 0. || own_reflectance > 1. || own_roughness < 0. || own_roughness > 1.) continue;
          const Float4& answer = ANSWERS[(pixel + (pixel / SIDE)) % ANSWERS.size()];
          const double with_answer = lit_bare[pixel][channel] + ambient + (answer[channel] * behind_fog);
          // 8 levels over the whole roughness.
          const double specular_step = 2.2 * std::pow(own_specular, 1.2 / 2.2) * 0.51 / 255.;
          const double allowed = step * of
                                 + (answer[3] == 0.f && row.environment != 0
                                        ? behind_fog * ((own_specular * shine * ((roughness_step * 8. * 0.8) + FILTER_STEPS)) + (0.95 * ((own_specular * shine_step) + (shine * specular_step)))) : 0.);
          const double off = std::abs(reflected[pixel][channel] - (answer[3] == 0.f ? whole : with_answer)) / allowed;
          reflection_apart = std::max(reflection_apart, std::isfinite(off) ? off : 1e9);
        }
      }
      worst["environment, of what its steps allow"] = std::max(worst["environment, of what its steps allow"], environment_apart);
      worst["mix with a reflection, of what its steps allow"] = std::max(worst["mix with a reflection, of what its steps allow"], reflection_apart);
      least_environment = std::min(least_environment, (row.environment != 0 ? most_environment : least_environment));
      worst["mix with torches, of 1"] = std::max(worst["mix with torches, of 1"], torches_apart);
      if (torches_apart > 2e-5) line += std::format(" the mix with torches {:.2e} apart", torches_apart);
      right = right && torches_apart <= 2e-5;
      if (environment_apart > 1.) line += std::format(" environment {:.2f} x its steps apart", environment_apart);
      if (reflection_apart > 1.) line += std::format(" the mix with a reflection {:.2f} x its steps apart", reflection_apart);
      if (row.environment != 0 && most_environment < 0.05) line += std::format(" hardly any of the environment's light ({:.3f})", most_environment);
      right = right && environment_apart <= 1. && reflection_apart <= 1. && (row.environment == 0 || most_environment >= 0.05);
      worst["ambient, of 1"] = std::max(worst["ambient, of 1"], ambient_apart);
      worst["mix, of what its steps allow"] = std::max(worst["mix, of what its steps allow"], mix_apart);
      if (ambient_apart > 1e-5) line += std::format(" ambient {:.2e} apart", ambient_apart);
      if (mix_apart > 1.) line += std::format(" the mix {:.2f} x its steps apart", mix_apart);
      if (most_ambient < 0.05) line += std::format(" hardly any ambient light ({:.3f})", most_ambient);
      right = right && ambient_apart <= 1e-5 && mix_apart <= 1. && most_ambient >= 0.05;
      double light_apart = 0.;
      UINT sun_lit = 0;
      UINT other_surface = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (wanted[pixel][3] == -7.f) continue;
        if (dark_packed[pixel] != packed[pixel] || dark_depth[pixel] != depth[pixel]) ++other_surface;
        bool lit = false;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double whole = bare.back()[pixel][channel];
          const double behind_fog = 1. - std::clamp(double{fog[pixel][0]}, 0., 1.);
          if (!std::isfinite(whole) || !std::isfinite(double{wanted[pixel][channel]})) continue;
          lit = lit || whole - bare.front()[pixel][channel] > 1e-3;
          for (size_t share = 0; share < SHARES.size(); ++share) {
            const double visible = SHARES[share];
            const double want = bare[share][pixel][channel];
            const double want_in_fog = wanted[pixel][channel] - (behind_fog * (whole - want));
            const double got_bare = (whole * visible) + (dark_bare[pixel][channel] * (1. - visible));
            const double got_in_fog = (wanted[pixel][channel] * visible) + (dark_in_fog[pixel][channel] * (1. - visible));
            const double apart = std::max(std::abs(got_bare - want), std::abs(got_in_fog - want_in_fog)) / std::max(1., std::abs(whole));
            light_apart = std::max(light_apart, std::isfinite(apart) ? apart : 1e9);
          }
        }
        sun_lit += (lit ? 1u : 0u);
      }
      ID3D11ShaderResourceView* const none = nullptr;
      context->PSSetShaderResources(49, 1, &none);
      worst["light, of 1"] = std::max(worst["light, of 1"], light_apart);
      least_sun_lit = std::min(least_sun_lit, sun_lit);
      if (light_apart > 1e-5) line += std::format(" light {:.2e} apart", light_apart);
      if (sun_lit < 200) line += std::format(" the sun reaches {} pixels alone", sun_lit);
      if (!no_fog_left) line += " fog where none should be";
      // A value may round the other way in another build of the program.
      if (other_surface * 1000 > pixels) line += std::format(" the dark draw's surface differs at {} pixels", other_surface);
      right = right && light_apart <= 1e-5 && sun_lit >= 200 && no_fog_left && other_surface * 1000 <= pixels;
    }
    for (const auto& [name, bar] : bars) {
      right = right && bar.apart <= 1.;
      worst[name] = std::max(worst[name], bar.apart);
      if (bar.apart > 1.) line += std::format(" {} {:.2f} steps", name, bar.apart);
      if (pixels >= 200 && bar.high - bar.low < 0.01) flat.push_back(std::format("{:08X} {}", row.hash, name));
    }
    worst["normal, degrees"] = std::max(worst["normal, degrees"], normal_apart);
    worst["triangle's normal, degrees"] = std::max(worst["triangle's normal, degrees"], triangle_apart);
    if (pixels < 200) {
      ++not_run;
      std::printf("  %08X not run: %u pixels drawn\n", row.hash, pixels);
      continue;
    }
    ++run[static_cast<size_t>(row.row_class)];
    if (!right) {
      ++failed;
      std::printf("  %08X wrong: target %s, depth %s, normal %.4f, triangle %.4f degrees%s\n", row.hash, (same ? "same" : "DIFFERS"), (depth_right ? "right" : "WRONG"), normal_apart, triangle_apart, line.c_str());
    }
  }
  for (const auto& [name, apart] : worst) std::printf("worst %s: %.4f\n", name.c_str(), apart);
  std::printf("flat over the picture (proves only its place): %zu\n", flat.size());
  for (const auto& name : flat) std::printf("  flat %s\n", name.c_str());
  std::printf("rows: solid %u of 241, blended %u of 123, leaves %u of 40 (the record alone); refused %u, not run %u, wrong %u\n", run[0], run[1], run[2], refused, not_run, failed);
  const bool passed = run[0] == 241 && run[1] == 123 && run[2] == 40 && refused == 0 && not_run == 0 && failed == 0 && table_sum == TABLE_SUM;
  std::printf("the sun reaches at least %u pixels of a solid row; its environment brings at least %.3f somewhere on each that reads it\n", least_sun_lit, least_environment);
  std::printf("%s L0 L3 L4\n", (passed ? "PASS" : "FAIL"));
  return (passed ? 0 : 1);
}
