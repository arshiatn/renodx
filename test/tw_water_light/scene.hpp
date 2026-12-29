// The game's battle water draws on the test's own flat water, for tw_water_light and tw_wading_waves: the shaders' bindings, a camera, a bed.
#ifndef TEST_TW_WATER_LIGHT_SCENE_HPP_
#define TEST_TW_WATER_LIGHT_SCENE_HPP_

#define RENODX_TW_TRACED_GI_FORM  // as the 64-bit add-on
#include <windows.h>

#include <d3d11_4.h>
#include <d3dcompiler.h>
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
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/water_light.hpp"

namespace {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace water = twattila::water_effects;
namespace light = twattila::water_light;
namespace aa = twattila::anti_aliasing;

constexpr UINT W = 3840;
constexpr UINT H = 2160;

// addon.cpp's battle waters (tw_water_guides B9 holds that table against the shaders).
using water::Bend;
constexpr std::array<water::WaterShader, 11> WATERS = {{
    {.hash = 0x2E9F5935, .lighting_slot = 2, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = Bend::RIVER},
    {.hash = 0xC9FBACCB, .lighting_slot = 2, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = Bend::RIVER},
    {.hash = 0x2E69BF8E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = Bend::RIVER},
    {.hash = 0x2BD86A89, .lighting_slot = 2, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 3, .bend = Bend::SEA},
    {.hash = 0x108F6C71, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = Bend::SEA},
    {.hash = 0x301DB1B5, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
    {.hash = 0x52228234, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = Bend::RIVER},
    {.hash = 0x5CB9A865, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = Bend::RIVER},
    {.hash = 0x6583F5D8, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = Bend::SEA},
    {.hash = 0x33758F15, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2},
    {.hash = 1, .lighting_slot = 2, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3},  // the test's own waves
}};
constexpr uint32_t PLANE = 0xC9FBACCB;
constexpr uint32_t OWN = 1;
// The recorded river's place on the map, so the numbers are as large as the game's.
constexpr std::array<double, 3> EYE = {-526.05, 6.32, 383.15};
constexpr double SURFACE = 2.642;

int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
fs::path out;

void Bar(bool passed, const std::string& text) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
  failures += passed ? 0 : 1;
}

void Must(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL setup: %s (0x%08X, removed 0x%08X)\n", what, static_cast<unsigned>(result), static_cast<unsigned>(device ? device->GetDeviceRemovedReason() : S_OK));
  std::exit(1);
}

template <typename T>
std::vector<T> Load(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
  if (bytes.empty()) {
    std::printf("FAIL setup: %s is empty or missing\n", path.string().c_str());
    std::exit(1);
  }
  std::vector<T> values(bytes.size() / sizeof(T));
  std::memcpy(values.data(), bytes.data(), values.size() * sizeof(T));
  return values;
}

template <typename T>
void Save(const std::string& name, const std::vector<T>& values) {
  std::ofstream(out / name, std::ios::binary).write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
}

ComPtr<ID3DBlob> Compile(const std::string& source, const char* target, const char* file = nullptr) {
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  const HRESULT made = D3DCompile(source.data(), source.size(), file, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                  blob.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(made) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  Must(made, "a shader of the test");
  return blob;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* texels = nullptr, UINT row = 0, UINT mips = 1) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = mips, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  std::array<D3D11_SUBRESOURCE_DATA, 16> initial = {};
  const auto* bytes = static_cast<const uint8_t*>(texels);
  for (UINT mip = 0; mip < mips; ++mip) {
    initial[mip] = {.pSysMem = bytes, .SysMemPitch = row};
    if (mips == 1) break;
    bytes += size_t{row} * std::max((height >> mip) / 4, 1u);  // block compressed: the test's one texture with mips
    row = std::max(row / 2, 16u);
  }
  ComPtr<ID3D11Texture2D> made;
  Must(device->CreateTexture2D(&desc, (texels != nullptr ? initial.data() : nullptr), made.GetAddressOf()), "a texture");
  return made;
}

ComPtr<ID3D11ShaderResourceView> ViewOf(ID3D11Resource* resource, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = UINT_MAX}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(resource, (format != DXGI_FORMAT_UNKNOWN ? &desc : nullptr), view.GetAddressOf()), "a view");
  return view;
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constants");
  return buffer;
}

