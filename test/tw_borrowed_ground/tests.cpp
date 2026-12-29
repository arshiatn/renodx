/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA room: none. The truth is the game's own shaders on its own G-buffer; her rooms have neither, and RTX Remix has no test of its search.
// The ground's light that half see-through things borrow (src/games/twattila/borrowed_ground.hpp, R-3372), on the graphics card, by the module's own
// calls: a sun draw kept, then the first half see-through draw that asks. The truth beside it is the light the picture holds of that ground, from
// the programs that lay it there: the game's own two sun shaders on the same G-buffer, patched as the add-on patches them (its sun, its ambient
// light), the game's own reflection pass (its environment, before that pass's blurs; under NVIDIA's reflections ours, whose sky is filtered
// by roughness, under the strength of its second blur: the game's, or NVIDIA's of ssr_nvidia.hlsli SsrNvidiaShine), the Light Bounce's composite, and the sums of the torches' and
// the reflection's pictures.
//
// Bars, written before the first run:
//  B1. At every pixel that has light to lend: its diffuse colour x diffuse + shine = that light, channel by channel, within 3 steps of a 16-bit
//      float at the light's value (two pictures of 16 bits, and the sun's form within one: test/tw_rt_sun_light). Where the mirror's way comes
//      within 1.5 degrees of the sun, 1 % of the light more: there an angle's last bits turn the highlight.
//  B2. A coat on the ground: the search (borrowed_light.ps_4_0.hlsl), drawn at each lit pixel's own place in the plane of its drawn triangle, with the
//      ground's normal or the opposite one and with the lent views and constants, finds that pixel and hands out the two pictures' values: which
//      way the game's normal of either looks tells nothing (some 1 in 5 is another side's than the triangle's, 1 in 16 looks away from the eye).
//      Where no normal of the triangle is known there is no coat: B5. On the white ground (colour 1, no reflectance, no specular colour) a white
//      coat, diffuse + shine, then has the ground's own light within B1's bar.
//  B3. Light to lend (diffuse's w 1) has every pixel of the standard and the skin model that is neither the sky nor water, nor covered since the
//      trace (its depth more than 16 steps of 24 bits off the traced one; 6 steps off still has it), and no other; those lend 0.
//  B4. The matte light and the shine stand in the right picture: where a surface has a colour and no specular one, the shine is the torches' own, plus
//      the reflection where it came with its material in it, and nothing else, within 1 step. On every surface, the coloured shiny floor beside a torch
//      among them, the torches change the diffuse light by their matte part and the shine by their shine alone, within 2 steps: what stands on the
//      floor takes the colour of no highlight.
//  B5. The lent depth is the game's to the bit, the lent normal the G-buffer's within 1 of 127, where there is light to lend turned to the side of the
//      drawn triangle that is seen: its own normal's, where the draw gave none or a mark the plane's through the neighbours' places
//      (dlaa_helper/rt_surface_normal.hlsli, worked out again here; not judged where its two sides fit alike).
//  B6. The pass leaves the game's compute stage, targets, depth view and predicate as they were, and a predicate that skips does not skip it, nor
//      what is kept of the game's two draws.
//  B7. Nothing is lent: before the ground's sun draw, for a mirror's view, under the game's MSAA, without the rays' shadow, places, sun, visibility
//      or camera. A second ask in a frame gets the first one's answer without another pass; a present lets go of all that is the game's. Before the
//      game's reflection pass has drawn, the ground mirrors the sun draw's cube, above the horizon alone. Without Ray Reconstruction the search
//      gets RTX Remix's noise (which one it takes: tw_forward_light D3).
// Eleven frames (CASES) take the bars, one of them without the game's reflection pass: its sun draw lays the environment itself then; one with the two
// sun shaders of the game's shadows-off builds, whose skin keeps the plain occlusion; the last over a map from above that is plain
// white in one half, where no land is painted: the game's own reflections keep that white. Then each planted fault (FAULTS: one place of the shader's text, or one wrong wire in what the module is handed) on
// its own frame: its bar must fail there.
// tests.exe <the game's shader dump> [compile]: 0 = every bar holds and every fault is caught; `compile` only fills the shader cache (no card).

#define RENODX_TW_TRACED_GI_FORM
#define ImTextureID ImU64

#include <windows.h>
#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_fxc_cache.hpp"
#include "../tw_ssr_shared.hpp"
#include "src/games/twattila/borrowed_ground.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Borrowed ground light test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}

namespace {

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;
namespace packed = DirectX::PackedVector;
namespace ground = twattila::borrowed_ground;
namespace borrowed = twattila::borrowed_light;
namespace bounce = twattila::light_bounce;

constexpr UINT WIDTH = 256;
constexpr UINT HEIGHT = 144;
constexpr float NEAR_PLANE = 0.5f;
constexpr Float3 EYE = {3.f, 1.75f, -2.f};
constexpr std::array<float, 2> FOCAL = {1.2f, 2.1f};

void Need(bool made, const std::string& what) {
  if (made) return;
  std::printf("SETUP FAILED: %s\n", what.c_str());
  std::exit(2);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT views, const void* texels = nullptr, UINT texel_size = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = views};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * texel_size};
  Texture made;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, (texels != nullptr ? &data : nullptr), made.texture.GetAddressOf())), "a texture");
  if ((views & D3D11_BIND_DEPTH_STENCIL) != 0) return made;
  if ((views & D3D11_BIND_SHADER_RESOURCE) != 0) Need(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf())), "a view");
  if ((views & D3D11_BIND_UNORDERED_ACCESS) != 0) Need(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf())), "a view to write");
  if ((views & D3D11_BIND_RENDER_TARGET) != 0) Need(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf())), "a target");
  return made;
}

template <typename Texel>
Texture Picture(UINT width, UINT height, DXGI_FORMAT format, const std::vector<Texel>& texels) {
  return Make(width, height, format, D3D11_BIND_SHADER_RESOURCE, texels.data(), sizeof(Texel));
}

template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())), "a texture to read");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Need(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a texture read");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(&texels[size_t{row} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

template <typename Texel>
std::vector<Texel> Read(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  view->GetResource(resource.GetAddressOf());
  Need(SUCCEEDED(resource.As(&texture)), "a view's texture");
  return Read<Texel>(texture.Get());
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Need(SUCCEEDED(device->CreateBuffer(&desc, &start, buffer.GetAddressOf())), "constants");
  return buffer;
}

// A 16-bit float's step at `value`.
double HalfStep(double value) {
  return std::ldexp(1., std::max(std::ilogb(std::max(std::abs(value), 1e-30)), -14) - 10);
}

float Unpacked(uint16_t half) { return packed::XMConvertHalfToFloat(half); }

ComPtr<ID3DBlob> Compile(std::string_view text, const std::string& path, const char* entry, const char* target) {
  constexpr std::array<D3D_SHADER_MACRO, 3> DEFINES = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  tw_ssr_test::RelativeInclude includes(std::filesystem::path(path).parent_path());
  const HRESULT result = tw_test::CompileKept(text.data(), text.size(), path.c_str(), DEFINES.data(), &includes, entry, target,
                                              D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, code.GetAddressOf(), errors.GetAddressOf());
  Need(SUCCEEDED(result), path + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
  return code;
}

// borrowed_ground.cs_5_0.hlsl with `from`, once in it, made `to`; `direct`: its other build.
ComPtr<ID3DBlob> PlantedShader(std::string_view from, std::string_view to, bool direct) {
  const std::string path = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/borrowed_ground.cs_5_0.hlsl").lexically_normal().string();
  std::ifstream file(path);
  std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  const size_t at = text.find(from);
  Need(at != std::string::npos && text.find(from, at + 1) == std::string::npos, "the planted fault's place is in the shader once: " + std::string(from));
  text.replace(at, from.size(), to);
  return Compile((direct ? "#define LIGHT_BOUNCE_DIRECT\n" : "") + text, path, "main", "cs_5_0");
}

// One frame's settings: what the rays bring, in the ways the add-on gets it.
struct Case {
  const char* name;
  std::array<UINT, 2> view = {WIDTH, HEIGHT};
  bool hdr = true;
  bool bounce = true;
  UINT bounce_scale = 1;        // 1: the bounce's texel is the pixel, a denoiser works on it (the direct form)
  bool bounce_resolved = false;  // NRD's, at the render pixels
  bool directional = false;
  Float4 ambient_rule = {1.f, 0.f, 0.f, 0.f};  // t51: x of the game's ambient light taken out, y its occlusion in the multi-bounce form
  bool tint = true;
  bool torches = true;
  bool torches_shine = false;
  bool reflection = true;
  bool reflection_whole = true;
  bool reflection_material = false;  // the light has its material in it
  bool own_environment = true;       // the reflection pass has another cube than the sun draw
  bool reflection_lobe = false;      // Squared Lobe
  bool pass_occlusion = false;       // the reflection pass's draw has an occlusion of its own (t46)
  bool ray_reconstruction = false;
  bool faces = true;             // the drawn triangles' normals are there
  bool reflection_pass = true;   // false: the game's Screen Space Reflections are off
  bool shadowless = false;       // the game's shadows are off: its other two sun shaders
  bool filtered_sky = false;     // NVIDIA's screen-space reflections: the pass is ours and mirrors the sky filtered by roughness
  bool nvidia_shine = false;     // and Shine on Rough Surfaces stands at NVIDIA
  bool unpainted = false;        // no land is painted in the left half of the map from above
};
constexpr float OCCLUSION_STRENGTH = 0.7f;
constexpr std::array<UINT, 2> SMALLER = {192, 108};
constexpr std::array<Case, 11> CASES = {{
    {.name = "Ray Reconstruction", .view = SMALLER, .ray_reconstruction = true},
    {.name = "unified path tracing", .torches = false, .reflection_material = true, .own_environment = false, .ray_reconstruction = true},
    {.name = "NRD's pair", .view = SMALLER, .bounce_scale = 2, .bounce_resolved = true, .torches_shine = true, .reflection_whole = false, .own_environment = false, .reflection_lobe = true},
    {.name = "bounce at half size, directional", .hdr = false, .bounce_scale = 2, .directional = true, .ambient_rule = {0.4f, 0.f, 0.f, 0.f}},
    {.name = "no bounce, our ambient occlusion", .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .tint = false, .torches = false, .reflection = false, .own_environment = false, .faces = false},
    {.name = "the game's ambient light", .hdr = false, .bounce = false, .ambient_rule = {}, .reflection = false, .own_environment = false, .pass_occlusion = true},
    {.name = "the game's reflections off", .view = SMALLER, .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .reflection = false, .own_environment = false, .ray_reconstruction = true, .reflection_pass = false},
    {.name = "the game's shadows off, our ambient occlusion", .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .torches = false, .reflection = false, .own_environment = false, .shadowless = true},
    {.name = "NVIDIA's screen-space reflections", .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .torches = false, .reflection = false, .filtered_sky = true},
    {.name = "NVIDIA's strength of the shine", .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .torches = false, .reflection = false, .filtered_sky = true, .nvidia_shine = true},
    {.name = "the game's reflections over unpainted map", .bounce = false, .ambient_rule = {0.f, 1.f, 0.f, 0.f}, .torches = false, .reflection = false, .unpainted = true},
}};

// The G-buffer and the camera, the same in every frame, and the frame's own pictures.
constexpr uint8_t STANDARD = 1;  // the stencil's two low bits
constexpr uint8_t SKIN = 3;
constexpr uint8_t WATER = 4;  // channel 3's a
enum class Traced : uint8_t { SAME, NEAR_ENOUGH, COVERED };
struct Scene {
  std::vector<uint8_t> stencil;
  std::vector<uint32_t> depth;  // 24 bits
  std::array<std::vector<std::array<uint8_t, 4>>, 3> channels;
  std::vector<Traced> traced;
  std::vector<uint32_t> faces;  // the drawn triangles' normals as the draws write them; from FACE_MARKS on: none
  std::vector<Float3> sides;    // the same, of length 1
  std::vector<float> traced_values;
  Texture face_picture;
  std::array<Texture, 3> gbuffer;
  Texture depth_stencil;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> stencil_view;
  Texture traced_depth;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> cubes;  // the sun draw's and the reflection pass's
  ComPtr<ID3D11ShaderResourceView> white_cube;
  ComPtr<ID3D11ShaderResourceView> filtered_sky;  // no filter of `cubes`: another light at each level, with a share of the map
  Texture shine_table;                            // shine_table.cs's
};
Scene scene;

size_t At(UINT x, UINT y) { return (size_t{y} * WIDTH) + x; }
bool IsSkin(size_t pixel) { return (scene.stencil[pixel] & 3) == SKIN; }
bool Lends(size_t pixel) {
  const uint8_t model = scene.stencil[pixel] & 3;
  return scene.depth[pixel] != 0xFFFFFFu && scene.traced[pixel] != Traced::COVERED
         && (model == SKIN || (model == STANDARD && (scene.channels[2][pixel][3] & WATER) == 0));
}
double Channel(int channel, size_t pixel, size_t part) { return scene.channels[channel][pixel][part] / 255.; }
// What the ground's diffuse light is multiplied by.
double Colour(size_t pixel, size_t part) {
  const double colour = Channel(1, pixel, part);
  return IsSkin(pixel) ? colour : colour * colour * (1. - Channel(1, pixel, 3));
}

// A cube whose light changes slowly over its directions, darker at each smaller level, `tone` its colours. `filtered`: with the levels of
// sky_filter.hlsli, and in a the map's share.
ComPtr<ID3D11ShaderResourceView> Cube(const Float3& tone, bool even, bool filtered = false) {
  const UINT SIDE = (filtered ? 128 : 32);
  const UINT LEVELS = (filtered ? 8 : 6);
  std::vector<std::vector<Float4>> levels;
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (UINT face = 0; face < 6; ++face) {
    for (UINT level = 0; level < LEVELS; ++level) {
      const UINT side = SIDE >> level;
      auto& texels = levels.emplace_back();
      for (UINT texel = 0; texel < side * side; ++texel) {
        const float u = (((texel % side) + 0.5f) / side * 2.f) - 1.f;
        const float v = (((texel / side) + 0.5f) / side * 2.f) - 1.f;
        const std::array<Float3, 6> ways = {{{1.f, -v, -u}, {-1.f, -v, u}, {u, 1.f, v}, {u, -1.f, -v}, {u, -v, 1.f}, {-u, -v, -1.f}}};
        const Float3& way = ways[face];
        const float length = std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
        const auto light = [&](size_t part) { return even ? 1.f : tone[part] * (1.f + (0.5f * way[part] / length)) / (1.f + (0.2f * level)); };
        texels.push_back({light(0), light(1), light(2), (filtered ? 0.5f - (0.3f * way[1] / length) + (0.02f * level) : 1.f)});
      }
    }
  }
  for (size_t index = 0; index < levels.size(); ++index) {
    data.push_back({.pSysMem = levels[index].data(), .SysMemPitch = (SIDE >> (index % LEVELS)) * static_cast<UINT>(sizeof(Float4))});
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = LEVELS, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())), "a cube");
  return view;
}

