// The guides before the trace in the games besides Attila (R-3049). Bars from before the first run (12-25).
// tests.exe flag: T1, no graphics card. The request's words "this frame's guides" (RT_SCENE_AO_GUIDES), the expression cut out of rt_core.hpp by
//   run.ps1, over all 32 cases of Half Resolution, NRD, a host that writes at the trace, one that writes before it, and written: set exactly
//   where the table below says. PLANTED FAULT, the form before (NRD asks trace_guides alone): caught.
// tests.exe light <the guides' .cso> <Warhammer III's .cso> <Shogun 2's .cso>: T2, the games' own sun light shaders (all that LIGHT_BOUNCE_DRAWS
//   names) and our guide shaders (rr_guides, rt_guides) on the same G-buffer: flat ground, bumps up to 45 degrees, roughness 0.2 to 0.8, a
//   perspective camera, the sun 5 degrees over and under the ground's plane, before the camera and behind it. The sun's light: the shader's output with the
//   sun less that without it, the larger of an open and a closed shadow map's (one of them is lit), of skin off and on. Lit: over a millionth
//   of the mean light of the texels turned to the sun. Whether a texel keeps its ray: rt_sun_pixel.hlsli's rule (tw_cloth_sigma tests the shader's own).
//   L1 the ground turned to the sun: every lit texel keeps its ray. Fault: guides without GUIDE_GLINT.
//   L2 the ground turned away: every lit foliage texel keeps its ray. Faults: no bit on foliage; the flags read from the colour's alpha.
//      What the others lose there is printed: NVIDIA's light has none by its face [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:1261-1266].
//   L3 not empty: in every shader at least 100 texels that are no foliage, turned from the sun by the normal alone, with over a thousandth of the mean
//      light; in those that light foliage from behind at least 100 lit foliage texels of L2.
//   Under one in a hundred texels without a number (NaN).
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

int failures = 0;
void Say(bool holds, const std::string& text) {
  std::printf("%s %s\n", holds ? "PASS" : "FAIL", text.c_str());
  failures += holds ? 0 : 1;
}

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup, line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

}  // namespace

// What rt_core.hpp's expression names.
namespace flag {

struct {
  struct {
    bool ambient_half;
    bool sun_through_sheets;
  } settings;
} runtime;
struct {
  void (*trace_guides)();
  bool guides_before_trace;
  bool (*guides_written)();
} host;
namespace dlaa_bridge {
constexpr uint32_t RT_SCENE_AO_GUIDES = 1u;
}
bool written = false;

#include "flag.inl"  // Now(nrd) and Before(nrd), by run.ps1

// Bits: 1 Half Resolution, 2 NRD, 4 the host writes at the trace, 8 before it, 16 written this frame.
constexpr std::array<uint32_t, 9> SENT = {16 + 4 + 1, 16 + 4 + 2, 16 + 4 + 2 + 1, 16 + 8 + 1, 16 + 8 + 2, 16 + 8 + 2 + 1, 16 + 8 + 4 + 1, 16 + 8 + 4 + 2, 16 + 8 + 4 + 2 + 1};

uint32_t Wrong(uint32_t (*sent)(bool)) {
  uint32_t wrong = 0;
  for (uint32_t bits = 0; bits < 32; ++bits) {
    runtime.settings.ambient_half = (bits & 1u) != 0;
    host.trace_guides = ((bits & 4u) != 0) ? +[] {} : nullptr;
    host.guides_before_trace = (bits & 8u) != 0;
    host.guides_written = [] { return written; };
    written = (bits & 16u) != 0;
    wrong += ((sent((bits & 2u) != 0) != 0) == (std::ranges::find(SENT, bits) != SENT.end())) ? 0 : 1;
  }
  return wrong;
}

int Test() {
  const uint32_t now = Wrong(Now);
  const uint32_t before = Wrong(Before);
  std::printf("T1: %u of 32 cases wrong; the form before: %u\n", now, before);
  Say(now == 0, "T1 the request says this frame's guides where a host wrote them, at the trace or before it");
  Say(before != 0, "T1 PLANTED FAULT the form before: seen");
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}

}  // namespace flag