float Half(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  const float magnitude = (exponent == 0u) ? std::ldexp(static_cast<float>(mantissa), -24) : std::ldexp(static_cast<float>(mantissa + 1024u), static_cast<int>(exponent) - 25);
  return (half & 0x8000u) != 0u ? -magnitude : magnitude;
}

// Array slice `slice`'s first mip.
template <typename T>
std::vector<T> Read(ID3D11View* view, UINT slice = 0) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  resource.As(&texture);
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const UINT mips = desc.MipLevels;
  desc = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING,
          .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), D3D11CalcSubresource(0, slice, mips), nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

using Half4 = std::array<uint16_t, 4>;

std::vector<uint8_t> GameCode(const fs::path& game_shaders, uint32_t hash) {
  for (const auto& file : fs::directory_iterator(game_shaders)) {
    if (file.path().extension() == ".cso" && file.path().filename().string().starts_with(std::format("0x{:08X}.", hash))) return Load<uint8_t>(file.path());
  }
  std::printf("FAIL setup: the game's shader %08X is not in %s\n", hash, game_shaders.string().c_str());
  std::exit(1);
}

// What a water draw has bound: the picture's targets, a flat water over `half` (metres to each side of its middle), the game's camera.
struct Scene {
  std::array<float, 120> camera = {};  // camera_VS_PS, 30 registers
  aa::internal::Camera seen;
  std::array<float, 64> lighting = {};  // lighting_VS_PS
  ComPtr<ID3D11Buffer> camera_constants, water_constants, lighting_constants, sea_constants, shadow_constants, own_constants;
  ComPtr<ID3D11Texture2D> normal;
  std::array<ComPtr<ID3D11RenderTargetView>, 4> targets;
  ComPtr<ID3D11ShaderResourceView> bed_depth, refraction, waves, sea_waves, swell, cube, white, black, lit, dark_array;
  ComPtr<ID3D11SamplerState> wrap, compare;
  ComPtr<ID3D11RasterizerState> both_sides;
  std::map<uint32_t, ComPtr<ID3D11VertexShader>> vertices;
  std::map<uint32_t, ComPtr<ID3D11PixelShader>> pixels;  // the game's files; made_waters.hpp: as the game's device gets them
  void (*bind_more)(ID3D11DeviceContext*) = nullptr;     // what else stands at the game's draws, behind the four targets (made_waters.hpp)

  // The camera's rows (`rows`: view_projection) and place, uploaded.
  void SetCamera(const std::array<float, 16>& rows, const std::array<float, 3>& eye, float time) {
    std::ranges::copy(eye, camera.begin());
    std::ranges::copy(rows, camera.begin() + (9 * 4));
    camera[26 * 4] = time;
    camera[27 * 4] = static_cast<float>(W);
    camera[(27 * 4) + 1] = static_cast<float>(H);
    camera[(27 * 4) + 2] = 1.f / W;
    camera[(27 * 4) + 3] = 1.f / H;
    camera[29 * 4] = static_cast<float>(W);
    camera[(29 * 4) + 1] = static_cast<float>(H);
    std::array<double, 16> exact;
    std::ranges::copy(rows, exact.begin());
    std::ranges::copy(twattila::frame_history::Stored(*twattila::frame_history::Inverse(exact)), camera.begin() + (21 * 4));
    seen = {.view_projection = rows, .position = eye, .valid = true};
    camera_constants = Constants(camera.data(), sizeof(camera));
  }
  // `sky`: the ambient cube's six colours; 0: the sun is all of the light.
  void SetSun(double elevation, double azimuth, float sky = 0.f) {
    const double e = elevation * std::numbers::pi / 180.;
    const double a = azimuth * std::numbers::pi / 180.;
    lighting = {};
    lighting[1] = static_cast<float>(-std::cos(e) * std::cos(a));
    lighting[2] = static_cast<float>(-std::sin(e));
    lighting[3] = static_cast<float>(-std::cos(e) * std::sin(a));
    lighting[4] = lighting[5] = lighting[6] = 1.f;
    for (size_t colour = 8; colour < 32; ++colour) lighting[colour] = ((colour % 4) != 3) ? sky : 0.f;
    std::ranges::copy(std::array{0.91f, 0.9f, 0.87f, 0.4f}, lighting.begin() + 40);  // what a metre of water lets through, a recorded day's
    lighting_constants = Constants(lighting.data(), sizeof(lighting));
  }
  // The water: its middle's x and z, height, half its size in x and in z.
  void SetWater(double x, double z, double height, double half_x = 400., double half_z = 400.) {
    const std::array<float, 8> placed = {static_cast<float>(x), static_cast<float>(height), static_cast<float>(z), 0.f, static_cast<float>(half_x), static_cast<float>(half_z), 0.f, 0.f};
    water_constants = Constants(placed.data(), sizeof(placed));
  }
  // The test's own waves: x: 0 a normal of slopes yz, 1 a sine along x, z its length, y its slope.
  void SetWaves(std::array<float, 4> waves_of) { own_constants = Constants(waves_of.data(), sizeof(waves_of)); }
};
Scene scene;

