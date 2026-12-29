/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Late light (src/games/twattila/late_light.hpp, R-2409 A4) on the card at 3840 x 2160: the battle's plane and river shaders (R-2722:
 * the placed water's and the two rivers' without a shadow map, and the battle sea's five) as
 * players get them (the game's code, then view_share, screen_space_shadows::Patch, the Water Caustics and the wave's normal, by the
 * add-on's own functions), drawn over a scene of this test's; the helper's answer is a texture of this test's. The bars were
 * written before the first run (R-2409 A4 section 5: C1 to C7, S1, S2); "2" runs in a full view and in Quality, 2560 x 1440 in
 * the top-left corner. Each has planted faults that must fail it.
 * S4 (R-2722): the orders' picture on the sea keeps its brightness in the shadow.
 * C9: no sea inside a ship: the game's stencil volumes and the sea's own test, in the states of the recorded frames.
 * C10: full shadow is the game's own shader without a sun, and the fog in front of the water keeps its sun.
 * T10a, T10b (`waves`, a run of its own; in the build with faults its three): a river under Flatter Waves in full shadow.
 *   tests.exe <the game's shader files; The Dawnless Days' after a ";"> <src/games/twattila> bars | faults | waves | time
 * Then R1 to R9, the fading rigid things (here "ropes"), for the solid group (tw_forward_light has its other 235 shaders): the game's three
 * builds and The Dawnless Days', their own bytes, into an RGBA16F texture; their own surface by their dark draw (R5), a blended draw (R6),
 * the first frame, after a pause too (R7), water and ropes in one frame (R8), the campaign map (R9), their surface in the bridge's textures
 * and the light that bounces onto them or the path-traced torches' (R10).
 * Then C1, C10 (the rivers), R1 and R2 again at a Fog Strength of 0 and 2 (fog_layers.hpp), its hook around the module's as in the add-on. R12:
 * the ropes' own fog against the battle's at 0, 1 and 2; R10 the share their own surface gives the light in that fog.
 * PLANTED: built with run.ps1's changed copy of late_light.hpp, whose places ask Planted().
 */

#define RENODX_TW_TRACED_GI_FORM  // as the 64-bit add-on

#include <windows.h>

#include <d3d11_1.h>
#include <DirectXPackedVector.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The faults late_light.hpp's changed copy plays, a bit each.
inline uint64_t planted = 0;
inline bool Planted(uint32_t fault) { return ((planted >> fault) & 1u) != 0u; }

#include "../../src/games/twattila/fog_layers.hpp"
#include "../../src/games/twattila/forward_shadows.hpp"
#include "../../src/games/twattila/late_light.hpp"
#include "../../src/games/twattila/screen_space_shadows.hpp"
#include "../../src/games/twattila/shared.h"
#include "../../src/games/twattila/surface_export.hpp"
#include "../../src/games/twattila/view_share.hpp"
#include "../../src/games/twattila/water_builds.hpp"
#include "../../src/games/twattila/water_effects.hpp"
#include "../made_by_the_game.hpp"
#include "../tw_device.hpp"
#include "../tw_forward_shadows/captured_constants.h"
#include "../tw_forward_surface.hpp"
#include "../tw_particle_history/mock_reshade.hpp"

// What an add-on names itself (utils/settings.hpp).
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Late Light Test";
// ReShade's part: the module it looks for by its first two exports, and the add-on's log lines.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

using Microsoft::WRL::ComPtr;
namespace late_light = twattila::late_light;
namespace builds = twattila::water_builds;
namespace fog_layers = twattila::fog_layers;
using renodx::utils::command_action::DrawIndexedArguments;

constexpr UINT WIDTH = 3840, HEIGHT = 2160;
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
struct View {
  const char* name;
  UINT width, height;
};
constexpr View FULL = {"full", 3840, 2160}, QUALITY = {"Quality", 2560, 1440};
constexpr std::array<View, 2> VIEWS = {FULL, QUALITY};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// addon.cpp's rows of WATER_SHADERS (run.ps1 checks the thirteen lines).
constexpr std::array<twattila::water_effects::WaterShader, 13> WATER = {{
    {.hash = 0x2E9F5935, .lighting_slot = 2, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = twattila::water_effects::Bend::RIVER},
    {.hash = 0xC9FBACCB, .lighting_slot = 2, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = twattila::water_effects::Bend::RIVER},
    {.hash = 0x2E69BF8E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = twattila::water_effects::Bend::RIVER},
    {.hash = 0x52228234, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = twattila::water_effects::Bend::RIVER},
    {.hash = 0x5CB9A865, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = twattila::water_effects::Bend::RIVER},
    {.hash = 0x197D701E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3, .bend = twattila::water_effects::Bend::SEA},
    {.hash = 0x2BD86A89, .lighting_slot = 2, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 3, .bend = twattila::water_effects::Bend::SEA},
    {.hash = 0x108F6C71, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = twattila::water_effects::Bend::SEA},
    {.hash = 0x301DB1B5, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
    {.hash = 0x6583F5D8, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = twattila::water_effects::Bend::SEA},
    {.hash = 0x33758F15, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
    {.hash = 0xBEFDC3F9, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = twattila::water_effects::Bend::SEA},
    {.hash = 0x333ECE21, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
}};

// One of the waters: its builds, and a vertex shader with the game's output signature.
struct Water {
  const char* name = "";
  uint32_t pixel_hash = 0;
  uint32_t vertex_hash = 0;
  const char* target = "ps_5_0";
  bool river = false;                     // the river's inputs, else the plane's
  bool shadow_map = true;                 // false: no shadow map, its constants a slot lower
  bool sea = false;                       // the battle sea's inputs; the game keeps its own bytes, with a shadow map too (forward_shadows.hpp LATE_WATER)
  bool lake = false;                      // the campaign lake's inputs; it is drawn on the campaign map alone
  std::vector<uint8_t> whole_light_code;  // the module's dark draw
  std::vector<uint8_t> caustics_code;     // a fault's: that one with our Water Caustics
  std::vector<uint8_t> unruled_code;      // a fault's: the sea's without its rule of the sun's reads
  std::vector<uint8_t> bright_code;       // a fault's: the first read of the sun's colour left bright
  std::vector<uint8_t> fog_shadowed_code; // a fault's: the rivers' with the fog's sun shadowed too
  std::vector<uint8_t> old_fog_code;      // a fault's: the rivers' made before Fog Strength's patch
  ComPtr<ID3D11PixelShader> today;        // what the game's draw has
  ComPtr<ID3D11PixelShader> whole_light;  // the reference's, with our Water Caustics
  std::vector<uint8_t> today_code;
  ComPtr<ID3D11VertexShader> vertex_shader;
};
enum : size_t { RIVER,
                PLANE,
                LAKE = 5,
                SEA,
                SEA_MEDIUM };
std::array<Water, 13> waters = {{{.name = "river", .pixel_hash = 0x2E9F5935, .vertex_hash = 0x07E1944B, .river = true},
                                 {.name = "plane", .pixel_hash = 0xC9FBACCB, .vertex_hash = 0xAFFFF9EC},
                                 {.name = "placed water", .pixel_hash = 0x2E69BF8E, .vertex_hash = 0x50CBD3EA, .target = "ps_4_0", .shadow_map = false},
                                 {.name = "river, shadows off", .pixel_hash = 0x52228234, .vertex_hash = 0x07E1944B, .target = "ps_4_1", .river = true, .shadow_map = false},
                                 {.name = "river, shadows off, 4.0", .pixel_hash = 0x5CB9A865, .vertex_hash = 0xBD34B0B5, .target = "ps_4_0", .river = true, .shadow_map = false},
                                 {.name = "campaign lake", .pixel_hash = 0x197D701E, .vertex_hash = 0xAC0A011C, .target = "ps_4_0", .shadow_map = false, .lake = true},
                                 {.name = "sea", .pixel_hash = 0x2BD86A89, .vertex_hash = 0xAB20418F, .sea = true},
                                 {.name = "sea, medium", .pixel_hash = 0x108F6C71, .vertex_hash = 0xAB20418F, .shadow_map = false, .sea = true},
                                 {.name = "sea, low", .pixel_hash = 0x301DB1B5, .vertex_hash = 0xAB20418F, .shadow_map = false, .sea = true},
                                 {.name = "sea, shadows off", .pixel_hash = 0x6583F5D8, .vertex_hash = 0xAB20418F, .target = "ps_4_0", .shadow_map = false, .sea = true},
                                 {.name = "sea, low, shadows off", .pixel_hash = 0x33758F15, .vertex_hash = 0xAB20418F, .target = "ps_4_0", .shadow_map = false, .sea = true},
                                 {.name = "sea, medium, 4.1", .pixel_hash = 0xBEFDC3F9, .vertex_hash = 0xAB20418F, .target = "ps_4_1", .shadow_map = false, .sea = true},
                                 {.name = "sea, low, 4.1", .pixel_hash = 0x333ECE21, .vertex_hash = 0xAB20418F, .target = "ps_4_1", .shadow_map = false, .sea = true}}};

// The ropes' three builds (Shader Model 5, 4.1, 4.0), then The Dawnless Days': the game draws with its own bytes.
struct Rope {
  uint32_t pixel_hash = 0;
  const char* target = "";
  size_t shader_model_5 = 0;  // where in `ropes` its Shader Model 5 build is
  UINT first_cube = 7;        // its first cube map's slot
  std::vector<uint8_t> today_code;
  std::vector<uint8_t> whole_light_code;
  std::vector<uint8_t> fog_shadowed_code;  // a fault's: every read of the sun's colour, the fog's too
  std::vector<uint8_t> old_fog_code;       // a fault's: made before Fog Strength's patch
  ComPtr<ID3D11PixelShader> today;
  ComPtr<ID3D11PixelShader> whole_light;
  ComPtr<ID3D11PixelShader> surface;  // with surface_export's targets
};
std::array<Rope, 6> ropes = {{{.pixel_hash = 0xDF98CBDF, .target = "ps_5_0"},
                              {.pixel_hash = 0xB9B8931C, .target = "ps_4_1"},
                              {.pixel_hash = 0x330D72E3, .target = "ps_4_0"},
                              {.pixel_hash = 0x6C661E5D, .target = "ps_5_0", .shader_model_5 = 3, .first_cube = 6},
                              {.pixel_hash = 0x4EEF7085, .target = "ps_4_1", .shader_model_5 = 3, .first_cube = 6},
                              {.pixel_hash = 0x6C704B8B, .target = "ps_4_0", .shader_model_5 = 3, .first_cube = 6}}};
constexpr uint32_t ROPE_VERTEX_HASH = 0x347F3DD9;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind, UINT samples = 1) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {samples, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &made.texture))) std::printf("SETUP: no %u x %u texture of format %d\n", width, height, static_cast<int>(format));
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv);
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
  return made;
}

struct Depth {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> dsv;
};

Depth MakeDepth(UINT width, UINT height, bool readable, UINT samples = 1) {
  Depth made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = readable ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_D24_UNORM_S8_UINT, .SampleDesc = {samples, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | (readable ? D3D11_BIND_SHADER_RESOURCE : 0u)};
  const D3D11_DEPTH_STENCIL_VIEW_DESC view = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D};
  device->CreateTexture2D(&desc, nullptr, &made.texture);
  device->CreateDepthStencilView(made.texture.Get(), &view, &made.dsv);
  return made;
}

ComPtr<ID3DBlob> Compile(const std::string& source, const char* target, const char* entry = "main") {
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("SETUP: a %s shader is not compiled: %s\n", target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  return code;
}
ComPtr<ID3D11PixelShader> PixelShader(const std::string& source) {
  const auto code = Compile(source, "ps_5_0");
  ComPtr<ID3D11PixelShader> shader;
  device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  return shader;
}

template <typename T>
ComPtr<ID3D11Buffer> MakeBuffer(std::span<const T> data, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

// A texture's texels, `Texel` each.
template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("SETUP: a texture could not be read (device %08lX)\n", device->GetDeviceRemovedReason());
    std::exit(2);
  }
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) std::memcpy(texels.data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
  context->Unmap(staging.Get(), 0);
  return texels;
}

// R11G11B10's largest difference in codes (each channel's bits order as its values do).
int Codes(uint32_t a, uint32_t b) {
  const auto channel = [](uint32_t value, int at) { return static_cast<int>(at == 0 ? value & 0x7FFu : (at == 1 ? (value >> 11) & 0x7FFu : value >> 22)); };
  int most = 0;
  for (int at = 0; at < 3; ++at) most = std::max(most, std::abs(channel(a, at) - channel(b, at)));
  return most;
}
bool Drawn(uint32_t dark) { return (dark & 0x7FFu) < 0x7C0u; }  // not +INF in red

// The camera, in doubles: rows acting on column vectors, as the game's constants.
using Matrix = std::array<std::array<double, 4>, 4>;
Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t at = 0; at < 4; ++at) product[row][column] += a[row][at] * b[at][column];
    }
  }
  return product;
}
Matrix Inverse(Matrix a) {
  Matrix inverse = {};
  for (size_t at = 0; at < 4; ++at) inverse[at][at] = 1.0;
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column; row < 4; ++row) {
      if (std::abs(a[row][column]) > std::abs(a[pivot][column])) pivot = row;
    }
    std::swap(a[pivot], a[column]);
    std::swap(inverse[pivot], inverse[column]);
    const double scale = 1.0 / a[column][column];
    for (size_t at = 0; at < 4; ++at) a[column][at] *= scale, inverse[column][at] *= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = a[row][column];
      for (size_t at = 0; at < 4; ++at) a[row][at] -= factor * a[column][at], inverse[row][at] -= factor * inverse[column][at];
    }
  }
  return inverse;
}
struct Camera {
  std::array<double, 3> eye = {};
  Matrix view = {}, projection = {}, view_projection = {};
};
// Looking along z, `pitch` radians down; 60 degrees high, 0.5 m to 4000 m.
Camera MakeCamera(std::array<double, 3> eye, double pitch) {
  constexpr double NEAR_Z = 0.5, FAR_Z = 4000.0;
  const double s = std::sin(pitch), c = std::cos(pitch), focal = 1.0 / std::tan(3.14159265358979 / 6.0);
  Camera camera = {.eye = eye};
  camera.view = {{{1, 0, 0, -eye[0]}, {0, c, s, -(c * eye[1]) - (s * eye[2])}, {0, -s, c, (s * eye[1]) - (c * eye[2])}, {0, 0, 0, 1}}};
  camera.projection = {{{focal * 9.0 / 16.0, 0, 0, 0}, {0, focal, 0, 0}, {0, 0, FAR_Z / (FAR_Z - NEAR_Z), -NEAR_Z * FAR_Z / (FAR_Z - NEAR_Z)}, {0, 0, 1, 0}}};
  camera.view_projection = Multiply(camera.projection, camera.view);
  return camera;
}

struct Mesh {
  std::vector<std::array<float, 3>> vertices;
  std::vector<uint32_t> indices;
  ComPtr<ID3D11Buffer> vertex_buffer, index_buffer;
};
// Rows from `near_z` to `far_z` m ahead, each 5 % farther than the last, `width` x its distance wide; its waves `wave` m high.
Mesh Grid(std::array<double, 2> origin, double y, double wave, double near_z, double far_z, double width, uint32_t columns = 96) {
  Mesh mesh;
  uint32_t rows = 0;
  for (double z = near_z; z < far_z * 1.05; z *= 1.05, ++rows) {
    for (uint32_t column = 0; column <= columns; ++column) {
      const double x = ((2.0 * column / columns) - 1.0) * width * z;
      mesh.vertices.push_back({static_cast<float>(origin[0] + x), static_cast<float>(y + (wave * (std::sin(x * 0.8) + std::sin((z * 0.5) + (x * 0.3))))), static_cast<float>(origin[1] + z)});
    }
  }
  for (uint32_t row = 0; row + 1 < rows; ++row) {
    for (uint32_t column = 0; column < columns; ++column) {
      const uint32_t at = (row * (columns + 1)) + column;
      mesh.indices.insert(mesh.indices.end(), {at, at + columns + 1, at + 1, at + 1, at + columns + 1, at + columns + 2});
    }
  }
  mesh.vertex_buffer = MakeBuffer<std::array<float, 3>>(mesh.vertices, D3D11_BIND_VERTEX_BUFFER);
  mesh.index_buffer = MakeBuffer<uint32_t>(mesh.indices, D3D11_BIND_INDEX_BUFFER);
  return mesh;
}

constexpr const char* VERTEX_SOURCE = R"(
cbuffer camera : register(b0) { float4 rows[4]; }
struct Out {
  float4 position : SV_Position;
#if SEA
  float3 colour : COLOR0; float4 world : TEXCOORD1; float4 overlay : TEXCOORD2; float4 orders : TEXCOORD3; float3 unread : TEXCOORD4; float4 waves : TEXCOORD5; float4 reach : TEXCOORD6;
#elif RIVER
  float4 world : TEXCOORD0; float3 a : TEXCOORD2; float4 b : TEXCOORD4; float4 c : TEXCOORD5; float4 d : TEXCOORD6; float4 e : TEXCOORD1; float2 f : TEXCOORD7;
#else
  float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 world : TEXCOORD3; float4 c : TEXCOORD4;
#endif
};
Out main(float3 at : POSITION) {
  Out o = (Out)0;
  o.position = float4(dot(rows[0], float4(at, 1)), dot(rows[1], float4(at, 1)), dot(rows[2], float4(at, 1)), dot(rows[3], float4(at, 1)));
  o.world = float4(at, o.position.w);
  const float4 uv = float4(at.xz * 0.11, at.zx * 0.07);
#if SEA
  // The two overlays' places: the shader fades them where y / w is over 0.4, and the water is ahead (z > 0).
  o.colour = 1; o.overlay = o.orders = float4(at.x * 0.02, -at.z * 0.02, 0, 1); o.waves = uv; o.reach = o.position.wwww;
#elif RIVER
  o.a = float3(uv.xy, 1); o.b = uv; o.c = uv * 1.3 + 0.2; o.d = uv * 0.7 + 0.4; o.e = uv + 0.6; o.f = uv.xy;
#else
  o.a = uv; o.b = uv.zwxy * 1.3; o.c = uv;
#endif
  return o;
})";

// All a run needs of the size of the targets.
struct Scene {
  View view = FULL;
  Camera camera;
  std::array<Texture, 3> gbuffer;
  Texture light, bed_depth;
  Depth depth;
  Texture late_depth, late_surface, visibility, tint;  // the bridge's
  Texture answer_visibility, answer_tint;              // what the helper "traces"
  Texture bed_occlusion, bed_tint;                     // t49 and t50 of today
  ComPtr<ID3D11Buffer> vertex_camera, camera_constants, shadow_constants, lighting, fog, wind, ocean, campaign, view_share;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> inputs;  // normal map, sky cube, refraction
  // The sea's: its slopes, the foam's pictures, and the orders' picture in parts and over all of it.
  ComPtr<ID3D11ShaderResourceView> swell, foam, orders, orders_whole;
  ID3D11ShaderResourceView* bound_orders = nullptr;
  ComPtr<ID3D11ShaderResourceView> caustics;
  bool caustics_bound = false;  // they fade in the late shadow: a single draw can not show that, so the references go without them
  ComPtr<ID3D11SamplerState> linear, comparison;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11DepthStencilState> game_depth;
  ComPtr<ID3D11RasterizerState> rasterizer, cull_back;  // the river's and the plane's, as recorded
  ComPtr<ID3D11BlendState> blend;                       // null: off
  // C9's: the seas' own test of the stencil (null: game_depth), the moving sea's targets 6 and 7, and what a frame draws before its waters.
  ComPtr<ID3D11DepthStencilState> sea_depth;
  std::array<Texture, 2> sea_motion;
  std::function<void()> ship;
};
Scene scene;
constexpr UINT STENCIL_REFERENCE = 5;
constexpr std::array<float, 4> BLEND_FACTOR = {0.7f, 0.7f, 0.7f, 0.7f};

// The host late_light asks, as the wiring gives it.
constexpr std::array<float, 4> BOUNCED = {0.5f, 0.25f, 0.125f, 1.f};  // the helper's answer: the light the rays bring, everywhere
constexpr std::array<float, 4> TORCHED = {0.3f, 0.8f, 0.1f, 1.f};     // and the torches'
struct HostState {
  late_light::Frame frame;
  uint32_t requests = 0;
  std::array<UINT, 2> requested_size = {};
  uint32_t requested_layer = UINT32_MAX;
  uint32_t waits = 0;
  enum : uint8_t { GIVEN,
                   ALPHA_0,
                   NONE } answer = GIVEN;
  bool torches_answered = true;  // else the torches' texture is left as the add-on hands it over
  bool today_in_dark = false;     // a fault: the dark draw with today's build
  bool caustics_in_dark = false;  // a fault: with the caustics
  bool unruled_in_dark = false;   // a fault: the sea's without its rule
  bool fog_in_dark = false;       // a fault: the ropes' or the rivers' with the fog's sun shadowed
  bool bright_in_dark = false;    // a fault: one light read bright
  bool rows_from_map = false;     // a fault: the frame's places not from the eye
  bool old_fog_in_dark = false;   // a fault: the ropes' or the rivers' made before Fog Strength's patch
  ID3D11VertexShader* moving_vertex_shader = nullptr;  // a moving draw left its own bound: the game's to put back (object_motion.hpp)
  ID3D11ShaderResourceView* smoke = nullptr;
  std::function<void()> asked_for_rope;  // R7's: a rope's build is asked for, its group's textures just made
};
HostState host_state;
late_light::Frame HostFrame() { return host_state.frame; }
std::span<const uint8_t> HostWholeLight(uint32_t pixel_shader) {
  if (const auto rope = std::ranges::find(ropes, pixel_shader, &Rope::pixel_hash); rope != ropes.end()) {
    if (host_state.asked_for_rope) host_state.asked_for_rope();
    if (host_state.old_fog_in_dark) return rope->old_fog_code;
    return host_state.today_in_dark ? rope->today_code : (host_state.fog_in_dark ? rope->fog_shadowed_code : rope->whole_light_code);
  }
  const auto& water = *std::ranges::find(waters, pixel_shader, &Water::pixel_hash);
  if (host_state.unruled_in_dark) return water.unruled_code;
  if (host_state.old_fog_in_dark) return water.old_fog_code;
  if (host_state.bright_in_dark) return water.bright_code;
  if (host_state.fog_in_dark) return water.fog_shadowed_code;
  return host_state.today_in_dark ? water.today_code : (host_state.caustics_in_dark ? water.caustics_code : water.whole_light_code);
}
void HostBeforeSharedWrites(ID3D11DeviceContext*) { ++host_state.waits; }
// As object_motion.hpp RestoreBindings: once, whoever asks first.
void HostRestoreBindings(ID3D11DeviceContext* native) {
  if (auto* const games = std::exchange(host_state.moving_vertex_shader, nullptr); games != nullptr) native->VSSetShader(games, nullptr, 0);
}
bool HostTrace(ID3D11DeviceContext* native, uint32_t layer) {
  HostRestoreBindings(native);  // under NRD the request asks for the late surfaces' motion
  ++host_state.requests;
  host_state.requested_layer = layer;
  host_state.requested_size = host_state.frame.render_size;
  if (host_state.answer == HostState::NONE) return false;
  native->CopyResource(scene.visibility.texture.Get(), scene.answer_visibility.texture.Get());
  if (host_state.answer == HostState::GIVEN) native->CopyResource(scene.tint.texture.Get(), scene.answer_tint.texture.Get());
  if (auto* const bounce = host_state.frame.textures.bounce_target; bounce != nullptr) native->ClearUnorderedAccessViewFloat(bounce, BOUNCED.data());
  if (auto* const torches = host_state.frame.textures.torches_target; torches != nullptr && host_state.torches_answered) {
    native->ClearUnorderedAccessViewFloat(torches, TORCHED.data());
  }
  return true;
}

ID3D11ShaderResourceView* HostSmoke(ID3D11DeviceContext*, ID3D11ShaderResourceView*) { return host_state.smoke; }

using Pattern = std::array<uint8_t, 4> (*)(UINT x, UINT y);  // a visibility's code and a filter's three (1 - the filter)
std::array<uint8_t, 4> AllShadow(UINT, UINT) { return {0, 0, 0, 0}; }
std::array<uint8_t, 4> AllLit(UINT, UINT) { return {255, 0, 0, 0}; }
std::array<uint8_t, 4> Columns(UINT x, UINT) { return {static_cast<uint8_t>((x / 3) % 2 == 0 ? 0 : 255), 0, 0, 0}; }
std::array<uint8_t, 4> Between(UINT x, UINT y) {
  return {static_cast<uint8_t>(1 + (((x * 7) + (y * 13)) % 254)), static_cast<uint8_t>(x * 3), static_cast<uint8_t>(y * 5), static_cast<uint8_t>((x + y) * 11)};
}
std::array<uint8_t, 4> Bed(UINT x, UINT y) {
  return {static_cast<uint8_t>((x * 5) + (y * 3)), static_cast<uint8_t>((x * 2) % 128), static_cast<uint8_t>(y % 128), static_cast<uint8_t>(((x * 3) + y) % 128)};
}
// `occlusion`: 1 - the visibility, as t49 has it.
void Fill(const Texture& visibility, const Texture& tint, Pattern pattern, bool occlusion) {
  static std::vector<uint8_t> shares(PIXELS);
  static std::vector<uint32_t> tints(PIXELS);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const auto [share, red, green, blue] = pattern(x, y);
      shares[(size_t{y} * WIDTH) + x] = occlusion ? static_cast<uint8_t>(255 - share) : share;
      tints[(size_t{y} * WIDTH) + x] = red | (uint32_t{green} << 8) | (uint32_t{blue} << 16) | 0xFF000000u;
    }
  }
  context->UpdateSubresource(visibility.texture.Get(), 0, nullptr, shares.data(), WIDTH, 0);
  context->UpdateSubresource(tint.texture.Get(), 0, nullptr, tints.data(), WIDTH * 4, 0);
}

void SetCamera(const Camera& camera) {
  scene.camera = camera;
  std::array<float, 36 * 4> words = {};
  const auto put = [&words](size_t row, const Matrix& matrix) {
    for (size_t at = 0; at < 16; ++at) words[(row * 4) + at] = static_cast<float>(matrix[at / 4][at % 4]);
  };
  for (size_t at = 0; at < 3; ++at) words[at] = static_cast<float>(camera.eye[at]);
  put(1, camera.view);
  put(5, camera.projection);
  put(9, camera.view_projection);
  put(13, Inverse(camera.view));
  put(17, Inverse(camera.projection));
  put(21, Inverse(camera.view_projection));
  const std::array<float, 4> size = {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT}, open = {-1e30f, -1e30f, 1e30f, 1e30f};
  for (const size_t row : {27, 29, 30}) std::ranges::copy(size, words.begin() + static_cast<ptrdiff_t>(row * 4));
  std::ranges::copy(open, words.begin() + (34 * 4));
  scene.camera_constants = MakeBuffer<float>(words, D3D11_BIND_CONSTANT_BUFFER);
  scene.vertex_camera = MakeBuffer<float>(std::span<const float>(words).subspan(9 * 4, 16), D3D11_BIND_CONSTANT_BUFFER);
  // As the wiring hands it on (rt_core.hpp's positions): from the eye, the depth from the far plane.
  Matrix from_eye = camera.view_projection;
  for (auto& row : from_eye) {
    for (size_t axis = 0; axis < 3 && !host_state.rows_from_map; ++axis) row[3] += row[axis] * camera.eye[axis];
  }
  for (size_t column = 0; column < 4; ++column) from_eye[2][column] -= from_eye[3][column];
  const Matrix clip_to_eye = Inverse(from_eye);
  for (size_t at = 0; at < 16; ++at) host_state.frame.clip_to_eye[at] = static_cast<float>(clip_to_eye[at / 4][at % 4]);
  for (size_t at = 0; at < 3; ++at) host_state.frame.camera[at] = static_cast<float>(camera.eye[at]);
}