namespace {

constexpr UINT SIZE = 512;
constexpr size_t TEXELS = size_t{SIZE} * SIZE;
constexpr float NEAR_PLANE = 0.1f;
constexpr Float3 CAMERA = {0.f, 12.f, 0.f};
constexpr float DIAGONAL = 0.70710678f;
// The camera looks down +x, 45 degrees under the horizon, 90 degrees wide.
constexpr std::array<Float3, 3> AXES = {{{0.f, 0.f, 1.f}, {DIAGONAL, DIAGONAL, 0.f}, {DIAGONAL, -DIAGONAL, 0.f}}};  // right, up, forward
constexpr float SUN_HEIGHT = 0.0871557f;  // sin 5 degrees
constexpr float LIT = 1e-6f;
constexpr float VISIBLE = 1e-3f;
constexpr size_t LEAST = 100;
constexpr uint32_t FOLIAGE = 128u;
constexpr float GUIDE_LIT_BEHIND = 4.f;  // material_id.hlsli
constexpr float GUIDE_GLINT = 16.f;

struct SunShader {
  const char* hash;
  float rule;                  // rr_guides' diffuse_rule (taa_dlss.hpp)
  bool foliage_from_behind;    // it has wrapped light or light through leaves
};
struct Game {
  const char* name;
  const char* guides;
  bool angles;  // Shogun 2's G-buffer, else Warhammer III's
  std::array<uint32_t, 4> flags;
  std::vector<SunShader> shaders;
};
const std::array<Game, 2> GAMES = {{
    // The sun lights where both of 9 are set.
    {"Warhammer III", "rr_guides", false, {9u, 9u | FOLIAGE, 9u | 32u, 9u | 32u | FOLIAGE},
     {{"24F97B7B", 1.f, true}, {"9EAD8951", 1.f, true}, {"CCEF2C1E", 1.f, false}, {"F0E2D5EC", 1.f, false}, {"76A707E5", 2.f, false}, {"18A84893", 0.f, false}, {"F9F8CE80", 0.f, false}}},
    // Where 1 is set.
    {"Shogun 2", "rt_guides", true, {1u, 1u | FOLIAGE, 9u, 9u | FOLIAGE}, {{"ED1BED93", 0.f, true}, {"5496DE73", 0.f, true}, {"C3E0E939", 0.f, true}, {"D5FDDE8F", 0.f, true}}},
}};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

float Dot(const Float3& a, const Float3& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

uint32_t random_state = 20261225u;
float Random() {
  random_state = (random_state * 1664525u) + 1013904223u;
  return static_cast<float>(random_state >> 8) / 16777216.f;
}

std::vector<char> FileOf(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.empty()) std::printf("no %s\n", path.c_str());
  REQUIRE(!bytes.empty());
  return bytes;
}

ComPtr<ID3D11ShaderResourceView> View(const std::vector<Float4>& texels, UINT size, bool array = false) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = array ? 4u : 1u, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA slice = {.pSysMem = texels.data(), .SysMemPitch = size * static_cast<UINT>(sizeof(Float4))};
  const std::array<D3D11_SUBRESOURCE_DATA, 4> init = {slice, slice, slice, slice};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, init.data(), &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

std::vector<Float4> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Float4> texels(TEXELS);
  for (UINT y = 0; y < SIZE; ++y) std::memcpy(texels.data() + (size_t{y} * SIZE), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), SIZE * sizeof(Float4));
  context->Unmap(staging.Get(), 0);
  return texels;
}

// A shader's inputs by the names its own description gives.
using Constants = std::map<std::string, std::vector<float>>;
using Views = std::map<std::string, ID3D11ShaderResourceView*>;

struct Bound {
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::array<ID3D11Buffer*, 14> constants = {};
  std::array<ID3D11ShaderResourceView*, 32> views = {};
};