constexpr Float3 FORWARD = {0.5f, -0.35f, 0.8f};  // the camera's, not of length 1
constexpr uint32_t FACE_MARKS = 0xFFFF0000u;      // dxbc.hpp's

template <typename A, typename B>
double Dot(const A& a, const B& b) { return (double{a[0]} * b[0]) + (double{a[1]} * b[1]) + (double{a[2]} * b[2]); }

Float3 Unit(std::mt19937* random) {
  std::normal_distribution<float> gauss;
  const Float3 way = {gauss(*random), gauss(*random), gauss(*random)};
  const float length = std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
  return {way[0] / length, way[1] / length, way[2] / length};
}

// [NV: Donut utils.hlsli ndirToOctUnorm32], cut off.
uint32_t PackFace(const Float3& normal) {
  const float sum = std::abs(normal[0]) + std::abs(normal[1]) + std::abs(normal[2]);
  std::array<float, 2> folded = {normal[0] / sum, normal[1] / sum};
  if (normal[2] < 0.f) {
    folded = {(1.f - std::abs(folded[1])) * (folded[0] >= 0.f ? 1.f : -1.f), (1.f - std::abs(folded[0])) * (folded[1] >= 0.f ? 1.f : -1.f)};
  }
  const auto bits = [](float value) { return static_cast<uint32_t>(std::clamp((value * 0.5f) + 0.5f, 0.f, 1.f) * 65534.f); };
  return bits(folded[0]) | (bits(folded[1]) << 16);
}

// What the G-buffer holds of a pixel's normal.
std::array<double, 3> KeptNormal(size_t pixel) {
  return {(Channel(0, pixel, 0) * 2.) - 1., (Channel(0, pixel, 1) * 2.) - 1., (Channel(0, pixel, 2) * 2.) - 1.};
}