// The game's targets and its drawing state for a water draw; `depth_only` leaves the pixel shader's part out.
void BindGame(const Water& water) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(scene.view.width), .Height = static_cast<float>(scene.view.height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState((water.river ? scene.rasterizer : scene.cull_back).Get());
  const std::array<ID3D11RenderTargetView*, 4> targets = {scene.gbuffer[0].rtv.Get(), scene.gbuffer[1].rtv.Get(), scene.gbuffer[2].rtv.Get(), scene.light.rtv.Get()};
  context->OMSetRenderTargets(4, targets.data(), scene.depth.dsv.Get());
  context->OMSetDepthStencilState(scene.game_depth.Get(), STENCIL_REFERENCE);
  if (water.sea && scene.sea_depth) {
    const std::array<ID3D11RenderTargetView*, 8> moving = {targets[0], targets[1], targets[2], targets[3], nullptr, nullptr, scene.sea_motion[0].rtv.Get(), scene.sea_motion[1].rtv.Get()};
    context->OMSetRenderTargets(8, moving.data(), scene.depth.dsv.Get());
    context->OMSetDepthStencilState(scene.sea_depth.Get(), 0);
  }
  context->OMSetBlendState(scene.blend.Get(), BLEND_FACTOR.data(), 0xFFFFFFFF);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetInputLayout(scene.layout.Get());
  context->VSSetShader(water.vertex_shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, scene.vertex_camera.GetAddressOf());
  context->GSSetShader(nullptr, nullptr, 0);
  std::array<ID3D11Buffer*, 6> constants = {scene.camera_constants.Get(), scene.shadow_constants.Get(), scene.lighting.Get(), scene.fog.Get(), scene.wind.Get()};
  if (!water.shadow_map) constants = {scene.camera_constants.Get(), scene.lighting.Get(), scene.fog.Get(), scene.wind.Get(), nullptr};
  if (water.sea) constants[water.shadow_map ? 3 : 2] = scene.ocean.Get();
  // Its fog of war off (all 0), then the sea's detail, the map's size and the waves' scales.
  if (water.lake) constants = {scene.camera_constants.Get(), scene.lighting.Get(), scene.shadow_constants.Get(), scene.ocean.Get(), scene.campaign.Get(), scene.campaign.Get()};
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetConstantBuffers(12, 1, scene.view_share.GetAddressOf());
  std::array<ID3D11ShaderResourceView*, 11> views = {scene.inputs[0].Get(), scene.inputs[1].Get(), scene.inputs[2].Get(), scene.bed_depth.srv.Get(), water.river ? scene.inputs[1].Get() : nullptr};
  if (water.sea) {
    views = {scene.inputs[0].Get(), scene.swell.Get(), scene.swell.Get(), scene.bed_depth.srv.Get(), scene.inputs[1].Get(), scene.inputs[2].Get(), nullptr, scene.bound_orders};
    views[water.shadow_map ? 9 : 8] = scene.foam.Get();
    views[water.shadow_map ? 10 : 9] = scene.inputs[2].Get();
  }
  if (water.lake) views = {scene.inputs[2].Get(), scene.inputs[0].Get(), scene.swell.Get(), scene.swell.Get(), scene.bed_depth.srv.Get(), scene.inputs[1].Get(), scene.inputs[2].Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::array<ID3D11SamplerState*, 11> samplers;
  samplers.fill(scene.linear.Get());
  if (water.shadow_map) samplers[water.river ? 2 : 1] = scene.comparison.Get();
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
}
void BindMesh(const Mesh& mesh) {
  constexpr UINT STRIDE = 12, OFFSET = 0;
  context->IASetVertexBuffers(0, 1, mesh.vertex_buffer.GetAddressOf(), &STRIDE, &OFFSET);
  context->IASetIndexBuffer(mesh.index_buffer.Get(), DXGI_FORMAT_R32_UINT, 0);
}
void BindShadow(ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* tint) {
  const std::array<ID3D11ShaderResourceView*, 2> views = {occlusion, tint};
  context->PSSetShaderResources(49, 2, views.data());
}

// Fog Strength of the pictures (1: the game's fog, nothing at its slot).
float fog_strength = 1.f;
// Its hook around the game's draw of `pixel_shader`, as the add-on runs it: first of the draw's hooks, its finalize callback behind all of them.
class FogHook {
 public:
  explicit FogHook(uint32_t pixel_shader) {
    if (!std::ranges::binary_search(fog_layers::LAYERS, pixel_shader)) return;
    game_device_.native = device;
    list_.owner = &game_device_;
    list_.native = context;
    fog_layers::Update(fog_strength);
    result_ = fog_layers::OnFogLayerDraw(command_);
  }
  FogHook(const FogHook&) = delete;
  FogHook& operator=(const FogHook&) = delete;
  ~FogHook() {
    if (result_.finalize_callback != nullptr) result_.finalize_callback(command_, nullptr);
  }

 private:
  using Command = renodx::utils::command_action::CommandContext<DrawIndexedArguments>;
  mock::Device game_device_;
  mock::CommandList list_;
  Command command_ = {.cmd_list = &list_};
  renodx::utils::command_action::CallbackResult<Command> result_;
};
// The strength for a reference's draw, by the test's own buffer; taken off again with nullptr.
void BindStrength(bool on) {
  const ComPtr<ID3D11Buffer> buffer = (on && fog_strength != 1.f) ? MakeBuffer<float>(std::array<float, 4>{fog_strength, 1.f, 0.f, 0.f}, D3D11_BIND_CONSTANT_BUFFER) : nullptr;
  context->PSSetConstantBuffers(fog_layers::SLOT, 1, buffer.GetAddressOf());
}

struct WaterDraw {
  size_t water = RIVER;
  const Mesh* mesh = nullptr;
  std::function<void()> before;  // what the game draws between the water before and this one
};
// A fault's hands on a run: after the module took a draw, before the game's; after the game's; before the mix.
struct Hooks {
  std::function<void(size_t draw)> taken, drawn;
  std::function<void()> before_mix;
};

// The frame's start: the opaque light and an empty depth.
constexpr std::array<float, 4> GROUND = {0.35f, 0.21f, 0.13f, 1.f};
void Clear() {
  ++host_state.frame.number;
  constexpr std::array<float, 4> GREY = {0.5f, 0.5f, 0.5f, 0.5f};
  for (const auto& target : scene.gbuffer) context->ClearRenderTargetView(target.rtv.Get(), GREY.data());
  context->ClearRenderTargetView(scene.light.rtv.Get(), GROUND.data());
  context->ClearDepthStencilView(scene.depth.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  if (scene.ship) scene.ship();
}

// The waters through the module; the answer: how many it took.
uint32_t DrawLate(std::span<const WaterDraw> draws, const Hooks& hooks = {}) {
  uint32_t taken_draws = 0;
  for (size_t at = 0; at < draws.size(); ++at) {
    const auto& [index, mesh, before] = draws[at];
    if (before) before();
    BindGame(waters[index]);
    BindMesh(*mesh);
    context->PSSetShader(waters[index].today.Get(), nullptr, 0);
    BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
    if (scene.caustics_bound) context->PSSetShaderResources(51, 1, scene.caustics.GetAddressOf());
    const DrawIndexedArguments arguments = {.index_count = static_cast<uint32_t>(mesh->indices.size()), .instance_count = 1};
    twattila::frame_history::campaign_frames = (waters[index].lake ? 3u : 0u);
    const FogHook fog(waters[index].pixel_hash);
    const bool taken = late_light::internal::BeforeDraw(context.Get(), waters[index].pixel_hash, waters[index].vertex_hash, arguments);
    twattila::frame_history::campaign_frames = 0;
    if (taken && hooks.taken) hooks.taken(at);
    context->DrawIndexedInstanced(arguments.index_count, 1, 0, 0, 0);
    if (taken) {
      if (hooks.drawn) hooks.drawn(at);
      late_light::internal::AfterDraw(arguments);
      ++taken_draws;
    }
    ID3D11ShaderResourceView* const none = nullptr;
    context->PSSetShaderResources(51, 1, &none);
  }
  return taken_draws;
}
// The waters drawn once with `build`, its t49 and t50: the reference.
std::vector<uint32_t> Reference(std::span<const WaterDraw> draws, bool whole_light, ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* tint) {
  Clear();
  for (const auto& [index, mesh, before] : draws) {
    if (before) before();
    BindGame(waters[index]);
    BindMesh(*mesh);
    context->PSSetShader((whole_light ? waters[index].whole_light : waters[index].today).Get(), nullptr, 0);
    BindShadow(occlusion, tint);
    ID3D11ShaderResourceView* const caustics = scene.caustics_bound ? scene.caustics.Get() : nullptr;
    context->PSSetShaderResources(51, 1, &caustics);
    BindStrength(true);
    context->DrawIndexedInstanced(static_cast<UINT>(mesh->indices.size()), 1, 0, 0, 0);
    BindStrength(false);
  }
  return Read<uint32_t>(scene.light.texture.Get());
}
// One late frame with the helper's answer `pattern`: the light after its mix.
std::vector<uint32_t> Late(std::span<const WaterDraw> draws, Pattern pattern, const Hooks& hooks = {}) {
  Fill(scene.answer_visibility, scene.answer_tint, pattern, false);
  Clear();
  DrawLate(draws, hooks);
  if (hooks.before_mix) hooks.before_mix();
  late_light::OnReader(context.Get());
  return Read<uint32_t>(scene.light.texture.Get());
}

void MakeScene(const View& view) {
  constexpr UINT TARGET = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  const bool first = !scene.light.texture;
  scene.view = view;
  if (first) {
    for (auto& target : scene.gbuffer) target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    scene.light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, TARGET);
    scene.bed_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, TARGET);
    scene.depth = MakeDepth(WIDTH, HEIGHT, true);
    scene.late_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, TARGET);
    scene.late_surface = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_SNORM, TARGET);
    scene.visibility = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    scene.tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    scene.answer_visibility = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    scene.answer_tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    scene.bed_occlusion = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    scene.bed_tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    Fill(scene.bed_occlusion, scene.bed_tint, Bed, true);

    // The plane's and river's own inputs: a normal map (its y and w read), a sky, what shows through the water, the caustics' tile.
    constexpr UINT TILE = 256;
    std::vector<uint32_t> normals(size_t{TILE} * TILE), below(size_t{TILE} * TILE), swell(size_t{TILE} * TILE), orders(size_t{TILE} * TILE);
    // Its brightness here (8.26, from the sun's colour) x these codes is no whole step of the light's format, so S4's sums can not fall on two sides of one.
    const std::vector<uint32_t> orders_whole(size_t{TILE} * TILE, 200u | (120u << 8) | (60u << 16) | 0xFF000000u);
    std::vector<float> caustic(size_t{TILE} * TILE);
    for (UINT y = 0; y < TILE; ++y) {
      for (UINT x = 0; x < TILE; ++x) {
        const double u = x * (2.0 * 3.14159265358979 / TILE), v = y * (2.0 * 3.14159265358979 / TILE);
        const auto code = [](double value) { return static_cast<uint32_t>(std::lround(127.5 + (value * 127.5))); };
        normals[(size_t{y} * TILE) + x] = (code(0.12 * std::sin((3 * u) + v)) << 8) | (code(0.12 * std::cos((2 * v) - u)) << 24);
        below[(size_t{y} * TILE) + x] = code(0.3 * std::sin(u)) | (code(0.4 * std::cos(v)) << 8) | (code(0.2 * std::sin(u + v)) << 16) | 0xFF000000u;
        swell[(size_t{y} * TILE) + x] = code(0.05 * std::sin((2 * u) + v)) | (code(0.05 * std::cos(v - u)) << 8);
        orders[(size_t{y} * TILE) + x] = (below[(size_t{y} * TILE) + x] & 0xFFFFFFu) | (code(std::sin(u) * std::cos(2 * v)) << 24);
        caustic[(size_t{y} * TILE) + x] = static_cast<float>(0.5 + (0.45 * std::sin(5 * u) * std::sin(4 * v)));
      }
    }
    const auto tile = [&](DXGI_FORMAT format, const void* texels, UINT layers) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = TILE, .Height = TILE, .MipLevels = 1, .ArraySize = layers, .Format = format, .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = layers == 6 ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u};
      const std::vector<D3D11_SUBRESOURCE_DATA> init(layers, {.pSysMem = texels, .SysMemPitch = TILE * 4});
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> made;
      device->CreateTexture2D(&desc, init.data(), &texture);
      device->CreateShaderResourceView(texture.Get(), nullptr, &made);
      return made;
    };
    scene.inputs = {tile(DXGI_FORMAT_R8G8B8A8_UNORM, normals.data(), 1), tile(DXGI_FORMAT_R8G8B8A8_UNORM, below.data(), 6), tile(DXGI_FORMAT_R8G8B8A8_UNORM, below.data(), 1)};
    scene.caustics = tile(DXGI_FORMAT_R32_FLOAT, caustic.data(), 1);
    scene.swell = tile(DXGI_FORMAT_R8G8B8A8_UNORM, swell.data(), 1);
    scene.foam = tile(DXGI_FORMAT_R8G8B8A8_UNORM, below.data(), 2);
    scene.orders = tile(DXGI_FORMAT_R8G8B8A8_UNORM, orders.data(), 1);
    scene.orders_whole = tile(DXGI_FORMAT_R8G8B8A8_UNORM, orders_whole.data(), 1);
    const D3D11_SAMPLER_DESC linear = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
    D3D11_SAMPLER_DESC comparison = linear;
    comparison.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    comparison.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    device->CreateSamplerState(&linear, &scene.linear);
    device->CreateSamplerState(&comparison, &scene.comparison);
    const D3D11_DEPTH_STENCILOP_DESC mark = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
    const D3D11_DEPTH_STENCIL_DESC game_depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF, .FrontFace = mark, .BackFace = mark};
    device->CreateDepthStencilState(&game_depth, &scene.game_depth);
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    device->CreateRasterizerState(&rasterizer, &scene.rasterizer);
    const D3D11_RASTERIZER_DESC cull_back = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
    device->CreateRasterizerState(&cull_back, &scene.cull_back);

    // The captured battle's light with a sun ahead of the camera; no shadow map (its split count 0); a light fog.
    std::array<float, 12 * 4> lighting = {};
    const std::map<std::string_view, size_t> places = {{"g_apply_environment_specular", 0}, {"sun_colour", 4}, {"ambient_cube_lr", 8}, {"ambient_cube_tb", 16}, {"ambient_cube_fb", 24}, {"g_hdr_on", 44}, {"g_ssr_enabled", 45}};
    for (const auto& constant : CAPTURED_CONSTANTS) {
      if (const auto place = places.find(constant.variable); std::string_view(constant.buffer) == "lighting_VS_PS" && place != places.end()) {
        for (size_t at = 0; at < constant.words.size(); ++at) lighting[place->second + at] = std::bit_cast<float>(constant.words[at]);
      }
    }
    std::ranges::copy(std::array<float, 3>{0.f, -0.287f, -0.958f}, lighting.begin() + 1);
    std::ranges::copy(std::array<float, 12>{0.05f, 0.12f, 0.15f, 0.f, 0.1f, 0.2f, 0.2f, 0.f, 0.6f, 0.8f, 0.85f, 0.95f}, lighting.begin() + 32);
    lighting[44] = 1.f;
    lighting[45] = 0.f;
    std::printf("Sun colour %.3g %.3g %.3g\n", lighting[4], lighting[5], lighting[6]);
    scene.lighting = MakeBuffer<float>(lighting, D3D11_BIND_CONSTANT_BUFFER);
    scene.shadow_constants = MakeBuffer<float>(std::array<float, 48 * 4>{}, D3D11_BIND_CONSTANT_BUFFER);
    scene.fog = MakeBuffer<float>(std::array<float, 12>{0.4f, 0.5f, 0.6f, 0.4f, 0.5f, 0.5f, 0.f, 100.f, 0.f, 0.5f, 0.01f, 0.f}, D3D11_BIND_CONSTANT_BUFFER);
    scene.wind = MakeBuffer<float>(std::array<float, 4>{}, D3D11_BIND_CONSTANT_BUFFER);
    // OceanSharedConstants: the detail's scales and speeds, how fast the water hides its ground, the foam's two pictures and their mix.
    scene.ocean = MakeBuffer<float>(std::array<float, 5 * 4>{0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 3.f, 5.f, 0.f, 0.f, 0.1f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.5f, 0.f}, D3D11_BIND_CONSTANT_BUFFER);
    // campaign_ocean_cb's two scales (row 0) and campaign_CB's map size (row 1): the lake reads one of the two at each slot.
    scene.campaign = MakeBuffer<float>(std::array<float, 8>{0.11f, 0.07f, 0.f, 0.f, 678.f, 556.f, 0.f, 0.f}, D3D11_BIND_CONSTANT_BUFFER);
    const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
    for (auto& water : waters) {
      const auto code = Compile(std::format("#define RIVER {}\n#define SEA {}\n{}", water.river ? 1 : 0, water.sea ? 1 : 0, VERTEX_SOURCE), "vs_5_0");
      device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &water.vertex_shader);
      if (!scene.layout) device->CreateInputLayout(&element, 1, code->GetBufferPointer(), code->GetBufferSize(), &scene.layout);
    }
  }
  const std::array<float, 2> share = {static_cast<float>(view.width) / WIDTH, static_cast<float>(view.height) / HEIGHT};
  scene.view_share = view.width == WIDTH ? nullptr : MakeBuffer<float>(std::array<float, 4>{share[0], share[1], share[0], share[1]}, D3D11_BIND_CONSTANT_BUFFER);
  twattila::frame_history::render_width = view.width;
  twattila::frame_history::render_height = view.height;
  const late_light::Textures textures = {
      .depth_target = scene.late_depth.rtv.Get(), .depth = scene.late_depth.srv.Get(), .surface_target = scene.late_surface.rtv.Get(), .surface = scene.late_surface.srv.Get(), .visibility = scene.visibility.srv.Get(), .tint = scene.tint.srv.Get(), .tint_target = scene.tint.uav.Get(), .width = WIDTH, .height = HEIGHT};
  host_state.frame = {.number = host_state.frame.number + 1, .shadows_only = true, .traced = true, .occluded = true, .occlusion = scene.bed_occlusion.srv.Get(), .tint = scene.bed_tint.srv.Get(), .render_size = {view.width, view.height}, .textures = textures};
  scene.blend.Reset();
  scene.sea_depth.Reset();
  scene.ship = nullptr;
  scene.caustics_bound = false;
  scene.bound_orders = scene.orders.Get();
  SetCamera(MakeCamera({0.0, 3.0, 0.0}, 0.2));
  // The bed, 1.5 m under the water: its depth, as the game's copy has it.
  static const Mesh bed = Grid({0, 0}, -1.5, 0.0, 1.0, 3000.0, 1.6);
  static const auto depth_shader = PixelShader("float main(float4 position : SV_Position) : SV_Target0 { return position.z; }");
  BindGame(waters[RIVER]);
  BindMesh(bed);
  constexpr std::array<float, 4> FAR_AWAY = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(scene.bed_depth.rtv.Get(), FAR_AWAY.data());
  context->ClearDepthStencilView(scene.depth.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  ID3D11ShaderResourceView* const none = nullptr;
  context->PSSetShaderResources(3, 1, &none);
  context->OMSetRenderTargets(1, scene.bed_depth.rtv.GetAddressOf(), scene.depth.dsv.Get());
  context->PSSetShader(depth_shader.Get(), nullptr, 0);
  context->DrawIndexedInstanced(static_cast<UINT>(bed.indices.size()), 1, 0, 0, 0);
}

struct Result {
  bool pass = false;
  std::string text;
};

// The dark light of the waters late_light took; where it took none, no texture: drawn nowhere.
std::vector<uint32_t> WaterDark() {
  auto* const dark = late_light::internal::objects.layers[0].dark.texture.Get();
  return (dark != nullptr ? Read<uint32_t>(dark) : std::vector<uint32_t>(PIXELS, UINT32_MAX));
}

Mesh sea, sea_above, raft, box;  // y about 0; 0.4; 1 (12 m x 24 m ahead); a solid thing at 2

// C1: v 0 and v 1 are the whole-light build at t49 = 1 without caustics and the game's draw lit with them, bit for bit; at least
// 10 % of the pixels sun-lit.
Result Ends(const View& view, size_t water, const Hooks& hooks = {}) {
  MakeScene(view);
  scene.caustics_bound = true;
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  const auto shadowed = Late(draws, AllShadow, hooks);
  const auto dark = WaterDark();
  const auto lit = Late(draws, AllLit, hooks);
  const auto lit_reference = Reference(draws, false, nullptr, nullptr);
  const Texture black = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(black.rtv.Get(), ONE.data());
  scene.caustics_bound = false;
  const auto dark_reference = Reference(draws, true, black.srv.Get(), nullptr);
  size_t wrong_dark = 0, wrong_lit = 0, water_pixels = 0, sun_lit = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    wrong_dark += shadowed[at] != dark_reference[at] ? 1 : 0;
    wrong_lit += lit[at] != lit_reference[at] ? 1 : 0;
    water_pixels += Drawn(dark[at]) ? 1 : 0;
    sun_lit += lit_reference[at] != dark_reference[at] ? 1 : 0;
  }
  const double share = water_pixels == 0 ? 0.0 : 100.0 * static_cast<double>(sun_lit) / static_cast<double>(water_pixels);
  return {wrong_dark == 0 && wrong_lit == 0 && share >= 10.0, std::format("{} water pixels, {:.1f} % sun-lit; v 0: {} wrong, v 1: {} wrong", water_pixels, share, wrong_dark, wrong_lit)};
}

// S4: the orders' picture over the whole sea is no light (forward_shadows.hpp READ_RULES): v 0 = v 1 there, bit for bit; without
// the picture at least 10 % of the same pixels differ.
Result Orders(size_t water) {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  scene.bound_orders = scene.orders_whole.Get();
  const auto shadowed = Late(draws, AllShadow);
  const auto dark = WaterDark();
  const auto lit = Late(draws, AllLit);
  scene.bound_orders = nullptr;
  const auto bare_shadowed = Late(draws, AllShadow);
  const auto bare_lit = Late(draws, AllLit);
  size_t water_pixels = 0, apart = 0, bare_apart = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (!Drawn(dark[at])) continue;
    ++water_pixels;
    apart += shadowed[at] != lit[at] ? 1 : 0;
    bare_apart += bare_shadowed[at] != bare_lit[at] ? 1 : 0;
  }
  return {apart == 0 && water_pixels > 1000000 && bare_apart * 10 >= water_pixels, std::format("{} water pixels, {} change with the shadow under the picture, {} without it", water_pixels, apart, bare_apart)};
}

// How far two pictures are, in codes, at the waters' pixels and outside them.
Result Within(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want, int limit) {
  std::array<size_t, 4> apart = {};  // 0, 1, 2, more
  int most = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    const int codes = Codes(got[at], want[at]);
    most = std::max(most, codes);
    ++apart[static_cast<size_t>(std::min(codes, 3))];
  }
  return {most <= limit, std::format("1 code {}, 2 codes {}, more {}; at most {}", apart[1], apart[2], apart[3], most)};
}
std::vector<uint32_t> BetweenReference(std::span<const WaterDraw> draws, Pattern pattern) {
  static const Texture occlusion = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE), tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  Fill(occlusion, tint, pattern, true);
  return Reference(draws, true, occlusion.srv.Get(), tint.srv.Get());
}

// C2: v 1/255 to 254/255 and a coloured filter: at most 2 codes from the whole-light build drawn once with that t49 / t50, and in
// each channel at most 0.15 codes in the mean (what the mix alone darkens or lightens).
Result Close(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want, const std::vector<uint32_t>& dark) {
  std::array<double, 3> sums = {};
  size_t pixels = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (!Drawn(dark[at])) continue;
    ++pixels;
    const auto apart = [&](int shift, uint32_t mask) { return static_cast<double>((got[at] >> shift) & mask) - static_cast<double>((want[at] >> shift) & mask); };
    sums[0] += apart(0, 0x7FFu), sums[1] += apart(11, 0x7FFu), sums[2] += apart(22, 0x3FFu);
  }
  auto result = Within(got, want, 2);
  for (auto& sum : sums) {
    sum /= static_cast<double>(std::max<size_t>(pixels, 1));
    result.pass = result.pass && std::abs(sum) <= 0.15;
  }
  result.text += std::format("; mean {:+.3f} {:+.3f} {:+.3f} codes", sums[0], sums[1], sums[2]);
  return result;
}
Result Middle(size_t water, const Hooks& hooks = {}) {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  const auto got = Late(draws, Between, hooks);
  const auto dark = WaterDark();
  return Close(got, BetweenReference(draws, Between), dark);
}
// C8: where the smoke's shadow map stands in for the rays, its share comes off their answer: smoke that takes the whole sun in every
// second three columns gives the full shadow there and C2's picture between them.
Result Smoke(const Hooks& hooks = {}) {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const Texture shade = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE), no_filter = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  Fill(shade, no_filter, Columns, true);
  host_state.smoke = shade.srv.Get();
  const auto got = Late(draws, Between, hooks);
  host_state.smoke = nullptr;
  const auto dark = WaterDark();
  const Pattern under_smoke = [](UINT x, UINT y) {
    auto answer = Between(x, y);
    if (Columns(x, y)[0] == 0) answer[0] = 0;
    return answer;
  };
  return Close(got, BetweenReference(draws, under_smoke), dark);
}
// The same with our Water Caustics, which fade with the visibility: against the two ends drawn into 32-bit floats and mixed there,
// cut to the light's format as a draw's store is.
Result Caustics(size_t water) {
  MakeScene(FULL);
  scene.caustics_bound = true;
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  const auto got = Late(draws, Between);
  const auto dark_codes = WaterDark();
  const Texture wide = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  const Texture black = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(black.rtv.Get(), ONE.data());
  const auto draw = [&](ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* caustics) {
    Clear();
    BindGame(waters[water]);
    BindMesh(sea);
    const std::array<ID3D11RenderTargetView*, 4> targets = {nullptr, nullptr, nullptr, wide.rtv.Get()};
    context->OMSetRenderTargets(4, targets.data(), scene.depth.dsv.Get());
    context->PSSetShader(waters[water].whole_light.Get(), nullptr, 0);
    BindShadow(occlusion, nullptr);
    context->PSSetShaderResources(51, 1, &caustics);
    context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
    return Read<std::array<float, 4>>(wide.texture.Get());
  };
  const auto lit = draw(nullptr, scene.caustics.Get());
  const auto dark = draw(black.srv.Get(), nullptr);
  auto want = got;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (!Drawn(dark_codes[at])) continue;
    const auto shares = Between(static_cast<UINT>(at % WIDTH), static_cast<UINT>(at / WIDTH));
    std::array<uint32_t, 3> codes = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      const double visibility = (shares[0] / 255.0) * (1.0 - (shares[channel + 1] / 255.0));
      const auto mixed = static_cast<float>((dark[at][channel] * (1.0 - visibility)) + (lit[at][channel] * visibility));
      // The float's exponent from 127 to 15, its mantissa cut to 6 or 5 bits; no light here is below 2^-14.
      const uint32_t mantissa = channel == 2 ? 5u : 6u;
      codes[channel] = (std::bit_cast<uint32_t>(mixed) >> (23u - mantissa)) - ((127u - 15u) << mantissa);
    }
    want[at] = codes[0] | (codes[1] << 11) | (codes[2] << 22);
  }
  return Close(got, want, dark_codes);
}