Bound Bind(const std::vector<char>& code, const Constants& constants, const Views& views, ID3D11ShaderResourceView* white, ID3D11ShaderResourceView* shadow, ID3D11ShaderResourceView* shadows) {
  ComPtr<ID3D11ShaderReflection> reflection;
  REQUIRE(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))));
  D3D11_SHADER_DESC shader = {};
  reflection->GetDesc(&shader);
  Bound bound;
  for (UINT index = 0; index < shader.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC input = {};
    reflection->GetResourceBindingDesc(index, &input);
    const std::string name = input.Name;
    if (input.Type == D3D_SIT_CBUFFER) {
      ID3D11ShaderReflectionConstantBuffer* const block = reflection->GetConstantBufferByName(input.Name);
      D3D11_SHADER_BUFFER_DESC block_desc = {};
      block->GetDesc(&block_desc);
      std::vector<float> values(((block_desc.Size + 15u) / 16u) * 4u);
      for (UINT variable = 0; variable < block_desc.Variables; ++variable) {
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        block->GetVariableByIndex(variable)->GetDesc(&variable_desc);
        const auto found = constants.find(variable_desc.Name);
        if (found == constants.end()) continue;
        std::memcpy(values.data() + (variable_desc.StartOffset / 4), found->second.data(), std::min<size_t>(variable_desc.Size, found->second.size() * 4));
      }
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values.data()};
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &bound.buffers.emplace_back())));
      bound.constants.at(input.BindPoint) = bound.buffers.back().Get();
    } else if (input.Type == D3D_SIT_TEXTURE) {
      auto*& view = bound.views.at(input.BindPoint);
      if (const auto found = views.find(name); found != views.end()) {
        view = found->second;
      } else if (name == "t_ssao" || name == "t_skin_scattering_lut") {
        view = white;
      } else if (name.find("shadow") != std::string::npos && name != "t_cloud_shadow") {
        view = (input.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) ? shadows : shadow;
      }
    }
  }
  return bound;
}

struct GBuffer {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;  // normal, colour, material, depth
  std::vector<uint32_t> flags;
};

// Bumps on flat ground as the game writes them. `upper_bits`: Warhammer III's rule 0, the normal in the upper 8 of each 10 bits.
GBuffer MakeGBuffer(const Game& game, bool upper_bits) {
  random_state = 20261225u;
  std::array<std::vector<Float4>, 4> texels;
  for (auto& texture : texels) texture.resize(TEXELS);
  GBuffer made;
  made.flags.resize(TEXELS);
  for (size_t texel = 0; texel < TEXELS; ++texel) {
    const float tilt = Random() * 0.7853982f;
    const float around = Random() * 6.2831853f;
    const Float3 normal = {std::sin(tilt) * std::cos(around), std::cos(tilt), std::sin(tilt) * std::sin(around)};
    const float roughness = 0.2f + (0.6f * Random());
    const float metal = (Random() < 0.25f) ? 0.8f : 0.f;
    made.flags[texel] = game.flags[static_cast<size_t>(Random() * 3.9999f)];
    const float flags = static_cast<float>(made.flags[texel]) / 255.f;
    if (game.angles) {
      texels[0][texel] = {(std::asin(normal[1]) + 1.5707963f) / 3.1415927f, (std::atan2(normal[2], normal[0]) + 3.1415927f) / 6.2831853f, 0.f, 0.f};
      texels[2][texel] = {metal, 1.f - roughness, 0.f, flags};
    } else {
      const float forward = Dot(normal, AXES[2]);
      const float scale = 0.5f / std::sqrt((1.f - forward) * 0.5f);
      std::array<float, 2> stored = {(Dot(normal, AXES[0]) * scale * 0.5f) + 0.5f, (Dot(normal, AXES[1]) * scale * 0.5f) + 0.5f};
      if (upper_bits) {
        for (float& value : stored) value = std::round(value * 255.f) * 4.f / 1023.f;
      }
      texels[0][texel] = {stored[0], stored[1], 0.f, 0.f};
      texels[2][texel] = {metal, roughness, roughness, flags};
    }
    texels[1][texel] = {0.4f, 0.35f, 0.3f, 0.2f};  // alpha 51 of 255: no foliage, no water, were it read as the flags
    const float up = 1.f - ((static_cast<float>(texel / SIZE) + 0.5f) / SIZE * 2.f);
    const float down = -((up * AXES[1][1]) + AXES[2][1]);
    texels[3][texel] = {NEAR_PLANE / std::min(CAMERA[1] / std::max(down, 1e-4f), 200.f), 0.f, 0.f, 0.f};
  }
  std::ranges::transform(texels, made.views.begin(), [](const std::vector<Float4>& texture) { return View(texture, SIZE); });
  return made;
}