void MakeScene() {
  std::mt19937 random(3372);
  const auto uniform = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  constexpr std::array<uint8_t, 10> STENCILS = {STANDARD, 0x81, 0x11, SKIN, 0x83, 0x23, STANDARD, 0x81, 0, 2};
  std::vector<uint32_t> depth_stencil;
  std::vector<float>& traced_depth = scene.traced_values;
  std::mt19937 face_random(665);
  for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
    scene.stencil.push_back(STENCILS[random() % STENCILS.size()]);
    const bool skin = IsSkin(pixel);
    const uint32_t kind = (pixel == 0 ? 19 : random() % 20);  // the first one is no sky: the apply asks it whether the bounce is resolved
    const float view_depth = uniform(4.f, 40.f);
    scene.depth.push_back(kind == 0 ? 0xFFFFFFu : static_cast<uint32_t>(std::lround((1.f - (NEAR_PLANE / view_depth)) * 16777215.f)));
    scene.traced.push_back(kind == 1 ? Traced::COVERED : (kind == 2 ? Traced::NEAR_ENOUGH : Traced::SAME));
    std::normal_distribution<float> gauss;
    Float3 normal = {};
    float length = 0.f;
    float away = 0.f;
    while (std::abs(away) <= 0.02f * length) {
      normal = {gauss(random), gauss(random), gauss(random)};
      length = std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));
      away = (normal[0] * FORWARD[0]) + (normal[1] * FORWARD[1]) + (normal[2] * FORWARD[2]);
    }
    // A normal picture's bend past the edge, or a leaf's other side.
    const bool looks_away = random() % 16 == 0;
    if ((away > 0.f) != looks_away) {
      normal = {-normal[0], -normal[1], -normal[2]};
    }
    const auto byte = [](float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255.f)); };
    std::array<std::array<uint8_t, 4>, 3> channels = {};
    for (size_t part = 0; part < 3; ++part) {
      channels[0][part] = byte((normal[part] / length * 0.5f) + 0.5f);
      channels[1][part] = byte(uniform(0.f, 1.f));
      channels[2][part] = byte(uniform(0.f, 1.f));
    }
    channels[0][3] = byte(uniform(0.f, 1.f));
    channels[1][3] = byte(uniform(0.f, 1.f) < 0.8f ? uniform(0.f, 0.1f) : uniform(0.f, 1.f));
    channels[2][3] = (skin ? byte(uniform(0.f, 1.f)) : static_cast<uint8_t>(kind == 3 ? WATER : (kind == 4 ? 8 : 0)));
    if (kind == 5 || kind == 6) {
      // White without any shine: the standard model's, then the skin's (its sky sheen is channel 3's x).
      channels[1] = {255, 255, 255, 0};
      channels[2] = {0, (skin ? channels[2][1] : uint8_t{0}), (skin ? channels[2][2] : uint8_t{0}), channels[2][3]};
    } else if (kind == 7) {
      channels[1] = {0, 0, 0, channels[1][3]};
    } else if (kind == 8) {
      channels[1][3] = 255;
    }
    for (size_t channel = 0; channel < channels.size(); ++channel) scene.channels[channel].push_back(channels[channel]);
    // Its triangle looks to the eye from every place in the view, within 40 degrees of the way back.
    Float3 side = {};
    do {
      side = Unit(&face_random);
    } while (Dot(side, FORWARD) > -0.77 * std::sqrt(Dot(FORWARD, FORWARD)) || std::abs(Dot(side, KeptNormal(pixel))) < 0.05);
    scene.sides.push_back(side);
    scene.faces.push_back(face_random() % 20 == 0 ? FACE_MARKS + 1 : PackFace(side));
    depth_stencil.push_back((uint32_t{scene.stencil[pixel]} << 24) | scene.depth[pixel]);
    const float depth = static_cast<float>(scene.depth[pixel]) / 16777215.f;
    constexpr float STEP = 1.f / 16777216.f;
    traced_depth.push_back(scene.traced[pixel] == Traced::COVERED ? depth + (64.f * STEP) : (scene.traced[pixel] == Traced::NEAR_ENOUGH ? depth + (6.f * STEP) : depth));
  }
  for (size_t channel = 0; channel < scene.gbuffer.size(); ++channel) scene.gbuffer[channel] = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, scene.channels[channel]);
  scene.traced_depth = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, traced_depth);
  scene.face_picture = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT, scene.faces);
  scene.depth_stencil = Make(WIDTH, HEIGHT, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, depth_stencil.data(), sizeof(uint32_t));
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC TARGET = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC STENCIL = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  Need(SUCCEEDED(device->CreateDepthStencilView(scene.depth_stencil.texture.Get(), &TARGET, scene.depth_target.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(scene.depth_stencil.texture.Get(), &STENCIL, scene.stencil_view.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(scene.depth_stencil.texture.Get(), &VIEW, scene.depth_view.GetAddressOf())),
       "the depth's views");
  scene.cubes = {Cube({0.5f, 0.7f, 1.1f}, false), Cube({1.3f, 0.4f, 0.2f}, false)};
  scene.white_cube = Cube({}, true);
  scene.filtered_sky = Cube({0.3f, 1.2f, 0.8f}, false, true);
  constexpr UINT SIDE = twattila::ssr_nvidia::internal::SHINE_TABLE_SIDE;
  scene.shine_table = Make(SIDE, SIDE, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11ComputeShader> fill;
  Need(SUCCEEDED(device->CreateComputeShader(__shine_table.data(), __shine_table.size(), nullptr, fill.GetAddressOf())), "the shine's table");
  context->CSSetShader(fill.Get(), nullptr, 0);
  context->CSSetUnorderedAccessViews(0, 1, scene.shine_table.uav.GetAddressOf(), nullptr);
  context->Dispatch(SIDE / 8, SIDE / 8, 1);
  context->ClearState();
}

// The camera: right, up and forward, an endless far plane.
struct Camera {
  std::array<Float3, 3> ways = [] {
    const auto unit = [](Float3 way) {
      const float length = std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
      return Float3{way[0] / length, way[1] / length, way[2] / length};
    };
    const auto cross = [](const Float3& a, const Float3& b) { return Float3{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; };
    const Float3 forward = unit(FORWARD);
    const Float3 right = unit(cross({0.f, 1.f, 0.f}, forward));
    return std::array{right, cross(forward, right), forward};
  }();

  // From the eye to a place on `view`'s picture (pixels), 1 of view depth.
  std::array<double, 3> Way(const std::array<UINT, 2>& view, double x, double y) const {
    const std::array<double, 2> along = {((x / view[0] * 2.) - 1.) / FOCAL[0], (1. - (y / view[1] * 2.)) / FOCAL[1]};
    std::array<double, 3> way = {};
    for (size_t axis = 0; axis < 3; ++axis) way[axis] = (ways[0][axis] * along[0]) + (ways[1][axis] * along[1]) + ways[2][axis];
    return way;
  }

  float AlongEye(size_t way) const { return (ways[way][0] * EYE[0]) + (ways[way][1] * EYE[1]) + (ways[way][2] * EYE[2]); }

  // (ndc.xy, depth - 1, 1) to (the place from the eye, 1) / view depth (rt_positions_eye), rows.
  std::array<float, 16> ClipToEye(float focal_share = 1.f) const {
    std::array<float, 16> rows = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      rows[(axis * 4) + 0] = ways[0][axis] / (FOCAL[0] * focal_share);
      rows[(axis * 4) + 1] = ways[1][axis] / (FOCAL[1] * focal_share);
      rows[(axis * 4) + 3] = ways[2][axis];
    }
    rows[14] = -1.f / NEAR_PLANE;
    return rows;
  }

  // camera_VS_PS, for the game's shaders and the Light Bounce's alike.
  std::array<Float4, 36> Registers(const std::array<UINT, 2>& view) const {
    std::array<Float4, 36> registers = {};
    registers[0] = {EYE[0], EYE[1], EYE[2], 0.f};
    for (size_t way = 0; way < 3; ++way) registers[1 + way] = {ways[way][0], ways[way][1], ways[way][2], -AlongEye(way)};
    registers[4] = {0.f, 0.f, 0.f, 1.f};
    for (size_t way = 0; way < 2; ++way) {
      for (size_t part = 0; part < 4; ++part) registers[9 + way][part] = registers[1 + way][part] * FOCAL[way];
    }
    registers[11] = {ways[2][0], ways[2][1], ways[2][2], -AlongEye(2) - NEAR_PLANE};
    registers[12] = registers[3];
    registers[17] = {1.f / FOCAL[0], 0.f, 0.f, 0.f};
    registers[18] = {0.f, 1.f / FOCAL[1], 0.f, 0.f};
    registers[19] = {0.f, 0.f, 0.f, 1.f};
    registers[20] = {0.f, 0.f, -1.f / NEAR_PLANE, 1.f / NEAR_PLANE};
    for (size_t axis = 0; axis < 3; ++axis) {
      registers[21 + axis] = {ways[0][axis] / FOCAL[0], ways[1][axis] / FOCAL[1], -EYE[axis] / NEAR_PLANE, ways[2][axis] + (EYE[axis] / NEAR_PLANE)};
    }
    registers[24] = registers[20];
    registers[27] = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
    registers[29] = {static_cast<float>(view[0]), static_cast<float>(view[1]), 1.f / static_cast<float>(view[0]), 1.f / static_cast<float>(view[1])};
    return registers;
  }
};
const Camera camera;

// B5: which way the side of the pixel's surface that is seen looks. `sure`: both tangents have one side that fits better, and it is not edge-on
// to the pixel's normal.
struct Side {
  std::array<double, 3> way = {};
  bool sure = true;
};
Side SideOf(const Case& options, UINT x, UINT y) {
  const size_t pixel = At(x, y);
  if (options.faces && scene.faces[pixel] < FACE_MARKS) return {.way = {scene.sides[pixel][0], scene.sides[pixel][1], scene.sides[pixel][2]}};
  struct Place {
    bool there = false;
    double inverse = 0.;  // 1 / view depth
    std::array<double, 3> from_eye = {};
  };
  const auto place = [&](int64_t column, int64_t row) -> Place {
    if (column < 0 || row < 0 || column >= options.view[0] || row >= options.view[1]) return {};
    const float depth = scene.traced_values[At(static_cast<UINT>(column), static_cast<UINT>(row))];
    if (depth >= 1.f) return {};
    Place found = {.there = true, .inverse = (1. - depth) / NEAR_PLANE, .from_eye = camera.Way(options.view, column + 0.5, row + 0.5)};
    for (double& part : found.from_eye) part /= found.inverse;
    return found;
  };
  Side side;
  const Place own = place(x, y);
  const auto tangent = [&](int64_t across, int64_t down) -> std::array<double, 3> {
    const std::array<Place, 4> taps = {place(x - (2 * across), y - (2 * down)), place(x - across, y - down), place(x + across, y + down), place(x + (2 * across), y + (2 * down))};
    const bool before = taps[0].there && taps[1].there;
    const bool after = taps[2].there && taps[3].there;
    const double before_miss = std::abs((2. * taps[1].inverse) - taps[0].inverse - own.inverse);
    const double after_miss = std::abs((2. * taps[2].inverse) - taps[3].inverse - own.inverse);
    if (before && after && std::abs(before_miss - after_miss) < 1e-5) side.sure = false;
    if (!before && !after && !taps[1].there && !taps[2].there) side.sure = false;
    const bool takes_after = (before && after) ? after_miss <= before_miss : (before != after ? after : taps[2].there);
    const auto& to = taps[takes_after ? 2 : 1].from_eye;
    const double sign = (takes_after ? 1. : -1.);
    return {(to[0] - own.from_eye[0]) * sign, (to[1] - own.from_eye[1]) * sign, (to[2] - own.from_eye[2]) * sign};
  };
  const auto a = tangent(1, 0);
  const auto b = tangent(0, 1);
  side.way = {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  const double length = std::sqrt(Dot(side.way, side.way)) * (Dot(side.way, own.from_eye) > 0. ? -1. : 1.);
  for (double& part : side.way) part /= length;
  // Seen or lit edge-on, float32's last bits tell the side.
  side.sure = side.sure && std::abs(Dot(side.way, KeptNormal(pixel))) > 0.01 && std::abs(Dot(side.way, own.from_eye)) > 1e-3 * std::sqrt(Dot(own.from_eye, own.from_eye));
  return side;
}

// The game's sun light (lighting_VS_PS).
struct Sunlight {
  Float3 direction = [] {
    const float length = std::sqrt((0.4f * 0.4f) + (0.8f * 0.8f) + (0.45f * 0.45f));
    return Float3{0.4f / length, -0.8f / length, 0.45f / length};
  }();
  Float3 colour = {900.f, 760.f, 610.f};
  float ambient = 1.f;
  bool environment = false;
};
std::array<Float4, 12> Lighting(const Sunlight& sunlight, bool hdr) {
  std::array<Float4, 12> registers = {};
  registers[0] = {std::bit_cast<float>(sunlight.environment ? 1u : 0u), sunlight.direction[0], sunlight.direction[1], sunlight.direction[2]};
  const float scale = (hdr ? 1.f : 0.002f);
  registers[1] = {sunlight.colour[0] * scale, sunlight.colour[1] * scale, sunlight.colour[2] * scale, 0.f};
  constexpr std::array<Float3, 6> CUBE = {{{0.3f, 0.35f, 0.5f}, {0.2f, 0.22f, 0.3f}, {0.6f, 0.8f, 1.2f}, {0.12f, 0.1f, 0.08f}, {0.4f, 0.3f, 0.35f}, {0.25f, 0.45f, 0.4f}}};
  for (size_t side = 0; side < CUBE.size(); ++side) registers[2 + side] = {CUBE[side][0] * sunlight.ambient, CUBE[side][1] * sunlight.ambient, CUBE[side][2] * sunlight.ambient, 0.f};
  registers[8] = {0.02f, 0.05f, 0.09f, 0.f};  // the deep sea's colour
  registers[11] = {hdr ? 1.f : 0.f, 0.f, 0.f, 0.f};
  return registers;
}

// The two sun shaders of the main view and their rows (addon.cpp LIGHT_BOUNCE_DRAWS), as the add-on patches them for Attila 64.
struct SunShader {
  bounce::SunDraw row;
  ComPtr<ID3D11ShaderReflection> reflection;
  ComPtr<ID3D11PixelShader> pixel;
};
SunShader reflection_shader = {.row = {.shader_hash = 0x66006BEA}};  // the game's own reflection pass
ComPtr<ID3D11PixelShader> our_reflection_shader;                     // the add-on's in its place
ComPtr<ID3D11PixelShader> nvidia_strength;                           // SsrNvidiaShine at each pixel
// The ground's and its skin twin; then the two of the shadows-off builds.
std::array<SunShader, 4> sun_shaders = {{
    {.row = {.shader_hash = 0xC64DB947, .standard = true, .ao_slot = 4}},
    {.row = {.shader_hash = 0x00D1F51E, .ao_slot = 4, .whole_light = true, .diffuse_rule = 1.f}},
    {.row = {.shader_hash = 0x837C91EB, .standard = true, .lighting_slot = 1, .ao_slot = 4, .shadowless = true}},
    {.row = {.shader_hash = 0x592DA747, .lighting_slot = 1, .ao_slot = 4, .ambient_final_sites = bounce::AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f}},
}};
const SunShader& SunShaderOf(const Case& options, bool skin) { return sun_shaders[(options.shadowless ? 2 : 0) + (skin ? 1 : 0)]; }

ComPtr<ID3D11VertexShader> full_screen;
ComPtr<ID3D11VertexShader> coat;
ComPtr<ID3D11PixelShader> search;

void LoadShaders(const std::filesystem::path& dump) {
  namespace shadows = twattila::screen_space_shadows::internal;
  for (auto& shader : sun_shaders) {
    std::ifstream file(dump / std::format("0x{:08X}.ps_{}_0.cso", shader.row.shader_hash, (shader.row.shadowless ? 4 : 5)), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Need(!bytes.empty(), std::format("{:08X} is in the dump", shader.row.shader_hash));
    Need(SUCCEEDED(D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(shader.reflection.GetAddressOf()))), "a sun shader's names");
    bytes = shadows::Patch(bytes, false, 1, false, shader.row.whole_light, shader.row.whole_light || shader.row.shadowless, 0, {}, false, true);
    Need(!bytes.empty(), "a sun shader takes the shadow's patch");
    bool foliage = false;
    bytes = shadows::PatchAmbient(bytes, &foliage, shader.row.ambient_final_sites);
    Need(!bytes.empty(), "a sun shader takes the ambient light's patch");
    Need(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.pixel.GetAddressOf())), "a sun shader");
  }
  {
    std::ifstream file(dump / std::format("0x{:08X}.ps_5_0.cso", reflection_shader.row.shader_hash), std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Need(!bytes.empty() && SUCCEEDED(D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(reflection_shader.reflection.GetAddressOf())))
             && SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, reflection_shader.pixel.GetAddressOf())),
         "the reflection pass's shader is in the dump");
    Need(SUCCEEDED(device->CreatePixelShader(__0x66006BEA.data(), __0x66006BEA.size(), nullptr, our_reflection_shader.GetAddressOf())), "the reflection pass's own shader");
    // As reflections_blur_y_half calls it. t0 to t2: the G-buffer's normal, colour and constants; t3: n.v.
    constexpr std::string_view STRENGTH = R"(
#include "../../src/games/twattila/ssr_nvidia.hlsli"
Texture2D<float4> gbuffer[3] : register(t0);
Texture2D<float> cosine : register(t3);
SamplerState trilinear : register(s0);
float4 main(float4 at : SV_Position) : SV_Target {
  const int3 pixel = int3(at.xy, 0);
  const float4 material = gbuffer[2].Load(pixel);
  return float4(SsrNvidiaShine(t_shine_table, trilinear, gbuffer[1].Load(pixel).w * material.rgb, cosine.Load(pixel), SsrNvidiaRoughness(gbuffer[0].Load(pixel).w, material.w)), 1.f);
}
)";
    const auto code = Compile(STRENGTH, __FILE__, "main", "ps_5_0");
    Need(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, nvidia_strength.GetAddressOf())), "NVIDIA's strength");
  }
  constexpr std::string_view VERTICES = R"(