// C3: overlapping waters in three orders, both waters in one frame: each pixel the nearer one's, the late depth its depth. A solid
// thing drawn over them into the same targets keeps its pixels. `readable` false: a depth that takes no view.
Result Over(const View& view, const Hooks& hooks = {}, bool readable = true) {
  MakeScene(view);
  const auto kept_depth = scene.depth;
  if (!readable) scene.depth = MakeDepth(WIDTH, HEIGHT, false);
  const std::array<std::vector<WaterDraw>, 3> orders = {{{{PLANE, &raft}, {RIVER, &sea}}, {{RIVER, &sea}, {PLANE, &raft}}, {{RIVER, &sea}, {PLANE, &raft}, {RIVER, &sea_above}}}};
  static const auto solid = PixelShader(
      "struct Out { float4 a : SV_Target0; float4 b : SV_Target1; float4 c : SV_Target2; float4 light : SV_Target3; };\n"
      "Out main(float4 p : SV_Position) { Out o; o.a = o.b = o.c = 0.25; o.light = float4(3, 2, frac(p.x * 0.013), 1); return o; }");
  size_t wrong = 0, wrong_depth = 0, solid_pixels = 0, solid_changed = 0;
  for (const auto& order : orders) {
    const auto got = Late(order, Columns, hooks);
    const auto late_depth = Read<float>(scene.late_depth.texture.Get());
    const auto depth = Read<uint32_t>(scene.depth.texture.Get());
    const auto surface = Read<uint64_t>(scene.late_surface.texture.Get());
    const auto want = BetweenReference(order, Columns);
    for (size_t at = 0; at < PIXELS; ++at) {
      wrong += got[at] != want[at] ? 1 : 0;
      wrong_depth += (surface[at] >> 48) != 0 && std::abs((static_cast<double>(late_depth[at]) * 16777215.0) - (depth[at] & 0xFFFFFFu)) > 1.0 ? 1 : 0;
    }
    Hooks with_solid = hooks;
    std::vector<uint32_t> before, before_stencil;
    with_solid.before_mix = [&] {
      BindMesh(box);
      context->PSSetShader(solid.Get(), nullptr, 0);
      context->OMSetDepthStencilState(scene.game_depth.Get(), 9);
      context->DrawIndexedInstanced(static_cast<UINT>(box.indices.size()), 1, 0, 0, 0);
      before = Read<uint32_t>(scene.light.texture.Get());
      before_stencil = Read<uint32_t>(scene.depth.texture.Get());
    };
    const auto after = Late(order, AllShadow, with_solid);
    for (size_t at = 0; at < PIXELS; ++at) {
      if ((before_stencil[at] >> 24) != 9) continue;
      ++solid_pixels;
      solid_changed += before[at] != after[at] ? 1 : 0;
    }
  }
  scene.depth = kept_depth;
  return {wrong == 0 && wrong_depth == 0 && solid_changed == 0 && solid_pixels > 100000, std::format("{} wrong, {} wrong depths; {} solid pixels, {} changed", wrong, wrong_depth, solid_pixels, solid_changed)};
}

// C3 too: a solid sheet 8 steps of the 24-bit depth before the water (the game's planes, 1 m and 12987 m) keeps its light.
Result Thin(const Hooks& hooks = {}) {
  MakeScene(FULL);
  constexpr double NEAR_PLANE = 1.0, FAR_PLANE = 12987.0;
  Camera camera = MakeCamera({0.0, 3.0, 0.0}, 0.2);
  camera.projection[2] = {0, 0, FAR_PLANE / (FAR_PLANE - NEAR_PLANE), -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE)};
  camera.view_projection = Multiply(camera.projection, camera.view);
  SetCamera(camera);
  static const auto solid = PixelShader(
      "struct Out { float4 a : SV_Target0; float4 b : SV_Target1; float4 c : SV_Target2; float4 light : SV_Target3; };\n"
      "Out main(float4 p : SV_Position) { Out o; o.a = o.b = o.c = 0.25; o.light = float4(3, 2, 1, 1); return o; }");
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  Hooks with_solid = hooks;
  std::vector<uint32_t> before, stencil;
  with_solid.before_mix = [&] {
    // The water's own triangles, moved nearer by the depth bias.
    BindMesh(sea);
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthBias = -8, .DepthClipEnable = TRUE};
    ComPtr<ID3D11RasterizerState> biased;
    device->CreateRasterizerState(&rasterizer, &biased);
    context->RSSetState(biased.Get());
    context->PSSetShader(solid.Get(), nullptr, 0);
    context->OMSetDepthStencilState(scene.game_depth.Get(), 9);
    context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
    before = Read<uint32_t>(scene.light.texture.Get());
    stencil = Read<uint32_t>(scene.depth.texture.Get());
  };
  const auto after = Late(draws, AllShadow, with_solid);
  size_t pixels = 0, changed = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if ((stencil[at] >> 24) != 9) continue;
    ++pixels;
    changed += before[at] != after[at] ? 1 : 0;
  }
  return {changed == 0 && pixels > 100000, std::format("{} solid pixels, {} changed", pixels, changed)};
}

ComPtr<ID3D11DepthStencilState> StencilState(D3D11_DEPTH_WRITE_MASK write, UINT8 read_mask, const D3D11_DEPTH_STENCILOP_DESC& front, const D3D11_DEPTH_STENCILOP_DESC& back) {
  const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = write, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilEnable = TRUE, .StencilReadMask = read_mask, .StencilWriteMask = 0xFF, .FrontFace = front, .BackFace = back};
  ComPtr<ID3D11DepthStencilState> made;
  device->CreateDepthStencilState(&desc, &made);
  return made;
}
// The seas from here on as recorded: drawn where the stencil is 0, their motion at targets 6 and 7.
void SeaAsRecorded() {
  for (auto& target : scene.sea_motion) {
    if (!target.texture) target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET);
  }
  static const auto outside_bodies = StencilState(D3D11_DEPTH_WRITE_MASK_ALL, 0xFF, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INCR, D3D11_COMPARISON_EQUAL}, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_ZERO, D3D11_COMPARISON_NEVER});
  scene.sea_depth = outside_bodies;
}

// C9: the sea as the game draws it with ships near (states of the recorded frames, 10 of 56 with the sea): its depth alone, which
// writes stencil 0; closed bodies that leave another number where the sea's surface lies inside them (written where the depth
// test fails, on both sides); then placed water and the sea, which is drawn where the stencil is 0. At both ends each pixel is the
// game's own draw's, inside a body (5 to 30 % of the view) the light that was there; nothing of the late surface lies in it; the
// stencil and the moving sea's targets are as after the game's draws alone.
// `behind`: the depth-only draw 2 depth steps farther than the sea's own, as another vertex shader may leave it.
// `between`: the placed water first, then the depth-only draw and the bodies.
Result Hull(const View& view, size_t water, bool behind = false, bool between = false) {
  MakeScene(view);
  SeaAsRecorded();
  static const auto depth_alone = StencilState(D3D11_DEPTH_WRITE_MASK_ALL, 0, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS}, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS});
  static const auto body = StencilState(D3D11_DEPTH_WRITE_MASK_ZERO, 0xFF, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INCR, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_DECR, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS});
  static const auto a_step_behind = [] {
    D3D11_RASTERIZER_DESC desc = {};
    scene.cull_back->GetDesc(&desc);
    desc.DepthBias = 2;
    ComPtr<ID3D11RasterizerState> made;
    device->CreateRasterizerState(&desc, &made);
    return made;
  }();
  static const Mesh ship = [] {
    Mesh made;
    for (uint32_t corner = 0; corner < 8; ++corner) made.vertices.push_back({(corner & 1u) != 0u ? 4.f : -4.f, (corner & 2u) != 0u ? 1.f : -1.f, (corner & 4u) != 0u ? 14.f : 6.f});
    made.indices = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7};
    made.vertex_buffer = MakeBuffer<std::array<float, 3>>(made.vertices, D3D11_BIND_VERTEX_BUFFER);
    made.index_buffer = MakeBuffer<uint32_t>(made.indices, D3D11_BIND_INDEX_BUFFER);
    return made;
  }();
  static const Mesh berth = Grid({9.0, 0.0}, 0.3, 0.0, 8.0, 25.0, 0.1);
  scene.ship = [water, behind] {
    BindGame(waters[water]);
    // The G-buffer without the light, as recorded; the add-on tells the module of each bind.
    const std::array<ID3D11RenderTargetView*, 3> targets = {scene.gbuffer[0].rtv.Get(), scene.gbuffer[1].rtv.Get(), scene.gbuffer[2].rtv.Get()};
    context->OMSetRenderTargets(3, targets.data(), scene.depth.dsv.Get());
    late_light::OnBind(context.Get());
    context->PSSetShader(nullptr, nullptr, 0);
    const auto draw = [](const Mesh& mesh, const ComPtr<ID3D11DepthStencilState>& state) {
      BindMesh(mesh);
      context->OMSetDepthStencilState(state.Get(), 0);
      context->DrawIndexedInstanced(static_cast<UINT>(mesh.indices.size()), 1, 0, 0, 0);
    };
    if (behind) context->RSSetState(a_step_behind.Get());
    draw(sea, depth_alone);
    context->RSSetState(scene.rasterizer.Get());
    draw(ship, body);
  };
  Clear();
  const auto before = Read<uint32_t>(scene.depth.texture.Get());
  const uint32_t ground = Read<uint32_t>(scene.light.texture.Get())[0];
  constexpr size_t PLACED_WATER = 2;
  std::array<WaterDraw, 2> draws = {{{PLACED_WATER, &berth}, {water, &sea}}};
  if (between) draws[1].before = std::exchange(scene.ship, nullptr);
  const Texture black = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(black.rtv.Get(), ONE.data());
  size_t inside = 0, changed = 0, taken_inside = 0, wrong = 0, wrong_stencil = 0, water_pixels = 0;
  bool frame_right = true;
  for (const bool shadowed : {true, false}) {
    host_state.requests = 0;
    Hooks hooks;
    hooks.before_mix = [&] {
      std::array<ComPtr<ID3D11RenderTargetView>, 8> bound;
      context->OMGetRenderTargets(8, bound[0].GetAddressOf(), nullptr);
      frame_right = frame_right && bound[3] == scene.light.rtv && bound[6] == scene.sea_motion[0].rtv && bound[7] == scene.sea_motion[1].rtv;
    };
    const auto got = Late(draws, shadowed ? AllShadow : AllLit, hooks);
    frame_right = frame_right && host_state.requests == 1 && late_light::LastReport().draws == draws.size();
    const auto stencil = Read<uint32_t>(scene.depth.texture.Get());
    const auto dark = WaterDark();
    const auto surface = Read<uint64_t>(scene.late_surface.texture.Get());
    const auto want = Reference(draws, shadowed, shadowed ? black.srv.Get() : nullptr, nullptr);
    const auto want_stencil = Read<uint32_t>(scene.depth.texture.Get());
    for (size_t at = 0; at < PIXELS; ++at) {
      wrong += got[at] != want[at] ? 1 : 0;
      wrong_stencil += stencil[at] != want_stencil[at] ? 1 : 0;
      water_pixels += Drawn(dark[at]) ? 1 : 0;
      if ((before[at] >> 24) == 0) continue;
      ++inside;
      changed += got[at] != ground ? 1 : 0;
      taken_inside += Drawn(dark[at]) || (surface[at] >> 48) != 0 ? 1 : 0;
    }
  }
  const double share = 50.0 * static_cast<double>(inside) / (static_cast<double>(view.width) * view.height);
  return {frame_right && share >= 5.0 && share <= 30.0 && changed == 0 && taken_inside == 0 && wrong == 0 && wrong_stencil == 0 && water_pixels > 2000000,
          std::format("{:.1f} % of the view inside the body: {} changed, {} with a late surface; {} wrong, {} with another depth or stencil; {} water pixels; the frame {}", share, changed, taken_inside, wrong, wrong_stencil, water_pixels, frame_right ? "right" : "WRONG")};
}

// C4: the game blends at the light (0.7): as C2 against one blended draw; `layers` 2: a second water blended over the first.
Result Blending(const Hooks& hooks = {}, size_t layers = 2) {
  MakeScene(FULL);
  D3D11_BLEND_DESC desc = {.IndependentBlendEnable = TRUE};
  for (auto& target : desc.RenderTarget) target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  desc.RenderTarget[3] = {TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_INV_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  device->CreateBlendState(&desc, &scene.blend);
  const std::array<WaterDraw, 2> BOTH = {{{RIVER, &sea}, {PLANE, &raft}}};
  const std::span<const WaterDraw> draws = std::span(BOTH).first(layers);
  const auto got = Late(draws, Between, hooks);
  auto result = Within(got, BetweenReference(draws, Between), 2);
  result.pass = result.pass && late_light::LastReport().blended;
  return result;
}

// ONE and ZERO by ADD: a plain write with blending switched on.
constexpr D3D11_BLEND_DESC PLAIN_WRITE = {.RenderTarget = {{.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                                                            .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
// C4 too: a water that writes so stays a blended one (its `dark` begins as the light then, not at +INF, which a factor of 0 need not take
// away), and its picture is the one without blending.
Result PlainWater() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const auto want = Late(draws, Between);
  device->CreateBlendState(&PLAIN_WRITE, &scene.blend);
  auto result = Within(Late(draws, Between), want, 1);
  scene.blend.Reset();
  const auto& report = late_light::LastReport();
  result.pass = result.pass && report.draws == 1 && report.blended;
  result.text += std::format("; {} draws taken, {}", report.draws, (report.blended ? "as a blended one" : "NOT as a blended one"));
  return result;
}

// C4's two waters against the same blended draws into 32-bit floats: how far the light's format (each stored layer cut) puts the
// game's own draw and the module's mix from them, in codes, and each pixel where those two lie more than 2 codes apart.
// Told only: C4 judges.
std::string BlendingAgainstFloats() {
  const std::array<WaterDraw, 2> BOTH = {{{RIVER, &sea}, {PLANE, &raft}}};
  static const Texture occlusion = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE), tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  const auto got = Late(BOTH, Between);
  const auto dark = WaterDark();
  const auto lit = Read<uint32_t>(late_light::internal::objects.layers[0].light_copy.texture.Get());
  const auto want = BetweenReference(BOTH, Between);
  Fill(occlusion, tint, Between, true);
  const Texture wide = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  Clear();
  context->ClearRenderTargetView(wide.rtv.Get(), GROUND.data());
  for (const auto& [index, mesh, before] : BOTH) {
    BindGame(waters[index]);
    BindMesh(*mesh);
    const std::array<ID3D11RenderTargetView*, 4> targets = {nullptr, nullptr, nullptr, wide.rtv.Get()};
    context->OMSetRenderTargets(4, targets.data(), scene.depth.dsv.Get());
    context->PSSetShader(waters[index].whole_light.Get(), nullptr, 0);
    BindShadow(occlusion.srv.Get(), tint.srv.Get());
    context->DrawIndexedInstanced(static_cast<UINT>(mesh->indices.size()), 1, 0, 0, 0);
  }
  const auto exact = Read<std::array<float, 4>>(wide.texture.Get());
  // A value's place among the codes, with its fraction; and a code's value.
  const auto place = [](double value, int bits) {
    const int exponent = std::ilogb(value);
    return ((exponent + 15) + (std::ldexp(value, -exponent) - 1.0)) * (1 << bits);
  };
  const auto value = [](uint32_t code, int bits) { return std::ldexp(1.0 + (static_cast<double>(code & ((1u << bits) - 1u)) / (1 << bits)), static_cast<int>(code >> bits) - 15); };
  double most_got = 0.0, most_want = 0.0;
  size_t not_cut = 0;
  std::string far_pixels;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (Codes(got[at], want[at]) == 0 && got[at] == lit[at]) continue;
    const auto shares = Between(static_cast<UINT>(at % WIDTH), static_cast<UINT>(at / WIDTH));
    for (int channel = 0; channel < 3; ++channel) {
      const int bits = channel == 2 ? 5 : 6;
      const auto code = [&](const std::vector<uint32_t>& picture) { return channel == 2 ? picture[at] >> 22 : (picture[at] >> (11 * channel)) & 0x7FFu; };
      const double visibility = (shares[0] / 255.0) * (1.0 - (shares[static_cast<size_t>(channel) + 1] / 255.0));
      const double truth = place(exact[at][static_cast<size_t>(channel)], bits);
      const auto half_step = [bits](uint32_t stored) { return std::ldexp(1.0, static_cast<int>(stored >> bits) - 15 - bits - 1); };
      const double mix = place(((value(code(dark), bits) + half_step(code(dark))) * (1.0 - visibility)) + ((value(code(lit), bits) + half_step(code(lit))) * visibility), bits);
      most_got = std::max(most_got, std::abs(code(got) - truth));
      most_want = std::max(most_want, std::abs(code(want) - truth));
      // Cut as a store cuts; the card's 32-bit sum may fall on the other side of a whole code.
      not_cut += code(got) > mix + 0.001 || code(got) < mix - 1.001 ? 1 : 0;
      if (std::abs(static_cast<int>(code(got)) - static_cast<int>(code(want))) > 2) {
        far_pixels += std::format("\n    pixel {} channel {}: 32-bit {:.2f}, the game's draw {}, the module {}; stored ends {} and {}, visibility {:.3f}, their exact mix {:.2f}", at, channel, truth,
                                  code(want), code(got), code(dark), code(lit), visibility, mix);
      }
    }
  }
  return std::format("  from 32-bit floats at most: the game's own draw {:.2f} codes, the module {:.2f}; not the stored ends' mix (each with half its own step) cut once: {}{}", most_want, most_got, not_cut, far_pixels);
}

// The triangles of `mesh` behind those of `normals`: each one's normal toward the camera, and how far its first corner is.
void AddTriangles(const Mesh& mesh, std::vector<std::array<double, 3>>* normals, std::vector<double>* distances) {
  for (size_t at = 0; at < mesh.indices.size(); at += 3) {
    std::array<std::array<double, 3>, 3> corners;
    for (size_t corner = 0; corner < 3; ++corner) std::ranges::copy(mesh.vertices[mesh.indices[at + corner]], corners[corner].begin());
    std::array<double, 3> a, b, normal, to_eye;
    for (size_t axis = 0; axis < 3; ++axis) a[axis] = corners[1][axis] - corners[0][axis], b[axis] = corners[2][axis] - corners[0][axis], to_eye[axis] = scene.camera.eye[axis] - corners[0][axis];
    for (size_t axis = 0; axis < 3; ++axis) normal[axis] = (a[(axis + 1) % 3] * b[(axis + 2) % 3]) - (a[(axis + 2) % 3] * b[(axis + 1) % 3]);
    double length = std::hypot(normal[0], normal[1], normal[2]);
    if ((normal[0] * to_eye[0]) + (normal[1] * to_eye[1]) + (normal[2] * to_eye[2]) < 0) length = -length;
    for (double& component : normal) component /= length;
    normals->push_back(normal);
    distances->push_back(std::hypot(to_eye[0], to_eye[1], to_eye[2]));
  }
}
// A late surface's texel against a normal, in degrees.
double DegreesOff(const std::array<int16_t, 4>& texel, const std::array<double, 3>& normal) {
  std::array<double, 3> got;
  for (size_t axis = 0; axis < 3; ++axis) got[axis] = std::max(-1.0, texel[axis] / 32767.0);
  const std::array<double, 3> across = {(got[1] * normal[2]) - (got[2] * normal[1]), (got[2] * normal[0]) - (got[0] * normal[2]), (got[0] * normal[1]) - (got[1] * normal[0])};
  return std::atan2(std::hypot(across[0], across[1], across[2]), (got[0] * normal[0]) + (got[1] * normal[1]) + (got[2] * normal[2])) * 180.0 / 3.14159265358979;
}

// C5: the surface drawn exactly where the dark draw wrote; its normal the triangle's within 0.1 degree on 99.9 %; water 2 m to
// 2000 m away, at the origin and 1500 m from it. `near_wrong`: the share over 0.1 degree nearer than 15 m, in percent.
Result Surface(const View& view, size_t water, std::array<double, 2> origin, const Hooks& hooks = {}, bool split = false) {
  MakeScene(view);
  SetCamera(MakeCamera({origin[0], split ? 1.6 : 2.0, origin[1]}, 0.2));
  const Mesh waves = Grid(origin, 0.0, 0.08, 1.0, 2000.0, 1.6);
  const Mesh ahead = Grid(origin, 0.6, 0.02, 8.0, 40.0, 0.3);
  const std::array<WaterDraw, 2> draws = {{{water, &waves}, {water, &ahead}}};
  Late(draws, AllShadow, hooks);
  const auto dark = WaterDark();
  const auto surface = Read<std::array<int16_t, 4>>(scene.late_surface.texture.Get());
  // Which triangle each pixel shows: the same draws again with the same vertex shader, depth EQUAL.
  const Texture triangles = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> NONE = {};
  context->ClearRenderTargetView(triangles.rtv.Get(), NONE.data());
  std::vector<std::array<double, 3>> normals = {{}};
  std::vector<double> distances = {0.0};
  for (size_t draw = 0; draw < draws.size(); ++draw) {
    const Mesh& mesh = *draws[draw].mesh;
    BindGame(waters[water]);
    BindMesh(mesh);
    context->OMSetRenderTargets(1, triangles.rtv.GetAddressOf(), scene.depth.dsv.Get());
    context->OMSetDepthStencilState(late_light::internal::objects.same_depth.Get(), 0);
    const auto offset_shader = PixelShader(std::format("uint2 main(float4 position : SV_Position, uint id : SV_PrimitiveID) : SV_Target0 {{ return uint2(id + {}u, 0); }}", normals.size()));
    context->PSSetShader(offset_shader.Get(), nullptr, 0);
    context->DrawIndexedInstanced(static_cast<UINT>(mesh.indices.size()), 1, 0, 0, 0);
    AddTriangles(mesh, &normals, &distances);
  }
  const auto ids = Read<std::array<uint32_t, 2>>(triangles.texture.Get());
  size_t water_pixels = 0, apart = 0, unknown = 0, wrong = 0, near_pixels = 0, near_wrong = 0;
  double farthest = 0.0, nearest = 1e9, most = 0.0;
  for (size_t at = 0; at < PIXELS; ++at) {
    const bool drawn = surface[at][3] == 32767;
    apart += drawn != Drawn(dark[at]) || (!drawn && surface[at][3] != 0) ? 1 : 0;
    if (!drawn) continue;
    ++water_pixels;
    const uint32_t id = ids[at][0];
    if (id == 0) {
      ++unknown;
      continue;
    }
    const double angle = DegreesOff(surface[at], normals[id]);
    most = std::max(most, angle);
    wrong += angle > 0.1 ? 1 : 0;
    nearest = std::min(nearest, distances[id]);
    farthest = std::max(farthest, distances[id]);
    if (distances[id] < 15.0) ++near_pixels, near_wrong += angle > 0.1 ? 1 : 0;
  }
  const double right = water_pixels == 0 ? 0.0 : 100.0 * static_cast<double>(water_pixels - wrong - unknown) / static_cast<double>(water_pixels);
  return {apart == 0 && right >= 99.9 && water_pixels > 1000000,
          std::format("{} water pixels, {:.1f} m to {:.0f} m; {} not where the dark is; normal right on {:.3f} %, at most {:.3f} degrees; nearer than 15 m over 0.1 degree: {:.1f} %", water_pixels, nearest, farthest, apart, right, most,
                      near_pixels == 0 ? 0.0 : 100.0 * static_cast<double>(near_wrong) / static_cast<double>(near_pixels))};
}

// C6: the surface missing on 1 % of the pixels: the bed's shadow there, within 2 codes.
Result Holes(const View& view, Hooks hooks = {}) {
  MakeScene(view);
  static const auto holes = PixelShader("float4 main(float4 p : SV_Position) : SV_Target0 { if ((uint(p.x) * 7 + uint(p.y) * 31) % 100 != 0) discard; return 0; }");
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  hooks.before_mix = [&] {
    BindMesh(sea);
    context->OMSetRenderTargets(1, scene.late_surface.rtv.GetAddressOf(), scene.depth.dsv.Get());
    context->OMSetDepthStencilState(late_light::internal::objects.same_depth.Get(), 0);
    context->PSSetShader(holes.Get(), nullptr, 0);
    context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
  };
  const auto got = Late(draws, Between, hooks);
  const auto dark = WaterDark();
  const auto surface = Read<uint64_t>(scene.late_surface.texture.Get());
  const auto want = Reference(draws, true, scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
  size_t pixels = 0, over = 0;
  int most = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (!Drawn(dark[at]) || (surface[at] >> 48) != 0) continue;
    ++pixels;
    const int codes = Codes(got[at], want[at]);
    most = std::max(most, codes);
    over += codes > 2 ? 1 : 0;
  }
  return {over == 0 && pixels > 5000, std::format("{} holes, {} over 2 codes, at most {}", pixels, over, most)};
}

// C6 too: no answer in this frame, or none at any pixel (alpha 0): the bed's shadow, never the last frame's answer (all lit).
Result NoAnswer(decltype(HostState::answer) answer, const Hooks& hooks = {}) {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  Late(draws, AllLit, hooks);
  host_state.answer = answer;
  const auto got = Late(draws, AllLit, hooks);
  host_state.answer = HostState::GIVEN;
  return Within(got, Reference(draws, true, scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get()), 2);
}

// C7: every draw taken, one request with the render size, every water pixel of the view mixed, none outside it written.
Result RenderScale(const View& view, const Hooks& hooks = {}) {
  MakeScene(view);
  const std::array<WaterDraw, 3> draws = {{{RIVER, &sea}, {PLANE, &raft}, {RIVER, &sea_above}}};
  Fill(scene.answer_visibility, scene.answer_tint, AllShadow, false);
  Clear();
  host_state.requests = 0;
  const auto ground = Read<uint32_t>(scene.light.texture.Get())[0];
  const uint32_t taken = DrawLate(draws, hooks);
  late_light::OnReader(context.Get());
  const auto got = Read<uint32_t>(scene.light.texture.Get());
  const auto stencil = Read<uint32_t>(scene.depth.texture.Get());
  const Texture black = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(black.rtv.Get(), ONE.data());
  const auto want = Reference(draws, true, black.srv.Get(), nullptr);
  size_t water_pixels = 0, not_mixed = 0, outside = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    const bool in_view = at % WIDTH < view.width && at / WIDTH < view.height;
    if (in_view && (stencil[at] >> 24) == STENCIL_REFERENCE) {
      ++water_pixels;
      not_mixed += got[at] != want[at] ? 1 : 0;
    } else {
      outside += got[at] != ground ? 1 : 0;
    }
  }
  const bool right_size = host_state.requested_size == std::array<UINT, 2>{view.width, view.height};
  return {taken == draws.size() && host_state.requests == 1 && right_size && not_mixed == 0 && outside == 0 && water_pixels > 500000,
          std::format("{} of {} draws taken, {} requests at {} x {}; {} water pixels, {} not mixed; {} others written", taken, draws.size(), host_state.requests, host_state.requested_size[0], host_state.requested_size[1], water_pixels, not_mixed, outside)};
}