// The camera's matrices as the shaders read them: register k gives the result's component k.
Constants CameraConstants() {
  Constants constants = {
      {"camera_position", {CAMERA[0], CAMERA[1], CAMERA[2]}},
      {"inv_projection", {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f / NEAR_PLANE, 0.f}},
      {"g_vegetation_wrap_lighting_bias", {0.5f}},
      {"g_light_scale_for_units", {1.f}},
      {"warscape_3d_overscan", {1.f}},
      {"ssao_overscan", {1.f}},
      {"g_ambient_fudge_factor", {1.f}},
      {"g_cloud_shadow_scale", {1.f}},
      {"g_fog_of_war_saturation", {1.f}},
      {"g_fog_of_war_brightness", {1.f}},
      {"g_saturation_matrix", {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
      {"g_playable_area_bounds", {-1e4f, -1e4f, 1e4f, 1e4f}},
      {"g_campaign_world_bounds", {-1e4f, -1e4f, 1e4f, 1e4f}},
      {"g_probe_grid_area", {-1e4f, -1e4f, 1e4f, 1e4f}},
      {"g_irradiance_voxel_size", std::vector<float>(13, 1.f)},
      {"g_skin_blood_colour", {1.f, 1.f, 1.f}},
      {"g_skin_curvature_scale_bias", {1.f, 0.f}},
      {"g_skin_translucency_scale_bias", {1.f, 0.f}},
      {"sun_specular", {1.f}},
      // Some light besides the sun: the shaders divide by the two together, and three of them write the 0 / 0 out.
      {"ambient_cube_lr", std::vector<float>(8, 1e-6f)},
      {"ambient_cube_tb", std::vector<float>(8, 1e-6f)},
      {"ambient_cube_fb", std::vector<float>(8, 1e-6f)},
  };
  for (const char* name : {"g_screen_size", "screen_size", "g_viewport_dimensions", "g_render_target_dimensions"}) constants[name] = {SIZE, SIZE, 1.f / SIZE, 1.f / SIZE};
  std::vector<float>& inverse_view = constants["inv_view"];
  std::vector<float>& inverse_view_projection = constants["inv_view_projection"];
  for (size_t axis = 0; axis < 3; ++axis) {
    inverse_view.insert(inverse_view.end(), {AXES[0][axis], AXES[1][axis], AXES[2][axis], CAMERA[axis]});
    inverse_view_projection.insert(inverse_view_projection.end(), {AXES[0][axis], AXES[1][axis], CAMERA[axis] / NEAR_PLANE, AXES[2][axis]});
  }
  inverse_view.insert(inverse_view.end(), {0.f, 0.f, 0.f, 1.f});
  inverse_view_projection.insert(inverse_view_projection.end(), {0.f, 0.f, 1.f / NEAR_PLANE, 0.f});
  return constants;
}

// The guides' normals and fourth channel by `code` on `gbuffer`.
std::vector<Float4> GuidesOf(const std::vector<char>& code, const Constants& constants, const Views& views) {
  const Bound bound = Bind(code, constants, views, nullptr, nullptr, nullptr);
  ComPtr<ID3D11ComputeShader> shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)));
  constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R8_UNORM};
  std::array<ComPtr<ID3D11Texture2D>, 4> textures;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> outputs;
  for (size_t index = 0; index < textures.size(); ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = FORMATS[index], .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &textures[index])) && SUCCEEDED(device->CreateUnorderedAccessView(textures[index].Get(), nullptr, &outputs[index])));
  }
  const std::array<ID3D11UnorderedAccessView*, 4> written = {outputs[0].Get(), outputs[1].Get(), outputs[2].Get(), outputs[3].Get()};
  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, static_cast<UINT>(bound.constants.size()), bound.constants.data());
  context->CSSetShaderResources(0, static_cast<UINT>(bound.views.size()), bound.views.data());
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(written.size()), written.data(), nullptr);
  context->Dispatch(SIZE / 8, SIZE / 8, 1);
  context->ClearState();
  return Read(textures[2].Get());
}

// rt_sun_pixel.hlsli's rule on a solid.
bool KeepsRay(const Float4& guide, const Float3& toward_sun) {
  const Float3 normal = {guide[0], guide[1], guide[2]};
  const bool face_away = toward_sun[1] <= 0.f;  // the ground's normal is up
  const auto has = [&](float mark) { return std::fmod(guide[3], 2.f * mark) >= mark; };  // material_id.hlsli GuideHas
  return !(Dot(normal, normal) > 0.5f && Dot(normal, toward_sun) <= 0.f && !has(GUIDE_LIT_BEHIND) && (!has(GUIDE_GLINT) || face_away));
}