void FullScreen(uint id : SV_VertexID, out float4 position : SV_Position) { position = float4((id == 1u) ? 3.f : -1.f, (id == 2u) ? -3.f : 1.f, 0.f, 1.f); }
// A triangle within each pixel, at the ground's place and in the plane of its drawn triangle, with its normal or the opposite one.
Texture2D<float> ground_depth : register(t0);
Texture2D<float4> ground_normal : register(t1);
Texture2D<float4> coats : register(t2);  // xyz the drawn triangle's normal, w what the ground's is multiplied by; 0: no coat
cbuffer view : register(b0) { float4 ways[3]; float2 view_size; float near_plane; }  // to the right, up and forward, 1 of view depth
float2 OnScreen(float2 pixel) { return pixel / view_size * float2(2.f, -2.f) + float2(-1.f, 1.f); }
float3 Way(float2 at) { return ways[0].xyz * at.x + ways[1].xyz * at.y + ways[2].xyz; }
void Coat(uint id : SV_VertexID, out float4 position : SV_Position, out nointerpolation float3 normal : NORMAL) {
  const uint2 pixel = uint2((id / 3u) % uint(view_size.x), (id / 3u) / uint(view_size.x));
  const float4 coat = coats.Load(int3(pixel, 0));
  const float2 corners[3] = {float2(-0.3f, -0.3f), float2(0.3f, -0.3f), float2(0.f, 0.3f)};
  const float2 middle = OnScreen(float2(pixel) + 0.5f);
  const float2 corner = OnScreen(float2(pixel) + 0.5f + corners[id % 3u]);
  const float depth = ground_depth.Load(int3(pixel, 0));
  const float along = near_plane / (1.f - depth) * dot(coat.xyz, Way(middle)) / dot(coat.xyz, Way(corner));
  position = (coat.w == 0.f) ? float4(2.f, 2.f, 0.f, 1.f) : float4(corner, depth, 1.f) * along;
  normal = normalize(ground_normal.Load(int3(pixel, 0)).xyz * 2.f - 1.f) * coat.w;
}
)";
  for (const auto& [entry, shader] : {std::pair{"FullScreen", std::addressof(full_screen)}, std::pair{"Coat", std::addressof(coat)}}) {
    const auto code = Compile(VERTICES, "tests.cpp", entry, "vs_5_0");
    Need(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader->GetAddressOf())), entry);
  }
  Need(SUCCEEDED(device->CreatePixelShader(__borrowed_light.data(), __borrowed_light.size(), nullptr, search.GetAddressOf())), "the search");
}

// The frame's own pictures.
struct Frame {
  ComPtr<ID3D11Buffer> camera;
  Texture sun;
  Texture places;
  Texture visibility;  // t49: 1 - what of the sun arrives, below 0 more than all of it
  Texture tint;
  Texture ambient_rule;
  Texture occlusion;
  std::vector<float> occlusion_texels;
  Texture reflection;
  Texture map;  // the ground's colours from above
  Texture pass_occlusion;
  std::vector<float> pass_occlusion_texels;
  std::array<Texture, 2> torches;
  Texture bounce;
  Texture geometry;
  std::array<Texture, 2> directional;
  std::vector<Float4> reflection_texels;
  std::array<std::vector<Float4>, 2> torch_texels;
};

Frame MakeFrame(const Case& options) {
  std::mt19937 random(745);
  const auto uniform = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  const auto half = [&](float low, float high) { return packed::XMConvertFloatToHalf(uniform(low, high)); };
  constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  constexpr UINT WRITTEN = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  Frame frame;
  const auto registers = camera.Registers(options.view);
  frame.camera = Constants(registers.data(), sizeof(registers));
  std::vector<float> visibility;
  std::vector<std::array<uint8_t, 4>> tint;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    visibility.push_back(pixel % 11 == 0 ? 1.f : (pixel % 13 == 0 ? uniform(-0.5f, 0.f) : uniform(0.f, 1.f)));
    tint.push_back({static_cast<uint8_t>(random() % 256), static_cast<uint8_t>(random() % 256), static_cast<uint8_t>(random() % 256), 0});
    // The rays' mark on the pixel: a share, or 2 with the material in the light.
    const float mark = (options.reflection_material ? 2.f : (pixel % 3 == 0 ? 0.f : (options.reflection_whole ? 1.f : uniform(0.1f, 1.f))));
    frame.reflection_texels.push_back({uniform(0.f, 3.f), uniform(0.f, 2.f), uniform(0.f, 1.f), mark});
    for (size_t part = 0; part < frame.torches.size(); ++part) {
      // In their two parts (dlaa_bridge.h RT_DI_PARTS) each picture has every pixel; the shine alone is the standard model's, then the skin's.
      const bool own = !options.torches_shine || IsSkin(pixel) == (part == 1);
      frame.torch_texels[part].push_back(own ? Float4{uniform(0.f, 5.f), uniform(0.f, 2.f), uniform(0.f, 0.5f), 0.f} : Float4{});
    }
  }
  frame.visibility = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, visibility);
  frame.tint = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, tint);
  frame.ambient_rule = Picture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector{options.ambient_rule});
  frame.reflection = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, frame.reflection_texels);
  for (size_t part = 0; part < frame.torches.size(); ++part) frame.torches[part] = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, frame.torch_texels[part]);
  // The ambient occlusion covers the view with all of its texture.
  std::vector<float> occlusion;
  for (UINT texel = 0; texel < options.view[0] * options.view[1]; ++texel) {
    occlusion.push_back(0.55f + (0.4f * std::sin(static_cast<float>(texel % options.view[0]) * 0.05f) * std::cos(static_cast<float>(texel / options.view[0]) * 0.07f)));
  }
  frame.occlusion = Picture(options.view[0], options.view[1], DXGI_FORMAT_R32_FLOAT, occlusion);
  frame.occlusion_texels = std::move(occlusion);

  constexpr UINT MAP_SIDE = 64;
  std::vector<Float4> map;
  for (UINT texel = 0; texel < MAP_SIDE * MAP_SIDE; ++texel) {
    const float across = static_cast<float>(texel % MAP_SIDE) / MAP_SIDE;
    const float down = static_cast<float>(texel / MAP_SIDE) / MAP_SIDE;
    map.push_back((options.unpainted && across < 0.5f) ? Float4{1.f, 1.f, 1.f, 1.f} : Float4{0.2f + (0.6f * across), 0.7f - (0.5f * down), 0.1f + (0.4f * across * down), 1.f});
  }
  frame.map = Picture(MAP_SIDE, MAP_SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT, map);
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) frame.pass_occlusion_texels.push_back(static_cast<float>((pixel * 2654435761u) % 1000u) / 1000.f);
  frame.pass_occlusion = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, frame.pass_occlusion_texels);

  const UINT width = (WIDTH + options.bounce_scale - 1) / options.bounce_scale;
  const UINT height = (HEIGHT + options.bounce_scale - 1) / options.bounce_scale;
  const auto distance = [&](UINT x, UINT y) {
    const float view_depth = NEAR_PLANE / (1.f - (static_cast<float>(scene.depth[At(x, y)]) / 16777215.f));
    const float across = (((static_cast<float>(x) + 0.5f) / static_cast<float>(options.view[0]) * 2.f) - 1.f) / FOCAL[0];
    const float down = (((static_cast<float>(y) + 0.5f) / static_cast<float>(options.view[1]) * -2.f) + 1.f) / FOCAL[1];
    return std::sqrt((across * across) + (down * down) + 1.f) * view_depth;
  };
  // Resolved at the render pixels: minus the distance.
  const UINT bounce_width = (options.bounce_resolved ? WIDTH : width);
  const UINT bounce_height = (options.bounce_resolved ? HEIGHT : height);
  std::vector<Half4> bounce_texels;
  for (UINT texel = 0; texel < bounce_width * bounce_height; ++texel) {
    const UINT step = (options.bounce_resolved ? 1 : options.bounce_scale);
    const float away = distance(std::min((texel % bounce_width) * step, WIDTH - 1), std::min((texel / bounce_width) * step, HEIGHT - 1));
    bounce_texels.push_back({half(0.02f, 2.f), half(0.02f, 1.f), half(0.02f, 3.f), packed::XMConvertFloatToHalf(std::isfinite(away) ? (options.bounce_resolved ? -away : away) : 0.f)});
  }
  frame.bounce = Picture(bounce_width, bounce_height, DXGI_FORMAT_R16G16B16A16_FLOAT, bounce_texels);
  std::vector<std::array<uint32_t, 2>> geometry;
  std::vector<Half4> directions;
  std::vector<uint16_t> zonal;
  for (UINT texel = 0; texel < width * height; ++texel) {
    const size_t pixel = At(std::min((texel % width) * options.bounce_scale, WIDTH - 1), std::min((texel / width) * options.bounce_scale, HEIGHT - 1));
    geometry.push_back({std::bit_cast<uint32_t>(static_cast<float>(scene.depth[pixel]) / 16777215.f), static_cast<uint32_t>(random())});
    directions.push_back({half(-0.2f, 0.2f), half(-0.2f, 0.2f), half(-0.4f, 0.f), half(0.f, 0.3f)});
    zonal.push_back(half(-0.05f, 0.05f));
  }
  frame.geometry = Picture(width, height, DXGI_FORMAT_R32G32_UINT, geometry);
  frame.directional = {Picture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, directions), Picture(width, height, DXGI_FORMAT_R16_FLOAT, zonal)};

  // The sun texture and the places, from the add-on's own passes.
  frame.sun = Make(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, WRITTEN);
  frame.places = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, WRITTEN);
  const Texture faces = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT, WRITTEN);
  const auto run = [](std::span<const uint8_t> code, std::span<ID3D11Buffer* const> constants, ID3D11ShaderResourceView* view, std::span<ID3D11UnorderedAccessView* const> writes, UINT x, UINT y) {
    ComPtr<ID3D11ComputeShader> shader;
    Need(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "a pass of the add-on's");
    context->ClearState();
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
    context->CSSetShaderResources(0, 1, &view);
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
    context->Dispatch(x, y, 1);
    context->ClearState();
  };
  const auto lighting = Lighting({}, options.hdr);
  constexpr std::array<uint32_t, 8> SUN_PLACES = {1, 8, 0, 0, 4, 0, 0, 0};  // sun_direction's, the ambient cube's and sun_colour's first float
  const auto lighting_constants = Constants(lighting.data(), sizeof(lighting));
  const auto sun_places = Constants(SUN_PLACES.data(), sizeof(SUN_PLACES));
  run(__rt_sun, std::array{lighting_constants.Get(), sun_places.Get()}, nullptr, std::array{frame.sun.uav.Get()}, 1, 1);
  struct {
    std::array<float, 16> rows;
    Float4 eye;
    std::array<uint32_t, 4> size;
  } positions = {.rows = camera.ClipToEye(), .eye = {EYE[0], EYE[1], EYE[2], 1.f}, .size = {options.view[0], options.view[1], 0, 0}};
  const auto position_constants = Constants(&positions, sizeof(positions));
  run(__rt_positions_eye, std::array{position_constants.Get()}, scene.traced_depth.srv.Get(), std::array{frame.places.uav.Get(), frame.sun.uav.Get(), faces.uav.Get()}, (options.view[0] + 7) / 8, (options.view[1] + 7) / 8);
  return frame;
}

ComPtr<ID3D11SamplerState> Sampler(D3D11_FILTER filter) {
  const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                   .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Need(SUCCEEDED(device->CreateSamplerState(&desc, sampler.GetAddressOf())), "a sampler");
  return sampler;
}

void SetView(const std::array<UINT, 2>& view) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view[0]), .Height = static_cast<float>(view[1]), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