// All the state a draw or a dispatch depends on, as words (its pointers held by what is bound).
std::vector<uint64_t> State() {
  std::vector<uint64_t> words;
  const auto add = [&words](auto* object) {
    words.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) object->Release();
  };
  const auto stage = [&](auto get_shader, auto get_views, auto get_constants, auto get_samplers, auto* shader) {
    (context.Get()->*get_shader)(&shader, nullptr, nullptr);
    add(shader);
    std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
    (context.Get()->*get_views)(0, static_cast<UINT>(views.size()), views.data());
    std::ranges::for_each(views, add);
    std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
    (context.Get()->*get_constants)(0, static_cast<UINT>(buffers.size()), buffers.data());
    std::ranges::for_each(buffers, add);
    std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
    (context.Get()->*get_samplers)(0, static_cast<UINT>(samplers.size()), samplers.data());
    std::ranges::for_each(samplers, add);
  };
  using Native = ID3D11DeviceContext;
  stage(&Native::PSGetShader, &Native::PSGetShaderResources, &Native::PSGetConstantBuffers, &Native::PSGetSamplers, static_cast<ID3D11PixelShader*>(nullptr));
  stage(&Native::VSGetShader, &Native::VSGetShaderResources, &Native::VSGetConstantBuffers, &Native::VSGetSamplers, static_cast<ID3D11VertexShader*>(nullptr));
  stage(&Native::GSGetShader, &Native::GSGetShaderResources, &Native::GSGetConstantBuffers, &Native::GSGetSamplers, static_cast<ID3D11GeometryShader*>(nullptr));
  stage(&Native::HSGetShader, &Native::HSGetShaderResources, &Native::HSGetConstantBuffers, &Native::HSGetSamplers, static_cast<ID3D11HullShader*>(nullptr));
  stage(&Native::DSGetShader, &Native::DSGetShaderResources, &Native::DSGetConstantBuffers, &Native::DSGetSamplers, static_cast<ID3D11DomainShader*>(nullptr));
  stage(&Native::CSGetShader, &Native::CSGetShaderResources, &Native::CSGetConstantBuffers, &Native::CSGetSamplers, static_cast<ID3D11ComputeShader*>(nullptr));
  std::array<ID3D11UnorderedAccessView*, 8> compute_views = {};
  context->CSGetUnorderedAccessViews(0, 8, compute_views.data());
  std::ranges::for_each(compute_views, add);
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargetsAndUnorderedAccessViews(8, targets.data(), &depth, 0, D3D11_PS_CS_UAV_REGISTER_COUNT, output_views.data());
  std::ranges::for_each(targets, add);
  std::ranges::for_each(output_views, add);
  add(depth);
  ID3D11BlendState* blend = nullptr;
  std::array<float, 4> factor = {};
  UINT mask = 0, reference = 0;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  add(blend);
  for (const float value : factor) words.push_back(std::bit_cast<uint32_t>(value));
  ID3D11DepthStencilState* depth_state = nullptr;
  context->OMGetDepthStencilState(&depth_state, &reference);
  add(depth_state);
  words.insert(words.end(), {mask, reference});
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  add(rasterizer);
  UINT count = 16;
  std::array<D3D11_VIEWPORT, 16> viewports = {};
  context->RSGetViewports(&count, viewports.data());
  words.push_back(count);
  for (const auto& viewport : viewports) words.insert(words.end(), {std::bit_cast<uint32_t>(viewport.TopLeftX), std::bit_cast<uint32_t>(viewport.TopLeftY), std::bit_cast<uint32_t>(viewport.Width), std::bit_cast<uint32_t>(viewport.Height)});
  count = 16;
  std::array<D3D11_RECT, 16> scissors = {};
  context->RSGetScissorRects(&count, scissors.data());
  words.push_back(count);
  for (const auto& rect : scissors) words.insert(words.end(), {static_cast<uint64_t>(rect.left), static_cast<uint64_t>(rect.top), static_cast<uint64_t>(rect.right), static_cast<uint64_t>(rect.bottom)});
  ID3D11InputLayout* layout = nullptr;
  context->IAGetInputLayout(&layout);
  add(layout);
  D3D11_PRIMITIVE_TOPOLOGY topology = {};
  context->IAGetPrimitiveTopology(&topology);
  std::array<ID3D11Buffer*, 16> vertex_buffers = {};
  std::array<UINT, 16> strides = {}, offsets = {};
  context->IAGetVertexBuffers(0, 16, vertex_buffers.data(), strides.data(), offsets.data());
  std::ranges::for_each(vertex_buffers, add);
  ID3D11Buffer* index_buffer = nullptr;
  DXGI_FORMAT format = {};
  UINT offset = 0;
  context->IAGetIndexBuffer(&index_buffer, &format, &offset);
  add(index_buffer);
  words.insert(words.end(), {static_cast<uint64_t>(topology), strides[0], offsets[0], static_cast<uint64_t>(format), offset});
  return words;
}

// S2: every slot, target, view and state equal before and after the callback and the resolve at each trigger.
Result Kept(const View& view) {
  MakeScene(view);
  const Texture written = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
  const std::array<float, 4> any = {1.f, 2.f, 3.f, 4.f};
  const auto extra = MakeBuffer<float>(any, D3D11_BIND_CONSTANT_BUFFER);
  std::string text;
  size_t differences = 0;
  const auto compare = [&](const char* where, const std::vector<uint64_t>& before) {
    const auto after = State();
    size_t apart = 0;
    for (size_t at = 0; at < before.size(); ++at) apart += before[at] != after[at] ? 1 : 0;
    differences += apart;
    text += std::format("{} {}; ", where, apart);
  };
  // The game's state with every slot of the pixel stage used, a view above the targets and a geometry shader's constants.
  const auto fill = [&](const Water& water) {
    BindGame(water);
    BindMesh(sea);
    context->PSSetShader(water.today.Get(), nullptr, 0);
    for (UINT slot = 5; slot < 14; ++slot) {
      if (slot != 12) context->PSSetConstantBuffers(slot, 1, extra.GetAddressOf());
    }
    for (UINT slot = 6; slot < 64; ++slot) context->PSSetShaderResources(slot, 1, scene.inputs[0].GetAddressOf());
    context->GSSetConstantBuffers(8, 1, extra.GetAddressOf());
    BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
    context->PSSetShaderResources(51, 1, scene.caustics.GetAddressOf());
    for (UINT slot = 6; slot < 16; ++slot) context->PSSetSamplers(slot, 1, scene.linear.GetAddressOf());
  };
  const auto draw = [&](const Water& water, const char* where, bool view_above) {
    fill(water);
    if (view_above) {
      const std::array<ID3D11RenderTargetView*, 4> targets = {scene.gbuffer[0].rtv.Get(), scene.gbuffer[1].rtv.Get(), scene.gbuffer[2].rtv.Get(), scene.light.rtv.Get()};
      context->OMSetRenderTargetsAndUnorderedAccessViews(4, targets.data(), scene.depth.dsv.Get(), 5, 1, written.uav.GetAddressOf(), nullptr);
    }
    const auto before = State();
    const DrawIndexedArguments arguments = {.index_count = static_cast<uint32_t>(sea.indices.size()), .instance_count = 1};
    const bool taken = late_light::internal::BeforeDraw(context.Get(), water.pixel_hash, water.vertex_hash, arguments);
    if (where != nullptr) {
      // At the game's own draw all but t49 and t50 is the game's.
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> lit;
      context->PSGetShaderResources(49, 2, lit[0].GetAddressOf());
      BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
      compare("before it", before);
      BindShadow(lit[0].Get(), lit[1].Get());
    }
    context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
    if (taken) {
      late_light::internal::AfterDraw(arguments);
    } else {
      ++differences;
      text += "not taken; ";
    }
    if (where != nullptr) compare(where, before);
  };
  Clear();
  draw(waters[RIVER], "river draw", false);
  draw(waters[PLANE], "plane draw with a view above the targets", true);
  SeaAsRecorded();
  draw(waters[SEA], "sea draw in its own states", false);
  late_light::OnReader(context.Get());
  // At each trigger the game's next pass is bound: other targets, the light buffer as a view at t6.
  for (const auto trigger : {late_light::Trigger::COPY, late_light::Trigger::BIND, late_light::Trigger::READER}) {
    Clear();
    draw(waters[RIVER], nullptr, false);
    if (trigger != late_light::Trigger::COPY) {
      context->OMSetRenderTargets(1, scene.gbuffer[1].rtv.GetAddressOf(), nullptr);
      context->PSSetShaderResources(6, 1, scene.light.srv.GetAddressOf());
      context->PSSetShaderResources(8, 1, scene.late_depth.srv.GetAddressOf());
    }
    const auto before = State();
    if (trigger == late_light::Trigger::COPY) late_light::OnCopy(context.Get(), scene.depth.texture.Get());
    if (trigger == late_light::Trigger::BIND) late_light::OnBind(context.Get());
    if (trigger == late_light::Trigger::READER) late_light::OnReader(context.Get());
    if (late_light::LastReport().trigger != trigger) {
      ++differences;
      text += "the trigger did nothing; ";
    }
    compare(trigger == late_light::Trigger::COPY ? "at the copy" : (trigger == late_light::Trigger::BIND ? "at the bind" : "at the reader"), before);
  }
  context->ClearState();
  return {differences == 0, text + "words differ"};
}

// S2 too: the game's own sample mask and geometry shader stand after a draw.
Result KeptShader() {
  MakeScene(FULL);
  const auto pass_on = Compile(
      "struct V { float4 p : SV_Position; float4 w : TEXCOORD0; float3 a : TEXCOORD2; float4 b : TEXCOORD4; float4 c : TEXCOORD5; float4 d : TEXCOORD6; float4 e : TEXCOORD1; float2 f : TEXCOORD7; };\n"
      "[maxvertexcount(3)] void main(triangle V v[3], inout TriangleStream<V> s) { for (uint i = 0; i < 3; ++i) s.Append(v[i]); }",
      "gs_5_0");
  ComPtr<ID3D11GeometryShader> games;
  device->CreateGeometryShader(pass_on->GetBufferPointer(), pass_on->GetBufferSize(), nullptr, &games);
  Clear();
  BindGame(waters[RIVER]);
  BindMesh(sea);
  context->PSSetShader(waters[RIVER].today.Get(), nullptr, 0);
  context->GSSetShader(games.Get(), nullptr, 0);
  context->OMSetBlendState(nullptr, BLEND_FACTOR.data(), 0xFFFF0001);
  const auto before = State();
  const DrawIndexedArguments arguments = {.index_count = static_cast<uint32_t>(sea.indices.size()), .instance_count = 1};
  const bool taken = late_light::internal::BeforeDraw(context.Get(), waters[RIVER].pixel_hash, waters[RIVER].vertex_hash, arguments);
  context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
  if (taken) late_light::internal::AfterDraw(arguments);
  const auto after = State();
  size_t apart = 0;
  for (size_t at = 0; at < before.size(); ++at) apart += before[at] != after[at] ? 1 : 0;
  late_light::OnReader(context.Get());
  context->ClearState();
  return {taken && apart == 0, std::format("{} words differ", apart)};
}

// S2 too: a moving draw's own vertex shader left bound behind the water (object_motion.hpp) does not come back with the mix.
Result KeptMoving() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  Hooks hooks;
  hooks.before_mix = [] {
    context->VSSetShader(waters[SEA].vertex_shader.Get(), nullptr, 0);
    host_state.moving_vertex_shader = waters[RIVER].vertex_shader.Get();
  };
  Late(draws, AllShadow, hooks);
  ComPtr<ID3D11VertexShader> bound;
  context->VSGetShader(&bound, nullptr, nullptr);
  const bool right = bound == waters[RIVER].vertex_shader && host_state.moving_vertex_shader == nullptr;
  context->ClearState();
  return {right, right ? "the game's stands behind the mix" : "the moving draw's stands behind the mix"};
}

// S3, a frame's course. A second group of water after the mix stays today's.
Result SecondGroup() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> first = {{{RIVER, &sea}}}, second = {{{PLANE, &raft}}};
  Fill(scene.answer_visibility, scene.answer_tint, AllShadow, false);
  Clear();
  host_state.requests = 0;
  DrawLate(first);
  late_light::OnReader(context.Get());
  const auto one = Read<uint32_t>(scene.light.texture.Get());
  const uint32_t taken = DrawLate(second);
  const auto two = Read<uint32_t>(scene.light.texture.Get());
  late_light::OnReader(context.Get());
  const bool same = two == Read<uint32_t>(scene.light.texture.Get());
  return {taken == 0 && one != two && same && host_state.requests == 1 && late_light::LastReport().second_group == 1,
          std::format("taken {}, {} requests, counted {}", taken, host_state.requests, late_light::LastReport().second_group)};
}
// Which copies and binds end the late draws.
Result Triggers() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  Clear();
  DrawLate(draws);
  BindGame(waters[RIVER]);
  late_light::OnBind(context.Get());
  const bool bind_ignored = late_light::Waiting();
  const std::array<ID3D11RenderTargetView*, 3> bodies = {scene.gbuffer[0].rtv.Get(), scene.gbuffer[1].rtv.Get(), scene.gbuffer[2].rtv.Get()};
  context->OMSetRenderTargets(3, bodies.data(), scene.depth.dsv.Get());
  late_light::OnBind(context.Get());
  const bool bodies_ignored = late_light::Waiting();
  late_light::OnCopy(context.Get(), scene.gbuffer[0].texture.Get());
  const bool copy_ignored = late_light::Waiting();
  late_light::OnCopy(context.Get(), scene.light.texture.Get());
  const bool mixed = !late_light::Waiting() && late_light::LastReport().trigger == late_light::Trigger::COPY;
  Clear();
  DrawLate(draws);
  late_light::OnPresent();
  const bool dropped = !late_light::Waiting();
  late_light::Release();
  return {bind_ignored && bodies_ignored && copy_ignored && mixed && dropped,
          std::format("the same targets ignored {}, the ships' bodies {}, another copy {}, the light's copy mixes {}, dropped at the present {}", bind_ignored, bodies_ignored, copy_ignored, mixed, dropped)};
}
void BlendAt(size_t target, bool independent) {
  D3D11_BLEND_DESC desc = {.IndependentBlendEnable = independent};
  for (auto& rule : desc.RenderTarget) rule.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  desc.RenderTarget[target] = {TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_INV_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  device->CreateBlendState(&desc, scene.blend.ReleaseAndGetAddressOf());
}
// A draw with another blending than the frame's first stays today's.
Result OtherBlend() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> first = {{{RIVER, &sea}}}, second = {{{PLANE, &raft}}};
  Clear();
  const uint32_t one = DrawLate(first);
  BlendAt(3, true);
  const uint32_t two = DrawLate(second);
  late_light::OnReader(context.Get());
  return {one == 1 && two == 0 && late_light::LastReport().other_blend == 1, std::format("taken {} then {}, counted {}", one, two, late_light::LastReport().other_blend)};
}
// Without independent rules target 0's blending is the light's too.
Result SharedBlend() {
  MakeScene(FULL);
  BlendAt(0, false);
  D3D11_BLEND_DESC desc = {};
  scene.blend->GetDesc(&desc);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const auto got = Late(draws, Between);
  auto result = Within(got, BetweenReference(draws, Between), 2);
  result.pass = result.pass && late_light::LastReport().blended;
  result.text += std::format("; the runtime tells target 3's blending as {}", desc.RenderTarget[3].BlendEnable != FALSE ? "on" : "off");
  return result;
}
// The game's GPU waits before each of our two writes into the shared textures.
Result Waits() {
  MakeScene(FULL);
  const std::array<WaterDraw, 2> draws = {{{RIVER, &sea}, {PLANE, &raft}}};
  host_state.waits = 0;
  Late(draws, AllShadow);
  return {host_state.waits == 2, std::format("{} waits", host_state.waits)};
}
// A new resolution: all targets of the new size, then the bed's shadow mixed in them.
Result NewSize() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  Late(draws, AllShadow);
  const Scene kept = scene;
  const HostState kept_host = host_state;
  constexpr UINT SMALL_WIDTH = 1920, SMALL_HEIGHT = 1080, TARGET = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  for (auto& target : scene.gbuffer) target = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
  scene.light = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, TARGET);
  scene.depth = MakeDepth(SMALL_WIDTH, SMALL_HEIGHT, true);
  scene.late_depth = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R32_FLOAT, TARGET);
  scene.late_surface = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R16G16B16A16_SNORM, TARGET);
  scene.visibility = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  scene.tint = Make(SMALL_WIDTH, SMALL_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  scene.view = {"small", SMALL_WIDTH, SMALL_HEIGHT};
  twattila::frame_history::render_width = SMALL_WIDTH;
  twattila::frame_history::render_height = SMALL_HEIGHT;
  host_state.frame.render_size = {SMALL_WIDTH, SMALL_HEIGHT};
  host_state.frame.textures = {.depth_target = scene.late_depth.rtv.Get(), .depth = scene.late_depth.srv.Get(), .surface_target = scene.late_surface.rtv.Get(), .surface = scene.late_surface.srv.Get(), .visibility = scene.visibility.srv.Get(), .tint = scene.tint.srv.Get(), .tint_target = scene.tint.uav.Get(), .width = SMALL_WIDTH, .height = SMALL_HEIGHT};
  Clear();
  const uint32_t taken = DrawLate(draws);
  const auto lit = Read<uint32_t>(scene.light.texture.Get());
  host_state.answer = HostState::NONE;
  late_light::OnReader(context.Get());
  const auto got = Read<uint32_t>(scene.light.texture.Get());
  D3D11_TEXTURE2D_DESC desc = {};
  late_light::internal::objects.layers[0].dark.texture->GetDesc(&desc);
  const auto want = Reference(draws, true, scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
  int most = 0;
  size_t mixed = 0;
  for (size_t at = 0; at < got.size(); ++at) {
    most = std::max(most, Codes(got[at], want[at]));
    mixed += got[at] != lit[at] ? 1 : 0;
  }
  scene = kept;
  host_state = kept_host;
  late_light::Release();
  return {taken == 1 && desc.Width == SMALL_WIDTH && most <= 2 && mixed > 100000, std::format("taken {}, `dark` {} wide, at most {} codes from the bed's shadow, {} pixels mixed", taken, desc.Width, most, mixed)};
}
// No water since: the present lets our textures go at a new resolution, without the bridge's late textures (the bridge keeps its size
// for DLSS, as the wiring tells it) and with Shadows Only off; with nothing changed it keeps them.
Result OldSize() {
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const auto let_go = [&draws](const std::function<void()>& change) {
    MakeScene(FULL);
    Late(draws, AllShadow);
    late_light::OnPresent();
    const bool kept = late_light::internal::objects.device != nullptr;
    change();
    late_light::OnPresent();
    const bool gone = !late_light::internal::objects.device && !late_light::internal::objects.depth_source;
    late_light::Release();
    return kept && gone;
  };
  const bool size = let_go([] { host_state.frame.textures.width = WIDTH / 2; });
  const bool textures = let_go([] { host_state.frame.textures = {.width = WIDTH, .height = HEIGHT}; });
  const bool setting = let_go([] { host_state.frame.shadows_only = false; });
  return {size && textures && setting, std::format("let go at another size {}, without the late textures {}, with Shadows Only off {}", size, textures, setting)};
}

// A group's textures stand for 600 frames after its last draw, go with the next present, and its next draw makes them again.
Result Unused() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const auto held = [] { return late_light::internal::objects.layers[0].dark.texture != nullptr; };
  const auto first = Late(draws, Between);
  host_state.frame.number += 600;
  late_light::OnPresent();
  const bool kept = held();
  ++host_state.frame.number;
  late_light::OnPresent();
  const bool gone = !held();
  auto result = Within(Late(draws, Between), first, 2);
  result.pass = result.pass && kept && gone && held();
  result.text += std::format("; after 600 frames kept {}, after 601 given back {}", kept, gone);
  return result;
}

// S1: with one condition missing the draw is today's: t49 and t50 as they were, one draw, no request, none of our passes.
struct Condition {
  const char* name;
  std::vector<uint32_t> faults;  // late_light.hpp's changed places that let the row through
  std::function<void()> set;
  std::function<void()> put_back = {};
  uint32_t vertex_hash = 0x07E1944B;
};
std::vector<Condition> Conditions() {
  static Texture kept_light;
  static std::array<Texture, 3> kept_gbuffer;
  static Depth kept_depth;
  static ComPtr<ID3D11DepthStencilState> kept_state;
  constexpr UINT TARGET = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  const auto keep = [] { kept_light = scene.light, kept_gbuffer = scene.gbuffer, kept_depth = scene.depth; };
  const auto put_back = [] { scene.light = kept_light, scene.gbuffer = kept_gbuffer, scene.depth = kept_depth; };
  return {
      {"Shadows Only off", {1}, [] { host_state.frame.shadows_only = false; }},
      {"ray tracing off", {2, 3, 6}, [] { host_state.frame.traced = host_state.frame.occluded = false, host_state.frame.textures.visibility = nullptr; }},
      {"not traced this frame", {2}, [] { host_state.frame.traced = false; }},
      {"no occlusion this frame", {3}, [] { host_state.frame.occluded = false; }},
      {"campaign", {4}, [] { twattila::frame_history::campaign_frames = 3; }, [] { twattila::frame_history::campaign_frames = 0; }},
      {"outside the main view", {5}, [] { twattila::frame_history::render_width = 1280; }, [] { twattila::frame_history::render_width = FULL.width; }},
      {"no depth write", {12}, [] {
         kept_state = scene.game_depth;
         D3D11_DEPTH_STENCIL_DESC desc = {};
         kept_state->GetDesc(&desc);
         desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
         device->CreateDepthStencilState(&desc, scene.game_depth.ReleaseAndGetAddressOf()); }, [] { scene.game_depth = kept_state; }},
      {"4 samples", {7}, [=] {
         keep();
         for (auto& target : scene.gbuffer) target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 4);
         scene.light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET, 4);
         scene.depth = MakeDepth(WIDTH, HEIGHT, false, 4); }, put_back},
      {"late textures missing", {6}, [] { host_state.frame.textures.visibility = nullptr; }},
      {"switch 0", {8}, [] { late_light::internal::enabled = false; }, [] { late_light::internal::enabled = true; }},
      {"unknown vertex shader", {9}, [] {}, [] {}, 0x12345678},
      {"target 3 of another format", {10}, [=] { keep(), scene.light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, TARGET); }, put_back},
      {"target 3 of another size than the depth", {11}, [=] {
         keep();
         scene.depth = MakeDepth(WIDTH + 64, HEIGHT + 64, false); }, put_back},
  };
}
Result Unchanged(const Condition& condition) {
  MakeScene(FULL);
  condition.set();
  host_state.requests = 0;
  Clear();
  const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  ComPtr<ID3D11Query> query;
  device->CreateQuery(&query_desc, &query);
  BindGame(waters[RIVER]);
  BindMesh(sea);
  context->PSSetShader(waters[RIVER].today.Get(), nullptr, 0);
  BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
  const auto before = State();
  context->Begin(query.Get());
  const bool taken = late_light::internal::BeforeDraw(context.Get(), waters[RIVER].pixel_hash, condition.vertex_hash, DrawIndexedArguments{.index_count = static_cast<uint32_t>(sea.indices.size()), .instance_count = 1});
  const bool bound_as_before = State() == before;
  context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
  context->End(query.Get());
  late_light::OnReader(context.Get());
  D3D11_QUERY_DATA_PIPELINE_STATISTICS statistics = {};
  while (context->GetData(query.Get(), &statistics, sizeof(statistics), 0) == S_FALSE) Sleep(1);
  const double draws = static_cast<double>(statistics.IAPrimitives) / (static_cast<double>(sea.indices.size()) / 3.0);
  if (condition.put_back) condition.put_back();
  late_light::Release();
  context->ClearState();
  return {!taken && bound_as_before && host_state.requests == 0 && draws == 1.0, std::format("{}, {} draws, {} requests, t49 and all else {}", taken ? "TAKEN" : "today's", draws, host_state.requests, bound_as_before ? "as bound" : "CHANGED")};
}

// The game's own vertex shaders, and ours that stand for the sea's (addon.cpp's rows of AB20418F and F80C6EEE), give the geometry
// shaders what they read: each input at the output's register, by name.
Result Signatures(std::span<const std::filesystem::path> dumps) {
  size_t inputs = 0, wrong = 0;
  std::vector<std::pair<late_light::internal::LateVertexShader, std::vector<uint8_t>>> shaders;
  for (const auto& known : late_light::internal::VERTEX_SHADERS) shaders.emplace_back(known, std::vector<uint8_t>{});
  for (const std::span<const uint8_t> moving : {std::span<const uint8_t>(__motion_draw_ocean_sea), std::span<const uint8_t>(__motion_draw_ocean_tdd_sea)}) {
    shaders.emplace_back(late_light::internal::LateVertexShader{.head = late_light::internal::Head::SEA}, std::vector<uint8_t>(moving.begin(), moving.end()));
  }
  for (auto& [known, code] : shaders) {
    for (const auto& folder : dumps) {
      for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".cso" || !entry.path().filename().string().starts_with(std::format("0x{:08X}.", known.hash))) continue;
        std::ifstream file(entry.path(), std::ios::binary);
        code.assign(std::istreambuf_iterator<char>(file), {});
      }
    }
    const std::array<std::span<const BYTE>, 3> surfaces = {__late_surface_river_gs, __late_surface_plane_gs, __late_surface_sea_gs};
    const std::span<const BYTE> surface = surfaces.at(static_cast<size_t>(known.head));
    ComPtr<ID3D11ShaderReflection> vertex, geometry;
    if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&vertex))) || FAILED(D3DReflect(surface.data(), surface.size(), IID_PPV_ARGS(&geometry)))) return {false, std::format("{:08X} not read", known.hash)};
    D3D11_SHADER_DESC desc = {};
    geometry->GetDesc(&desc);
    for (UINT at = 0; at < desc.InputParameters; ++at, ++inputs) {
      D3D11_SIGNATURE_PARAMETER_DESC in = {}, out = {};
      geometry->GetInputParameterDesc(at, &in);
      const bool same = SUCCEEDED(vertex->GetOutputParameterDesc(at, &out)) && _stricmp(in.SemanticName, out.SemanticName) == 0 && in.SemanticIndex == out.SemanticIndex && in.Register == out.Register && (in.Mask & ~out.Mask) == 0;
      wrong += same ? 0 : 1;
    }
  }
  return {wrong == 0 && inputs == 32, std::format("{} inputs of {} vertex shaders, {} wrong", inputs, shaders.size(), wrong)};
}

