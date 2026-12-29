/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray Reconstruction's albedo guides where tw_bounce_composite's bar 13 does not go (twattila/rr_specular.hlsli RrDiffuseAlbedo): Attila's late
// pass (the guides of water mixed with its bed) and Warhammer III's writer, into R11G11B10_FLOAT as the bridge has them.
// - late: water without a reflectance over a black bed gets 0.0001 for a diffuse albedo; the game's own water (reflectance 0.02) keeps 0.
// - warhammer3: the sky 0.5 and no specular albedo whatever colour the G-buffer holds there; a black surface without a reflectance 0.0001.
// - pharaoh: a unit banner (flags 2 + 8, which the sun draws 4 x its colour) keeps 0.0001 in the rays' guide and has RTXPT's mix of its light in
//   Ray Reconstruction's own (u6; the numbers by hand from DenoisingGuidesBaker.hlsl:354-357, :475-479); a lit surface, water and the sky the same in both.
// - warhammer3, what glows (12-26; bars before their data): the sun light's own term, channel 1's z x 255 x colour x (1 - metal), in RTXPT's mix
//   in Ray Reconstruction's own guide (u4) alone, within the larger of 1 / 128 and the format's step; no light in z, water and the sky: the rays'
//   guide to the bit. Its numbers by hand and from tw_guide_albedo.hpp.
// Planted faults, each a text of the shader changed, which their own row must catch: the late pass without the rule, the sky without its 0.5; Pharaoh's
// light not weighed (the formula), taken x 1 (the wiring) and mixed into the rays' guide (the wiring); Warhammer III's 255, its metal, its channel
// and its water.
// tests.exe <repository>
#include <d3d11.h>
#include <DirectXPackedVector.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_fxc_cache.hpp"
#include "../tw_guide_albedo.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

using Microsoft::WRL::ComPtr;
using Texel = std::array<float, 4>;

namespace {

constexpr UINT GUIDE_SIZE = 8;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

void Need(bool condition, const std::string& what) {
  if (condition) return;
  std::printf("FAIL setup: %s\n", what.c_str());
  std::exit(1);
}

ComPtr<ID3D11ComputeShader> Shader(const std::string& path, const std::string& defines, const std::string& fault, const std::string& fault_becomes) {
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  Need(!text.empty(), path);
  if (!fault.empty()) {
    const size_t at = text.find(fault);
    Need(at != std::string::npos && text.find(fault, at + 1) == std::string::npos, "the planted fault's text once in " + path);
    text.replace(at, fault.size(), fault_becomes);
  }
  text.insert(0, defines);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT compiled = tw_test::CompileKept(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  Need(SUCCEEDED(compiled), path + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
  ComPtr<ID3D11ComputeShader> shader;
  Need(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)), path);
  return shader;
}

ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT bind, const std::vector<Texel>& texels = {}) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = GUIDE_SIZE, .Height = GUIDE_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = GUIDE_SIZE * sizeof(Texel)};
  ComPtr<ID3D11Texture2D> texture;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, texels.empty() ? nullptr : &data, &texture)), "a texture");
  return texture;
}

struct Surface {
  Texel normal = {};
  Texel colour = {};
  Texel material = {};
};