// The game's sun draw, or its reflection pass's, with what the add-on binds for it; its bindings stay.
void BindSunDraw(const Case& options, const Frame& frame, const SunShader& shader, const Sunlight& sunlight, ID3D11ShaderResourceView* cube, ID3D11ShaderResourceView* occlusion) {
  context->ClearState();
  SetView(options.view);
  const auto lighting = Lighting(sunlight, options.hdr);
  D3D11_SHADER_DESC desc = {};
  shader.reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    shader.reflection->GetResourceBindingDesc(index, &bind);
    const std::string_view name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC buffer = {};
      shader.reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer);
      std::vector<uint8_t> none((buffer.Size + 15u) & ~15u);  // no cascade of the game's shadow, no shroud, no overlay
      if (name == "parameters" && shader.row.shader_hash == reflection_shader.row.shader_hash) {
        // The whole view is nearer than the depths its march fades out at, so there is none; where a place lies on the map; the whole size.
        constexpr std::array<Float4, 6> PASS = {{{}, {}, {0.f, 9.f, 10.f, 0.f}, {}, {0.45f, 0.55f, 120.f, 140.f}, {1.f, 0.f, 0.f, 0.f}}};
        Need(none.size() >= sizeof(PASS), "the reflection pass's parameters");
        std::memcpy(none.data(), PASS.data(), sizeof(PASS));
      }
      const auto constants = (name == "camera_VS_PS" ? frame.camera : (name == "lighting_VS_PS" ? Constants(lighting.data(), sizeof(lighting)) : Constants(none.data(), none.size())));
      context->PSSetConstantBuffers(bind.BindPoint, 1, constants.GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      const bool compares = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
      const bool smooth = (name == "s_ssao" || name == "s_environment" || name == "s_terrain");
      context->PSSetSamplers(bind.BindPoint, 1, Sampler(compares ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : (smooth ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT)).GetAddressOf());
    } else {
      const std::map<std::string_view, ID3D11ShaderResourceView*> views = {
          {"gbuffer_channel_1_sampler", scene.gbuffer[0].srv.Get()}, {"gbuffer_channel_2_sampler", scene.gbuffer[1].srv.Get()}, {"gbuffer_channel_3_sampler", scene.gbuffer[2].srv.Get()},
          {"gbuffer_channel_4_sampler", scene.depth_view.Get()}, {"s_ssao", occlusion}, {"s_environment", cube}, {"s_terrain", frame.map.srv.Get()},
          {"t_depth_stencil_int", scene.stencil_view.Get()}};
      if (const auto view = views.find(name); view != views.end()) context->PSSetShaderResources(bind.BindPoint, 1, &view->second);
    }
  }
  if (shader.row.shader_hash == reflection_shader.row.shader_hash && options.pass_occlusion) {
    context->PSSetShaderResources(46, 1, frame.pass_occlusion.srv.GetAddressOf());
  }
  const bool ours_reflects = options.filtered_sky && shader.row.shader_hash == reflection_shader.row.shader_hash;
  if (ours_reflects) {
    namespace nvidia = twattila::ssr_nvidia::internal;
    constexpr std::array<uint32_t, 4> FLAGS = {0, 0, 1, 0};  // ssr_nvidia.hpp OnReflectionDraw's
    context->PSSetConstantBuffers(nvidia::FLAGS_SLOT, 1, Constants(FLAGS.data(), sizeof(FLAGS)).GetAddressOf());
    context->PSSetShaderResources(nvidia::SKY_SLOT, 1, scene.filtered_sky.GetAddressOf());
    context->PSSetSamplers(nvidia::CHAIN_SAMPLER_SLOT, 1, Sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR).GetAddressOf());
  }
  const std::array<ID3D11ShaderResourceView*, 3> ours = {frame.visibility.srv.Get(), (options.tint ? frame.tint.srv.Get() : nullptr), frame.ambient_rule.srv.Get()};
  context->PSSetShaderResources(twattila::screen_space_shadows::internal::MASK_SLOT, static_cast<UINT>(ours.size()), ours.data());
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader((ours_reflects ? our_reflection_shader : shader.pixel).Get(), nullptr, 0);
}

std::vector<Float4> DrawSun(const Case& options, const Frame& frame, const SunShader& shader, const Sunlight& sunlight, ID3D11ShaderResourceView* cube, ID3D11ShaderResourceView* occlusion) {
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  BindSunDraw(options, frame, shader, sunlight, cube, occlusion);
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read<Float4>(target.texture.Get());
}

// NVIDIA's strength of what each pixel reflects.
std::vector<Float4> DrawNvidiaStrength(const Case& options) {
  std::vector<float> cosines(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const auto way = camera.Way(options.view, x + 0.5, y + 0.5);
      const auto normal = KeptNormal(At(x, y));
      cosines[At(x, y)] = static_cast<float>(-Dot(way, normal) / std::sqrt(Dot(way, way) * Dot(normal, normal)));
    }
  }
  const Texture cosine = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, cosines);
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  context->ClearState();
  SetView({WIDTH, HEIGHT});
  const std::array<ID3D11ShaderResourceView*, 4> views = {scene.gbuffer[0].srv.Get(), scene.gbuffer[1].srv.Get(), scene.gbuffer[2].srv.Get(), cosine.srv.Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetShaderResources(54, 1, scene.shine_table.srv.GetAddressOf());  // ssr_nvidia.hlsli t_shine_table
  context->PSSetSamplers(0, 1, Sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR).GetAddressOf());
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(nvidia_strength.Get(), nullptr, 0);
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read<Float4>(target.texture.Get());
}

// The module's state behind a trace of this frame (light_bounce.hpp BounceOfFrame).
void SetBounce(const Case& options, const Frame& frame) {
  auto& runtime = bounce::internal::runtime;
  runtime.objects = {};
  runtime.denoise = false;
  ++runtime.frame;
  auto& objects = runtime.objects;
  objects.bounce_scale = options.bounce_scale;
  objects.light_desc = {.Width = WIDTH, .Height = HEIGHT, .SampleDesc = {.Count = 1}};
  objects.history[objects.history_index].srv = frame.bounce.srv;
  if (options.bounce_resolved) objects.resolved_bounce = frame.bounce.srv;
  objects.traced_rays = true;
  objects.sh_traced = options.directional;
  objects.prepared_geometry.srv = frame.geometry.srv;
  objects.history_sh[objects.history_index].direction.srv = frame.directional[0].srv;
  objects.history_sh[objects.history_index].zonal.srv = frame.directional[1].srv;
  objects.traced_frame = (options.bounce ? runtime.frame : runtime.frame - 1);
  objects.previous_camera = frame.camera;
  const LightBounceConstants constants = {
      .strength = 0.7f,
      .scale = static_cast<float>(options.bounce_scale),
      .region_width = static_cast<float>((options.view[0] + options.bounce_scale - 1) / options.bounce_scale),
      .region_height = static_cast<float>((options.view[1] + options.bounce_scale - 1) / options.bounce_scale),
      .level0_width = static_cast<float>((WIDTH + options.bounce_scale - 1) / options.bounce_scale),
      .texel_centre = (options.bounce_resolved ? -0.5f : 0.f) * static_cast<float>(options.bounce_scale),
      .directional = (options.directional ? 1.f : 0.f),
      .transport = 0.5f,
      .units_per_metre = 1.f,
  };
  objects.constants = Constants(&constants, sizeof(constants));
  twattila::dlaa_bridge::bridge.nrd_bounce = true;
  twattila::dlaa_bridge::bridge.reconstructing = false;
}

// The bounce as the composite lays it into the game's light, from black.
std::vector<Float4> CompositeBounce(const Case& options, const Frame& frame) {
  std::vector<Float4> none(size_t{WIDTH} * HEIGHT);
  if (!options.bounce) return none;
  const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, none.data(), sizeof(Float4));
  const std::span<const uint8_t> code = (options.directional ? (options.bounce_scale == 1 ? __light_bounce_composite_sh_direct : __light_bounce_composite_sh) : (options.bounce_scale == 1 ? __light_bounce_composite_direct : __light_bounce_composite));
  ComPtr<ID3D11ComputeShader> shader;
  Need(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "the composite");
  struct Entry {
    uint32_t read_mask = 3;
    uint32_t function = D3D11_COMPARISON_EQUAL;
    uint32_t reference = 0;
    float diffuse_rule = 0.f;
  };
  struct {
    std::array<Entry, 8> entries = {{{.reference = STANDARD}, {.reference = SKIN, .diffuse_rule = 1.f}}};
    uint32_t count = 2;
    std::array<uint32_t, 2> view = {};
    uint32_t overlays = 0;
  } run = {.view = options.view};
  const auto run_constants = Constants(&run, sizeof(run));
  Need(twattila::material_id::Write(context.Get(), device.Get(), scene.depth_view.Get(), options.view), "the stencil's plane");
  context->ClearState();
  const std::array<ID3D11ShaderResourceView*, 8> views = {twattila::material_id::View(), frame.bounce.srv.Get(), scene.gbuffer[0].srv.Get(), scene.gbuffer[1].srv.Get(), scene.gbuffer[2].srv.Get(), scene.depth_view.Get(), nullptr, frame.geometry.srv.Get()};
  const std::array<ID3D11ShaderResourceView*, 2> directional = {frame.directional[0].srv.Get(), frame.directional[1].srv.Get()};
  const std::array<ID3D11Buffer*, 4> constants = {frame.camera.Get(), frame.camera.Get(), bounce::internal::runtime.objects.constants.Get(), run_constants.Get()};  // b10 to b13
  context->CSSetShaderResources(40, static_cast<UINT>(views.size()), views.data());
  context->CSSetShaderResources(56, static_cast<UINT>(directional.size()), directional.data());
  context->CSSetConstantBuffers(10, static_cast<UINT>(constants.size()), constants.data());
  context->CSSetUnorderedAccessViews(0, 1, light.uav.GetAddressOf(), nullptr);
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->Dispatch((options.view[0] + 7) / 8, (options.view[1] + 7) / 8, 1);
  context->ClearState();
  return Read<Float4>(light.texture.Get());
}

// The torches' matte light, without the ground's colour, and their shine.
std::array<double, 2> TorchParts(const Case& options, const Frame& frame, size_t pixel, size_t part) {
  const std::array<double, 2> texels = {frame.torch_texels[0][pixel][part], frame.torch_texels[1][pixel][part]};
  return (options.torches_shine ? std::array{0., texels[0] + texels[1]} : texels);
}

// The light the picture holds of the ground, and of it what stands in the shine where the surface has no specular colour (B4).
struct Truth {
  std::vector<std::array<double, 3>> light;
  std::vector<std::array<double, 3>> plain_shine;
  std::vector<bool> near_mirror;  // B1's highlight
  std::vector<double> mirrored_up;  // the mirrored way's part toward the sky
};
Truth MakeTruth(const Case& options, const Frame& frame) {
  Truth truth;
  const Texture open = Picture(1, 1, DXGI_FORMAT_R32_FLOAT, std::vector{1.f});
  ID3D11ShaderResourceView* const cube = scene.cubes[options.own_environment ? 1 : 0].Get();
  const Sunlight whole = {.environment = !options.reflection_pass};
  const Sunlight dark = {.colour = {}, .ambient = 0.f, .environment = true};
  const std::array sums = {DrawSun(options, frame, SunShaderOf(options, false), whole, scene.cubes[0].Get(), frame.occlusion.srv.Get()), DrawSun(options, frame, SunShaderOf(options, true), whole, scene.cubes[0].Get(), frame.occlusion.srv.Get())};
  // The game's environment as its reflection pass reads it, then how much of one the surface reflects, without the ambient occlusion and with it.
  const auto environment = DrawSun(options, frame, reflection_shader, whole, cube, open.srv.Get());
  const auto factor = DrawSun(options, frame, SunShaderOf(options, false), dark, scene.white_cube.Get(), open.srv.Get());
  const auto shaded_factor = DrawSun(options, frame, SunShaderOf(options, false), dark, scene.white_cube.Get(), frame.occlusion.srv.Get());
  const auto strength = (options.nvidia_shine ? DrawNvidiaStrength(options) : std::vector<Float4>{});
  const auto added = CompositeBounce(options, frame);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const size_t pixel = At(x, y);
      const bool skin = IsSkin(pixel);
      std::array<double, 3> light = {};
      std::array<double, 3> plain_shine = {};
      const float mark = (options.reflection ? frame.reflection_texels[pixel][3] : 0.f);
      const double gloss = Channel(0, pixel, 3);
      const double lobe_roughness = 1. - (gloss <= 0.0031308 ? 12.92 * gloss : (1.055 * std::pow(gloss, 1. / 2.4)) - 0.055);
      const bool traced_here = options.reflection && (options.reflection_whole ? mark > 0.5f : (options.reflection_lobe ? lobe_roughness : 1. - gloss) <= 0.75);
      const double share = (traced_here ? std::min(double{mark}, 1.) : 0.);
      const double pass_open = 1. - (OCCLUSION_STRENGTH * (1. - frame.pass_occlusion_texels[pixel]));
      for (size_t part = 0; part < 3; ++part) {
        light[part] = double{sums[skin ? 1 : 0][pixel][part]} + added[pixel][part];
        if (options.torches) {
          const auto [matte, shine] = TorchParts(options, frame, pixel, part);
          light[part] += (Colour(pixel, part) * matte) + shine;
          plain_shine[part] += shine;
        }
        if (!skin && mark > 1.75f) {
          light[part] += frame.reflection_texels[pixel][part];
          plain_shine[part] += frame.reflection_texels[pixel][part];
        } else if (!skin && options.reflection_pass) {
          const double of_sky = options.nvidia_shine ? double{strength[pixel][part]} * frame.occlusion_texels[(size_t{y} * options.view[0]) + x]
                                : (options.pass_occlusion ? pass_open * factor[pixel][part] : double{(traced_here ? factor : shaded_factor)[pixel][part]});
          light[part] += ((1. - share) * environment[pixel][part] * of_sky) + (share * frame.reflection_texels[pixel][part] * factor[pixel][part]);
        }
      }
      truth.light.push_back(light);
      truth.plain_shine.push_back(plain_shine);

      const auto way = camera.Way(options.view, x + 0.5, y + 0.5);
      const auto normal = KeptNormal(pixel);
      const double facing = Dot(way, normal) / Dot(normal, normal);
      double toward_sun = 0.;
      for (size_t axis = 0; axis < 3; ++axis) toward_sun -= (way[axis] - (2. * facing * normal[axis])) * whole.direction[axis];
      truth.mirrored_up.push_back((way[1] - (2. * facing * normal[1])) / std::sqrt(Dot(way, way)));
      truth.near_mirror.push_back(toward_sun / std::sqrt(Dot(way, way)) > std::cos(1.5 * std::numbers::pi / 180.));
    }
  }
  return truth;
}