// The dark draw's build of `code` as the add-on makes it while the game creates the shader: view_share's callback, then
// screen_space_shadows' (KeepWholeLight).
std::vector<uint8_t> CreatedWholeLight(const std::vector<uint8_t>& code, uint32_t hash, bool strength = true) {
  mock::Device game_device;
  reshade::api::shader_desc shader = {};
  shader.code = code.data();
  shader.code_size = code.size();
  const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &shader};
  if (strength) fog_layers::internal::OnCreatePipeline(&game_device, {0}, 1, &subobject);
  twattila::view_share::internal::OnCreatePipeline(&game_device, {0}, 1, &subobject);
  twattila::screen_space_shadows::internal::OnCreatePipeline(&game_device, {0}, 1, &subobject);
  const auto made = twattila::screen_space_shadows::WholeLight(hash);
  return {made.begin(), made.end()};
}

// A layer's code with Fog Strength (every patch may stand on it or under it), any other as it is.
std::vector<uint8_t> Strengthened(const std::vector<uint8_t>& code, uint32_t hash) {
  const auto patched = (std::ranges::binary_search(fog_layers::LAYERS, hash) ? fog_layers::Patch(code) : std::vector<uint8_t>());
  return patched.empty() ? code : patched;
}

bool MakeWaters(const std::filesystem::path& dumps) {
  constexpr uint64_t OVERLAYS = 0b11000000;  // the seas' rows of RENDER_SCALE_READS (run.ps1 checks them)
  // As forward_shadows::Install.
  for (const auto& rule : twattila::forward_shadows::READ_RULES) {
    if (!rule.nvidia.empty()) twattila::screen_space_shadows::SetForwardSunReads(rule.hashes, rule.nvidia);
  }
  twattila::screen_space_shadows::KeepWholeLight(twattila::forward_shadows::BATTLE_WATER);
  twattila::screen_space_shadows::KeepWholeLight(twattila::forward_shadows::LATE_WATER);
  const std::vector<std::string> whole_textures(twattila::view_share::WHOLE_TEXTURES.begin(), twattila::view_share::WHOLE_TEXTURES.end());
  twattila::view_share::internal::runtime.whole_textures = whole_textures;
  for (auto& water : waters) {
    std::ifstream file(dumps / std::format("0x{:08X}.{}.cso", water.pixel_hash, water.target), std::ios::binary);
    std::vector<uint8_t> code(std::istreambuf_iterator<char>(file), {});
    if (code.empty()) return false;
    // The add-on's chain.
    if (water.sea) twattila::view_share::internal::runtime.region_reads[water.pixel_hash] = {.region_slots = OVERLAYS};
    const auto fogged = Strengthened(code, water.pixel_hash);
    auto shared = twattila::view_share::internal::Patch(fogged, twattila::view_share::internal::Reflect(fogged, twattila::dxbc::Read(fogged), whole_textures), water.sea ? OVERLAYS : 0).code;
    if (shared.empty()) shared = fogged;
    const auto& row = *std::ranges::find(WATER, water.pixel_hash, &twattila::water_effects::WaterShader::hash);
    for (const bool whole_light : {false, true}) {
      // A water of LATE_WATER keeps its own bytes in the game: KeepWholeLight's build is the dark draw's alone.
      const auto shadowed = whole_light ? CreatedWholeLight(code, water.pixel_hash)
                                        : ((water.shadow_map && !water.sea) ? twattila::screen_space_shadows::internal::Patch(shared, true, 1, true, true) : shared);
      auto last = (shadowed.empty() || !row.caustics) ? shadowed : twattila::water_effects::PatchWaterCaustics(shadowed, row);
      // The dark draw has no target for the wave's normal.
      if (!last.empty() && !whole_light && row.bend != twattila::water_effects::Bend::NONE) last = twattila::water_effects::PatchWaveNormal(last, row.bend);
      // The pictures' reference has the strength whatever the order of the patches; the module's own build only by it.
      const auto drawn = Strengthened(last, water.pixel_hash);
      if (last.empty() || FAILED(device->CreatePixelShader(drawn.data(), drawn.size(), nullptr, whole_light ? &water.whole_light : &water.today))) return false;
      (whole_light ? water.caustics_code : water.today_code) = std::move(last);
      if (whole_light) water.whole_light_code = shadowed;
    }
    if (water.sea) {
      auto& runtime = twattila::screen_space_shadows::internal::runtime;
      runtime.sun_reads.erase(water.pixel_hash);
      runtime.whole_light_twins.erase(water.pixel_hash);
      water.unruled_code = CreatedWholeLight(code, water.pixel_hash);
      if (water.unruled_code.empty()) return false;
    }
    {
      // The body's light bright, the others in shadow; behind them the rivers' fog, or the sea's foam and its picture of the orders.
      using namespace twattila::forward_shadows;
      static constexpr std::array<twattila::screen_space_shadows::SunRead, 5> FIRST_BRIGHT = {NO_LIGHT, ONCE, ONCE, ONCE, NO_LIGHT};
      const bool fog = water.river;
      auto& runtime = twattila::screen_space_shadows::internal::runtime;
      if (fog) {
        // The render scale keeps its build by the game's hash: the one with the strength steps aside, then this one (never freed: known by their place).
        auto& scaled = twattila::view_share::internal::runtime.patched;
        static std::vector<decltype(scaled.extract(0u))> aside;
        aside.push_back(scaled.extract(water.pixel_hash));
        runtime.whole_light_twins.erase(water.pixel_hash);
        water.old_fog_code = CreatedWholeLight(code, water.pixel_hash, false);
        aside.push_back(scaled.extract(water.pixel_hash));
        if (water.old_fog_code.empty() || water.old_fog_code == water.whole_light_code) return false;
      }
      runtime.sun_reads[water.pixel_hash] = std::span(FIRST_BRIGHT).first(water.sea ? 5 : (fog ? 4 : 3));
      runtime.whole_light_twins.erase(water.pixel_hash);
      water.bright_code = CreatedWholeLight(code, water.pixel_hash);
      if (fog) {
        // The patch knows the fog's read by the name of its constants: under another name it is one of the surface's.
        auto unnamed = shared;
        static constexpr std::string_view FOG_CONSTANTS = "fog_VS_PS";
        for (auto at = unnamed.begin(); (at = std::search(at, unnamed.end(), FOG_CONSTANTS.begin(), FOG_CONSTANTS.end())) != unnamed.end();) *at = 'g';
        water.fog_shadowed_code = twattila::screen_space_shadows::internal::Patch(unnamed, true, 1, true, true, true);
      }
      if (water.bright_code.empty() || (fog && water.fog_shadowed_code.empty())) {
        std::printf("SETUP: %08X: a fault's build is not made (bright %zu, fog %zu bytes)\n", water.pixel_hash, water.bright_code.size(), water.fog_shadowed_code.size());
        return false;
      }
    }
  }
  return true;
}

bool MakeRopes(std::span<const std::filesystem::path> dumps) {
  using twattila::screen_space_shadows::internal::Patch;
  twattila::screen_space_shadows::KeepWholeLight(twattila::surface_export::FADING_RIGID);
  for (auto& rope : ropes) {
    const auto& folder = (rope.shader_model_5 == 0 ? dumps.front() : dumps.back());
    std::ifstream file(folder / std::format("0x{:08X}.{}.cso", rope.pixel_hash, rope.target), std::ios::binary);
    const std::vector<uint8_t> code(std::istreambuf_iterator<char>(file), {});
    if (code.empty()) return false;
    rope.today_code = Strengthened(code, rope.pixel_hash);
    // The add-on's order: the record knows the game's own bytes, the strength goes on behind the surface.
    const auto* row = twattila::surface_export::ExportRow(code);
    const auto kept = (row != nullptr ? twattila::surface_export::AddTargets(code, *row) : std::vector<uint8_t>{});
    const auto surface = fog_layers::Patch(kept);
    rope.whole_light_code = CreatedWholeLight(code, rope.pixel_hash);
    rope.fog_shadowed_code = Patch(surface, true, 1, true, false, true);
    rope.old_fog_code = Patch(kept, true, 1, true, true, true);
    const auto reference = Strengthened(Patch(rope.today_code, true, 1, true, true, true), rope.pixel_hash);  // without the surface
    if (rope.whole_light_code.empty() || rope.fog_shadowed_code.empty() || rope.old_fog_code.empty() || surface.empty() || reference.empty()
        || FAILED(device->CreatePixelShader(rope.today_code.data(), rope.today_code.size(), nullptr, &rope.today))
        || FAILED(device->CreatePixelShader(reference.data(), reference.size(), nullptr, &rope.whole_light))
        || FAILED(device->CreatePixelShader(surface.data(), surface.size(), nullptr, &rope.surface))) {
      std::printf("SETUP: %08X not made (whole light %zu, surface %zu bytes)\n", rope.pixel_hash, rope.whole_light_code.size(), surface.size());
      return false;
    }
  }
  return true;
}

using Half4 = std::array<uint16_t, 4>;
using RopePicture = std::vector<Half4>;
int HalfCode(uint16_t half) { return (half & 0x8000u) != 0u ? -static_cast<int>(half & 0x7FFFu) : static_cast<int>(half); }

// The game's rope draw into its own texture. `fog`: 0 none, 1 the battle's, 2 nothing but the fog's sun, 3 a black one, low and near: what a fog takes away.
struct RopeScene {
  Texture light;
  std::array<ComPtr<ID3D11Buffer>, 4> fogs;
  ComPtr<ID3D11Buffer> zeros, no_sun;
  ComPtr<ID3D11VertexShader> vertex_shader;
  Mesh net;
  // LateRope's: whether the draw was taken, and whether b11 (dxbc.hpp FACE_ROWS_SLOT) was put back.
  bool taken = false;
  bool rows_kept = false;
  UINT first_cube = 7;  // of the rope that is drawn
};
RopeScene rope_scene;
void BindRope(int fog, bool sun) {
  if (!rope_scene.light.texture) {
    rope_scene.light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    rope_scene.fogs = {MakeBuffer<float>(std::array<float, 12>{0.4f, 0.5f, 0.6f, 0.4f, 0.5f, 0.f, 0.f, 100.f, 0.f, 0.5f, 0.01f, 0.f}, D3D11_BIND_CONSTANT_BUFFER), scene.fog,
                       MakeBuffer<float>(std::array<float, 12>{0.4f, 0.5f, 0.6f, 0.4f, 1.f, 1.f, 0.f, 100.f, 0.f, 0.f, 0.01f, 0.f}, D3D11_BIND_CONSTANT_BUFFER),
                       MakeBuffer<float>(std::array<float, 12>{0.f, 0.f, 0.f, 0.5f, 0.98f, 0.8f, 0.f, 4.f, 0.2f, 0.f, 6.f, 0.f}, D3D11_BIND_CONSTANT_BUFFER)};
    rope_scene.zeros = MakeBuffer<float>(std::array<float, 64>{}, D3D11_BIND_CONSTANT_BUFFER);
    rope_scene.no_sun = MakeBuffer<float>(std::array<float, 12 * 4>{}, D3D11_BIND_CONSTANT_BUFFER);
    context->CopyResource(rope_scene.no_sun.Get(), scene.lighting.Get());
    const D3D11_BOX colour = {.left = 16, .right = 28, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(rope_scene.no_sun.Get(), 0, 16, 0, 0, rope_scene.zeros.Get(), 0, &colour);
    // 347F3DD9's output signature.
    const auto code = Compile(
        "cbuffer camera : register(b0) { float4 rows[4]; }\n"
        "struct Out { float4 position : SV_Position; float4 world : TEXCOORD0; float4 uv : TEXCOORD1; float4 normal : TEXCOORD2; float4 tangent : TEXCOORD3;\n"
        "  float3 bitangent : TEXCOORD4; float4 share : TEXCOORD5; float4 wet : TEXCOORD6; float4 burnt : TEXCOORD7; float4 colour_1 : COLOR1; float4 colour_2 : COLOR2;\n"
        "  float4 faction : NORMAL; uint index : POSITION1; };\n"
        "Out main(float3 at : POSITION) {\n"
        "  Out o = (Out)0;\n"
        "  o.position = float4(dot(rows[0], float4(at, 1)), dot(rows[1], float4(at, 1)), dot(rows[2], float4(at, 1)), dot(rows[3], float4(at, 1)));\n"
        "  o.world = float4(at, 1); o.uv = float4(at.xz * 0.11, 0, 0); o.normal = float4(0, 1, 0, 0); o.tangent = float4(1, 0, 0, 0); o.bitangent = float3(0, 0, 1);\n"
        "  o.share = 800; o.colour_2 = 1; return o; }",
        "vs_5_0");
    device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &rope_scene.vertex_shader);
    rope_scene.net = Grid({0, 0}, 1.0, 0.1, 4.0, 40.0, 0.6);
  }
  BindGame(waters[RIVER]);
  context->OMSetRenderTargets(1, rope_scene.light.rtv.GetAddressOf(), scene.depth.dsv.Get());
  context->VSSetShader(rope_scene.vertex_shader.Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 6> constants = {scene.camera_constants.Get(), (sun ? scene.lighting : rope_scene.no_sun).Get(), rope_scene.fogs.at(static_cast<size_t>(fog)).Get(),
                                                  rope_scene.zeros.Get(), rope_scene.zeros.Get(), rope_scene.zeros.Get()};
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  auto* const map = scene.inputs[2].Get();
  auto* const sky = scene.inputs[1].Get();
  std::array<ID3D11ShaderResourceView*, 9> views = {map, map, map, map, scene.inputs[0].Get(), map, map, sky, sky};
  std::fill(views.begin() + rope_scene.first_cube, views.end(), sky);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::array<ID3D11SamplerState*, 9> samplers;
  samplers.fill(scene.linear.Get());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  BindMesh(rope_scene.net);
}
void ClearRope() {
  Clear();
  constexpr std::array<float, 4> NO_ROPE = {0.1f, 0.2f, 0.3f, 0.25f};
  context->ClearRenderTargetView(rope_scene.light.rtv.Get(), NO_ROPE.data());
}
RopePicture DrawnRope(ID3D11PixelShader* shader, int fog, bool sun, ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* tint) {
  BindRope(fog, sun);
  ClearRope();
  context->PSSetShader(shader, nullptr, 0);
  BindShadow(occlusion, tint);
  BindStrength(true);
  context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
  BindStrength(false);
  return Read<Half4>(rope_scene.light.texture.Get());
}
// One frame of it. `before`, `over`: what the game draws before it and after it.
RopePicture LateRope(const Rope& rope, int fog, Pattern pattern, const std::function<void()>& taken = {}, const std::function<void()>& over = {}, const std::function<void()>& before = {}) {
  Fill(scene.answer_visibility, scene.answer_tint, pattern, false);
  BindRope(fog, true);
  ClearRope();
  host_state.requests = 0;
  host_state.requested_layer = UINT32_MAX;
  if (before) {
    before();
    BindRope(fog, true);
  }
  context->PSSetShader(rope.today.Get(), nullptr, 0);
  BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
  context->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, scene.wind.GetAddressOf());
  const DrawIndexedArguments arguments = {.index_count = static_cast<uint32_t>(rope_scene.net.indices.size()), .instance_count = 1};
  {
    const FogHook hook(rope.pixel_hash);
    rope_scene.taken = late_light::internal::BeforeDraw(context.Get(), rope.pixel_hash, ROPE_VERTEX_HASH, arguments);
    if (rope_scene.taken && taken) taken();
    context->DrawIndexedInstanced(arguments.index_count, 1, 0, 0, 0);
    if (rope_scene.taken) late_light::internal::AfterDraw(arguments);
  }
  ComPtr<ID3D11Buffer> rows;
  context->PSGetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, &rows);
  rope_scene.rows_kept = rows == scene.wind;
  if (over) over();
  // The overlay's targets: the bind ends the group.
  context->OMSetRenderTargets(1, scene.gbuffer[0].rtv.GetAddressOf(), nullptr);
  late_light::OnBind(context.Get());
  late_light::OnPresent();
  return Read<Half4>(rope_scene.light.texture.Get());
}
// The colours at most `limit` codes apart, the alpha the same.
Result SameRope(const RopePicture& got, const RopePicture& want, int limit) {
  int most = 0;
  size_t over = 0, alpha = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    int codes = 0;
    for (size_t channel = 0; channel < 3; ++channel) codes = std::max(codes, std::abs(HalfCode(got[at][channel]) - HalfCode(want[at][channel])));
    most = std::max(most, codes);
    over += codes > limit ? 1 : 0;
    alpha += got[at][3] != want[at][3] ? 1 : 0;
  }
  return {over == 0 && alpha == 0, std::format("{} pixels over {} codes (at most {}), alpha changed at {}", over, limit, most, alpha)};
}
// R1 (L4): any visibility and filter: at most 2 codes from the whole-light build drawn once with that t49 / t50; the alpha is the
// game's; one request, of layer 1, at the next bind; at least 10 % of the ropes' pixels sun-lit.
Result RopeMiddle(const View& view, const Rope& rope, const std::function<void()>& taken = {}) {
  MakeScene(view);
  static const Texture occlusion = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE), tint = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  Fill(occlusion, tint, Between, true);
  const auto want = DrawnRope(rope.whole_light.Get(), 1, true, occlusion.srv.Get(), tint.srv.Get());
  const auto today = DrawnRope(rope.today.Get(), 1, true, nullptr, nullptr);
  const auto got = LateRope(rope, 1, Between, taken);
  size_t drawn = 0, sun_lit = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    drawn += today[at][3] != today[0][3] ? 1 : 0;
    sun_lit += today[at] != want[at] ? 1 : 0;
  }
  auto result = SameRope(got, want, 2);
  const auto& report = late_light::LastReport(twattila::dlaa_bridge::RT_LATE_SOLID);
  result.pass = result.pass && sun_lit * 10 >= drawn && drawn > 100000 && host_state.requests == 1 && host_state.requested_layer == twattila::dlaa_bridge::RT_LATE_SOLID
                && report.trigger == late_light::Trigger::BIND && report.draws == 1 && rope_scene.rows_kept;
  result.text += std::format("; {} pixels, {} sun-lit, {} requests of layer {}, b11 {}", drawn, sun_lit, host_state.requests, host_state.requested_layer, (rope_scene.rows_kept ? "put back" : "NOT put back"));
  return result;
}
// R2: in full shadow the game's own shader without the sun (no fog there), and behind nothing but fog the game's own picture: the
// fog in front of a shaded rope is not shaded by it. A Fog Strength of 0 leaves no fog to hide it: without the sun again. At most 1 code.
Result RopeShadow(const Rope& rope) {
  MakeScene(FULL);
  const auto surface = SameRope(LateRope(rope, 0, AllShadow), DrawnRope(rope.today.Get(), 0, false, nullptr, nullptr), 1);
  const auto fog = SameRope(LateRope(rope, 2, AllShadow), DrawnRope(rope.today.Get(), 2, fog_strength != 0.f, nullptr, nullptr), 1);
  return {surface.pass && fog.pass, std::format("no sun: {}; fog: {}", surface.text, fog.text)};
}
// R12: Fog Strength is one fog: what the ropes' own takes of their light is what the add-on's battle fog (shaders/battlefog00) takes of an
// unfogged rope at the same depth, at every strength. At most 2 codes. `battle_strength`: another one is a fault. The battle fog's opacity is
// read as 32-bit floats: the card's blend into the 16-bit light cuts it to 11 bits first, up to 5 % of the light that a dense fog leaves. The
// text says how far that blend is from the ropes' fog, and from the same opacity so cut (at most 2 codes: the cut is all of it).
// Both rope pictures are drawn into 32-bit floats too, and those are compared: the game's 16-bit light rounds the unfogged one before the
// fog takes its part and the fogged one behind it, which alone is up to 2 codes and leaves the two fogs none of theirs. The text tells that comparison too.
Result FogAgainstFog(const Rope& rope, float battle_strength) {
  MakeScene(FULL);
  static const Texture exact = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  const auto drawn_exactly = [&rope](int fog) {
    BindRope(fog, true);
    Clear();
    context->OMSetRenderTargets(1, exact.rtv.GetAddressOf(), scene.depth.dsv.Get());
    context->PSSetShader(rope.today.Get(), nullptr, 0);
    BindShadow(nullptr, nullptr);
    BindStrength(true);
    context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
    BindStrength(false);
    return Read<std::array<float, 4>>(exact.texture.Get());
  };
  const auto exactly_fogged = drawn_exactly(3);
  const auto exactly_clear = drawn_exactly(0);
  const auto fogged = DrawnRope(rope.today.Get(), 3, true, nullptr, nullptr);
  static const auto depth_shader = PixelShader("float main(float4 position : SV_Position) : SV_Target0 { return position.z; }");
  constexpr std::array<float, 4> FAR_AWAY = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(scene.bed_depth.rtv.Get(), FAR_AWAY.data());
  ID3D11ShaderResourceView* const none = nullptr;
  context->PSSetShaderResources(3, 1, &none);
  context->OMSetRenderTargets(1, scene.bed_depth.rtv.GetAddressOf(), scene.depth.dsv.Get());  // the ropes' depth is in it: the nearest alone
  context->PSSetShader(depth_shader.Get(), nullptr, 0);
  context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
  const auto clear = DrawnRope(rope.today.Get(), 0, true, nullptr, nullptr);

  static const auto screen = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4((id == 1) ? 3 : -1, (id == 2) ? 3 : -1, 0, 1); }", "vs_5_0");
  static ComPtr<ID3D11VertexShader> vertex_shader;
  static ComPtr<ID3D11PixelShader> battle_fog;
  static ComPtr<ID3D11BlendState> over;
  static const Texture opacity = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  if (!over) {
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    device->CreateVertexShader(screen->GetBufferPointer(), screen->GetBufferSize(), nullptr, &vertex_shader);
    device->CreatePixelShader(__0xA6A0F887.data(), __0xA6A0F887.size(), nullptr, &battle_fog);
    device->CreateBlendState(&blend, &over);
  }
  std::array<float, sizeof(ShaderInjectData) / sizeof(float)> settings = {};
  settings[offsetof(ShaderInjectData, fog_strength) / sizeof(float)] = battle_strength;
  const auto injection = MakeBuffer<float>(settings, D3D11_BIND_CONSTANT_BUFFER);
  context->ClearState();
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(scene.rasterizer.Get());  // the triangle runs counter-clockwise
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(battle_fog.Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 3> constants = {scene.camera_constants.Get(), scene.lighting.Get(), rope_scene.fogs[3].Get()};
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 2> views = {scene.bed_depth.srv.Get(), scene.inputs[1].Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  const std::array<ID3D11SamplerState*, 2> samplers = {scene.linear.Get(), scene.linear.Get()};
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->OMSetRenderTargets(1, opacity.rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(1, rope_scene.light.rtv.GetAddressOf(), nullptr);
  context->OMSetBlendState(over.Get(), nullptr, 0xFFFFFFFFu);
  context->Draw(3, 0);
  context->ClearState();
  const auto battle = Read<std::array<float, 4>>(opacity.texture.Get());
  const auto blended = Read<Half4>(rope_scene.light.texture.Get());
  // The black fog over the unfogged rope, as a half.
  const auto code_of = [](float light) { return HalfCode(DirectX::PackedVector::XMConvertFloatToHalf(light)); };
  const auto fog_over = [&code_of](uint16_t light, float amount) { return code_of(DirectX::PackedVector::XMConvertHalfToFloat(light) * (1.f - amount)); };
  // On the ropes' pixels alone (the battle fog lies on the empty frame too).
  size_t drawn = 0, over_two = 0, hidden = 0;
  int most = 0, most_rounded = 0, most_blended = 0, most_cut = 0, most_nearest = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (clear[at][3] == clear[0][3]) continue;
    ++drawn;
    int codes = 0;
    int power = 0;
    const float digits = std::frexp(battle[at][3], &power);  // a statement of its own: it sets the power
    const float cut = std::ldexp(std::floor(std::ldexp(digits, 11)), power - 11);
    const float nearest = DirectX::PackedVector::XMConvertHalfToFloat(DirectX::PackedVector::XMConvertFloatToHalf(battle[at][3]));
    for (size_t channel = 0; channel < 3; ++channel) {
      codes = std::max(codes, std::abs(code_of(exactly_clear[at][channel] * (1.f - battle[at][3])) + code_of(battle[at][channel]) - code_of(exactly_fogged[at][channel])));
      most_rounded = std::max(most_rounded, std::abs(fog_over(clear[at][channel], battle[at][3]) + code_of(battle[at][channel]) - HalfCode(fogged[at][channel])));
      most_blended = std::max(most_blended, std::abs(HalfCode(blended[at][channel]) - HalfCode(fogged[at][channel])));
      most_cut = std::max(most_cut, std::abs(HalfCode(blended[at][channel]) - fog_over(clear[at][channel], cut)));
      most_nearest = std::max(most_nearest, std::abs(HalfCode(blended[at][channel]) - fog_over(clear[at][channel], nearest)));
    }
    most = std::max(most, codes);
    over_two += codes > 2 ? 1 : 0;
    hidden += fogged[at] != clear[at] ? 1 : 0;
  }
  return {drawn > 100000 && over_two == 0 && (fog_strength == 0.f ? hidden == 0 : hidden * 10 >= drawn * 9),
          std::format("{} pixels, {} fogged, {} over 2 codes (at most {}; between the 16-bit pictures {}); the card's 16-bit blend at most {}, {} from the opacity cut to a half, {} from the nearest half", drawn, hidden, over_two, most, most_rounded, most_blended, most_cut, most_nearest)};
}
// C10, the same of a water: in full shadow the game's own shader without the sun (no fog, no picture of the orders); behind nothing
// but fog, which three rivers' builds have, the game's own picture, at a Fog Strength of 0 the one without the sun. At most 1 code; the
// first with at least 10 % sun-lit pixels.
Result NoSun(size_t water) {
  MakeScene(FULL);
  BindRope(0, true);  // makes the fogs and the light without a sun
  const ComPtr<ID3D11Buffer> fog = scene.fog, lighting = scene.lighting;
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  scene.bound_orders = nullptr;
  scene.fog = rope_scene.fogs[0];
  const auto dark = Late(draws, AllShadow);
  const auto with_sun = Reference(draws, false, nullptr, nullptr);
  scene.lighting = rope_scene.no_sun;
  const auto without = Reference(draws, false, nullptr, nullptr);
  scene.lighting = lighting;
  auto result = Within(dark, without, 1);
  size_t sun_lit = 0;
  for (size_t at = 0; at < PIXELS; ++at) sun_lit += with_sun[at] != without[at] ? 1 : 0;
  result.pass = result.pass && sun_lit * 10 >= PIXELS / 2;
  result.text = std::format("no sun: {}, {} sun-lit", result.text, sun_lit);
  if (waters[water].river) {
    scene.fog = rope_scene.fogs[2];
    const auto shaded = Late(draws, AllShadow);
    if (fog_strength == 0.f) scene.lighting = rope_scene.no_sun;
    const auto fogged = Within(shaded, Reference(draws, false, nullptr, nullptr), 1);
    scene.lighting = lighting;
    result.pass = result.pass && fogged.pass;
    result.text += std::format("; fog: {}", fogged.text);
  }
  scene.fog = fog;
  return result;
}
// R3 (L7): without an answer, and with one that traced nothing: the game's own picture, bit for bit, and the mix leaves what it
// found. In a shader's first draws the driver may change its build of it (the game's own draw, twice: at most 2 codes apart in 3461
// pixels, then the same 32 times), so the game's own pictures are gathered first and after: `got` must be one of them.
Result RopeNoAnswer(const Rope& rope, decltype(HostState::answer) answer) {
  MakeScene(FULL);
  std::vector<std::pair<RopePicture, int>> pictures;
  const auto gather = [&] {
    for (int draw = 0; draw < 16; ++draw) {
      auto own = DrawnRope(rope.today.Get(), 1, true, nullptr, nullptr);
      const auto known = std::ranges::find_if(pictures, [&own](const auto& picture) { return picture.first == own; });
      if (known != pictures.end()) {
        ++known->second;
      } else {
        pictures.emplace_back(std::move(own), 1);
      }
    }
  };
  gather();
  host_state.answer = answer;
  const auto got = LateRope(rope, 1, AllShadow);
  host_state.answer = HostState::GIVEN;
  const auto lit = Read<Half4>(late_light::internal::objects.layers[twattila::dlaa_bridge::RT_LATE_SOLID].light_copy.texture.Get());
  gather();
  Result result = {false, "the game's own pictures:"};
  for (const auto& [picture, times] : pictures) {
    const auto same = SameRope(got, picture, 0);
    result.pass = result.pass || same.pass;
    result.text += std::format(" one {} times, {} from it;", times, same.text);
  }
  const auto mixed = SameRope(got, lit, 0);
  result.pass = result.pass && mixed.pass && pictures.size() <= 2 && host_state.requests == 1;
  result.text += std::format(" the mix against what it found: {}", mixed.text);
  return result;
}
// R4: a twin's surface for Ray Reconstruction's guides (surface_export.hpp) is that of its own Shader Model 5 build, each value within 0.004.
Result RopeSurface(const Rope& rope) {
  MakeScene(FULL);
  namespace surface_export = twattila::surface_export;
  const auto surface = [](const Rope& of) {
    static std::array<Texture, surface_export::TARGETS> targets;
    std::array<ID3D11RenderTargetView*, surface_export::FIRST_TARGET + surface_export::TARGETS> bound = {};
    BindRope(1, true);
    ClearRope();
    bound[0] = rope_scene.light.rtv.Get();
    for (size_t target = 0; target < targets.size(); ++target) {
      if (!targets[target].texture) targets[target] = Make(WIDTH, HEIGHT, surface_export::FORMATS[target], D3D11_BIND_RENDER_TARGET);
      context->ClearRenderTargetView(targets[target].rtv.Get(), std::array<float, 4>{}.data());
      bound[surface_export::FIRST_TARGET + target] = targets[target].rtv.Get();
    }
    context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), scene.depth.dsv.Get());
    context->PSSetShader(of.surface.Get(), nullptr, 0);
    context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
    const auto material = Read<std::array<uint32_t, 4>>(targets[surface_export::MATERIAL].texture.Get());
    const auto drawn = Read<std::array<uint32_t, 2>>(targets[surface_export::DRAWN].texture.Get());
    std::vector<tw_test::ForwardSurface> read(PIXELS);
    for (size_t at = 0; at < PIXELS; ++at) read[at] = tw_test::UnpackForwardSurface(material[at], drawn[at]);
    return read;
  };
  const auto want = surface(ropes.at(rope.shader_model_5));
  const auto got = surface(rope);
  std::array<double, 4> most = {};       // the normal, the colours with reflectance, roughness, fog share and alpha, the depth, pixels of one alone
  std::array<double, 2> brightest = {};  // the diffuse and the specular colour
  size_t drawn = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    const auto& one = got[at];
    const auto& other = want[at];
    if ((one.depth != 0.f) != (other.depth != 0.f)) ++most[3];
    if (one.depth == 0.f || other.depth == 0.f) continue;
    ++drawn;
    for (size_t channel = 0; channel < 3; ++channel) {
      most[0] = std::max(most[0], std::abs(one.normal[channel] - other.normal[channel]));
      most[1] = std::max({most[1], std::abs(one.albedo[channel] - other.albedo[channel]), std::abs(one.coded_specular[channel] - other.coded_specular[channel])});
      brightest = {std::max(brightest[0], other.albedo[channel]), std::max(brightest[1], other.specular[channel])};
    }
    most[1] = std::max({most[1], std::abs(one.coded_specular[3] - other.coded_specular[3]), std::abs(one.reflectance - other.reflectance), std::abs(one.fog_share - other.fog_share),
                        std::abs(one.alpha - other.alpha)});
    most[2] = std::max(most[2], std::abs(double{one.depth} - other.depth));
  }
  return {drawn > PIXELS / 1000 && std::ranges::all_of(most, [](double apart) { return apart <= 0.004; }) && std::ranges::all_of(brightest, [](double value) { return value > 0.05; }),
          std::format("{} pixels: normal {:.5f}, the other values {:.5f}, depth {:.7f} apart at most, {:.0f} pixels of one alone", drawn, most[0], most[1], most[2], most[3])};
}