// The albedo guides (diffuse, specular, Ray Reconstruction's own diffuse, at `own_slot`) of one surface, the same at every pixel. `settings`: b0's
// or b1's floats.
std::array<Texel, 3> Guides(ID3D11ComputeShader* shader, const Surface& surface, const std::array<std::vector<float>, 2>& settings, size_t own_slot = 6) {
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> inputs;
  std::array<ID3D11ShaderResourceView*, 3> input_views = {};
  const std::array<Texel, 3> values = {surface.normal, surface.colour, surface.material};
  for (size_t index = 0; index < inputs.size(); ++index) {
    const auto texture = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, std::vector<Texel>(size_t{GUIDE_SIZE} * GUIDE_SIZE, values[index]));
    Need(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &inputs[index])), "an input");
    input_views[index] = inputs[index].Get();
  }
  constexpr std::array<DXGI_FORMAT, 5> FORMATS = {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT,
                                                  DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM};
  const std::array<size_t, 5> slots = {0, 1, own_slot, 2, 3};
  std::array<ComPtr<ID3D11Texture2D>, 5> outputs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 5> views;
  std::array<ID3D11UnorderedAccessView*, 7> output_views = {};
  for (size_t index = 0; index < outputs.size(); ++index) {
    outputs[index] = Texture(FORMATS[index], D3D11_BIND_UNORDERED_ACCESS);
    Need(SUCCEEDED(device->CreateUnorderedAccessView(outputs[index].Get(), nullptr, &views[index])), "an output");
    output_views[slots[index]] = views[index].Get();
    constexpr std::array<float, 4> UNWRITTEN = {1.f, 1.f, 1.f, 1.f};
    context->ClearUnorderedAccessViewFloat(views[index].Get(), UNWRITTEN.data());
  }
  std::array<ComPtr<ID3D11Buffer>, 2> constants;
  std::array<ID3D11Buffer*, 2> constant_views = {};
  for (size_t index = 0; index < constants.size(); ++index) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(settings[index].size() * sizeof(float)), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = settings[index].data()};
    Need(SUCCEEDED(device->CreateBuffer(&desc, &data, &constants[index])), "constants");
    constant_views[index] = constants[index].Get();
  }
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, static_cast<UINT>(input_views.size()), input_views.data());
  context->CSSetConstantBuffers(0, static_cast<UINT>(constant_views.size()), constant_views.data());
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(output_views.size()), output_views.data(), nullptr);
  context->Dispatch(1, 1, 1);
  context->ClearState();
  std::array<Texel, 3> guides = {};
  for (size_t index = 0; index < guides.size(); ++index) {
    D3D11_TEXTURE2D_DESC desc = {};
    outputs[index]->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a texture to read back");
    context->CopyResource(staging.Get(), outputs[index].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read back");
    const DirectX::PackedVector::XMFLOAT3PK packed(*static_cast<const uint32_t*>(mapped.pData));
    DirectX::XMFLOAT3 value = {};
    DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
    guides[index] = {value.x, value.y, value.z, 0.f};
    context->Unmap(staging.Get(), 0);
  }
  return guides;
}

// Every channel `value` within the format's step at 0.0001 (blue 2^-19), exact at 0 and 0.5.
bool Holds(const Texel& guide, float value) {
  const float step = (value == 0.0001f) ? 0x1p-19f : 0.f;
  return std::abs(guide[0] - value) <= step && std::abs(guide[1] - value) <= step && std::abs(guide[2] - value) <= step;
}

}  // namespace