// What the add-on would tell the module of the frame (addon.cpp).
ground::Frame handed;
size_t host_calls = 0;
ground::Frame Hand() {
  ++host_calls;
  return handed;
}

ground::Frame HandedOf(const Case& options, const Frame& frame) {
  return {
      .sun_from_rays = true,
      .view_size = options.view,
      .clip_to_eye = camera.ClipToEye(),
      .places = frame.places.srv.Get(),
      .faces = (options.faces ? scene.face_picture.srv.Get() : nullptr),
      .sun = frame.sun.srv.Get(),
      .bounce = bounce::BounceOfFrame(),
      .reflection = (options.reflection ? frame.reflection.srv.Get() : nullptr),
      .reflection_whole = options.reflection && options.reflection_whole,
      .reflection_lobe = options.reflection_lobe,
      .reflection_occlusion = (options.pass_occlusion ? OCCLUSION_STRENGTH : 1.f),
      .eye = EYE,
      .ray_reconstruction = options.ray_reconstruction,
      .torches = (options.torches ? std::array{frame.torches[0].srv.Get(), frame.torches[1].srv.Get()} : std::array<ID3D11ShaderResourceView*, 2>{}),
      .torches_shine = options.torches_shine,
  };
}

struct Fault {
  const char* name;
  size_t frame;
  int bar;
  std::string_view from = {};  // of the shader's text
  std::string_view to = {};
  std::function<void()> wire = {};  // what the module is handed, or keeps of the sun draw
};

struct Bars {
  std::array<size_t, 8> broken = {};  // values outside each bar
  std::array<std::string, 8> first = {};
  size_t lent = 0;
  size_t white = 0;
  size_t turned = 0;
  size_t unsure = 0;  // of B5's sides
  double worst = 0.;  // B1, in steps
  void Break(int bar, const std::string& what) {
    if (broken[bar]++ == 0) first[bar] = what;
  }
};

// The game's state at a half see-through draw: it draws into the light with the depth as its target, and its last dispatch is still bound.
struct GameState {
  Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
  Texture view = Make(4, 4, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  Texture write = Make(4, 4, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11Buffer> constants = Constants(std::array<float, 4>{}.data(), 16);
  ComPtr<ID3D11SamplerState> sampler = Sampler(D3D11_FILTER_ANISOTROPIC);
  ComPtr<ID3D11Predicate> predicate;

  GameState() {
    // A predicate of an occlusion query nothing passed: it skips.
    constexpr D3D11_QUERY_DESC QUERY = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
    Need(SUCCEEDED(device->CreatePredicate(&QUERY, predicate.GetAddressOf())), "a predicate");
    context->Begin(predicate.Get());
    context->End(predicate.Get());
  }
  void Bind(const std::array<UINT, 2>& size) const {
    context->ClearState();
    SetView(size);
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), scene.depth_target.Get());
    for (UINT slot = 0; slot < ground::internal::VIEW_SLOTS; ++slot) context->CSSetShaderResources(slot, 1, view.srv.GetAddressOf());
    for (UINT slot = 0; slot < 14; ++slot) context->CSSetConstantBuffers(slot, 1, constants.GetAddressOf());
    for (UINT slot = 0; slot < 4; ++slot) context->CSSetUnorderedAccessViews(slot, 1, write.uav.GetAddressOf(), nullptr);
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->SetPredication(predicate.Get(), FALSE);
  }
  bool Stands() const {
    bool stands = true;
    for (UINT slot = 0; slot < ground::internal::VIEW_SLOTS; ++slot) {
      ComPtr<ID3D11ShaderResourceView> bound;
      context->CSGetShaderResources(slot, 1, bound.GetAddressOf());
      stands = stands && bound == view.srv;
    }
    for (UINT slot = 0; slot < 14; ++slot) {
      ComPtr<ID3D11Buffer> bound;
      context->CSGetConstantBuffers(slot, 1, bound.GetAddressOf());
      stands = stands && bound == constants;
    }
    // One view at four slots: D3D11 keeps it at the last.
    std::array<ID3D11UnorderedAccessView*, 4> writes = {};
    context->CSGetUnorderedAccessViews(0, 4, writes.data());
    stands = stands && writes[3] == write.uav.Get();
    for (auto* bound : writes) {
      if (bound != nullptr) bound->Release();
    }
    ComPtr<ID3D11SamplerState> bound_sampler;
    ComPtr<ID3D11ComputeShader> bound_shader;
    ComPtr<ID3D11RenderTargetView> bound_target;
    ComPtr<ID3D11DepthStencilView> bound_depth;
    ComPtr<ID3D11Predicate> bound_predicate;
    BOOL value = TRUE;
    context->CSGetSamplers(0, 1, bound_sampler.GetAddressOf());
    context->CSGetShader(bound_shader.GetAddressOf(), nullptr, nullptr);
    context->OMGetRenderTargets(1, bound_target.GetAddressOf(), bound_depth.GetAddressOf());
    context->GetPredication(bound_predicate.GetAddressOf(), &value);
    return stands && bound_sampler == sampler && !bound_shader && bound_target == target.rtv && bound_depth == scene.depth_target && bound_predicate == predicate && value == FALSE;
  }
};

// One frame through the module: the ground's sun draw, then what a half see-through draw gets.
ground::Loan Borrow(const Case& options, const Frame& frame, const Fault& fault, Bars* bars) {
  static const GameState game;
  ground::OnPresent();
  twattila::material_id::Update();
  BindSunDraw(options, frame, SunShaderOf(options, false), {.environment = !options.reflection_pass}, scene.cubes[0].Get(), frame.occlusion.srv.Get());
  context->SetPredication(game.predicate.Get(), FALSE);
  ground::internal::KeepGround(context.Get(), SunShaderOf(options, false).row);
  if (options.reflection_pass) {
    BindSunDraw(options, frame, reflection_shader, {}, scene.cubes[options.own_environment ? 1 : 0].Get(), frame.occlusion.srv.Get());
    context->SetPredication(game.predicate.Get(), FALSE);
    auto& nvidia = twattila::ssr_nvidia::internal::runtime;  // as its OnReflectionDraw leaves it for the draw
    nvidia.drawing = options.filtered_sky;
    nvidia.sky_view = scene.filtered_sky;
    nvidia.nvidia_shine = options.nvidia_shine;
    nvidia.objects.shine_table.view = scene.shine_table.srv;  // stays from one use of the row to the next
    ground::OnGroundLight(context.Get());
    nvidia.drawing = false;
  }
  context->SetPredication(nullptr, FALSE);
  handed = HandedOf(options, frame);
  if (fault.wire) fault.wire();
  if (!fault.from.empty()) {
    context->ClearState();
    Need(ground::internal::Prepare(context.Get(), handed), "the pass's objects");
    for (const bool direct : {false, true}) {
      const auto code = PlantedShader(fault.from, fault.to, direct);
      auto& shader = (direct ? ground::internal::objects.shader_direct : ground::internal::objects.shader);
      Need(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.ReleaseAndGetAddressOf())), "a planted fault");
    }
  }
  game.Bind(options.view);
  const ground::Loan loan = ground::Lend(context.Get());
  if (!game.Stands()) bars->Break(6, "a binding of the game's is not back");
  context->SetPredication(nullptr, FALSE);
  context->ClearState();
  return loan;
}

// The pixel gets a coat: it has light to lend, and its triangle is known.
bool Coated(const Case& options, size_t pixel) { return Lends(pixel) && options.faces && scene.faces[pixel] < FACE_MARKS; }

// The search at each lit pixel's own place on the ground: its two answers.
std::array<std::vector<Float4>, 2> DrawCoat(const Case& options, const ground::Loan& loan) {
  std::array<Texture, 2> targets;
  std::ranges::generate(targets, [] { return Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET); });
  context->ClearState();
  SetView(options.view);
  constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  Need(SUCCEEDED(device->CreateRasterizerState(&RASTERIZER, rasterizer.GetAddressOf())), "a rasterizer");
  context->RSSetState(rasterizer.Get());
  std::vector<Float4> coats;
  for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
    const Float3& side = scene.sides[pixel];
    coats.push_back({side[0], side[1], side[2], (Coated(options, pixel) ? (pixel % 7 < 3 ? -1.f : 1.f) : 0.f)});
  }
  const Texture coat_picture = Picture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, coats);
  std::array<Float4, 4> view = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    view[0][axis] = camera.ways[0][axis] / FOCAL[0];
    view[1][axis] = camera.ways[1][axis] / FOCAL[1];
    view[2][axis] = camera.ways[2][axis];
  }
  view[3] = {static_cast<float>(options.view[0]), static_cast<float>(options.view[1]), NEAR_PLANE, 0.f};
  const std::array<ID3D11ShaderResourceView*, 3> of_ground = {scene.depth_view.Get(), scene.gbuffer[0].srv.Get(), coat_picture.srv.Get()};
  const std::array<ID3D11RenderTargetView*, 2> bound = {targets[0].rtv.Get(), targets[1].rtv.Get()};
  context->VSSetConstantBuffers(0, 1, Constants(view.data(), sizeof(view)).GetAddressOf());
  context->VSSetShaderResources(0, static_cast<UINT>(of_ground.size()), of_ground.data());
  context->VSSetShader(coat.Get(), nullptr, 0);
  context->PSSetShaderResources(borrowed::VIEWS_SLOT, static_cast<UINT>(loan.views.size()), loan.views.data());
  context->PSSetConstantBuffers(borrowed::CONSTANTS_SLOT, 1, &loan.constants);
  context->PSSetShader(search.Get(), nullptr, 0);
  context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
  context->Draw(options.view[0] * options.view[1] * 3, 0);
  context->ClearState();
  return {Read<Float4>(targets[0].texture.Get()), Read<Float4>(targets[1].texture.Get())};
}

bool IsLent(const ground::Loan& loan) { return loan.constants != nullptr && std::ranges::count(std::span(loan.views).first(borrowed::GROUND_VIEWS), nullptr) == 0; }