// R5: what the helper gets of a solid thing, by its dark draw: a surface exactly where the rope is the last thing drawn (a box stands
// before a part of it), its normal the triangle's within 0.25 degrees on 99.9 % (from the pixel's own view depth, not the vertices).
Result RopeFaces(const View& view, std::array<double, 2> origin, const std::function<void()>& taken = {}) {
  MakeScene(view);
  BindRope(1, true);  // makes the scene's own net
  const Mesh net = std::exchange(rope_scene.net, Grid(origin, 1.0, 0.1, 4.0, 40.0, 0.6));
  const Mesh front = Grid(origin, 1.6, 0.0, 5.0, 12.0, 0.2);
  SetCamera(MakeCamera({origin[0], 3.0, origin[1]}, 0.2));
  static const auto black = PixelShader("float4 main(float4 position : SV_Position) : SV_Target0 { return 0; }");
  LateRope(ropes[0], 1, AllShadow, taken, [&front] {
    BindMesh(front);
    context->PSSetShader(black.Get(), nullptr, 0);
    context->DrawIndexedInstanced(static_cast<UINT>(front.indices.size()), 1, 0, 0, 0);
  });
  const auto surface = Read<std::array<int16_t, 4>>(scene.late_surface.texture.Get());
  // Which triangle each pixel shows: the same draw again, depth EQUAL.
  const Texture triangles = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> NONE = {};
  context->ClearRenderTargetView(triangles.rtv.Get(), NONE.data());
  static const auto number = PixelShader("uint2 main(float4 position : SV_Position, uint id : SV_PrimitiveID) : SV_Target0 { return uint2(id + 1, 0); }");
  BindRope(1, true);
  context->OMSetRenderTargets(1, triangles.rtv.GetAddressOf(), scene.depth.dsv.Get());
  context->OMSetDepthStencilState(late_light::internal::objects.same_depth.Get(), 0);
  context->PSSetShader(number.Get(), nullptr, 0);
  context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
  const auto ids = Read<std::array<uint32_t, 2>>(triangles.texture.Get());
  std::vector<std::array<double, 3>> normals = {{}};
  std::vector<double> distances = {0.0};
  AddTriangles(rope_scene.net, &normals, &distances);
  rope_scene.net = net;
  size_t pixels = 0, apart = 0, wrong = 0;
  double most = 0.0;
  for (UINT y = 0; y < view.height; ++y) {
    for (UINT x = 0; x < view.width; ++x) {
      const size_t at = (size_t{y} * WIDTH) + x;
      const bool drawn = surface[at][3] == 32767;
      apart += drawn != (ids[at][0] != 0) || (!drawn && surface[at][3] != 0) ? 1 : 0;
      if (!drawn || ids[at][0] == 0) continue;
      ++pixels;
      const double angle = DegreesOff(surface[at], normals[ids[at][0]]);
      most = std::max(most, angle);
      wrong += angle > 0.25 ? 1 : 0;
    }
  }
  return {apart == 0 && pixels > 100000 && wrong * 1000 <= pixels, std::format("{} pixels, {} with a surface where no rope is last or none where one is; normal over 0.25 degrees off at {}, at most {:.3f}", pixels, apart, wrong, most)};
}
// R6: a solid shader's draw that blends stays the game's own: no request, the picture its own. One with ONE and ZERO by ADD is a plain
// write: taken, as without blending; with another factor or another rule it is none.
Result RopeBlends() {
  MakeScene(FULL);
  constexpr D3D11_BLEND_DESC DESC = {.RenderTarget = {{.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                                                       .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  device->CreateBlendState(&DESC, &scene.blend);
  const auto want = DrawnRope(ropes[0].today.Get(), 1, true, nullptr, nullptr);
  auto result = SameRope(LateRope(ropes[0], 1, AllShadow), want, 2);
  const auto& report = late_light::LastReport(twattila::dlaa_bridge::RT_LATE_SOLID);
  scene.blend.Reset();
  result.pass = result.pass && report.other_blend == 1 && report.draws == 0 && host_state.requests == 0;
  result.text += std::format("; {} draws taken, {} left for their blending", report.draws, report.other_blend);

  const auto unblended = LateRope(ropes[0], 1, Between);
  device->CreateBlendState(&PLAIN_WRITE, &scene.blend);
  const auto same = SameRope(LateRope(ropes[0], 1, Between), unblended, 1);
  result.pass = result.pass && same.pass && report.draws == 1 && host_state.requests == 1;
  result.text += std::format("; ONE and ZERO: {} draws taken, {}", report.draws, same.text);

  // The first is how a picture with its alpha multiplied in is laid over [NV: Remix rtx_instance_manager.cpp:917-937], the second light on light.
  struct Rule {
    D3D11_BLEND source, over;
    D3D11_BLEND_OP by;
  };
  constexpr std::array<Rule, 4> NOT_PLAIN = {{{D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD}, {D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD},
                                              {D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD}, {D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_REV_SUBTRACT}}};
  size_t left = 0;
  for (const auto& [source, over, by] : NOT_PLAIN) {
    auto desc = PLAIN_WRITE;
    desc.RenderTarget[0].SrcBlend = source;
    desc.RenderTarget[0].DestBlend = over;
    desc.RenderTarget[0].BlendOp = by;
    device->CreateBlendState(&desc, &scene.blend);
    LateRope(ropes[0], 1, AllShadow);
    left += report.other_blend == 1 && report.draws == 0 && host_state.requests == 0 ? 1 : 0;
  }
  scene.blend.Reset();
  result.pass = result.pass && left == NOT_PLAIN.size();
  result.text += std::format("; {} of {} other rules left to the game", left, NOT_PLAIN.size());
  return result;
}
// R8 (L9, the add-on's half): water and ropes in one frame, each with its own request and its own mix: both pictures as when each is alone.
// What ends the water: the game's first pass that reads the light, or without one (`read` false) the bind of the ropes' picture.
Result RopesAndWater(bool read) {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  const auto ropes_alone = LateRope(ropes[0], 1, Between);
  const auto water_alone = Late(draws, Between);
  const auto together = LateRope(ropes[0], 1, Between, {}, {}, [&draws, read] {
    DrawLate(draws);
    if (read) {
      late_light::OnReader(context.Get());
    } else {
      BindRope(1, true);
      late_light::OnBind(context.Get());
    }
  });
  const auto water = Read<uint32_t>(scene.light.texture.Get());
  auto result = SameRope(together, ropes_alone, 2);
  const auto same_water = Within(water, water_alone, 1);
  const auto& of_water = late_light::LastReport(twattila::dlaa_bridge::RT_LATE_WATER);
  const auto& of_ropes = late_light::LastReport(twattila::dlaa_bridge::RT_LATE_SOLID);
  const bool both = of_water.answered && of_ropes.answered && of_water.frame == of_ropes.frame && host_state.requests == 2;
  result.pass = result.pass && same_water.pass && both;
  result.text = std::format("ropes: {}; water: {}; {} requests, {}", result.text, same_water.text, host_state.requests, (both ? "both answered" : "NOT both answered"));
  return result;
}
// R7: the frame that makes the group's textures is the rays' as every one behind it, not a flash of the game's full sun: after the
// start, whatever the textures' memory held, with the game's state as it was at its own draw, and (`paused`) after each of four pauses that
// gave them back (OnPresent's 600 frames), behind two other pictures of the same submission. A clear in place of the module's full-screen draw
// would pass here: this card loses parts of the first draw behind one (R-2397), but none in this format was seen; run.ps1 looks for it.
Result RopeFirst(bool paused) {
  constexpr std::array<uint32_t, 2> HELD = {0x3F123456u, 0xFFFFFFFFu};
  const auto layer = []() -> const auto& { return late_light::internal::objects.layers[twattila::dlaa_bridge::RT_LATE_SOLID]; };
  const auto drawn = [&layer] { return layer().surface[twattila::surface_export::DRAWN].texture; };
  late_light::Release();
  MakeScene(FULL);
  size_t held = 0;
  size_t written = 0;
  const auto count = [&] {
    held = 0;
    written = 0;
    if (!drawn()) return;
    for (const auto& texel : Read<std::array<uint32_t, 2>>(drawn().Get())) {
      held += texel == HELD ? 1 : 0;
      written += texel[0] != 0 && texel != HELD ? 1 : 0;
    }
  };
  bool made = false;
  std::vector<uint64_t> games;
  host_state.asked_for_rope = [&] {
    games = State();
    made = drawn() != nullptr;
    if (made) context->UpdateSubresource(drawn().Get(), 0, nullptr, std::vector(PIXELS, HELD).data(), WIDTH * sizeof(HELD), 0);
  };
  // As Kept's: at the game's own draw all but t49 and t50 is the game's.
  size_t state_apart = 0;
  const auto at_the_draw = [&] {
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> lit;
    context->PSGetShaderResources(49, 2, lit[0].GetAddressOf());
    BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
    const auto now = State();
    for (size_t at = 0; at < games.size(); ++at) state_apart += games[at] != now[at] ? 1 : 0;
    BindShadow(lit[0].Get(), lit[1].Get());
  };
  const auto first = LateRope(ropes[0], 1, Between, at_the_draw, count);
  host_state.asked_for_rope = {};
  const bool first_taken = rope_scene.taken;
  const size_t first_held = held;
  const size_t first_written = written;
  const auto want = LateRope(ropes[0], 1, Between, {}, count);
  const size_t whole = written;
  if (!paused) {
    auto result = SameRope(first, want, 2);
    result.pass = result.pass && first_taken && rope_scene.taken && made && !games.empty() && state_apart == 0 && first_held == 0 && first_written == whole && whole > 100000;
    result.text += std::format("; {} pixels written, {} in the next frame, {} as the memory was{}; {} words of the state differ at its draw", first_written, whole, first_held,
                               (made ? "" : ", its memory NOT filled"), state_apart);
    return result;
  }
  // Each cleared and drawn behind the clears of this frame's own.
  const auto others = [] {
    constexpr std::array<float, 4> NOTHING = {};
    for (const size_t picture : {1, 2}) {
      context->ClearRenderTargetView(scene.gbuffer[picture].rtv.Get(), NOTHING.data());
      context->OMSetRenderTargets(1, scene.gbuffer[picture].rtv.GetAddressOf(), nullptr);
      context->PSSetShader(ropes[0].today.Get(), nullptr, 0);
      context->DrawIndexedInstanced(static_cast<UINT>(rope_scene.net.indices.size()), 1, 0, 0, 0);
    }
  };
  Result result = {rope_scene.taken && whole > 100000, "against the frame before them"};
  int given_back = 0;
  int taken = 0;
  for (int pause = 0; pause < 4; ++pause) {
    host_state.frame.number += late_light::internal::UNUSED_FRAMES + 1;
    late_light::OnPresent();
    given_back += drawn() ? 0 : 1;
    const auto after = SameRope(LateRope(ropes[0], 1, Between, {}, count, others), want, 2);
    taken += rope_scene.taken && host_state.requests == 1 ? 1 : 0;
    result.pass = result.pass && after.pass && written == whole;
    result.text += std::format("; after pause {}: {}, {} of {} pixels written", pause + 1, after.text, written, whole);
  }
  result.pass = result.pass && given_back == 4 && taken == 4;
  result.text += std::format("; textures given back {} times, {} of 4 first frames taken", given_back, taken);
  return result;
}

// C2 into the RGBA16F twin the game's light buffer has while the Light Bounce is on: at most 2 codes from the whole-light build drawn
// once with that t49 / t50 (each of the two stores and the mix's own cut less than a step: v x lit <= the mix, so less than 2 of its
// steps before its cut), the alpha the game's, nothing changed outside the water.
Result MiddleTwin(size_t water, const Hooks& hooks = {}) {
  MakeScene(FULL);
  const Texture own = std::exchange(scene.light, Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE));
  const std::array<WaterDraw, 1> draws = {{{water, &sea}}};
  Late(draws, Between, hooks);
  const auto got = Read<Half4>(scene.light.texture.Get());
  const uint32_t taken = late_light::LastReport().draws;
  BetweenReference(draws, Between);
  auto result = SameRope(got, Read<Half4>(scene.light.texture.Get()), 2);
  scene.light = own;
  result.pass = result.pass && taken == 1;
  result.text += std::format("; {} draws taken", taken);
  return result;
}

std::filesystem::path shader_folder;
// One of the module's shaders' source with one place changed.
std::string Changed(const char* file, std::string_view from, std::string_view to) {
  const auto read = [](const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(stream), {});
    std::erase(text, '\r');
    return text;
  };
  std::string text = read(shader_folder / file);
  for (const char* included : {"late_light.hlsli", "forward_surface.hlsli", "game_ambient.hlsli"}) {
    const std::string line = std::format("#include \"./{}\"", included);
    if (const size_t include = text.find(line); include != std::string::npos) text.replace(include, line.size(), read(shader_folder / included));
  }
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
    std::printf("SETUP: a planted fault's place in %s changed: %.*s\n", file, static_cast<int>(from.size()), from.data());
    std::exit(2);
  }
  return text.replace(at, from.size(), to);
}

int failures = 0;
void Report(const char* bar, const std::string& cell, const Result& result, bool must_fail) {
  const bool right = result.pass != must_fail;
  std::printf("%s %-46s %s  %s\n", bar, cell.c_str(), must_fail ? (right ? "fails as it must" : "FAULT NOT SEEN") : (right ? "PASS" : "FAIL"), result.text.c_str());
  failures += right ? 0 : 1;
}