int LightTest(const std::string& guide_folder, const std::array<std::string, 2>& game_folders) {
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  constexpr const char* VERTEX_SOURCE = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3D11VertexShader> vertex;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX_SOURCE, std::strlen(VERTEX_SOURCE), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, nullptr))
          && SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex)));
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target_texture;
  ComPtr<ID3D11RenderTargetView> target;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, &target_texture)) && SUCCEEDED(device->CreateRenderTargetView(target_texture.Get(), nullptr, &target)));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, &sampler)));
  std::array<ID3D11SamplerState*, 8> samplers;
  samplers.fill(sampler.Get());
  const std::vector<Float4> ones(16, Float4{1.f, 1.f, 1.f, 1.f});
  const auto white = View(ones, 4);
  const auto white_slices = View(ones, 4, true);
  const auto black = View(std::vector<Float4>(16), 4);
  const auto black_slices = View(std::vector<Float4>(16), 4, true);

  for (size_t game_index = 0; game_index < GAMES.size(); ++game_index) {
    const Game& game = GAMES[game_index];
    // Ours, then a fault each: what L1 or L2 has lost in the whole game.
    constexpr std::array<const char*, 4> ARMS = {"", "_no_glint", "_no_foliage", "_colour_flags"};
    std::array<std::array<size_t, 2>, 4> lost = {};
    for (const SunShader& sun : game.shaders) {
      const std::vector<char> code = FileOf(game_folders[game_index] + "\\0x" + sun.hash + ".ps_5_0.cso");
      ComPtr<ID3D11PixelShader> shader;
      REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)));
      const GBuffer gbuffer = MakeGBuffer(game, !game.angles && sun.rule == 0.f);
      const auto [normal, colour, material, depth] = std::array{gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get(), gbuffer.views[3].Get()};
      const Views views = {{"gbuffer_channel_1_texture", normal}, {"gbuffer_channel_2_texture", colour}, {"gbuffer_channel_3_texture", material}, {"gbuffer_channel_4_texture", depth},
                           {"gbuffer_normal_texture", normal}, {"gbuffer_colour_texture", colour}, {"gbuffer_constants_texture", material}, {"gbuffer_readable_depth_texture", depth},
                           {"gbuffer_normal", normal}, {"gbuffer_colour", colour}, {"gbuffer_material", material}, {"gbuffer_constants", material}, {"gbuffer_depth", depth}};
      Constants constants = CameraConstants();
      constants["diffuse_rule"] = {sun.rule};
      std::array<std::vector<Float4>, ARMS.size()> guides;
      for (size_t arm = 0; arm < ARMS.size(); ++arm) guides[arm] = GuidesOf(FileOf(guide_folder + "\\" + game.guides + ARMS[arm] + ".cso"), constants, views);

      const auto output = [&](float light, bool open, bool skin, const Float3& toward_sun) {
        constants["sun_direction"] = {-toward_sun[0], -toward_sun[1], -toward_sun[2]};
        constants["g_shadow_light_direction"] = constants["sun_direction"];
        constants["sun_colour"] = {light, light, light};
        constants["g_skin_enable"] = {std::bit_cast<float>(skin ? 1u : 0u)};
        const Bound bound = Bind(code, constants, views, white.Get(), open ? white.Get() : black.Get(), open ? white_slices.Get() : black_slices.Get());
        const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
        context->ClearState();
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(shader.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, static_cast<UINT>(bound.constants.size()), bound.constants.data());
        context->PSSetShaderResources(0, static_cast<UINT>(bound.views.size()), bound.views.data());
        context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
        context->RSSetViewports(1, &viewport);
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        context->Draw(3, 0);
        context->ClearState();
        return Read(target_texture.Get());
      };
      size_t glint_seen = 0;       // L3's, no foliage
      size_t foliage_behind = 0;   // L3's, foliage
      size_t without_number = 0;
      size_t dark_glint = 0;       // no foliage, the ground turned away: visible light that goes
      float dark_glint_most = 0.f;
      size_t skipped = 0;          // texels without a ray over both suns' heights
      std::array<std::array<size_t, 2>, ARMS.size()> shader_lost = {};
      for (const bool over : {true, false}) {
        for (const float before : {1.f, -1.f}) {
          const Float3 toward_sun = {before * std::sqrt(1.f - (SUN_HEIGHT * SUN_HEIGHT)), over ? SUN_HEIGHT : -SUN_HEIGHT, 0.f};
          std::vector<float> light(TEXELS);
          std::vector<bool> no_number(TEXELS);
          for (const bool open : {false, true}) {
            for (const bool skin : {false, true}) {
              const std::vector<Float4> with = output(1.f, open, skin, toward_sun);
              const std::vector<Float4> without = output(0.f, open, skin, toward_sun);
              for (size_t texel = 0; texel < TEXELS; ++texel) {
                for (size_t channel = 0; channel < 3; ++channel) {
                  const float difference = with[texel][channel] - without[texel][channel];
                  if (!std::isfinite(difference)) no_number[texel] = true;
                  light[texel] = std::max(light[texel], difference);
                }
              }
            }
          }
          without_number += static_cast<size_t>(std::ranges::count(no_number, true));
          const auto n_dot_l = [&](size_t texel) { return Dot({guides[0][texel][0], guides[0][texel][1], guides[0][texel][2]}, toward_sun); };
          double sum = 0.;
          size_t turned_to = 0;
          for (size_t texel = 0; texel < TEXELS; ++texel) {
            if (n_dot_l(texel) <= 0.f || !std::isfinite(light[texel])) continue;
            sum += light[texel];
            ++turned_to;
          }
          REQUIRE(turned_to > 1000);
          const float mean = static_cast<float>(sum / static_cast<double>(turned_to));
          REQUIRE(mean > 0.f);
          for (size_t texel = 0; texel < TEXELS; ++texel) {
            if (n_dot_l(texel) > 0.f) continue;
            const bool foliage = (gbuffer.flags[texel] & FOLIAGE) != 0;
            const bool lit = light[texel] > mean * LIT;
            const bool visible = light[texel] > mean * VISIBLE;
            if (over && !foliage && visible) ++glint_seen;
            if (!over && foliage && lit) ++foliage_behind;
            const bool kept = KeepsRay(guides[0][texel], toward_sun);
            skipped += kept ? 0 : 1;
            if (!over && !foliage && visible && !kept) {
              ++dark_glint;
              dark_glint_most = std::max(dark_glint_most, light[texel] / mean);
            }
            if (!lit || !(over || foliage)) continue;
            for (size_t arm = 0; arm < ARMS.size(); ++arm) shader_lost[arm][over ? 0 : 1] += KeepsRay(guides[arm][texel], toward_sun) ? 0 : 1;
          }
        }
      }
      for (size_t arm = 0; arm < ARMS.size(); ++arm) {
        for (size_t bar = 0; bar < 2; ++bar) lost[arm][bar] += shader_lost[arm][bar];
      }
      std::printf("%s 0x%s: highlight past the horizon %zu texels, foliage lit from behind %zu, no number %zu; lost over the ground's plane %zu, foliage under it %zu; without a ray %zu; "
                  "under it %zu others lose light, the most %.3f of the mean\n",
                  game.name, sun.hash, glint_seen, foliage_behind, without_number, shader_lost[0][0], shader_lost[0][1], skipped, dark_glint, dark_glint_most);
      const std::string which = std::string(game.name) + " 0x" + sun.hash;
      Say(shader_lost[0][0] == 0, "L1 " + which + " every lit texel keeps its ray where the ground is turned to the sun");
      Say(shader_lost[0][1] == 0, "L2 " + which + " every lit foliage texel keeps its ray where the ground is turned away");
      Say(glint_seen >= LEAST && (!sun.foliage_from_behind || foliage_behind >= LEAST), "L3 " + which + " has light past the horizon to lose");
      Say(without_number * 100 < TEXELS * 4, "   " + which + " gives numbers");
    }
    std::printf("%s, lost with the faults: no glint %zu, no foliage bit %zu, the colour's alpha %zu\n", game.name, lost[1][0], lost[2][1], lost[3][1]);
    Say(lost[1][0] > 0, std::string("L1 PLANTED FAULT ") + game.name + " without GUIDE_GLINT: seen");
    Say(lost[2][1] > 0, std::string("L2 PLANTED FAULT ") + game.name + " without the foliage's bit: seen");
    Say(lost[3][1] > 0, std::string("L2 PLANTED FAULT ") + game.name + " with the flags from the colour's alpha: seen");
  }
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string part = (argc > 1) ? argv[1] : "";
  if (part == "flag") return flag::Test();
  if (part == "light" && argc == 5) return LightTest(argv[2], {argv[3], argv[4]});
  std::printf("tests.exe flag | light <the guides' .cso> <Warhammer III's .cso> <Shogun 2's .cso>\n");
  return 2;
}