Bars Judge(const Case& options, const Frame& frame, const Truth& truth, const Fault& fault) {
  Bars bars;
  // B4: what is lent of the same ground without its torches.
  std::array<std::vector<Half4>, 2> unlit;
  if (options.torches) {
    Case dark = options;
    dark.torches = false;
    if (const ground::Loan loan = Borrow(dark, frame, fault, &bars); IsLent(loan)) unlit = {Read<Half4>(loan.views[2]), Read<Half4>(loan.views[3])};
  }
  const ground::Loan loan = Borrow(options, frame, fault, &bars);
  if (!IsLent(loan)) {
    for (const int bar : {1, 2, 3, 4, 5}) bars.Break(bar, "nothing was lent");
    return bars;
  }
  const auto depth = Read<float>(loan.views[0]);
  const auto normal = Read<std::array<int8_t, 4>>(loan.views[1]);
  const auto diffuse = Read<Half4>(loan.views[2]);
  const auto shine = Read<Half4>(loan.views[3]);
  const auto coats = DrawCoat(options, loan);
  D3D11_TEXTURE2D_DESC lent_desc = {};
  {
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    loan.views[0]->GetResource(resource.GetAddressOf());
    Need(SUCCEEDED(resource.As(&texture)), "the lent depth");
    texture->GetDesc(&lent_desc);
  }
  for (UINT y = 0; y < options.view[1]; ++y) {
    for (UINT x = 0; x < options.view[0]; ++x) {
      const size_t pixel = At(x, y);
      const size_t at = (size_t{y} * lent_desc.Width) + x;
      const std::string where = std::format("pixel {}, {} (stencil {:#x})", x, y, scene.stencil[pixel]);
      const bool lends = Lends(pixel);
      if ((Unpacked(diffuse[at][3]) == 1.f) != lends) bars.Break(3, where + (lends ? " lends nothing" : " lends light"));
      const auto kept = KeptNormal(pixel);
      const Side side = (lends ? SideOf(options, x, y) : Side{});
      const bool turned = lends && Dot(side.way, kept) < 0.;
      const double length = std::sqrt(Dot(kept, kept)) * (turned ? -1. : 1.);
      bars.turned += (turned ? 1 : 0);
      bars.unsure += (side.sure ? 0 : 1);
      for (size_t axis = 0; axis < 3; ++axis) {
        if (side.sure && std::abs((kept[axis] / length) - (normal[at][axis] / 127.)) > 1. / 127.) bars.Break(5, where + (turned ? " has a normal that is not turned" : " has another normal"));
      }
      if (depth[at] != static_cast<float>(scene.depth[pixel]) / 16777215.f) bars.Break(5, std::format("{} has the depth {:.9f}, not {:.9f}", where, depth[at], scene.depth[pixel] / 16777215.));
      if (!lends) {
        if ((diffuse[at][0] | diffuse[at][1] | diffuse[at][2] | shine[at][0] | shine[at][1] | shine[at][2]) != 0) bars.Break(3, where + " holds light");
        continue;
      }
      ++bars.lent;
      const bool white = std::ranges::all_of(std::array{0, 1, 2}, [&](size_t part) { return Colour(pixel, part) == 1.; }) && Channel(1, pixel, 3) == 0. && (IsSkin(pixel) ? scene.channels[2][pixel][0] == 0 : true);
      bars.white += white ? 1 : 0;
      const bool coated = Coated(options, pixel);
      if (coated && coats[0][pixel][3] != 1.f) bars.Break(2, where + ": the coat finds nothing");
      for (size_t part = 0; part < 3; ++part) {
        const double matte = Unpacked(diffuse[at][part]);
        const double shining = Unpacked(shine[at][part]);
        const double light = truth.light[pixel][part];
        const double allowed = (3. * HalfStep(light)) + (truth.near_mirror[pixel] ? 0.01 * light : 0.);
        const double off = std::abs((Colour(pixel, part) * matte) + shining - light);
        if (!(off <= allowed)) bars.Break(1, std::format("{} channel {}: {:.6f} x {:.6f} + {:.6f}, the ground has {:.6f}", where, part, Colour(pixel, part), matte, shining, light));
        if (!truth.near_mirror[pixel]) bars.worst = std::max(bars.worst, off / HalfStep(light));
        if (coated && (coats[0][pixel][part] != static_cast<float>(matte) || coats[1][pixel][part] != static_cast<float>(shining))) bars.Break(2, where + ": the coat has another pixel's light");
        const double coat_light = double{coats[0][pixel][part]} + coats[1][pixel][part];
        if (coated && white && !(std::abs(coat_light - light) <= allowed)) bars.Break(2, std::format("{} channel {}: a white coat has {:.6f}, the white ground {:.6f}", where, part, coat_light, light));
        const bool plain = (IsSkin(pixel) ? (scene.channels[1][pixel][3] == 0 && scene.channels[2][pixel][0] == 0) : (scene.channels[2][pixel][0] | scene.channels[2][pixel][1] | scene.channels[2][pixel][2]) == 0);
        const double expected = truth.plain_shine[pixel][part];
        if (plain && !(std::abs(shining - expected) <= HalfStep(expected))) bars.Break(4, std::format("{} channel {}: no specular colour, its shine is {:.6f}, not {:.6f}", where, part, shining, expected));
        if (unlit[0].empty()) continue;
        const auto torch = TorchParts(options, frame, pixel, part);
        const std::array<double, 2> lit = {matte, shining};
        for (size_t picture = 0; picture < unlit.size(); ++picture) {
          const double added = lit[picture] - Unpacked(unlit[picture][at][part]);
          if (!(std::abs(added - torch[picture]) <= 2. * HalfStep(lit[picture]))) bars.Break(4, std::format("{} channel {}: the torches add {:.6f} to its {}, not {:.6f}", where, part, added, (picture == 0 ? "diffuse light" : "shine"), torch[picture]));
        }
      }
    }
  }
  if (bars.lent < 1000 || bars.white < 100) bars.Break(3, std::format("only {} pixels lend, {} of them white", bars.lent, bars.white));
  if (bars.turned * 10 < bars.lent || bars.unsure * 10 > bars.lent) bars.Break(5, std::format("of {} pixels that lend only {} are turned, and of {} the side is not sure", bars.lent, bars.turned, bars.unsure));
  return bars;
}

// B7: when nothing is lent, and how often the pass runs.
size_t JudgeAsks(const Case& options, const Frame& frame, const Truth& truth) {
  size_t broken = 0;
  const auto expect = [&](bool holds, const char* what) {
    if (holds) return;
    ++broken;
    std::printf("FAIL B7: %s\n", what);
  };
  const auto kept = [&](const bounce::SunDraw& row) {
    ground::OnPresent();
    twattila::material_id::Update();
    BindSunDraw(options, frame, sun_shaders[0], {}, scene.cubes[0].Get(), frame.occlusion.srv.Get());
    ground::internal::KeepGround(context.Get(), row);
    context->ClearState();
  };
  const bounce::SunDraw row = sun_shaders[0].row;
  handed = HandedOf(options, frame);
  ground::OnPresent();
  expect(!IsLent(ground::Lend(context.Get())), "light was lent before the ground's sun draw");
  auto mirror = row;
  mirror.mirror_view = true;
  kept(mirror);
  expect(!IsLent(ground::Lend(context.Get())), "light was lent from a mirror's view");
  {
    ground::OnPresent();
    const D3D11_TEXTURE2D_DESC four = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Need(SUCCEEDED(device->CreateTexture2D(&four, nullptr, texture.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())), "a texture with samples");
    BindSunDraw(options, frame, sun_shaders[0], {}, scene.cubes[0].Get(), frame.occlusion.srv.Get());
    context->PSSetShaderResources(0, 1, view.GetAddressOf());
    ground::internal::KeepGround(context.Get(), row);
    expect(!IsLent(ground::Lend(context.Get())), "light was lent under the game's MSAA");
  }
  const std::array<std::pair<const char*, std::function<void()>>, 5> missing = {{
      {"light was lent under the game's own shadow", [] { handed.sun_from_rays = false; }},
      {"light was lent without the places", [] { handed.places = nullptr; }},
      {"light was lent without the sun", [] { handed.sun = nullptr; }},
      {"light was lent without the sun's visibility", [] { ground::internal::ground.sun[0].Reset(); }},
      {"light was lent without a camera", [] { handed.clip_to_eye = {}; }},
  }};
  for (const auto& [what, take] : missing) {
    kept(row);
    handed = HandedOf(options, frame);
    take();
    expect(!IsLent(ground::Lend(context.Get())), what);
  }
  {
    kept(row);
    handed = HandedOf(options, frame);
    const auto early = Read<Half4>(ground::Lend(context.Get()).views[3]);
    BindSunDraw(options, frame, reflection_shader, {}, scene.cubes[0].Get(), frame.occlusion.srv.Get());
    ground::OnGroundLight(context.Get());
    context->ClearState();
    const auto whole = Read<Half4>(ground::Lend(context.Get()).views[3]);
    size_t other_above = 0;
    size_t other_below = 0;
    for (UINT y = 0; y < options.view[1]; ++y) {
      for (UINT x = 0; x < options.view[0]; ++x) {
        const size_t at = (size_t{y} * options.view[0]) + x;
        const double up = truth.mirrored_up[At(x, y)];
        const size_t other = (early[at] != whole[at] ? 1 : 0);
        other_above += (up > 1e-3 ? other : 0);
        other_below += (up < -1e-3 ? other : 0);
      }
    }
    expect(other_above == 0 && other_below > 100, "before the reflection pass the ground does not mirror the sun draw's cube above the horizon alone");
  }
  {
    kept(row);
    handed = HandedOf(options, frame);
    handed.ray_reconstruction = false;
    const auto loan = ground::Lend(context.Get());
    expect(IsLent(loan) && loan.views[borrowed::GROUND_VIEWS] != nullptr && loan.size == options.view, "the search's noise or the view's size is not lent");
  }
  kept(row);
  handed = HandedOf(options, frame);
  host_calls = 0;
  const auto first = ground::Lend(context.Get());
  handed.places = nullptr;
  const auto second = ground::Lend(context.Get());
  expect(IsLent(first) && first.views == second.views && first.constants == second.constants && host_calls == 1, "a second ask ran another pass, or got another answer");
  ground::OnPresent();
  expect(!ground::internal::ground.gbuffer[0] && !ground::internal::ground.sun[0] && !ground::internal::ground.ambient[0] && !ground::internal::ground.lighting && !ground::internal::reflection_pass.environment[0], "a present keeps something of the game's");
  expect(!IsLent(ground::Lend(context.Get())), "the frame after lent the last one's light");
  return broken;
}