// R9: on the campaign map too a solid thing's light is the rays' (its waters but the lakes keep their own draw's shadow).
Result RopeOnMap(const Rope& rope) {
  MakeScene(FULL);
  twattila::frame_history::campaign_frames = 3;
  LateRope(rope, 1, Between);
  twattila::frame_history::campaign_frames = 0;
  return {host_state.requests == 1, std::format("{} requests", host_state.requests)};
}
// C5 too: the depth handed on puts a lake where it lies, over the map's sea (0.49 to 3.41 units in a recorded frame): the rays start there.
Result LakeHeight(double drawn_at) {
  constexpr double HEIGHT_OVER_SEA = 3.4;
  MakeScene(FULL);
  SetCamera(MakeCamera({0.0, 43.4, 0.0}, 0.6));
  const Mesh lake = Grid({0, 0}, drawn_at, 0.0, 10.0, 300.0, 0.9);
  const std::array<WaterDraw, 1> draws = {{{LAKE, &lake}}};
  Late(draws, AllShadow);
  const auto depth = Read<float>(scene.late_depth.texture.Get());
  const auto surface = Read<std::array<int16_t, 4>>(scene.late_surface.texture.Get());
  const Matrix to_world = Inverse(scene.camera.view_projection);
  size_t water_pixels = 0;
  double farthest = 0.0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (surface[at][3] != 32767) continue;
    ++water_pixels;
    const std::array<double, 4> clip = {(((at % WIDTH) + 0.5) * 2.0 / WIDTH) - 1.0, 1.0 - (((at / WIDTH) + 0.5) * 2.0 / HEIGHT), depth[at], 1.0};
    const auto row = [&](size_t axis) { return (to_world[axis][0] * clip[0]) + (to_world[axis][1] * clip[1]) + (to_world[axis][2] * clip[2]) + to_world[axis][3]; };
    farthest = std::max(farthest, std::abs((row(1) / row(3)) - HEIGHT_OVER_SEA));
  }
  return {water_pixels > 1000000 && farthest <= 0.05, std::format("{} water pixels, at most {:.4f} units from {}", water_pixels, farthest, HEIGHT_OVER_SEA)};
}
// R10: with the bridge's own textures for a solid thing's surface its dark draw writes there (no texture of the group's own), the mix reads
// it there, and the bounced light comes on: at most 3 codes from the picture without it + the rays' light x the strength x the diffuse colour
// without the metal's share x what the fog in front lets through. Whatever the new textures held, the first frame shows a surface where a rope
// is alone; each present leaves them without one.
// `torches`: the path-traced torches' light in its place, which knows no strength and has the surface's colours in it, so the fog alone is on
// it. Then a third frame, which the helper answers without them: the picture has none, whatever the frame before left in their texture.
Result RopeBounced(const Rope& rope, bool torches = false) {
  constexpr float STRENGTH = 0.75f;
  constexpr std::array<uint32_t, 4> HELD = {0x3F123456u, 0xFFFFFFFFu};
  constexpr UINT DRAWN_BIND = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  late_light::Release();
  MakeScene(FULL);
  const auto without = LateRope(rope, 1, Between);
  const Texture material = Make(WIDTH, HEIGHT, twattila::surface_export::FORMATS[twattila::surface_export::MATERIAL], DRAWN_BIND);
  const Texture drawn = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT, DRAWN_BIND);  // the bridge's (Shared::rt_late_drawn): xy written
  const Texture bounce = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
  const Texture sun = Make(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  context->UpdateSubresource(drawn.texture.Get(), 0, nullptr, std::vector(PIXELS, HELD).data(), WIDTH * sizeof(HELD), 0);
  auto& textures = host_state.frame.textures;
  textures.solid_surface[twattila::surface_export::MATERIAL] = {.target = material.rtv.Get(), .view = material.srv.Get()};
  textures.solid_surface[twattila::surface_export::DRAWN] = {.target = drawn.rtv.Get(), .view = drawn.srv.Get()};
  (torches ? textures.torches : textures.bounce) = bounce.srv.Get();
  (torches ? textures.torches_target : textures.bounce_target) = bounce.uav.Get();
  host_state.frame.sun = sun.srv.Get();
  host_state.frame.bounce_strength = STRENGTH;
  Result result = {true, ""};
  for (const std::string_view frame : {"the first frame", "the next", "one without the torches"}) {
    host_state.torches_answered = frame != "one without the torches";
    if (!torches && !host_state.torches_answered) continue;
    std::vector<std::array<uint32_t, 4>> materials;
    std::vector<std::array<uint32_t, 4>> depths;
    const auto got = LateRope(rope, 1, Between, {}, [&] {
      materials = Read<std::array<uint32_t, 4>>(material.texture.Get());
      depths = Read<std::array<uint32_t, 4>>(drawn.texture.Get());
    });
    size_t surfaces = 0;
    size_t held = 0;
    size_t over = 0;
    size_t brighter = 0;
    int most = 0;
    for (size_t at = 0; at < PIXELS; ++at) {
      const auto surface = tw_test::UnpackForwardSurface(materials[at], {depths[at][0], depths[at][1]});
      held += depths[at][0] == HELD[0] && depths[at][1] == HELD[1] ? 1 : 0;
      surfaces += surface.depth != 0.f ? 1 : 0;
      int codes = 0;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double light = (torches ? (host_state.torches_answered ? double{TORCHED[channel]} : 0.)
                                      : BOUNCED[channel] * double{STRENGTH} * surface.albedo[channel] * (1. - surface.reflectance));
        const double added = (surface.depth != 0.f ? light * surface.fog_share : 0.);
        const float want = static_cast<float>(DirectX::PackedVector::XMConvertHalfToFloat(without[at][channel]) + added);
        codes = std::max(codes, std::abs(HalfCode(got[at][channel]) - HalfCode(DirectX::PackedVector::XMConvertFloatToHalf(want))));
        brighter += HalfCode(DirectX::PackedVector::XMConvertFloatToHalf(want)) > HalfCode(without[at][channel]) + 12 ? 1 : 0;
      }
      most = std::max(most, codes);
      over += codes > 3 || got[at][3] != without[at][3] ? 1 : 0;
    }
    const auto left = Read<std::array<uint32_t, 4>>(drawn.texture.Get());
    const size_t uncleared = std::ranges::count_if(left, [](const auto& texel) { return texel[0] != 0; });
    const bool no_own = late_light::internal::objects.layers[twattila::dlaa_bridge::RT_LATE_SOLID].surface.front().texture == nullptr;
    result.pass = result.pass && rope_scene.taken && over == 0 && held == 0 && surfaces > 100000 && (brighter > 100000) == host_state.torches_answered && uncleared == 0 && no_own;
    result.text += std::format("{}: {} pixels over 3 codes (at most {}), {} of {} surfaces' colours brighter by more than 12, {} as the memory was, {} left behind the present{}; ", frame, over, most, brighter,
                               surfaces, held, uncleared, (no_own ? "" : ", a texture of the group's own"));
  }
  host_state.torches_answered = true;
  late_light::Release();
  return result;
}
// R10 too: the share that the light on the ropes keeps in the fog, as their own surface says it, is the one of Strength 1 to the power of the
// strength (fog_layers.hpp: max(1 - opacity, 0.001)), at most 3 of its 65,535 steps off; and it does change with it.
Result RopeShare(const Rope& rope, float strength) {
  constexpr UINT DRAWN_BIND = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  const float before = fog_strength;
  late_light::Release();
  MakeScene(FULL);
  const Texture material = Make(WIDTH, HEIGHT, twattila::surface_export::FORMATS[twattila::surface_export::MATERIAL], DRAWN_BIND);
  const Texture drawn = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT, DRAWN_BIND);
  auto& textures = host_state.frame.textures;
  textures.solid_surface[twattila::surface_export::MATERIAL] = {.target = material.rtv.Get(), .view = material.srv.Get()};
  textures.solid_surface[twattila::surface_export::DRAWN] = {.target = drawn.rtv.Get(), .view = drawn.srv.Get()};
  std::array<std::vector<tw_test::ForwardSurface>, 2> surfaces;
  bool taken = true;
  for (size_t at = 0; at < surfaces.size(); ++at) {
    fog_strength = (at == 0 ? 1.f : strength);
    LateRope(rope, 1, Between, {}, [&] {
      const auto materials = Read<std::array<uint32_t, 4>>(material.texture.Get());
      const auto depths = Read<std::array<uint32_t, 4>>(drawn.texture.Get());
      surfaces[at].reserve(PIXELS);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) surfaces[at].push_back(tw_test::UnpackForwardSurface(materials[pixel], {depths[pixel][0], depths[pixel][1]}));
    });
    taken = taken && rope_scene.taken;
  }
  fog_strength = before;
  late_light::Release();
  if (!taken || surfaces[0].size() != PIXELS || surfaces[1].size() != PIXELS) return {false, "the ropes were not taken"};
  size_t compared = 0;
  size_t changed = 0;
  size_t over = 0;
  double most = 0.;
  for (size_t at = 0; at < PIXELS; ++at) {
    const double share = surfaces[0][at].fog_share;
    if (surfaces[0][at].depth == 0.f || share <= 0.05) continue;
    ++compared;
    const double want = std::pow(std::max(share, 0.001), double{strength});
    const double steps = std::abs(surfaces[1][at].fog_share - want) * 65535.;
    most = std::max(most, steps);
    over += steps > 3. || surfaces[1][at].depth == 0.f ? 1 : 0;
    changed += std::abs(want - share) >= 0.05 ? 1 : 0;
  }
  return {over == 0 && compared > 100000 && changed >= 1000, std::format("{} pixels, {} over 3 steps (at most {:.1f}), {} whose share the strength changes by 0.05 or more", compared, over, most, changed)};
}
// R11: what the game lays over its fading things in the same picture (their smoke) goes on their finished light: the picture is that draw
// over the ropes' own mix, and it ends the group. A draw into another target, one of the depth alone and one that writes no colour end nothing.
Result RopeOver() {
  MakeScene(FULL);
  static const auto smoke = PixelShader("float4 main(float4 position : SV_Position) : SV_Target0 { return float4(0.5, 0.25, 0.75, 0.5); }");
  constexpr D3D11_BLEND_DESC OVER = {.RenderTarget = {{.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                                                       .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  static const Mesh front = Grid({0, 0}, 1.6, 0.0, 5.0, 12.0, 0.2);
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11BlendState> no_colour;
  auto nothing = OVER;
  nothing.RenderTarget[0].RenderTargetWriteMask = 0;
  device->CreateBlendState(&OVER, &blend);
  device->CreateBlendState(&nothing, &no_colour);
  const auto bind_smoke = [&] {
    BindMesh(front);
    context->PSSetShader(smoke.Get(), nullptr, 0);
    context->OMSetBlendState(blend.Get(), nullptr, UINT_MAX);
  };
  const auto draw_smoke = [] { context->DrawIndexedInstanced(static_cast<UINT>(front.indices.size()), 1, 0, 0, 0); };
  const auto before = LateRope(ropes[0], 1, Between);
  // The draw over the finished picture, as the game's own order would have it.
  BindRope(1, true);
  bind_smoke();
  draw_smoke();
  const auto want = Read<Half4>(rope_scene.light.texture.Get());
  size_t covered = 0;
  for (size_t at = 0; at < PIXELS; ++at) covered += want[at] != before[at] ? 1 : 0;

  size_t ended_early = 0;
  const auto got = LateRope(ropes[0], 1, Between, {}, [&] {
    bind_smoke();
    context->OMSetRenderTargets(1, scene.gbuffer[1].rtv.GetAddressOf(), scene.depth.dsv.Get());
    late_light::internal::OnOtherDraw(context.Get());
    ended_early += late_light::Waiting() ? 0 : 1;
    context->OMSetRenderTargets(1, rope_scene.light.rtv.GetAddressOf(), scene.depth.dsv.Get());
    context->PSSetShader(nullptr, nullptr, 0);
    late_light::internal::OnOtherDraw(context.Get());
    ended_early += late_light::Waiting() ? 0 : 1;
    context->PSSetShader(smoke.Get(), nullptr, 0);
    context->OMSetBlendState(no_colour.Get(), nullptr, UINT_MAX);
    late_light::internal::OnOtherDraw(context.Get());
    ended_early += late_light::Waiting() ? 0 : 1;
    context->OMSetBlendState(blend.Get(), nullptr, UINT_MAX);
    late_light::internal::OnOtherDraw(context.Get());
    draw_smoke();
  });
  const auto& report = late_light::LastReport(twattila::dlaa_bridge::RT_LATE_SOLID);
  auto result = SameRope(got, want, 2);
  result.pass = result.pass && covered > 100000 && ended_early == 0 && report.trigger == late_light::Trigger::DRAW && report.draws == 1 && host_state.requests == 1;
  result.text += std::format("; {} pixels covered, ended by trigger {}, {} of 3 draws beside the picture ended it, {} requests", covered, static_cast<int>(report.trigger), ended_early, host_state.requests);
  return result;
}
// R11 too: water that waits is not ended by such a draw, which its game does not have there.
Result WaterOver() {
  MakeScene(FULL);
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  bool goes_on = false;
  Late(draws, Between, {.drawn = [&](size_t) {
         context->OMSetRenderTargets(1, scene.light.rtv.GetAddressOf(), scene.depth.dsv.Get());
         late_light::internal::OnOtherDraw(context.Get());
         goes_on = late_light::Waiting();
       }});
  return {goes_on, (goes_on ? "the water waits on" : "the water was ended")};
}

// C1, C10, R1 and R2 with the player's fog off and doubled: the dark draw's fog is the game's draw's own at every strength.
void FogStrengths(bool waters_too) {
  Report("R12", "the ropes' fog and the battle's", FogAgainstFog(ropes[0], fog_strength), false);
  for (const float strength : {0.f, 2.f}) {
    fog_strength = strength;
    for (const auto& rope : ropes) {
      rope_scene.first_cube = rope.first_cube;
      Report("R12", std::format("ropes {:08X} and the battle's fog, Fog Strength {}", rope.pixel_hash, strength), FogAgainstFog(rope, fog_strength), false);
    }
    rope_scene.first_cube = ropes[0].first_cube;
    Report("R12", std::format("ropes at Fog Strength {} and the battle's fog at 1", strength), FogAgainstFog(ropes[0], 1.f), true);
    for (size_t water = 0; waters_too && water < waters.size(); ++water) {
      if (!waters[water].river) continue;
      Report("C1", std::format("{}, Fog Strength {}", waters[water].name, strength), Ends(FULL, water), false);
      Report("C10", std::format("{}, Fog Strength {}", waters[water].name, strength), NoSun(water), false);
    }
    for (const auto& rope : ropes) {
      rope_scene.first_cube = rope.first_cube;
      Report("R1", std::format("ropes {:08X}, Fog Strength {}", rope.pixel_hash, strength), RopeMiddle(FULL, rope), false);
      Report("R2", std::format("ropes {:08X} in full shadow, Fog Strength {}", rope.pixel_hash, strength), RopeShadow(rope), false);
    }
    for (const auto& rope : ropes) {
      rope_scene.first_cube = rope.first_cube;
      Report("R10", std::format("ropes {:08X}, their light's share in the fog, Fog Strength {}", rope.pixel_hash, strength), RopeShare(rope, strength), false);
    }
    rope_scene.first_cube = ropes[0].first_cube;
    late_light::Release();
    host_state.old_fog_in_dark = true;
    Report("R10", std::format("ropes: the share without the strength, Fog Strength {}", strength), RopeShare(ropes[0], strength), true);
    if (waters_too) Report("C1", std::format("the dark draw with the game's own fog, Fog Strength {}", strength), Ends(FULL, RIVER), true);
    Report("R1", std::format("ropes: the dark draw with the game's own fog, Fog Strength {}", strength), RopeMiddle(FULL, ropes[0]), true);
    host_state.old_fog_in_dark = false;
    late_light::Release();
  }
  fog_strength = 1.f;
}
void Ropes() {
  late_light::Release();
  for (const auto& rope : ropes) {
    rope_scene.first_cube = rope.first_cube;
    for (const View& view : VIEWS) Report("R1", std::format("ropes {:08X}, {}", rope.pixel_hash, view.name), RopeMiddle(view, rope), false);
    Report("R2", std::format("ropes {:08X} in full shadow", rope.pixel_hash), RopeShadow(rope), false);
    Report("R4", std::format("ropes {:08X}, the guides' surface", rope.pixel_hash), RopeSurface(rope), false);
  }
  rope_scene.first_cube = ropes[0].first_cube;
  Report("R9", "ropes on the campaign map", RopeOnMap(ropes[0]), false);
  Report("R10", "ropes, the light that bounces onto them", RopeBounced(ropes[0]), false);
  Report("R10", "ropes, the path-traced torches on them", RopeBounced(ropes[0], true), false);
  Report("R3", "ropes, no answer in this frame", RopeNoAnswer(ropes[0], HostState::NONE), false);
  Report("R3", "ropes, an answer without a traced pixel", RopeNoAnswer(ropes[0], HostState::ALPHA_0), false);
  Report("R3", "ropes: an answer all in shadow taken for none", RopeNoAnswer(ropes[0], HostState::GIVEN), true);
  for (const View& view : VIEWS) {
    Report("R5", std::format("ropes, {}, at the origin", view.name), RopeFaces(view, {0.0, 0.0}), false);
    Report("R5", std::format("ropes, {}, 1500 m from it", view.name), RopeFaces(view, {1060.66, 1060.66}), false);
  }
  Report("R6", "ropes that blend", RopeBlends(), false);
  Report("R11", "smoke over the ropes", RopeOver(), false);
  Report("R11", "a draw over the water", WaterOver(), false);
  Report("R7", "ropes, the first frame", RopeFirst(false), false);
  Report("R7", "ropes, the first frame after a pause", RopeFirst(true), false);
  Report("R8", "ropes and water in one frame", RopesAndWater(true), false);
  Report("R8", "ropes and water in one frame, nothing read between them", RopesAndWater(false), false);
}
void RopeFaults() {
  late_light::Release();
  Report("R1", "ropes: the alpha written", RopeMiddle(FULL, ropes[0], [] { late_light::internal::objects.colour_only.Reset(); }), true);
  late_light::Release();
  host_state.today_in_dark = true;
  Report("R1", "ropes: the wiring's twin left out", RopeMiddle(FULL, ropes[0]), true);
  host_state.today_in_dark = false;
  late_light::Release();
  host_state.fog_in_dark = true;
  Report("R2", "ropes: the fog's sun shadowed too", RopeShadow(ropes[0]), true);
  host_state.fog_in_dark = false;
  late_light::Release();
  host_state.rows_from_map = true;
  Report("R5", "ropes: the frame's places not from the eye", RopeFaces(FULL, {1060.66, 1060.66}), true);
  host_state.rows_from_map = false;
  const auto any_depth = PixelShader(Changed("late_unpack.ps_5_0.hlsl", "<= 2.f / 16777216.f", "<= 2.f"));
  Report("R5", "ropes: their surface where a box stands before them", RopeFaces(FULL, {0.0, 0.0}, [&any_depth] { late_light::internal::objects.unpack = any_depth; }), true);
  late_light::Release();
  const auto things_own = PixelShader(Changed("late_unpack.ps_5_0.hlsl", "any(drawn.triangle_normal != 0.f)", "false"));
  Report("R5", "ropes: the thing's own normal for its triangle's", RopeFaces(FULL, {0.0, 0.0}, [&things_own] { late_light::internal::objects.unpack = things_own; }), true);
  late_light::Release();
}

// T10, a river under Flatter Waves in full shadow (water_builds.hpp DrawnWaves, WithWaves): the five shaders as the game's device gets them
// (made_by_the_game.hpp), the add-on's own functions as addon.cpp hands them over, in its callbacks' order, the drawn surface's targets bound.
// The bars were written before the first run (R-2824).
constexpr std::array<double, 3> BED = {1.0, 128.0 / 255.0, 64.0 / 255.0};
using Words = std::array<uint32_t, 4>;  // water_lobe.hlsli's two in xy, as the bridge shares them
struct WaveScene {
  builds::Frame frame;
  Texture lobe, black, bed;
  Texture light;                             // RGBA16F: R11G11B10's codes are too wide for T10a's bar
  ComPtr<ID3D11Buffer> game_mirrors, shader_mirrors;  // clear water; g_ssr_enabled 1 (no sky in the shader's picture) and 0
  ComPtr<ID3D11Buffer> no_fog;
  ComPtr<ID3D11BlendState> blended;          // the light and the fifth target: TakeDraw refuses
  made_by_the_game::Standing standing;
  std::map<uint32_t, ComPtr<ID3D11PixelShader>> own;  // PatchFlatWaves over the whole-light build
};
WaveScene wave_scene;
size_t WaterOf(uint32_t hash) { return static_cast<size_t>(std::ranges::find(waters, hash, &Water::pixel_hash) - waters.begin()); }

bool MakeWaves(const std::filesystem::path& dumps) {
  const std::string order = made_by_the_game::OrderFault(shader_folder);
  Report("T10", "the test's order of the patches is the add-on's", {order.empty(), order}, false);
  made_by_the_game::Start({.waters = WATER});  // the rivers have no row in RENDER_SCALE_READS (run.ps1 checks)
  mock::Device game_device;
  game_device.native = device;
  for (const uint32_t hash : builds::SHADERS) {
    auto& water = waters[WaterOf(hash)];
    std::ifstream file(dumps / std::format("0x{:08X}.{}.cso", hash, water.target), std::ios::binary);
    const std::vector<uint8_t> code(std::istreambuf_iterator<char>(file), {});
    if (code.empty()) return false;
    const auto made = made_by_the_game::Make(&game_device, code, reshade::api::pipeline_stage::pixel_shader, hash, {builds::OnInitWater});
    const auto flat = twattila::water_effects::PatchFlatWaves(twattila::screen_space_shadows::WholeLight(hash), *std::ranges::find(WATER, hash, &twattila::water_effects::WaterShader::hash));
    if (made.patched[made_by_the_game::FOG_STRENGTH] != std::ranges::binary_search(fog_layers::LAYERS, hash) || !made.patched[made_by_the_game::WATER]
        || !made.patched[made_by_the_game::DRAWN_SURFACE] || flat.empty() || FAILED(device->CreatePixelShader(made.code.data(), made.code.size(), nullptr, water.today.ReleaseAndGetAddressOf()))
        || FAILED(device->CreatePixelShader(flat.data(), flat.size(), nullptr, wave_scene.own[hash].GetAddressOf()))) {
      std::printf("SETUP: %08X as the game gets it is not made (its flat whole-light build %zu bytes)\n", hash, flat.size());
      return false;
    }
  }
  MakeScene(FULL);
  if (!wave_scene.standing.Make(device.Get(), WIDTH, HEIGHT)) return false;
  constexpr UINT TARGET = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  wave_scene.lobe = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT, TARGET | D3D11_BIND_UNORDERED_ACCESS);
  wave_scene.light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, TARGET);
  wave_scene.black = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, TARGET);
  constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  context->ClearRenderTargetView(wave_scene.black.rtv.Get(), ONE.data());
  wave_scene.bed = Make(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
  constexpr std::array<float, 4> BED_LIGHT = {static_cast<float>(BED[0]), static_cast<float>(BED[1]), static_cast<float>(BED[2]), 1.f};
  context->ClearRenderTargetView(wave_scene.bed.rtv.Get(), BED_LIGHT.data());
  // lighting_VS_PS: g_sea_bed_light_scatter and g_refraction_light_scatter 1 (nothing absorbed, no light of the water's own), then g_ssr_enabled.
  const auto words = MakeBuffer<float>(std::array<float, 8>{1.f, 1.f, 1.f, 1.f, 1.f}, D3D11_BIND_CONSTANT_BUFFER);
  constexpr D3D11_BOX CLEAR = {.left = 0, .right = 16, .bottom = 1, .back = 1}, ON = {.left = 16, .right = 20, .bottom = 1, .back = 1}, OFF = {.left = 20, .right = 24, .bottom = 1, .back = 1};
  for (const bool mirrored : {true, false}) {
    auto& lighting = (mirrored ? wave_scene.game_mirrors : wave_scene.shader_mirrors);
    lighting = MakeBuffer<float>(std::array<float, 12 * 4>{}, D3D11_BIND_CONSTANT_BUFFER);
    context->CopyResource(lighting.Get(), scene.lighting.Get());
    context->CopySubresourceRegion(lighting.Get(), 0, 160, 0, 0, words.Get(), 0, &CLEAR);
    context->CopySubresourceRegion(lighting.Get(), 0, 180, 0, 0, words.Get(), 0, (mirrored ? &ON : &OFF));
  }
  wave_scene.no_fog = MakeBuffer<float>(std::array<float, 12>{0.4f, 0.5f, 0.6f, 0.4f, 0.5f, 0.f, 0.f, 100.f, 0.f, 0.5f, 0.01f, 0.f}, D3D11_BIND_CONSTANT_BUFFER);
  BlendAt(3, true);
  D3D11_BLEND_DESC blend = {};
  scene.blend->GetDesc(&blend);
  blend.RenderTarget[builds::GAME_TARGETS] = blend.RenderTarget[3];
  device->CreateBlendState(&blend, &wave_scene.blended);
  wave_scene.frame = {.lobe = wave_scene.lobe.srv.Get(), .lobe_writes = wave_scene.lobe.uav.Get(), .width = WIDTH, .height = HEIGHT, .flat = true};
  builds::host = {.frame = [] { return wave_scene.frame; }, .before_shared_writes = HostBeforeSharedWrites};
  auto& host = late_light::internal::host;
  host.whole_light = twattila::screen_space_shadows::WholeLight;
  host.waves = builds::DrawnWaves;
  host.with_waves = builds::WithWaves;
  Fill(scene.answer_visibility, scene.answer_tint, AllShadow, false);
  return true;
}

// One frame of `water` alone, in full shadow: its picture and the words of its wave; `flat`: Far Water took the draw, `late`: late light did,
// `stood`: the drawn surface's targets were still bound after it.
struct WaveFrame {
  std::vector<Half4> light;
  std::vector<Words> words;
  bool flat = false, late = false, stood = false;
};
struct WaveCell {
  bool flat = true;      // Flatter Waves; false: Far Water off
  bool blended = false;  // the game blends at the light and at the fifth target
  bool mirrored = true;  // g_ssr_enabled
};
void WaveInputs(const WaveCell& cell) {
  MakeScene(FULL);
  scene.light = wave_scene.light;
  scene.inputs[2] = wave_scene.bed.srv;
  scene.lighting = (cell.mirrored ? wave_scene.game_mirrors : wave_scene.shader_mirrors);
  scene.fog = wave_scene.no_fog;
  scene.blend = (cell.blended ? wave_scene.blended : nullptr);
}
WaveFrame DrawWaves(size_t water, const WaveCell& cell) {
  const Scene kept = scene;
  WaveInputs(cell);
  Clear();
  builds::OnPresent();
  wave_scene.frame.number = host_state.frame.number;
  wave_scene.frame.lobe_target = (cell.flat ? wave_scene.lobe.rtv.Get() : nullptr);
  constexpr std::array<float, 4> NONE = {};
  context->ClearRenderTargetView(wave_scene.lobe.rtv.Get(), NONE.data());
  BindGame(waters[water]);
  BindMesh(sea);
  context->PSSetShader(waters[water].today.Get(), nullptr, 0);
  BindShadow(scene.bed_occlusion.srv.Get(), scene.bed_tint.srv.Get());
  wave_scene.standing.Bind(context.Get());
  const DrawIndexedArguments arguments = {.index_count = static_cast<uint32_t>(sea.indices.size()), .instance_count = 1};
  WaveFrame drawn;
  drawn.flat = builds::internal::TakeDraw(context.Get(), waters[water].pixel_hash);
  drawn.late = late_light::internal::BeforeDraw(context.Get(), waters[water].pixel_hash, waters[water].vertex_hash, arguments);
  context->DrawIndexedInstanced(arguments.index_count, 1, 0, 0, 0);
  if (drawn.late) late_light::internal::AfterDraw(arguments);
  if (drawn.flat) builds::internal::PutBack(context.Get());
  drawn.stood = wave_scene.standing.Stand(context.Get());
  late_light::OnReader(context.Get());
  drawn.light = Read<Half4>(scene.light.texture.Get());
  drawn.words = Read<Words>(wave_scene.lobe.texture.Get());
  scene = kept;
  return drawn;
}

// How much of the bed's light the game's shader lets through under the wave of `words`, seen along `view` (to the eye), over 25 cm of water or more
// (the five alike: 1 less the part that wave mirrors).
double BedShare(const std::array<double, 3>& view, const Words& words) {
  const double x = (static_cast<double>(words[0] & 0xFFFFu) - 32768.0) / 32767.0, z = (static_cast<double>(words[0] >> 16) - 32768.0) / 32767.0;
  const double y = std::sqrt(std::max(1.0 - (x * x) - (z * z), 0.0));
  const double twice = 2.0 * ((view[0] * x) + (view[1] * y) + (view[2] * z));
  const std::array<double, 3> ray = {(twice * x) - view[0], (twice * y) - view[1], (twice * z) - view[2]};
  const double facing = std::max(-((ray[0] * view[0]) + (std::abs(ray[1]) * view[1]) + (ray[2] * view[2])), 1e-4);
  return 1.0 - (std::clamp(1.0 + ray[1], 0.0, 1.0) * (0.15 + (0.25 * std::pow(facing, 5.0))));
}

// T10a, the bed: seen at .05 to .39 (the cosine to the level water, where Flatter Waves turns every wave), a bed of one light under clear water has
// within .01 the share that the wave in the first draw's word leaves it, on 99.9 % of the pixels: one wave for both draws
// [NV: Godot fork 49a825d brdf_inc.glsl:1002-1004].
Result BedInShadow(size_t water) {
  const auto drawn = DrawWaves(water, {});
  const Matrix to_world = Inverse(scene.camera.view_projection);
  size_t pixels = 0, close = 0;
  double most = 0.0;
  for (size_t at = 0; at < PIXELS; ++at) {
    if (drawn.words[at][0] == 0) continue;
    const std::array<double, 4> clip = {(((at % WIDTH) + 0.5) * 2.0 / WIDTH) - 1.0, 1.0 - (((at / WIDTH) + 0.5) * 2.0 / HEIGHT), 0.5, 1.0};
    const auto row = [&](size_t axis) { return (to_world[axis][0] * clip[0]) + (to_world[axis][1] * clip[1]) + (to_world[axis][2] * clip[2]) + to_world[axis][3]; };
    std::array<double, 3> view;
    for (size_t axis = 0; axis < 3; ++axis) view[axis] = scene.camera.eye[axis] - (row(axis) / row(3));
    const double length = std::hypot(view[0], view[1], view[2]);
    for (double& component : view) component /= length;
    if (view[1] < 0.05 || view[1] > 0.39) continue;
    ++pixels;
    const double share = BedShare(view, drawn.words[at]);
    double off = 0.0;
    for (size_t channel = 0; channel < 3; ++channel) off = std::max(off, std::abs((DirectX::PackedVector::XMConvertHalfToFloat(drawn.light[at][channel]) / BED[channel]) - share));
    close += off <= 0.01 ? 1 : 0;
    most = std::max(most, off);
  }
  return {drawn.flat && drawn.late && drawn.stood && pixels > 1000000 && close * 1000 >= pixels * 999,
          std::format("{} pixels seen at .05 to .39, {:.3f} % have the share of the first draw's wave, at most {:.4f} off; taken {}, late {}, targets 5 to 7 {}", pixels,
                      100.0 * static_cast<double>(close) / static_cast<double>(std::max<size_t>(pixels, 1)), most, drawn.flat, drawn.late, drawn.stood ? "stand" : "GONE")};
}

// How many of the water's pixels have the bits of one of `drawings` (the driver runs one of two builds of a shader: tw_device.hpp MatchVariant).
size_t AsOneOf(const std::vector<Half4>& picture, const std::vector<Words>& words, std::initializer_list<const std::vector<Half4>*> drawings) {
  size_t same = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    same += words[at][0] != 0 && std::ranges::any_of(drawings, [&](const auto* drawing) { return (*drawing)[at] == picture[at]; }) ? 1 : 0;
  }
  return same;
}
size_t WaterPixels(const std::vector<Words>& words) {
  return static_cast<size_t>(std::ranges::count_if(words, [](const Words& each) { return each[0] != 0; }));
}

// T10a, the sky the shader mirrors by itself (the game's reflections off): 99.9 % of the pixels the bits of an own drawing of PatchFlatWaves over the
// whole-light build, t49 all shadow; and it is another picture than with Far Water off.
Result SkyInShadow(size_t water) {
  const auto drawn = DrawWaves(water, {.mirrored = false});
  const auto game = DrawWaves(water, {.flat = false, .mirrored = false});
  const auto own = [&] {
    const Scene kept = scene;
    WaveInputs({.mirrored = false});
    Clear();
    BindGame(waters[water]);
    BindMesh(sea);
    context->PSSetShader(wave_scene.own.at(waters[water].pixel_hash).Get(), nullptr, 0);
    BindShadow(wave_scene.black.srv.Get(), nullptr);
    context->DrawIndexedInstanced(static_cast<UINT>(sea.indices.size()), 1, 0, 0, 0);
    auto light = Read<Half4>(scene.light.texture.Get());
    scene = kept;
    return light;
  };
  const auto once = own(), again = own();
  const size_t pixels = WaterPixels(drawn.words), same = AsOneOf(drawn.light, drawn.words, {&once, &again});
  const size_t apart = pixels - AsOneOf(drawn.light, drawn.words, {&game.light});
  return {drawn.flat && drawn.late && !game.flat && game.late && pixels > 1000000 && same * 1000 >= pixels * 999 && apart > 10000,
          std::format("{} water pixels, {:.3f} % the bits of the own drawing, {} another picture than with Far Water off", pixels,
                      100.0 * static_cast<double>(same) / static_cast<double>(std::max<size_t>(pixels, 1)), apart)};
}