// The view's rows for an eye that looks along `look`; the recorded frames' projection (near 1 m, no far plane).
std::array<float, 16> Rows(const std::array<double, 3>& eye, std::array<double, 3> look) {
  const auto dot = [](const auto& a, const auto& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  const double length = std::sqrt(dot(look, look));
  for (double& axis : look) axis /= length;
  std::array<double, 3> right = {look[2], 0., -look[0]};
  const double wide = std::hypot(right[0], right[2]);
  right = {right[0] / wide, 0., right[2] / wide};
  const std::array<double, 3> up = {look[1] * right[2], (look[2] * right[0]) - (look[0] * right[2]), -look[1] * right[0]};
  return twattila::frame_history::Stored({0.883 * right[0], 0., 0.883 * right[2], -0.883 * dot(right, eye),
                                          1.57 * up[0], 1.57 * up[1], 1.57 * up[2], -1.57 * dot(up, eye),
                                          look[0], look[1], look[2], -dot(look, eye) - 1.,
                                          look[0], look[1], look[2], -dot(look, eye)});
}

void MakeScene(const fs::path& game_shaders, const fs::path& waves) {
  const auto normal_map = [](const fs::path& path) {
    const auto dds = Load<uint8_t>(path);
    uint32_t side = 0;
    std::memcpy(&side, &dds[12], 4);
    return ViewOf(Texture(side, side, DXGI_FORMAT_BC3_UNORM, D3D11_BIND_SHADER_RESOURCE, &dds[128], side * 4, static_cast<UINT>(std::bit_width(side))).Get());
  };
  scene.waves = normal_map(waves);
  scene.sea_waves = normal_map(waves.parent_path() / "sea_detail.dds");
  scene.normal = Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  Must(device->CreateRenderTargetView(scene.normal.Get(), nullptr, scene.targets[0].GetAddressOf()), "a target");
  for (size_t index = 1; index < 4; ++index) {
    Must(device->CreateRenderTargetView(Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, scene.targets[index].GetAddressOf()), "a target");
  }
  constexpr std::array<float, 4> WHITE = {1.f, 1.f, 1.f, 1.f};
  scene.white = ViewOf(Texture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, WHITE.data(), 16).Get());
  constexpr std::array<float, 4> BLACK = {};
  scene.black = ViewOf(Texture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, BLACK.data(), 16).Get());
  scene.lit = ViewOf(Texture(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, WHITE.data(), 4).Get());
  // The seas' swell holds angles, 0.5: none; up to 17 degrees each here.
  constexpr UINT SWELL = 64;
  std::vector<std::array<float, 4>> swell(size_t{SWELL} * SWELL);
  for (size_t at = 0; at < swell.size(); ++at) {
    const double x = static_cast<double>(at % SWELL) / SWELL * 2. * std::numbers::pi;
    const double z = static_cast<double>(at / SWELL) / SWELL * 2. * std::numbers::pi;
    swell[at] = {static_cast<float>(0.5 + (0.024 * std::sin(x + (2. * z)))), static_cast<float>(0.5 + (0.024 * std::cos(z - x))), 0.5f, 0.5f};
  }
  scene.swell = ViewOf(Texture(SWELL, SWELL, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, swell.data(), SWELL * 16).Get());
  const auto many = [](UINT count, UINT flags) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = count, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = flags};
    constexpr uint32_t GREY = 0xFF404040;
    std::array<D3D11_SUBRESOURCE_DATA, 6> initial;
    initial.fill({.pSysMem = &GREY, .SysMemPitch = 4});
    ComPtr<ID3D11Texture2D> texture;
    Must(device->CreateTexture2D(&desc, initial.data(), texture.GetAddressOf()), "a cube");
    ComPtr<ID3D11ShaderResourceView> view;
    Must(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "a cube's view");
    return view;
  };
  scene.cube = many(6, D3D11_RESOURCE_MISC_TEXTURECUBE);
  scene.dark_array = many(6, 0);
  const D3D11_SAMPLER_DESC wrap = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                   .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_SAMPLER_DESC compare = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_ALWAYS,
                                      .MaxLOD = D3D11_FLOAT32_MAX};
  Must(device->CreateSamplerState(&wrap, scene.wrap.GetAddressOf()), "a sampler");
  Must(device->CreateSamplerState(&compare, scene.compare.GetAddressOf()), "a sampler");
  constexpr D3D11_RASTERIZER_DESC BOTH_SIDES = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  Must(device->CreateRasterizerState(&BOTH_SIDES, scene.both_sides.GetAddressOf()), "a state");
  // OceanSharedConstants: ones, so no wave is scaled away. The others the shaders declare: nothing, no fog.
  std::vector<float> ones(1024, 1.f);
  ones[12] = 0.1f;  // g_transparency_exponential_scale: clear water, its bed seen
  scene.sea_constants = Constants(ones.data(), ones.size() * 4);
  std::vector<float> none(1024, 0.f);
  scene.shadow_constants = Constants(none.data(), none.size() * 4);

  for (const auto& shader : WATERS) {
    // As the game's vertex shaders hand them on, over a flat water; the plane's three layers as waterplane's vertex shader makes them.
    const bool sea = shader.sea_slot != 0;
    const bool river = !sea && shader.world_input == 1;
    const std::string outputs = (sea     ? "float3 a : COLOR0; float4 b : TEXCOORD1; float4 c : TEXCOORD2; float4 d : TEXCOORD3; float3 e : TEXCOORD4; float4 f : TEXCOORD5; float4 g : TEXCOORD6;"
                                 : river ? "float4 a : TEXCOORD0; float3 b : TEXCOORD2; float4 c : TEXCOORD4; float4 d : TEXCOORD5; float4 e : TEXCOORD6; float4 f : TEXCOORD1; float2 g : TEXCOORD7;"
                                         : "float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD3; float4 d : TEXCOORD4;");
    const std::string writes = (sea     ? "o.a = 1; o.b = float4(world, 1); o.c = o.p; o.d = o.p; o.e = eye.xyz - world; o.f = uv.xyyx; o.g = o.p.wwww;"
                                : river ? "o.a = float4(world, o.p.w); o.b = float3(0, 1, 0); o.c = 1; o.d = uv.xyxy * float2(0.2, 0.01).xyxy; o.f = 1; o.g = 1;"
                                        : "const float2 t = world.xz * 0.01; o.a = 2 * float4(t.x + 0.4, t.y - 0.00375 * time + 0.4, t.x - 0.015 * time, t.y);"
                                          " o.b = 2 * float4(t.x + 0.4, t.y + 0.0075 * time + 0.4, t.x + 0.00375 * time, t.y); o.c = float4(world, o.p.w); o.d = float4(world, 1);");
    const auto code = Compile(std::format(R"(
cbuffer camera : register(b0) {{ float4 eye : packoffset(c0); float4 m[4] : packoffset(c9); float time : packoffset(c26); }}
cbuffer water : register(b5) {{ float4 middle; float4 size; }}
struct Output {{ float4 p : SV_Position; {} }};
Output main(uint id : SV_VertexID) {{
  Output o = (Output)0;
  const float2 corner = float2((id == 1 || id == 2 || id == 4) ? 1 : -1, (id == 2 || id == 4 || id == 5) ? 1 : -1);
  const float3 world = float3(middle.x + corner.x * size.x, middle.y, middle.z + corner.y * size.y);
  const float2 uv = world.xz * 0.05;
  o.p = float4(dot(m[0], float4(world, 1)), dot(m[1], float4(world, 1)), dot(m[2], float4(world, 1)), dot(m[3], float4(world, 1)));
  {}
  return o;
}})", outputs, writes), "vs_5_0");
    Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, scene.vertices[shader.hash].GetAddressOf()), "a vertex shader");
    if (shader.hash == OWN) {
      const auto own = Compile("cbuffer own : register(b6) { float4 waves; }"
                               "struct Input { float4 p : SV_Position; float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD3; };"
                               "float4 main(Input i) : SV_Target { float2 slope = (waves.x == 0) ? waves.yz : float2(-waves.y * sin(6.283185307 * i.c.x / waves.z), 0);"
                               " return float4(slope.x, 0, slope.y, 0) / sqrt(1 + dot(slope, slope)) * float4(1, 1, 1, 0) + float4(0, 0, 0, 1); }", "ps_5_0");
      const auto* bytes = static_cast<const uint8_t*>(own->GetBufferPointer());
      water::wave_map_shaders[OWN] = std::vector<uint8_t>(bytes, bytes + own->GetBufferSize());
      Must(device->CreatePixelShader(bytes, own->GetBufferSize(), nullptr, scene.pixels[OWN].GetAddressOf()), "the test's waves");
      continue;
    }
    const auto game = GameCode(game_shaders, shader.hash);
    water::wave_map_shaders[shader.hash] = water::PatchWaveMap(game, shader);
    Must(device->CreatePixelShader(game.data(), game.size(), nullptr, scene.pixels[shader.hash].GetAddressOf()), "a water shader");
  }
}