std::vector<Fault> Faults() {
  using ground::internal::ground;
  return {
      {.name = "the ground's colour left in the diffuse light", .frame = 0, .bar = 1, .from = "matte.channel_2.rgb = 1.f;", .to = ""},
      {.name = "the reflectance not divided out", .frame = 0, .bar = 1, .from = "/ (1.f - reflectance) * visibility", .to = "* visibility"},
      {.name = "the sun's visibility left out", .frame = 0, .bar = 1, .from = "(1.f - sun_occlusion.Load(pixel)) * ", .to = ""},
      {.name = "the sun's tint left out", .frame = 0, .bar = 1, .from = " * (1.f - sun_tint.Load(pixel).rgb)", .to = ""},
      {.name = "the sun from the other side", .frame = 0, .bar = 1, .from = "= -sun.Load(int3(0, 0, 0)).xyz", .to = "= sun.Load(int3(0, 0, 0)).xyz"},
      {.name = "the game's ambient light beside the bounce", .frame = 0, .bar = 1, .from = "((1.f - rule.x) * ", .to = "("},
      {.name = "the occlusion without its many bounces", .frame = 4, .bar = 1, .from = "rule.y > 0.f", .to = "rule.y > 9.f"},
      {.name = "the skin's occlusion without its many bounces", .frame = 4, .bar = 1, .from = "bounces = !skin || (ground_flags & GROUND_PLAIN_SKIN) == 0u", .to = "bounces = !skin"},
      {.name = "the skin's colour squared in them", .frame = 4, .bar = 1, .from = "colour = skin ? BounceLoad(gbuffer_colour, pixel.xy).rgb : BounceDiffuseAlbedo(pixel.xy)", .to = "colour = BounceDiffuseAlbedo(pixel.xy)"},
      {.name = "the skin's own share of the ambient light left out", .frame = 5, .bar = 1, .from = "(skin ? sun.Load(int3(5, 0, 0)).w : 1.f)", .to = "1.f"},
      {.name = "the skin's sheen left out", .frame = 5, .bar = 1, .from = "occlusion * 1.5f", .to = "occlusion * 0.f"},
      {.name = "the bounce without its strength", .frame = 0, .bar = 1, .from = "diffuse += bounce.rgb;", .to = "diffuse += bounce.rgb / LB.strength;"},
      {.name = "the torches' matte light with the ground's colour in it", .frame = 0, .bar = 1, .from = "diffuse += torches[0].Load(pixel);", .to = "diffuse += torches[0].Load(pixel) * colour;"},
      {.name = "the torches' highlight as light on the ground's colour", .frame = 0, .bar = 4, .from = "shine += torches[1].Load(pixel);", .to = "diffuse += torches[1].Load(pixel) / max(colour, 1e-2f);"},
      {.name = "the torches' shine taken for all of their light", .frame = 2, .bar = 4, .from = "(ground_flags & GROUND_TORCHES_SHINE) != 0u", .to = "ground_flags == 0xFFFFu"},
      {.name = "the reflection without the surface's reflectivity", .frame = 0, .bar = 1, .from = "share) * strength;", .to = "share);"},
      {.name = "the reflectivity on a light that has it", .frame = 1, .bar = 1, .from = "traced.a > 1.75f", .to = "traced.a > 2.75f"},
      {.name = "the reflection on the skin too", .frame = 0, .bar = 1, .from = "(stencil & 15u) == TW_POINT_LIGHT_SLM", .to = "stencil != 0u"},
      {.name = "the reflection's share not asked", .frame = 2, .bar = 1, .from = "traced_here ? saturate(traced.a) : 0.f;", .to = "traced_here ? 1.f : 0.f;"},
      {.name = "the environment at a level of the roughness", .frame = 3, .bar = 1, .from = "max(mirrored.y, 0.f), mirrored.z), 0.f)", .to = "max(mirrored.y, 0.f), mirrored.z), mirror.roughness * 8.f)"},
      {.name = "the map asked at the place from the eye", .frame = 3, .bar = 1, .from = "eye + place.xyz", .to = "place.xyz"},
      {.name = "the filtered sky at the level of no roughness", .frame = 8, .bar = 1, .from = "at, GlossRoughness(surface.channel_1.w))", .to = "at, 0.f)"},
      {.name = "the filtered sky's share of the map as the cube's", .frame = 8, .bar = 1, .from = "(ground_flags & GROUND_FILTERED_SKY) != 0u", .to = "ground_flags == 0xFFFFu"},
      {.name = "the game's strength where the row stands at NVIDIA", .frame = 9, .bar = 1, .from = "(ground_flags & GROUND_NVIDIA_SHINE) != 0u", .to = "ground_flags == 0xFFFFu"},
      {.name = "NVIDIA's strength at the stored gloss", .frame = 9, .bar = 1, .from = "-way)), GlossRoughness(surface.channel_1.w))", .to = "-way)), mirror.roughness)"},
      {.name = "the deep sea in the game's own reflections", .frame = 10, .bar = 1, .from = "SunlitGround(map * map)", .to = "SunlitMap(map)"},
      {.name = "the ambient occlusion on what the rays left open", .frame = 2, .bar = 1, .from = "(traced_here ? 1.f : occlusion)", .to = "occlusion"},
      {.name = "light on the sky", .frame = 0, .bar = 3, .from = "lit ? 1.f : 0.f);", .to = "1.f);"},
      {.name = "light on water", .frame = 0, .bar = 3, .from = " && (uint(surface.channel_3.a * 255.f + 0.5f) & WATER_FLAG) == 0u", .to = ""},
      {.name = "light on what was covered since the trace", .frame = 0, .bar = 3, .from = " && abs(traced_depth - depth) <= 16.f / 16777216.f", .to = ""},
      {.name = "the normal turned away", .frame = 0, .bar = 2, .from = "float4(lent_normal, 0.f);", .to = "float4(-lent_normal, 0.f);"},
      {.name = "the normal as the game has it", .frame = 0, .bar = 2, .from = "float4(lent_normal, 0.f);", .to = "float4(normal, 0.f);"},
      {.name = "the normal turned by the view's way alone", .frame = 0, .bar = 2, .from = "dot(side, place.xyz) * dot(side, normal) > 0.f", .to = "dot(place.xyz, normal) > 0.f"},
      {.name = "a mark read as a triangle's normal", .frame = 0, .bar = 5, .from = " && face < FORWARD_FACE_MARKS", .to = ""},
      {.name = "the left neighbour's place from the right", .frame = 4, .bar = 5, .from = "neighbours.left = places.Load(pixel - int3(1, 0, 0));", .to = "neighbours.left = places.Load(pixel + int3(1, 0, 0));"},
      {.name = "the sun draw's own environment as the reflection pass reads it", .frame = 6, .bar = 1, .from = "apply_environment_specular != 0u", .to = "apply_environment_specular == 2u"},
      {.name = "the sun draw's own environment sharp", .frame = 6, .bar = 1, .from = "reflect(way, normal), mirror.roughness * 8.f", .to = "reflect(way, normal), 0.f"},
      {.name = "the sun draw's own environment cut at the horizon", .frame = 6, .bar = 1, .from = "reflect(way, normal), mirror.roughness * 8.f", .to = "max(reflect(way, normal), float3(-1.f, 0.f, -1.f)), mirror.roughness * 8.f"},
      {.name = "the sun draw's own environment without its occlusion", .frame = 6, .bar = 1, .from = "mirror.roughness * 8.f).rgb * occlusion", .to = "mirror.roughness * 8.f).rgb"},
      {.name = "WIRE: the drawn triangles' normals not handed over", .frame = 0, .bar = 2, .wire = [] { handed.faces = nullptr; }},
      {.name = "WIRE: not told that the game's shadows are off", .frame = 7, .bar = 1, .wire = [] { ground.shadowless = false; }},
      {.name = "WIRE: the sun draw's lighting not taken along", .frame = 6, .bar = 1, .wire = [] { ground.lighting.Reset(); }},
      {.name = "WIRE: the display's size as the view's", .frame = 0, .bar = 1, .wire = [] { handed.view_size = {WIDTH, HEIGHT}; }},
      {.name = "WIRE: another frame's camera", .frame = 0, .bar = 3, .wire = [] { handed.clip_to_eye = camera.ClipToEye(1.02f); }},
      {.name = "WIRE: the visibility and the tint exchanged", .frame = 0, .bar = 1, .wire = [] { std::swap(ground.sun[0], ground.sun[1]); }},
      {.name = "WIRE: the ambient light's rule not taken along", .frame = 0, .bar = 1, .wire = [] { ground.sun[2].Reset(); }},
      {.name = "WIRE: the depth's slot for the ambient occlusion's", .frame = 5, .bar = 1, .wire = [] { ground.ambient[0] = scene.depth_view; }},
      {.name = "WIRE: the sun draw's cube where the reflection pass has another", .frame = 0, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.environment[0] = scene.cubes[0]; }},
      {.name = "WIRE: not told that the reflection pass has drawn", .frame = 3, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.drawn = false; }},
      {.name = "WIRE: the reflection pass's two buffers exchanged", .frame = 3, .bar = 1, .wire = [] { std::swap(twattila::borrowed_ground::internal::reflection_constants[0], twattila::borrowed_ground::internal::reflection_constants[1]); }},
      {.name = "WIRE: the game's cube where the pass has the filtered sky", .frame = 8, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.environment[0] = scene.cubes[1]; }},
      {.name = "WIRE: the strength's table not taken along", .frame = 9, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.shine_table.Reset(); }},
      {.name = "WIRE: the strength's table where the row stands at the game's look", .frame = 8, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.shine_table = scene.shine_table.srv; }},
      {.name = "WIRE: the reflection pass's own occlusion not taken along", .frame = 5, .bar = 1, .wire = [] { twattila::borrowed_ground::internal::reflection_pass.occlusion.Reset(); }},
      {.name = "WIRE: how much of that occlusion counts not handed over", .frame = 5, .bar = 1, .wire = [] { handed.reflection_occlusion = 1.f; }},
      {.name = "WIRE: not told that the rays' limit is the lobe's", .frame = 2, .bar = 1, .wire = [] { handed.reflection_lobe = false; }},
      {.name = "WIRE: not told that the reflection is whole", .frame = 0, .bar = 1, .wire = [] { handed.reflection_whole = false; }},
      {.name = "WIRE: told that the reflection is whole", .frame = 2, .bar = 1, .wire = [] { handed.reflection_whole = true; }},
      {.name = "WIRE: not told that the torches are shine alone", .frame = 2, .bar = 4, .wire = [] { handed.torches_shine = false; }},
      {.name = "WIRE: the torches' shine not handed over", .frame = 0, .bar = 1, .wire = [] { handed.torches[1] = nullptr; }},
      {.name = "WIRE: the torches' two parts exchanged", .frame = 0, .bar = 4, .wire = [] { std::swap(handed.torches[0], handed.torches[1]); }},
      {.name = "WIRE: the bounce's window where its texel is the pixel", .frame = 0, .bar = 1, .wire = [] { handed.bounce.shown.direct = false; }},
      {.name = "WIRE: the bounce without its camera", .frame = 3, .bar = 1, .wire = [] { handed.bounce.camera = nullptr; }},
      {.name = "WIRE: Directional's views not taken along", .frame = 3, .bar = 1, .wire = [] { handed.bounce.shown.sh = {}; }},
      {.name = "WIRE: the bounce not taken along", .frame = 1, .bar = 1, .wire = [] { handed.bounce = {}; }},
  };
}

}  // namespace

int main(int count, char** words) {
  if (count < 2) return 2;
  const auto faults = Faults();
  if (count > 2 && std::string_view(words[2]) == "compile") {
    for (const Fault& fault : faults) {
      for (const bool direct : {false, true}) {
        if (!fault.from.empty()) PlantedShader(fault.from, fault.to, direct);
      }
    }
    std::printf("compiled\n");
    return 0;
  }
  Need(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())), "a device");
  MakeScene();
  LoadShaders(words[1]);
  ground::internal::host = &Hand;

  bool passed = true;
  std::vector<std::pair<Frame, Truth>> frames;
  for (const Case& options : CASES) {
    twattila::material_id::Update();
    Frame frame = MakeFrame(options);
    SetBounce(options, frame);
    Truth truth = MakeTruth(options, frame);
    const Bars bars = Judge(options, frame, truth, {});
    for (int bar = 1; bar <= 6; ++bar) {
      std::printf("%s B%d in \"%s\"", (bars.broken[bar] == 0 ? "PASS" : "FAIL"), bar, options.name);
      if (bars.broken[bar] != 0) std::printf(": %zu, first %s", bars.broken[bar], bars.first[bar].c_str());
      if (bar == 1) std::printf(" (%zu pixels lend, %zu white, worst %.2f steps)", bars.lent, bars.white, bars.worst);
      std::printf("\n");
      passed = passed && bars.broken[bar] == 0;
    }
    frames.emplace_back(std::move(frame), std::move(truth));
  }
  const auto& [first_frame, first_truth] = frames.front();
  SetBounce(CASES.front(), first_frame);
  const size_t asks = JudgeAsks(CASES.front(), first_frame, first_truth);
  std::printf("%s B7\n", (asks == 0 ? "PASS" : "FAIL"));
  passed = passed && asks == 0;

  size_t missed = 0;
  for (const Fault& fault : faults) {
    const Case& options = CASES[fault.frame];
    SetBounce(options, frames[fault.frame].first);
    ground::Release();
    const Bars bars = Judge(options, frames[fault.frame].first, frames[fault.frame].second, fault);
    const bool caught = bars.broken[fault.bar] != 0;
    missed += caught ? 0 : 1;
    std::printf("%s %s: B%d%s%s\n", (caught ? "CAUGHT" : "MISSED"), fault.name, fault.bar, (caught ? ", first " : ""), bars.first[fault.bar].c_str());
  }
  ground::Release();
  std::printf("%s FAULTS: %zu of %zu caught\n", (missed == 0 ? "PASS" : "FAIL"), faults.size() - missed, faults.size());
  std::printf("%s BORROWED GROUND\n", ((passed && missed == 0) ? "PASS" : "FAIL"));
  return (passed && missed == 0) ? 0 : 1;
}