// T10b, the draw decides, not the setting: Flatter Waves on; a frame whose draw Far Water refuses (the game blends) has in full shadow the picture it
// has with Far Water off, the frames before and after it the flat one; 99.9 % of the pixels, bits.
Result RefusedInShadow(size_t water) {
  const auto first = DrawWaves(water, {});
  const auto off = DrawWaves(water, {.flat = false, .blended = true});
  const auto off_again = DrawWaves(water, {.flat = false, .blended = true});
  const auto refused = DrawWaves(water, {.blended = true});
  const auto second = DrawWaves(water, {});
  const auto game = DrawWaves(water, {.flat = false});
  const size_t pixels = WaterPixels(first.words);
  const size_t as_off = AsOneOf(refused.light, first.words, {&off.light, &off_again.light}), as_first = AsOneOf(second.light, first.words, {&first.light});
  const size_t apart = pixels - AsOneOf(first.light, first.words, {&game.light});
  return {first.flat && second.flat && !refused.flat && refused.late && off.late && pixels > 1000000 && as_off * 1000 >= pixels * 999 && as_first * 1000 >= pixels * 999 && apart > 10000,
          std::format("{} water pixels; the refused draw (taken {}, late {}) {:.3f} % as with Far Water off, the next frame {:.3f} % as the first, {} another picture than the game's waves", pixels,
                      refused.flat, refused.late, 100.0 * static_cast<double>(as_off) / static_cast<double>(std::max<size_t>(pixels, 1)),
                      100.0 * static_cast<double>(as_first) / static_cast<double>(std::max<size_t>(pixels, 1)), apart)};
}

void WaveBars(bool must_fail, const char* fault, bool shadow, bool refused) {
  for (const uint32_t hash : builds::SHADERS) {
    const size_t water = WaterOf(hash);
    const std::string cell = std::format("{:08X}, {}", hash, fault != nullptr ? fault : waters[water].name);
    if (shadow) {
      Report("T10a", cell + ", the bed", BedInShadow(water), must_fail);
      Report("T10a", cell + ", the sky", SkyInShadow(water), must_fail);
    }
    if (refused) Report("T10b", cell + ", a refused draw", RefusedInShadow(water), must_fail);
  }
  late_light::Release();
}

void Bars(std::span<const std::filesystem::path> dumps) {
  Report("SIG", "the game's vertex shaders", Signatures(dumps), false);
  for (const View& view : VIEWS) {
    for (size_t water = 0; water < waters.size(); ++water) Report("C1", std::format("{}, {}", view.name, waters[water].name), Ends(view, water), false);
  }
  for (size_t water = 0; water < waters.size(); ++water) Report("C2", waters[water].name, Middle(water), false);
  for (size_t water = 0; water < waters.size(); ++water) Report("C2", std::format("{}, the light in RGBA16F", waters[water].name), MiddleTwin(water), false);
  for (size_t water = 0; water < waters.size(); ++water) Report("C2", std::format("{}, with caustics", waters[water].name), Caustics(water), false);
  for (const View& view : VIEWS) Report("C3", view.name, Over(view), false);
  Report("C3", "a depth that takes no view", Over(FULL, {}, false), false);
  Report("C3", "a solid sheet 8 depth steps before the water", Thin(), false);
  Report("C4", "blending 0.7", Blending(), false);
  std::printf("%s\n", BlendingAgainstFloats().c_str());
  Report("C4", "blending 0.7, one water", Blending({}, 1), false);
  Report("C4", "blending by ONE and ZERO", PlainWater(), false);
  for (const View& view : VIEWS) {
    for (const size_t water : {RIVER, PLANE, LAKE, SEA, SEA_MEDIUM}) {
      Report("C5", std::format("{}, {}, at the origin", view.name, waters[water].name), Surface(view, water, {0.0, 0.0}), false);
      Report("C5", std::format("{}, {}, 1500 m from it", view.name, waters[water].name), Surface(view, water, {1060.66, 1060.66}), false);
    }
  }
  Report("C5", "a campaign lake 3.4 units up", LakeHeight(3.4), false);
  for (const View& view : VIEWS) Report("C6", view.name, Holes(view), false);
  Report("C6", "no answer in this frame", NoAnswer(HostState::NONE), false);
  Report("C6", "an answer without a traced pixel", NoAnswer(HostState::ALPHA_0), false);
  for (const View& view : VIEWS) Report("C7", view.name, RenderScale(view), false);
  Report("C8", "the smoke's shadow map over the water", Smoke(), false);
  for (size_t water = SEA; water < waters.size(); ++water) Report("C9", std::format("{}, ships", waters[water].name), Hull(FULL, water), false);
  Report("C9", "sea, ships, Quality", Hull(QUALITY, SEA), false);
  Report("C9", "sea, ships, the depth-only draw 2 steps behind", Hull(FULL, SEA, true), false);
  Report("C9", "placed water, then ships, then the sea", Hull(FULL, SEA, false, true), false);
  for (size_t water = 0; water < waters.size(); ++water) Report("C10", waters[water].name, NoSun(water), false);
  for (const auto& condition : Conditions()) Report("S1", condition.name, Unchanged(condition), false);
  for (const View& view : VIEWS) Report("S2", view.name, Kept(view), false);
  Report("S2", "the game's sample mask and geometry shader", KeptShader(), false);
  Report("S2", "a moving draw's bindings", KeptMoving(), false);
  Report("S3", "a second group after the mix", SecondGroup(), false);
  Report("S3", "which copies and binds end the late draws", Triggers(), false);
  Report("S3", "another blending in one frame", OtherBlend(), false);
  Report("S3", "blending without independent rules", SharedBlend(), false);
  Report("S3", "waits before the shared writes", Waits(), false);
  Report("S3", "a new resolution", NewSize(), false);
  Report("S3", "a new resolution and no water since", OldSize(), false);
  Report("S3", "no water for 600 frames", Unused(), false);
  for (size_t water = SEA; water < waters.size(); ++water) Report("S4", waters[water].name, Orders(water), false);
  Ropes();
  FogStrengths(true);
}

// The card's time for what the module adds: the dark and the surface draw behind the game's own, the mix with all it needs (the waits'
// and the helper's stand-ins do nothing), and its copy of the light alone.
void Time() {
  MakeScene(FULL);
  host_state.answer = HostState::NONE;
  const std::array<WaterDraw, 1> draws = {{{RIVER, &sea}}};
  constexpr size_t FRAMES = 300, WARM = 50;
  constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP}, CLOCK = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  std::array<ComPtr<ID3D11Query>, 5> stamps;
  ComPtr<ID3D11Query> clock;
  for (auto& stamp : stamps) device->CreateQuery(&STAMP, &stamp);
  device->CreateQuery(&CLOCK, &clock);
  std::array<std::vector<double>, 3> times;
  for (size_t frame = 0; frame < FRAMES; ++frame) {
    Clear();
    context->Begin(clock.Get());
    DrawLate(draws, {.drawn = [&](size_t) { context->End(stamps[0].Get()); }});
    context->End(stamps[1].Get());
    // The draws' targets are let go outside the measured parts.
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->End(stamps[2].Get());
    late_light::OnReader(context.Get());
    context->End(stamps[3].Get());
    context->CopyResource(late_light::internal::objects.layers[0].light_copy.texture.Get(), scene.light.texture.Get());
    context->End(stamps[4].Get());
    context->End(clock.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate = {};
    while (context->GetData(clock.Get(), &rate, sizeof(rate), 0) == S_FALSE) Sleep(0);
    std::array<UINT64, 5> ticks = {};
    for (size_t at = 0; at < ticks.size(); ++at) context->GetData(stamps[at].Get(), &ticks[at], sizeof(UINT64), 0);
    if (frame < WARM || rate.Disjoint != FALSE) continue;
    constexpr std::array<std::array<size_t, 2>, 3> PARTS = {{{0, 1}, {2, 3}, {3, 4}}};
    for (size_t at = 0; at < times.size(); ++at) times[at].push_back(static_cast<double>(ticks[PARTS[at][1]] - ticks[PARTS[at][0]]) * 1000.0 / static_cast<double>(rate.Frequency));
  }
  constexpr std::array<const char*, 3> NAMES = {"the dark and the surface draw", "the mix, its copy in it", "that copy alone"};
  for (size_t at = 0; at < times.size(); ++at) {
    std::ranges::sort(times[at]);
    if (times[at].empty()) times[at].push_back(-1.0);
    const auto part = [&](size_t percent) { return times[at][(times[at].size() - 1) * percent / 100]; };
    std::printf("TIME %s: median %.4f ms, 10 %% %.4f, 90 %% %.4f (%zu frames, 3840 x 2160)\n", NAMES[at], part(50), part(10), part(90), times[at].size());
    failures += part(50) > 0.0 ? 0 : 1;
  }
}

#if defined(PLANTED)
void Faults() {
  auto& objects = late_light::internal::objects;
  // One object of the module's changed at each taken draw; made anew after the fault.
  const auto with = [&](const char* bar, const std::string& cell, const std::function<void(size_t)>& change, const std::function<Result(const Hooks&)>& run) {
    Report(bar, cell, run({.taken = change}), true);
    late_light::Release();
  };
  const auto combine = [&](const char* bar, const std::string& cell, std::string_view from, std::string_view to, const std::function<Result(const Hooks&)>& run) {
    const auto shader = PixelShader(Changed("late_combine.ps_5_0.hlsl", from, to));
    with(bar, cell, [&objects, shader](size_t) { objects.combine = shader; }, run);
  };
  const auto plant = [](const char* bar, const std::string& cell, uint32_t fault, const std::function<Result()>& run) {
    planted = uint64_t{1} << fault;
    Report(bar, cell, run(), true);
    planted = 0;
    late_light::Release();
  };
  const auto ends = [](const Hooks& hooks) { return Ends(FULL, RIVER, hooks); };
  const auto with_caustics = [](const char* bar, const std::function<Result()>& run) {
    late_light::Release();
    host_state.caustics_in_dark = true;
    Report(bar, "the dark draw with the caustics", run(), true);
    host_state.caustics_in_dark = false;
    late_light::Release();
  };
  with_caustics("C1", [] { return Ends(FULL, RIVER); });
  with_caustics("C2", [] { return Caustics(RIVER); });
  plant("C1", "the dark draw in the bed's shadow", 29, [] { return Ends(FULL, RIVER); });
  plant("C1", "the lake left out on the campaign map", 42, [] { return Ends(FULL, LAKE); });
  combine("C1", "dark and lit exchanged", "((1.f - visibility) * shadow) + (visibility * light)", "(visibility * shadow) + ((1.f - visibility) * light)", ends);
  for (size_t water = 0; water < waters.size(); ++water) {
    late_light::Release();
    host_state.today_in_dark = true;
    Report("C1", std::format("the dark draw with today's build, {}", waters[water].name), Ends(FULL, water), true);
    host_state.today_in_dark = false;
    late_light::Release();
  }
  const auto middle = [](const Hooks& hooks) { return Middle(RIVER, hooks); };
  combine("C2", "without the filter", "late_visibility.Load(pixel) * (1.f - tint.rgb)", "late_visibility.Load(pixel)", middle);
  combine("C2", "blue rounded with red's half code", "1.f / 64.f)", "1.f / 128.f)", middle);
  combine("C2", "the mix rounded down", "mixed + half_code", "mixed", middle);
  combine("C2", "the RGBA16F light with R11G11B10's half codes", "if ((late_flags & LATE_HALF_STEPS) == 0u) return float4(mixed, 0.f);", "", [](const Hooks& hooks) { return MiddleTwin(RIVER, hooks); });
  const D3D11_DEPTH_STENCIL_DESC always = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
  ComPtr<ID3D11DepthStencilState> any_depth;
  device->CreateDepthStencilState(&always, &any_depth);
  const auto over = [](const Hooks& hooks) { return Over(FULL, hooks); };
  with("C3", "the extra draws at any depth", [&](size_t) { objects.same_depth = any_depth; }, over);
  combine("C3", "the mix without its depth test", "> 2.f / 16777216.f) discard;", "> 2.f) discard;", over);
  combine("C3", "the mix's depth test 200 steps wide", "> 2.f / 16777216.f) discard;", "> 200.f / 16777216.f) discard;", [](const Hooks& hooks) { return Thin(hooks); });
  plant("C3", "the copy of the depth not made again", 28, [] { return Over(FULL, {}, false); });
  with("C4", "a clear in place of the copy", [&](size_t draw) {
    constexpr float FARTHEST = std::numeric_limits<float>::infinity();
    constexpr std::array<float, 4> NOT_DRAWN = {FARTHEST, FARTHEST, FARTHEST, FARTHEST};
    if (draw == 0) context->ClearRenderTargetView(objects.layers[0].dark.rtv.Get(), NOT_DRAWN.data()); }, [](const Hooks& hooks) { return Blending(hooks, 1); });
  plant("C4", "a water with ONE and ZERO taken for a plain write", 48, PlainWater);
  combine("C4", "the whole mix rounded down, two waters", "mixed + half_code", "mixed", [](const Hooks& hooks) { return Blending(hooks); });
  Report("C4", "the copy after the game's draw", Blending({.drawn = [&](size_t draw) { if (draw == 0) context->CopyResource(objects.layers[0].dark.texture.Get(), scene.light.texture.Get()); }}, 1), true);
  late_light::Release();
  ComPtr<ID3D11PixelShader> surface_shader;
  with("C5", "one water draw without its surface draw", [&](size_t draw) {
    if (draw == 0) surface_shader = objects.surface;
    objects.surface = draw == 0 ? surface_shader : nullptr; }, [](const Hooks& hooks) { return Surface(FULL, RIVER, {0.0, 0.0}, hooks); });
  // The world position handed on and the normal from its derivatives.
  const auto by_position = Compile(
      "struct In { float4 position : SV_Position; float4 world : TEXCOORD0; }; struct Out { float4 position : SV_Position; float3 world : TEXCOORD0; };\n"
      "[maxvertexcount(3)] void main(triangle In drawn[3], inout TriangleStream<Out> stream) { for (uint at = 0; at < 3; ++at) { Out o; o.position = drawn[at].position; o.world = drawn[at].world.xyz; stream.Append(o); } }",
      "gs_5_0");
  ComPtr<ID3D11GeometryShader> hand_on;
  device->CreateGeometryShader(by_position->GetBufferPointer(), by_position->GetBufferSize(), nullptr, &hand_on);
  const auto by_derivatives = PixelShader(
      "cbuffer late_light : register(b8) { float3 camera_position; uint blended; }\n"
      "void main(float4 position : SV_Position, float3 world : TEXCOORD0, out float depth : SV_Target0, out float4 surface : SV_Target1) { depth = position.z;\n"
      "const float3 normal = normalize(cross(ddx(world), ddy(world))); surface = float4(dot(normal, camera_position - world) < 0 ? -normal : normal, 1); }");
  with("C5", "the normal by ddx / ddy, 1500 m from the origin", [&](size_t) { objects.surfaces[0] = hand_on, objects.surface = by_derivatives; }, [](const Hooks& hooks) { return Surface(FULL, RIVER, {1060.66, 1060.66}, hooks); });
  plant("C5", "the camera of no frame", 32, [] { return Surface(FULL, RIVER, {1060.66, 1060.66}); });
  plant("C5", "the plane with the river's geometry shader", 33, [] { return Surface(FULL, PLANE, {0.0, 0.0}); });
  plant("C5", "the lake with the river's geometry shader", 33, [] { return Surface(FULL, LAKE, {0.0, 0.0}); });
  Report("C5", "the lake taken for one at the sea's height", LakeHeight(0.0), true);
  late_light::Release();
  plant("R9", "no solid thing taken on the campaign map", 43, [] { return RopeOnMap(ropes[0]); });
  plant("C5", "the sea with the river's geometry shader", 33, [] { return Surface(FULL, SEA, {0.0, 0.0}); });
  const auto away = PixelShader(Changed("late_surface.ps_5_0.hlsl", "< 0.f ? -normal", "> 0.f ? -normal"));
  with("C5", "the normal turned away from the camera", [&](size_t) { objects.surface = away; }, [](const Hooks& hooks) { return Surface(FULL, RIVER, {0.0, 0.0}, hooks); });
  const auto reversed = Compile("#define LATE_PLANE 1\n" + Changed("late_surface.gs_5_0.hlsl", "surface.position = drawn[index].position;", "surface.position = drawn[2 - index].position;"), "gs_5_0");
  ComPtr<ID3D11GeometryShader> other_side;
  device->CreateGeometryShader(reversed->GetBufferPointer(), reversed->GetBufferSize(), nullptr, &other_side);
  with("C5", "the triangle's corners in reverse, the plane", [&](size_t) { objects.surfaces[1] = other_side; }, [](const Hooks& hooks) { return Surface(FULL, PLANE, {0.0, 0.0}, hooks); });
  combine("C6", "the bed's shadow without its filter", "(1.f - bed_occlusion.Load(pixel)) * (1.f - bed_tint.Load(pixel).rgb)", "(1.f - bed_occlusion.Load(pixel))", [](const Hooks& hooks) { return Holes(FULL, hooks); });
  combine("C6", "an answer used where nothing was traced", "drawn > 0.f && tint.a > 0.5f", "drawn > 0.f", [](const Hooks& hooks) { return NoAnswer(HostState::ALPHA_0, hooks); });
  plant("C6", "the last frame's answer not cleared", 13, [] { return NoAnswer(HostState::NONE); });
  combine("C6", "the +INF test left out", "((late_flags & (LATE_BLENDED | LATE_SOLID)) != 0u) ? (drawn <= 0.f) : (shadow.r > 65504.f)", "drawn <= 0.f", [](const Hooks& hooks) { return Holes(FULL, hooks); });
  combine("C8", "the smoke left out", "visibility *= 1.f - late_smoke.Load(pixel);", "", Smoke);
  plant("C9", "the sea's stencil test left out", 36, [] { return Hull(FULL, SEA); });
  plant("C9", "the two draws write the stencil", 38, [] { return Hull(FULL, SEA); });
  plant("C9", "the two draws ask for the same depth", 39, [] { return Hull(FULL, SEA, true); });
  plant("C9", "the ships' bodies end the late draws", 40, [] { return Hull(FULL, SEA, false, true); });
  for (size_t water = 0; water < waters.size(); ++water) {
    late_light::Release();
    host_state.bright_in_dark = true;
    Report("C10", std::format("the first light read left bright, {}", waters[water].name), NoSun(water), true);
    host_state.bright_in_dark = false;
    late_light::Release();
    if (!waters[water].river) continue;
    host_state.fog_in_dark = true;
    Report("C10", std::format("the fog's sun shadowed too, {}", waters[water].name), NoSun(water), true);
    host_state.fog_in_dark = false;
    late_light::Release();
  }
  plant("C7", "the size test against the render size, Quality", 21, [] { return RenderScale(QUALITY); });
  twattila::frame_history::Target quality_size;
  with("C7", "`dark` of the render size, Quality", [&](size_t) {
    if (!quality_size.texture) twattila::frame_history::MakeTarget(device.Get(), QUALITY.width, QUALITY.height, DXGI_FORMAT_R11G11B10_FLOAT, &quality_size);
    objects.layers[0].dark = quality_size; }, [](const Hooks& hooks) { return RenderScale(QUALITY, hooks); });
  for (const auto& condition : Conditions()) {
    // Each condition's own; a row that several carry falls only when all of them are gone.
    planted = 0;
    for (const uint32_t fault : condition.faults) planted |= uint64_t{1} << fault;
    Report("S1", std::format("{}: not asked", condition.name), Unchanged(condition), true);
    planted = 0;
  }
  plant("S2", "the stencil reference not put back", 22, [] { return Kept(FULL); });
  plant("S2", "t6 not put back", 23, [] { return Kept(FULL); });
  plant("S2", "the constant buffer b8 not put back", 30, [] { return Kept(FULL); });
  plant("S2", "the sample mask not put back", 24, KeptShader);
  plant("S2", "the game's geometry shader not put back", 27, KeptShader);
  plant("S2", "a moving draw's bindings kept over the mix", 37, KeptMoving);
  plant("S3", "a second group starts anew", 15, SecondGroup);
  plant("S3", "every bind ends the late draws", 17, Triggers);
  plant("S3", "the ships' bodies end them", 40, Triggers);
  plant("S3", "the light's copy does not", 18, Triggers);
  plant("S3", "the present drops nothing", 26, Triggers);
  plant("S3", "another blending taken", 16, OtherBlend);
  plant("S3", "no wait before the shared writes", 14, Waits);
  plant("S3", "our textures stay at the old size", 25, NewSize);
  plant("S3", "the old size's textures wait for the next water", 31, OldSize);
  plant("S3", "only another size lets them go", 34, OldSize);
  plant("S3", "the textures kept without water", 35, Unused);
  plant("R1", "ropes: b11 not put back", 30, [] { return RopeMiddle(FULL, ropes[0]); });
  plant("R6", "ropes that blend taken", 20, RopeBlends);
  plant("R6", "ONE and ZERO taken for a blend", 45, RopeBlends);
  plant("R6", "ONE over anything taken for a plain write", 50, RopeBlends);
  plant("R7", "ropes: the frame that makes the textures left to the game", 19, [] { return RopeFirst(false); });
  plant("R7", "ropes: the frame after a pause left to the game", 19, [] { return RopeFirst(true); });
  plant("R7", "ropes: new textures not overwritten", 46, [] { return RopeFirst(false); });
  plant("R7", "ropes: one state not put back behind that draw", 49, [] { return RopeFirst(false); });
  plant("R10", "ropes: the bounce's strength left out", 47, [] { return RopeBounced(ropes[0]); });
  plant("R10", "ropes: the surface not cleared at the present", 51, [] { return RopeBounced(ropes[0]); });
  plant("R10", "ropes: the bridge's new textures not overwritten", 46, [] { return RopeBounced(ropes[0]); });
  // The torches', each by the frame it spoils alone: the other one stays right, or nothing was judged.
  const auto torches = [&plant](const char* cell, uint32_t fault, const char* right, const char* spoiled) {
    plant("R10", cell, fault, [right, spoiled] {
      auto result = RopeBounced(ropes[0], true);
      const auto as_it_must = [&result](const char* frame) { return result.text.find(std::format("{}: 0 pixels over", frame)) != std::string::npos; };
      result.pass = !as_it_must(right) || as_it_must(spoiled);
      return result;
    });
  };
  torches("ropes: the torches' last answer not cleared", 52, "the next", "one without the torches");
  torches("ropes: the torches' flag left out", 53, "one without the torches", "the next");
  torches("ropes: the torches' answer not handed to the mix", 54, "one without the torches", "the next");
  plant("R11", "ropes: what is drawn over them ends nothing", 55, RopeOver);
  plant("R11", "ropes: a draw into another picture ends them", 56, RopeOver);
  plant("R11", "ropes: a draw of the depth alone ends them", 57, RopeOver);
  plant("R11", "ropes: a draw without colour ends them", 58, RopeOver);
  plant("R11", "a draw over the water ends it", 59, WaterOver);
  plant("R8", "ropes and water as one group", 41, [] { return RopesAndWater(true); });
  plant("R8", "the ropes' picture taken for the ships' bodies", 44, [] { return RopesAndWater(false); });
  for (size_t water = SEA; water < waters.size(); ++water) {
    host_state.unruled_in_dark = true;
    Report("S4", std::format("{}: the rule left out", waters[water].name), Orders(water), true);
    host_state.unruled_in_dark = false;
    late_light::Release();
  }
}

void WaveFaults() {
  auto& host = late_light::internal::host;
  host.waves = nullptr;
  WaveBars(true, "F29 the wave not handed over", true, false);
  host.waves = [] { return (wave_scene.frame.flat && wave_scene.frame.lobe_target != nullptr ? builds::FLAT : 0u); };
  WaveBars(true, "F30 the setting asked, not the draw", false, true);
  host.waves = builds::DrawnWaves;
  planted = uint64_t{1} << 60;
  WaveBars(true, "one dark build for both waves", false, true);
  planted = 0;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) return 2;
  std::vector<std::filesystem::path> dumps;
  std::istringstream folders(argv[1]);
  for (std::string folder; std::getline(folders, folder, ';');) dumps.emplace_back(folder);
  shader_folder = argv[2];
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  char debug[2] = {};
  const UINT flags = GetEnvironmentVariableA("RENODX_TW_D3D11_DEBUG", debug, sizeof(debug)) == 1 ? D3D11_CREATE_DEVICE_DEBUG : 0;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("SETUP: no device\n");
    return 2;
  }
  late_light::internal::host = {.frame = HostFrame, .whole_light = HostWholeLight, .before_shared_writes = HostBeforeSharedWrites, .trace = HostTrace, .restore_bindings = HostRestoreBindings, .smoke = HostSmoke};
  const bool waves = std::string_view(argv[3]) == "waves";  // its shaders and tables are the add-on's whole ones
  if (!waves && !MakeWaters(dumps.front())) {
    std::printf("SETUP: a water shader is not read, patched or made\n");
    return 2;
  }
  sea = Grid({0, 0}, 0.0, 0.05, 1.0, 2000.0, 1.6);
  sea_above = Grid({0, 0}, 0.4, 0.05, 1.0, 60.0, 0.9);
  raft = Grid({0, 0}, 1.0, 0.0, 6.0, 30.0, 0.25);
  box = Grid({0, 0}, 1.6, 0.0, 5.0, 12.0, 0.2);
  if (!waves && !MakeRopes(dumps)) {
    std::printf("SETUP: the ropes' shaders are not read, patched or made\n");
    return 2;
  }
  if (std::string_view(argv[3]) == "bars") Bars(dumps);
  if (std::string_view(argv[3]) == "ropes") {
    Ropes();
    FogStrengths(false);
    RopeFaults();
  }
  if (std::string_view(argv[3]) == "time") Time();
  if (waves) {
    if (!MakeWaves(dumps.front())) {
      std::printf("SETUP: a river's shaders or what stands at its draw are not made\n");
      return 2;
    }
#if defined(PLANTED)
    WaveFaults();
#else
    WaveBars(false, nullptr, true, true);
#endif
  }
#if defined(PLANTED)
  if (std::string_view(argv[3]) == "faults") Faults();
#endif
  if (flags != 0) {
    ComPtr<ID3D11InfoQueue> messages;
    if (SUCCEEDED(device.As(&messages))) {
      std::map<std::string, size_t> seen;
      for (UINT64 at = 0; at < messages->GetNumStoredMessages(); ++at) {
        SIZE_T size = 0;
        messages->GetMessage(at, nullptr, &size);
        std::vector<uint8_t> bytes(size);
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
        messages->GetMessage(at, message, &size);
        if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) ++seen[std::format("{} {}", message->Severity == D3D11_MESSAGE_SEVERITY_WARNING ? "warning" : "error", std::string_view(message->pDescription).substr(0, 220))];
      }
      std::printf("Debug layer: %zu kinds of messages\n", seen.size());
      for (const auto& [text, count] : seen) std::printf("  %zu x %s\n", count, text.c_str());
    }
  }
  std::printf("tw_late_light %s: %s (%d failures), %.2f GB at most\n", argv[3], failures == 0 ? "PASS" : "FAIL", failures, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