// One frame's water draw as the game leaves it bound. `refraction`: null: the scene's.
const water::WaterShader& Bind(uint32_t hash) {
  const auto& shader = *std::ranges::find(WATERS, hash, &water::WaterShader::hash);
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->RSSetState(scene.both_sides.Get());
  context->VSSetShader(scene.vertices[hash].Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, scene.camera_constants.GetAddressOf());
  context->VSSetConstantBuffers(5, 1, scene.water_constants.GetAddressOf());
  context->PSSetShader(scene.pixels[hash].Get(), nullptr, 0);
  std::array<ID3D11RenderTargetView*, 4> targets;
  std::ranges::transform(scene.targets, targets.begin(), [](const auto& target) { return target.Get(); });
  context->OMSetRenderTargets(4, targets.data(), nullptr);
  constexpr D3D11_VIEWPORT VIEW = {.Width = W, .Height = H, .MaxDepth = 1.f};
  context->RSSetViewports(1, &VIEW);
  const bool sea = shader.sea_slot != 0;
  // The rivers' textures: waves, sky, refraction, depth, a second cube or the shadow map; the seas': three normal maps and foam.
  for (UINT slot = 0; slot < 13; ++slot) context->PSSetShaderResources(slot, 1, (sea && slot != 0) ? scene.waves.GetAddressOf() : (slot == 0 ? scene.waves : scene.white).GetAddressOf());
  if (sea) {
    context->PSSetShaderResources(0, 1, scene.sea_waves.GetAddressOf());
    context->PSSetShaderResources(4, 1, scene.cube.GetAddressOf());
    for (UINT slot = 6; slot < 13; ++slot) context->PSSetShaderResources(slot, 1, scene.black.GetAddressOf());  // overlays and foam: none
    context->PSSetShaderResources(1, 1, scene.swell.GetAddressOf());
    context->PSSetShaderResources(2, 1, scene.swell.GetAddressOf());
    // The foam's array: at t9 in the one that reads the shadow map at t8, else at t8.
    if (hash == 0x2BD86A89) context->PSSetShaderResources(8, 1, scene.lit.GetAddressOf());
    if (hash == 0x2BD86A89) context->PSSetShaderResources(9, 1, scene.dark_array.GetAddressOf());
    if (hash != 0x2BD86A89) context->PSSetShaderResources(8, 1, scene.dark_array.GetAddressOf());
  } else {
    context->PSSetShaderResources(1, 1, scene.cube.GetAddressOf());
    if (hash == 0x2E9F5935) context->PSSetShaderResources(5, 1, scene.lit.GetAddressOf());
    if (hash == PLANE) context->PSSetShaderResources(4, 1, scene.lit.GetAddressOf());
    if (hash == 0x2E9F5935 || hash == 0x52228234 || hash == 0x5CB9A865) context->PSSetShaderResources(4, 1, scene.cube.GetAddressOf());
  }
  context->PSSetShaderResources(shader.bed_depth_slot, 1, scene.bed_depth.GetAddressOf());
  context->PSSetShaderResources(shader.refraction_slot, 1, scene.refraction.GetAddressOf());
  for (UINT slot = 0; slot < 16; ++slot) context->PSSetSamplers(slot, 1, scene.wrap.GetAddressOf());
  if (hash == 0x2E9F5935) context->PSSetSamplers(2, 1, scene.compare.GetAddressOf());
  if (hash == 0x2BD86A89 || hash == PLANE) context->PSSetSamplers(1, 1, scene.compare.GetAddressOf());
  for (UINT slot = 1; slot < 8; ++slot) context->PSSetConstantBuffers(slot, 1, scene.shadow_constants.GetAddressOf());
  if (sea) context->PSSetConstantBuffers(shader.sea_slot, 1, scene.sea_constants.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, scene.camera_constants.GetAddressOf());
  context->PSSetConstantBuffers(shader.lighting_slot, 1, scene.lighting_constants.GetAddressOf());
  if (hash == OWN) context->PSSetConstantBuffers(6, 1, scene.own_constants.GetAddressOf());
  if (scene.bind_more != nullptr) scene.bind_more(context.Get());
  return shader;
}