int main(int argc, char** argv) {
  Need(argc == 2, "tests.exe <repository>");
  const std::string games = std::string(argv[1]) + "\\src\\games\\";
  const auto adapter = tw_test::Adapter();
  Need(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "a D3D11 device");
  bool failed = false;
  const auto row = [&](const std::string& name, bool holds, bool planted, const std::array<Texel, 3>& guides) {
    failed |= holds == planted;
    std::printf("%s %s%s: diffuse %.6f %.6f %.6f, specular %.6f %.6f %.6f\n", holds != planted ? "PASS" : "FAIL", planted ? "planted fault, " : "", name.c_str(), guides[0][0], guides[0][1],
                guides[0][2], guides[1][0], guides[1][1], guides[1][2]);
  };

  // Attila's late pass: GuidesCamera (anti_aliasing.hpp) with the camera above at (0, 2, 0) and NVIDIA's water guide; no bed bound.
  const std::string late = games + "twattila\\aa_rr_guides.cs_5_0.hlsl";
  const std::string late_defines = "#define TW_RR_LATE\n#define TW_RR_MODELS\n";
  const std::string late_rule = "RrDiffuseAlbedo(bed_weight * bed_diffuse_albedo.SampleLevel(linear_clamp, bed_place, 0.f).rgb, specular)";
  std::vector<float> camera(32, 0.f);
  for (size_t axis = 0; axis < 4; ++axis) camera[axis * 5] = 1.f;
  camera[17] = 2.f;
  camera[20] = camera[21] = 1.f / GUIDE_SIZE;
  const std::array<std::vector<float>, 2> late_settings = {camera, std::vector<float>(44, 0.f)};
  const Surface black_water = {.normal = {0.5f, 1.f, 0.5f, 1.f}, .colour = {0.f, 0.f, 0.f, 0.02f}, .material = {0.f, 0.f, 0.f, 4.f / 255.f}};
  const Surface game_water = {.normal = black_water.normal, .colour = black_water.colour, .material = {1.f, 1.f, 1.f, 4.f / 255.f}};
  for (const bool planted : {false, true}) {
    const auto shader = Shader(late, late_defines, planted ? late_rule : "", "(float3)0.f");
    const auto guides = Guides(shader.Get(), black_water, late_settings);
    row("late, water without a reflectance over a black bed", Holds(guides[0], 0.0001f) && Holds(guides[1], 0.f), planted, guides);
    if (planted) continue;
    const auto own = Guides(shader.Get(), game_water, late_settings);
    row("late, the game's water", Holds(own[0], 0.f) && own[1][0] > 0.01f, false, own);
  }

  // Warhammer III: b0 the camera's 41 registers (inv_projection the identity), b1 diffuse rule 1.
  const std::string warhammer3 = games + "twwarhammer3\\rr_guides.cs_5_0.hlsl";
  std::vector<float> view(44 * 4, 0.f);
  for (size_t axis = 0; axis < 4; ++axis) view[(18 * 4) + (axis * 5)] = view[(26 * 4) + (axis * 5)] = 1.f;
  view[(39 * 4) + 2] = view[(39 * 4) + 3] = 1.f / GUIDE_SIZE;
  const std::array<std::vector<float>, 2> warhammer3_settings = {view, {1.f, 0.f, 0.f, 0.f}};
  for (const bool planted : {false, true}) {
    const auto shader = Shader(warhammer3, "", planted ? "sky ? (float3)0.5f : RrDiffuseAlbedo(diffuse, reflectance)" : "", "RrDiffuseAlbedo(diffuse, reflectance)");
    for (const Texel& colour : {Texel{0.25f, 0.5f, 0.75f, 1.f}, Texel{}}) {
      const auto guides = Guides(shader.Get(), {.colour = colour}, warhammer3_settings);
      row(colour[0] > 0.f ? "warhammer3, the sky over a colour" : "warhammer3, the sky over black", Holds(guides[0], 0.5f) && Holds(guides[1], 0.f), planted, guides);
    }
    if (planted) continue;
    const auto black = Guides(shader.Get(), {.normal = {0.5f, 0.5f, 0.f, 0.f}}, warhammer3_settings);
    row("warhammer3, black without a reflectance", Holds(black[0], 0.0001f) && Holds(black[1], 0.f), false, black);
  }

  // What glows there. `light`: channel 1's z; the dielectric F0 is 0.08 x the colour's alpha, 0.04.
  constexpr size_t WARHAMMER3_OWN = 4;
  const auto glowing = [](float colour, float light, float metal, float flags = 0.f) {
    return Surface{.normal = {0.5f, 0.5f, light, 0.f}, .colour = {colour, colour, colour, 0.5f}, .material = {metal, 0.5f, 0.f, flags / 255.f}};
  };
  struct Glow {
    const char* name;
    Surface surface;
    float own;  // Ray Reconstruction's guide by hand; 0: the rays' guide to the bit
    std::string text;  // the planted fault
    std::string becomes;
  };
  const std::array<Glow, 9> glows = {{
      {"a rune", glowing(0.2f, 0.02f, 0.f), 0.519f},
      {"a rune from 10 bits", glowing(0.2f, 20.f / 1023.f, 0.f), 0.516f},
      {"glowing metal", glowing(0.5f, 0.02f, 0.5f), 0.551f},
      {"no light", glowing(0.2f, 0.f, 0.f), 0.f},
      {"water", glowing(0.2f, 0.02f, 0.f, 64.f), 0.f},
      {"a rune, 5.1 for 255", glowing(0.2f, 0.02f, 0.f), 0.519f, "channel.z * 255.f", "channel.z * 5.1f"},
      {"glowing metal, its metal left out", glowing(0.5f, 0.02f, 0.5f), 0.551f, "255.f * colour.rgb * (1.f - metal)", "255.f * colour.rgb"},
      {"no light, another channel read", glowing(0.2f, 0.f, 0.f), 0.f, "channel.z * 255.f", "channel.y * 255.f"},
      {"water, taken for a surface", glowing(0.2f, 0.02f, 0.f, 64.f), 0.f, "sky || water || !has_material", "sky || !has_material"},
  }};
  for (const auto& [name, surface, own, text, becomes] : glows) {
    const auto guides = Guides(Shader(warhammer3, "", text, becomes).Get(), surface, warhammer3_settings, WARHAMMER3_OWN);
    bool holds = guides[0] == guides[2];
    if (own != 0.f) {
      const double colour = surface.colour[0];
      const double metal = surface.material[0];
      const double specular = 0.04 + ((colour - 0.04) * metal);
      const double diffuse = colour * (1. - metal) * (1. - specular);
      const double light = surface.normal[2] * 255. * colour * (1. - metal);
      const double again = tw_test::GlowAlbedo({diffuse, diffuse, diffuse}, {light, light, light}, {specular, specular, specular})[0];
      Need(std::abs(again - own) <= 1e-3, std::string("the two counts of ") + name);
      holds = !holds;
      for (size_t channel = 0; channel < 3; ++channel) {
        // The format's step between 1/2 and 1 is 1 / 128 (red, green) and 1 / 64 (blue).
        holds = holds && std::abs(guides[2][channel] - own) <= (channel == 2 ? 1.f / 64.f : 1.f / 128.f) && std::abs(guides[0][channel] - static_cast<float>(diffuse)) <= 1.f / 256.f;
      }
    }
    row(std::string("warhammer3, ") + name, holds, !text.empty(), guides);
    std::printf("  Ray Reconstruction's own diffuse guide %.6f %.6f %.6f\n", guides[2][0], guides[2][1], guides[2][2]);
  }

  // Pharaoh: b0 as the late pass's.
  const std::string pharaoh = games + "twpharaohdynasties\\aa_rr_guides.cs_5_0.hlsl";
  const Texel upright = {0.5f, 0.5f, 0.f, 1.f};
  const Surface banner = {.normal = upright, .colour = {0.5f, 0.25f, 0.f, 1.f}, .material = {0.f, 0.f, 0.f, 10.f / 255.f}};
  const std::string light = "RrGlowAlbedo(diffuse, 4.f * colour)";
  const std::array<std::array<std::string, 3>, 4> pharaoh_faults = {{
      {"", "", ""},
      {"its light not weighed", light, "sqrt(4.f * colour / (1.f + 4.f * max(colour.r, max(colour.g, colour.b))))"},
      {"its light x 1", light, "RrGlowAlbedo(diffuse, colour)"},
      {"its light in the rays' guide", "RrDiffuseAlbedo(diffuse, reflectance)", "RrDiffuseAlbedo(4.f * colour, reflectance)"},
  }};
  for (const auto& [fault, text, becomes] : pharaoh_faults) {
    const auto shader = Shader(pharaoh, "", text, becomes);
    const auto guides = Guides(shader.Get(), banner, late_settings);
    // 4 x the colour, (2, 1, 0): sqrt(ReinhardMax) (0.8165, 0.5774, 0), its mean's root 0.68163 the weight, 0.8 x + 0.1 the mix.
    constexpr std::array<float, 3> MIXED = {0.51340f, 0.38299f, 0.06816f};
    bool mixed = true;
    for (size_t channel = 0; channel < MIXED.size(); ++channel) {
      mixed = mixed && std::abs(guides[2][channel] - MIXED[channel]) <= MIXED[channel] / 32.f;
    }
    row(fault.empty() ? "pharaoh, a unit banner" : "pharaoh, a unit banner, " + fault, mixed && Holds(guides[0], 0.0001f) && Holds(guides[1], 0.f), !fault.empty(), guides);
    std::printf("  Ray Reconstruction's own diffuse guide %.6f %.6f %.6f\n", guides[2][0], guides[2][1], guides[2][2]);
    if (!fault.empty()) continue;
    const std::array<std::pair<std::string, Surface>, 3> others = {{
        {"pharaoh, a lit surface", {.normal = upright, .colour = banner.colour, .material = {0.04f, 0.04f, 0.04f, 0.f}}},
        {"pharaoh, water", {.normal = {0.5f, 0.5f, 1.f, 1.f}, .colour = {1.f, 1.f, 1.f, 1.f}, .material = {0.f, 0.f, 0.f, 64.f / 255.f}}},
        {"pharaoh, the sky", {}},
    }};
    for (const auto& [name, surface] : others) {
      const auto same = Guides(shader.Get(), surface, late_settings);
      row(name + " the same in both", same[0] == same[2], false, same);
    }
  }
  std::printf("%s\n", failed ? "FAIL" : "PASS");
  return failed ? 1 : 0;
}