constexpr renodx::utils::command_action::DrawArguments QUAD = {.vertex_count = 6, .instance_count = 1};

// The view of an eye that looks along `look`, W / `divided` pixels wide in the depth picture's corner, over a bed `height` high under the eye that
// falls by `fall` a metre of x.
void LookFrom(const std::array<double, 3>& eye, const std::array<double, 3>& look, double height, double fall = 0., UINT divided = 1) {
  scene.SetCamera(Rows(eye, look), {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])}, 270.5f);
  twattila::frame_history::render_width = W / divided;
  twattila::frame_history::render_height = H / divided;
  std::vector<uint32_t> depth(size_t{W} * H, 0x00FFFFFF);
  std::array<double, 16> rows;
  std::ranges::copy(scene.seen.view_projection, rows.begin());
  const auto inverse = *twattila::frame_history::Inverse(twattila::frame_history::RowsFromEye(scene.seen.view_projection, scene.seen.position));
  const double below = height - scene.seen.position[1];
  for (UINT y = 0; y < H / divided; ++y) {
    for (UINT x = 0; x < W / divided; ++x) {
      // The pixel's ray: two places of it, met with the bed.
      const std::array<double, 2> ndc = {((x + 0.5) * divided / W * 2.) - 1., 1. - ((y + 0.5) * divided / H * 2.)};
      std::array<double, 3> ray;
      for (int axis = 0; axis < 3; ++axis) ray[axis] = (inverse[axis * 4] * ndc[0]) + (inverse[(axis * 4) + 1] * ndc[1]) + (inverse[(axis * 4) + 3]) + (inverse[(axis * 4) + 2] * 1.);
      const double down = ray[1] + (fall * ray[0]);
      if (down >= -1e-6) continue;
      const double far_by = below / down;
      const double view = far_by * ((rows[12] * ray[0]) + (rows[13] * ray[1]) + (rows[14] * ray[2]));
      if (view > 1.) depth[(size_t{y} * W) + x] = static_cast<uint32_t>(std::lround((1. - (1. / view)) * 16777215.));
    }
  }
  scene.bed_depth = ViewOf(Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, depth.data(), W * 4).Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
}

void SetNormal(float x, float y, float z) {
  const std::array<float, 4> colour = {(x * 0.5f) + 0.5f, (y * 0.5f) + 0.5f, (z * 0.5f) + 0.5f, 1.f};
  context->ClearRenderTargetView(scene.targets[0].Get(), colour.data());
}

}  // namespace

#endif  // TEST_TW_WATER_LIGHT_SCENE_HPP_
