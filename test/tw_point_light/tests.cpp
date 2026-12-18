/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// PT DI step 4a, W1 (designs/pt_di_rtxdi.md 2.1, 6 W1, R2.5): src/games/twattila/tw_point_light.hlsli against each of
// Attila's 40 point-light pixel shaders, the game's own DXBC (cmd_Decompiler's dump of data.pack) run on the same
// inputs, D3D11 WARP. 64 x 48 pixels a draw, a full-screen triangle; random G-buffer (some texels at exactly 0 / 1),
// SSAO, light (inside the pixels' reach), colour, camera and inverse view-projection; the point shadow map lit
// everywhere (visibility 1).
//   W1 fxc   point_light_ps.hlsl at the variant's own target (fxc /O3), every pixel the variant's model (stencil & 3):
//            4 seeds x HDR on / off; bit-exact on every rgba value (both NaN counts as equal), else at most 2 ulp
//            with the instruction named in ULP_INSTRUCTIONS (empty: no row needs it today; a row over 0 ulp without
//            its entry fails). Shadow variants: the hard path (g_shadow_soft_edges
//            0); the soft path (PCF) is printed as information (its lit sum need not be exactly 1).
//   W1 dxc   point_light_cs.hlsl (dxc cs_6_5 -O3, D3D12 WARP, the helper's compiler) on records of what the pixel
//            probe read, against the same game outputs (rgb): the same bar. The include spells out the DXBC's mad()s
//            and acos and makes its result precise: dxc's Acos and fast fmul / fadd gave up to 8e8 ulp without them.
//   model    per slm / skinlm pair, a random stencil & 3 per pixel: 1 = the slm shader's value, 3 = the skinlm one's,
//            0 / 2 = rgb 0 (both draws stencilled out), bit-exact.
//   static   fxc ps_4_0 / ps_4_1 / ps_5_0 / cs_5_0 and dxc cs_6_5 / cs_6_9 compile the include without warnings.
//   table    each variant's DXBC binds s_ssao exactly when the table says slm (the table's model is the shader's).
// Controls (each must change the light on lit pixels; CONTROL lines): the falloff kind swapped (every variant), the
// albedo squared on skinlm (Revision 1 S6, the 20 skinlm variants), the model swapped (every variant), lowdef
// swapped (every variant, on the SDR run, where the light goes above 1). A control draw that fails is a setup failure,
// never a control that fails as it must.
//   W-L1     designs/d_r1639_1217.md 6.1, stage 1: both probes take the falloff and lowdef from the variant's bridge v38
//            kind word at the pixel's model (kind_decode.hlsli), on a constant SSAO s in {1, 0.5, 0.25, 0} x {HDR, SDR
//            with the colour x 16} x seeds 1-2 (the x16 rows in the positive gate, where the clip bites): bit-exact
//            (fxc rgba, dxc rgb), and in every lowdef variant >= 1 % of the lit SDR values at s > 0 clipped to exactly
//            1. Controls, each must change lit values in every variant of its set (SDR rows): C-W1 lowdef forced false
//            (the 20 lowdef), C-W2 the SSAO after the saturate (the 10 slm lowdef at s 0.5 and 0.25), C-W3 lowdef read
//            from bit 0 (the 10 smooth lowdef and the 10 linear highdef), C-W5 the slm bit read for every model (the 10
//            skinlm lowdef).
// tests.exe <repository> <the dump's cso folder> <folder of dxcompiler.dll and dxil.dll>; exit 0 when every gate passes
// and every control fails.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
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
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT W = 64;
constexpr UINT H = 48;
constexpr size_t PIXELS = size_t(W) * H;
constexpr uint32_t SEEDS = 4;
constexpr uint32_t GROUP = 64;
constexpr uint32_t MODEL_SLM = 1;
constexpr uint32_t MODEL_SKIN = 3;
constexpr uint32_t BAR_ULP = 2;
// hash -> the instruction behind its <= BAR_ULP difference (W1's "with the instruction named").
const std::map<uint32_t, const char*> ULP_INSTRUCTIONS = {};
// W-L1 (kind_decode.hlsli): the v38 kind word's bits and the probes' decode modes.
constexpr uint32_t KIND_LINEAR = 1;
constexpr uint32_t KIND_LOWDEF_SLM = 2;
constexpr uint32_t KIND_LOWDEF_SKIN = 4;
constexpr uint32_t DECODE_DESIGN = 1;
constexpr uint32_t DECODE_MUTANT_BIT0 = 2;     // C-W3
constexpr uint32_t DECODE_MUTANT_SLM_BIT = 3;  // C-W5
constexpr uint32_t NO_KIND = 0xFFFFFFFFu;      // point_light_cs.hlsl: the record's linear_falloff / low_def as given (W1)

// The 40 (shaders/pointlightNN_<hash>.<target>.hlsl; names.tsv's fxc names): "shadow" = the point-shadow family's
// shadowed draw (the gather ones sample the game's point shadow map), lowdef = the draw's output saturated.
struct Variant {
  int index;
  uint32_t hash;
  const char* target;
  bool linear_falloff;
  bool skin;
  bool low_def;
  bool shadow;
};

constexpr std::array<Variant, 40> VARIANTS = {{
    {.index = 0, .hash = 0x6426B042, .target = "ps_4_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 1, .hash = 0x90981DA1, .target = "ps_4_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 2, .hash = 0x89FF812E, .target = "ps_4_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 3, .hash = 0xFD3BF1A8, .target = "ps_4_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 4, .hash = 0x593989DE, .target = "ps_4_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 5, .hash = 0x0D7A1213, .target = "ps_4_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 6, .hash = 0xB8F368CF, .target = "ps_4_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 7, .hash = 0xC9E4E52D, .target = "ps_4_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 8, .hash = 0xF59F5A63, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 9, .hash = 0x80A99678, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 10, .hash = 0xC15B836C, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 11, .hash = 0xC499C463, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 12, .hash = 0x448E583F, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = false, .shadow = true},
    {.index = 13, .hash = 0x3DD3CC25, .target = "ps_4_1", .linear_falloff = true, .skin = true, .low_def = true, .shadow = true},
    {.index = 14, .hash = 0x2F02F050, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = false, .shadow = true},
    {.index = 15, .hash = 0xEA5A7C4F, .target = "ps_4_1", .linear_falloff = true, .skin = false, .low_def = true, .shadow = true},
    {.index = 16, .hash = 0xE521F992, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 17, .hash = 0x27D78FB0, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 18, .hash = 0xD0F7E8B9, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 19, .hash = 0xA932AFD8, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 20, .hash = 0x42375E7D, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = false, .shadow = true},
    {.index = 21, .hash = 0x0CF2D4D9, .target = "ps_4_1", .linear_falloff = false, .skin = true, .low_def = true, .shadow = true},
    {.index = 22, .hash = 0x181545DF, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = false, .shadow = true},
    {.index = 23, .hash = 0xA7D5B0B1, .target = "ps_4_1", .linear_falloff = false, .skin = false, .low_def = true, .shadow = true},
    {.index = 24, .hash = 0x43CA2116, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = false},
    {.index = 25, .hash = 0xBB678513, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = false},
    {.index = 26, .hash = 0x463D51CA, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = false},
    {.index = 27, .hash = 0x194C988B, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = false},
    {.index = 28, .hash = 0x507F23D6, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = false, .shadow = true},
    {.index = 29, .hash = 0x819D9051, .target = "ps_5_0", .linear_falloff = true, .skin = true, .low_def = true, .shadow = true},
    {.index = 30, .hash = 0xD18997A5, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = false, .shadow = true},
    {.index = 31, .hash = 0xB5C224DF, .target = "ps_5_0", .linear_falloff = true, .skin = false, .low_def = true, .shadow = true},
    {.index = 32, .hash = 0x2CDF370B, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = false},
    {.index = 33, .hash = 0xA2EDBD29, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = false},
    {.index = 34, .hash = 0xD17728DD, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = false},
    {.index = 35, .hash = 0x490DFC4B, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = false},
    {.index = 36, .hash = 0xC1FE2079, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = false, .shadow = true},
    {.index = 37, .hash = 0x134C5AA8, .target = "ps_5_0", .linear_falloff = false, .skin = true, .low_def = true, .shadow = true},
    {.index = 38, .hash = 0xE48A600D, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = false, .shadow = true},
    {.index = 39, .hash = 0x5C3798EA, .target = "ps_5_0", .linear_falloff = false, .skin = false, .low_def = true, .shadow = true},
}};

// "linear shadow slm lowdef": the table's variant column and the gates' names.
// A light's v38 kind word as the add-on would send it for a draw of this falloff, model and definition.
uint32_t KindWord(bool linear_falloff, bool skin, bool low_def) {
  return (linear_falloff ? KIND_LINEAR : 0u) | (low_def ? (skin ? KIND_LOWDEF_SKIN : KIND_LOWDEF_SLM) : 0u);
}

std::string Label(const Variant& variant) {
  return std::string(variant.linear_falloff ? "linear" : "smooth") + (variant.shadow ? " shadow " : " ")
         + (variant.skin ? "skinlm " : "slm ") + (variant.low_def ? "lowdef" : "highdef");
}

std::string Name(const Variant& variant) {
  char text[32];
  std::snprintf(text, sizeof(text), "pointlight%02d 0x%08X %s ", variant.index, variant.hash, variant.target);
  return text + Label(variant);
}

// One draw's inputs: textures (rgba32f, W x H), the light, and every constant by its reflected name (32-bit words).
struct Inputs {
  std::array<std::vector<float>, 4> channels;
  std::vector<float> ssao;
  std::vector<uint32_t> models;
  std::array<float, 4> light = {};
  std::array<float, 4> colour = {};
  std::map<std::string, std::vector<uint32_t>> constants;
};

Inputs MakeInputs(uint32_t seed, bool hdr, bool soft_shadows) {
  const auto bits = [](std::initializer_list<float> values) {
    std::vector<uint32_t> words;
    for (const float value : values) {
      words.push_back(std::bit_cast<uint32_t>(value));
    }
    return words;
  };
  std::mt19937 rng(seed * 7919u + 17u);
  const auto unit = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
  // A texel value in [lo, hi], or (1 in 16) exactly lo or hi.
  const auto texel = [&](float lo, float hi) {
    const uint32_t pick = rng() % 32u;
    if (pick == 0u) return lo;
    if (pick == 1u) return hi;
    return unit(lo, hi);
  };
  Inputs inputs;
  for (int channel = 0; channel < 4; ++channel) {
    auto& data = inputs.channels[channel];
    data.resize(PIXELS * 4);
    for (size_t i = 0; i < data.size(); ++i) {
      if (channel == 3) {
        data[i] = unit(0.05f, 0.95f);  // .x the depth
      } else {
        data[i] = texel(0.f, 1.f);
      }
    }
  }
  inputs.ssao.resize(PIXELS * 4);
  for (float& value : inputs.ssao) {
    value = texel(0.f, 1.f);
  }
  inputs.models.resize(PIXELS);
  for (uint32_t& model : inputs.models) {
    model = rng() % 4u;
  }
  // World = (ndc x 2.0, ndc y 1.5, depth x 2) + offsets, a little skewed, w near 1 (row j: dp4 of (ndc, depth, 1)).
  const std::array<float, 3> offset = {unit(-1.f, 1.f), unit(-1.f, 1.f), unit(-0.5f, 0.5f)};
  const std::vector<uint32_t> matrix = bits({2.f, unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), offset[0],
                                              unit(-0.1f, 0.1f), 1.5f, unit(-0.1f, 0.1f), offset[1],
                                              unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), 2.f, offset[2],
                                              unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), 1.f});
  // The light over a random pixel's world point, reach 1.5-4 m (most pixels inside, some outside).
  const float ndc_x = unit(-0.6f, 0.6f);
  const float ndc_y = unit(-0.6f, 0.6f);
  inputs.light = {2.f * ndc_x + offset[0] + unit(-0.5f, 0.5f), 1.5f * ndc_y + offset[1] + unit(-0.5f, 0.5f),
                  1.f + offset[2] - unit(0.4f, 1.6f), unit(1.5f, 4.f)};
  inputs.colour = {unit(0.f, 3.f), unit(0.f, 3.f), unit(0.f, 3.f), 1.f};
  inputs.constants["camera_position"] = bits({unit(-1.f, 1.f), unit(-1.f, 1.f), unit(-4.f, -2.f)});
  inputs.constants["inv_view_projection"] = matrix;
  inputs.constants["g_screen_size"] = bits({float(W), float(H), 1.f / float(W), 1.f / float(H)});
  inputs.constants["g_vpos_texel_offset"] = bits({0.f});
  inputs.constants["g_viewport_offset_scale"] = bits({0.f, 0.f, 1.f, 1.f});
  inputs.constants["g_hdr_on"] = bits({hdr ? 1.f : 0.f});
  inputs.constants["g_shadow_buffer_size"] = bits({32.f, 32.f, 1.f / 32.f, 1.f / 32.f});
  inputs.constants["g_shadow_soft_edges"] = bits({soft_shadows ? 1.f : 0.f});
  inputs.constants["g_light_proj_zw"] = bits({1.001f, -0.1f});
  inputs.constants["g_point_light_shadow_map_sample_bias"] = bits({0.001f});
  // The probe's: the sun texture's texel 2 w (rt_sun.cs_5_0.hlsl: 0.004 with g_hdr_on, else 1).
  inputs.constants["probe_diffuse_scale"] = bits({hdr ? 0.004f : 1.f});
  return inputs;
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// Draws `ps` (its reflection `code`) over the W x H target(s) with `inputs` bound by name; one rgba32f vector per
// render target the shader writes.
std::vector<std::vector<float>> Draw(ID3D11PixelShader* ps, ID3DBlob* code, const Inputs& inputs) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(reflection.GetAddressOf())))) return {};
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  // A vertex shader feeding the pixel shader's own inputs: POSITION2 the light, POSITION1 its colour (flat), else 0.
  std::string outputs;
  std::string body;
  const auto float4_text = [](const std::array<float, 4>& v) {
    std::ostringstream text;
    text.precision(9);
    text << "float4(" << v[0] << "," << v[1] << "," << v[2] << "," << v[3] << ")";
    return text.str();
  };
  for (UINT i = 0; i < shader_desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(i, &parameter);
    const std::string semantic = parameter.SemanticName;
    if (semantic == "SV_Position" || semantic == "SV_POSITION") continue;
    const std::string name = "o" + std::to_string(i);
    outputs += ", out float4 " + name + " : " + semantic + std::to_string(parameter.SemanticIndex);
    std::string value = "float4(0,0,0,0)";
    if (semantic == "POSITION" && parameter.SemanticIndex == 2) value = float4_text(inputs.light);
    if (semantic == "POSITION" && parameter.SemanticIndex == 1) value = float4_text(inputs.colour);
    body += " " + name + " = " + value + ";";
  }
  const std::string source = "void main(uint id : SV_VertexID, out float4 p : SV_Position" + outputs
                             + ") { p = float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0.5, 1);"
                             + body + " }";
  ComPtr<ID3DBlob> vs_code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.c_str(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_code, &errors))) {
    std::printf("FAIL setup: vertex shader %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  // Every Create* below that fails returns {} (the callers' "FAIL setup: a draw").
  ComPtr<ID3D11VertexShader> vs;
  if (FAILED(device->CreateVertexShader(vs_code->GetBufferPointer(), vs_code->GetBufferSize(), nullptr, &vs))) return {};
  context->ClearState();
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  std::vector<ComPtr<ID3D11SamplerState>> samplers;
  const auto texture = [&](DXGI_FORMAT format, UINT width, UINT height, UINT layers, const void* data, UINT pitch,
                           bool array) {
    std::vector<D3D11_SUBRESOURCE_DATA> initial(layers);
    for (UINT l = 0; l < layers; ++l) {
      initial[l] = {.pSysMem = static_cast<const uint8_t*>(data) + (size_t(pitch) * height * l), .SysMemPitch = pitch};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = layers,
                                       .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> made;
    if (FAILED(device->CreateTexture2D(&desc, initial.data(), &made))) return static_cast<ID3D11ShaderResourceView*>(nullptr);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format};
    if (array) {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
      view_desc.Texture2DArray = {.MostDetailedMip = 0, .MipLevels = 1, .FirstArraySlice = 0, .ArraySize = layers};
    } else {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
      view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
    }
    if (FAILED(device->CreateShaderResourceView(made.Get(), &view_desc, views.emplace_back().GetAddressOf()))) {
      return static_cast<ID3D11ShaderResourceView*>(nullptr);
    }
    return views.back().Get();
  };
  // The point shadow map: 32 x 32 x 6, lit everywhere (the depth far past every pixel's).
  const std::vector<float> lit(32 * 32 * 6, 3.4e38f);
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(bind.Name);
      D3D11_SHADER_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      std::vector<uint32_t> data(desc.Size / 4, 0u);
      for (UINT v = 0; v < desc.Variables; ++v) {
        ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        variable->GetDesc(&variable_desc);
        if (const auto found = inputs.constants.find(variable_desc.Name); found != inputs.constants.end()) {
          std::copy_n(found->second.begin(), std::min(found->second.size(), size_t(variable_desc.Size / 4)),
                      data.begin() + variable_desc.StartOffset / 4);
        }
      }
      const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = desc.Size, .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
      if (FAILED(device->CreateBuffer(&buffer_desc, &initial, buffers.emplace_back().GetAddressOf()))) return {};
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                 .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                 .MaxLOD = D3D11_FLOAT32_MAX};
      if ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) {
        desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
      }
      if (FAILED(device->CreateSamplerState(&desc, samplers.emplace_back().GetAddressOf()))) return {};
      context->PSSetSamplers(bind.BindPoint, 1, samplers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      ID3D11ShaderResourceView* view = nullptr;
      if (name.find("shadow_map") != std::string::npos) {
        view = texture(DXGI_FORMAT_R32_FLOAT, 32, 32, 6, lit.data(), 32 * 4, true);
      } else if (name == "probe_models") {
        view = texture(DXGI_FORMAT_R32_UINT, W, H, 1, inputs.models.data(), W * 4, false);
      } else if (name.find("ssao") != std::string::npos) {
        view = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, W, H, 1, inputs.ssao.data(), W * 16, false);
      } else {
        for (int channel = 0; channel < 4; ++channel) {
          if (name.find("channel_" + std::to_string(channel + 1)) == std::string::npos) continue;
          view = texture(DXGI_FORMAT_R32G32B32A32_FLOAT, W, H, 1, inputs.channels[channel].data(), W * 16, false);
        }
      }
      if (view == nullptr) {
        std::printf("FAIL setup: no texture for %s\n", name.c_str());
        return {};
      }
      context->PSSetShaderResources(bind.BindPoint, 1, &view);
    }
  }
  const UINT target_count = shader_desc.OutputParameters;
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1,
                                            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::vector<ComPtr<ID3D11Texture2D>> targets(target_count);
  std::vector<ComPtr<ID3D11RenderTargetView>> target_views(target_count);
  std::vector<ID3D11RenderTargetView*> bound(target_count);
  const float clear[4] = {-7.f, -7.f, -7.f, -7.f};
  for (UINT t = 0; t < target_count; ++t) {
    if (FAILED(device->CreateTexture2D(&target_desc, nullptr, &targets[t]))
        || FAILED(device->CreateRenderTargetView(targets[t].Get(), nullptr, &target_views[t]))) {
      return {};
    }
    context->ClearRenderTargetView(target_views[t].Get(), clear);
    bound[t] = target_views[t].Get();
  }
  context->VSSetShader(vs.Get(), nullptr, 0);
  context->PSSetShader(ps, nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = float(W), .Height = float(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(target_count, bound.data(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  std::vector<std::vector<float>> results(target_count);
  D3D11_TEXTURE2D_DESC read_desc = target_desc;
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  for (UINT t = 0; t < target_count; ++t) {
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&read_desc, nullptr, &staging))) return {};
    context->CopyResource(staging.Get(), targets[t].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    results[t].resize(PIXELS * 4);
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(results[t].data() + size_t(y) * W * 4, static_cast<uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, W * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  return results;
}

struct Distance {
  size_t values = 0;
  size_t apart = 0;  // bits differ (both NaN: equal)
  uint64_t max_ulp = 0;
  size_t lit = 0;  // pixels whose rgb in the game's output is finite, >= 0 (not the clear value -7) and not 0

  void Add(float game, float ours) {
    ++values;
    if (std::bit_cast<uint32_t>(game) == std::bit_cast<uint32_t>(ours) || (std::isnan(game) && std::isnan(ours))) return;
    ++apart;
    // Monotonic key of a float's bits (+0 and -0 the same).
    const auto order_key = [](float value) {
      const uint32_t bits = std::bit_cast<uint32_t>(value);
      return ((bits & 0x80000000u) != 0) ? -int64_t(bits & 0x7FFFFFFFu) : int64_t(bits);
    };
    const uint64_t ulp = (std::isnan(game) || std::isnan(ours)) ? UINT64_MAX : uint64_t(std::llabs(order_key(game) - order_key(ours)));
    max_ulp = std::max(max_ulp, ulp);
  }
  void Add(const Distance& other) {
    values += other.values;
    apart += other.apart;
    max_ulp = std::max(max_ulp, other.max_ulp);
    lit += other.lit;
  }
  [[nodiscard]] std::string Text() const {
    char text[128];
    if (apart == 0) {
      std::snprintf(text, sizeof(text), "BIT-EXACT (%zu values)", values);
    } else if (max_ulp == UINT64_MAX) {
      std::snprintf(text, sizeof(text), "%zu of %zu apart, a NaN against a number", apart, values);
    } else {
      std::snprintf(text, sizeof(text), "%zu of %zu apart, <= %llu ulp", apart, values, static_cast<unsigned long long>(max_ulp));
    }
    return text;
  }
};

// rgba of every pixel (`rgb_only`: rgb), the game's against ours.
Distance Compare(const std::vector<float>& game, const std::vector<float>& ours, bool rgb_only) {
  Distance distance;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const float* g = &game[pixel * 4];
    const float* o = &ours[pixel * 4];
    const bool valid = std::isfinite(g[0]) && std::isfinite(g[1]) && std::isfinite(g[2]) && g[0] >= 0.f && g[1] >= 0.f
                       && g[2] >= 0.f;
    distance.lit += (valid && (g[0] != 0.f || g[1] != 0.f || g[2] != 0.f)) ? 1 : 0;
    for (int channel = 0; channel < (rgb_only ? 3 : 4); ++channel) {
      distance.Add(g[channel], o[channel]);
    }
  }
  return distance;
}

std::string Format(const char* format, auto... values) {
  char text[512];
  std::snprintf(text, sizeof(text), format, values...);
  return text;
}

// The compute probe's record (point_light_cs.hlsl ProbeRecord).
struct ProbeRecord {
  std::array<float, 4> channel_1;
  std::array<float, 4> channel_2;
  std::array<float, 4> channel_3;
  std::array<float, 4> position_ssao;
  std::array<float, 4> light;
  std::array<float, 4> colour_scale;
  std::array<float, 4> camera_position;
  uint32_t model;
  uint32_t linear_falloff;
  uint32_t low_def;
  uint32_t kind;  // NO_KIND: linear_falloff / low_def as given (W1)
};
static_assert(sizeof(ProbeRecord) == 128);

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <the dump's cso folder> <folder of dxcompiler.dll and dxil.dll>\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path cso_folder = argv[2];
  const std::string dxc_folder = argv[3];
  int gates_failed = 0;
  int controls_passed = 0;
  const auto gate = [&](const std::string& what, bool pass, const std::string& detail) {
    std::printf("%s %s: %s\n", pass ? "PASS" : "FAIL", what.c_str(), detail.c_str());
    gates_failed += pass ? 0 : 1;
  };
  const auto control = [&](const std::string& what, bool failed, const std::string& detail) {
    std::printf("CONTROL %s %s: %s\n", failed ? "FAILS as it must" : "PASSED (wrong)", what.c_str(), detail.c_str());
    controls_passed += failed ? 0 : 1;
  };
  const auto setup_failed = [&](const char* what) {
    std::printf("FAIL setup: %s\n", what);
    return 1;
  };
  // W1's bar: bit-exact, else <= BAR_ULP with the instruction named; and the gate line's text.
  const auto bar = [](const Variant& variant, const Distance& total) {
    const auto named = ULP_INSTRUCTIONS.find(variant.hash);
    if (total.apart == 0) return std::pair{true, total.Text()};
    if (named == ULP_INSTRUCTIONS.end()) return std::pair{false, total.Text() + ", no instruction named"};
    return std::pair{total.max_ulp <= BAR_ULP, total.Text() + ", the instruction: " + named->second};
  };
  // WARP until R-626: on the 5090 56 gates fail (fxc skinlm up to 26949 ulp, dxc 32 variants).
  if (FAILED(D3D11CreateDevice(tw_test::Adapter(/*warp=*/true).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    return setup_failed("no D3D11 device");
  }
  const std::filesystem::path probe_ps = repository / "test" / "tw_point_light" / "point_light_ps.hlsl";
  const std::filesystem::path probe_cs = repository / "test" / "tw_point_light" / "point_light_cs.hlsl";

  // fxc: the pixel probe at the three targets (/O3), the compute probe at cs_5_0; no warnings.
  std::map<std::string, std::pair<ComPtr<ID3DBlob>, ComPtr<ID3D11PixelShader>>> probes;
  for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0", "cs_5_0"}) {
    const bool compute = std::string(target) == "cs_5_0";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT compiled = D3DCompileFromFile((compute ? probe_cs : probe_ps).c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                                "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    const std::string message = (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "";
    gate(std::string("static fxc ") + target + " /O3 compiles without warnings", SUCCEEDED(compiled) && message.empty(),
         message.empty() ? "clean" : message);
    if (FAILED(compiled)) return setup_failed("fxc probe");
    if (compute) continue;
    ComPtr<ID3D11PixelShader> ps;
    if (FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps))) return setup_failed("probe pixel shader");
    probes[target] = {code, ps};
  }

  // The game's 40.
  std::vector<std::pair<ComPtr<ID3DBlob>, ComPtr<ID3D11PixelShader>>> games(VARIANTS.size());
  for (const Variant& variant : VARIANTS) {
    std::ifstream file(cso_folder / Format("0x%08X.%s.cso", variant.hash, variant.target), std::ios::binary);
    const std::vector<uint8_t> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11PixelShader> ps;
    if (bytes.empty() || FAILED(D3DCreateBlob(bytes.size(), &code))) return setup_failed("a game shader's DXBC");
    std::memcpy(code->GetBufferPointer(), bytes.data(), bytes.size());
    if (FAILED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &ps))) return setup_failed("a game pixel shader");
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(&reflection));
    D3D11_SHADER_INPUT_BIND_DESC ssao = {};
    const bool binds_ssao = reflection != nullptr && SUCCEEDED(reflection->GetResourceBindingDescByName("s_ssao", &ssao));
    gate("table " + Name(variant), binds_ssao == !variant.skin, binds_ssao ? "binds s_ssao (slm)" : "no s_ssao (skinlm)");
    games[variant.index] = {code, ps};
  }

  // W1 fxc, its controls, and the dxc records.
  struct Run {
    uint32_t seed;
    bool hdr;
  };
  std::vector<Run> runs;
  for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
    for (const bool hdr : {true, false}) {
      runs.push_back({.seed = seed, .hdr = hdr});
    }
  }
  std::vector<Inputs> run_inputs;
  for (const Run& run : runs) {
    run_inputs.push_back(MakeInputs(run.seed, run.hdr, false));
  }
  // game_outputs[variant][run]: target 0.
  std::vector<std::vector<std::vector<float>>> game_outputs(VARIANTS.size());
  // The dxc records' position / SSAO, light and colour per run (the probe's targets 1-3).
  std::vector<std::vector<std::vector<float>>> read_back(runs.size());
  std::vector<Distance> fxc_distances(VARIANTS.size());
  std::vector<std::string> soft_text(VARIANTS.size());
  std::vector<std::string> control_text(VARIANTS.size());
  const auto probe_constants = [](Inputs inputs, uint32_t model, bool linear_falloff, bool low_def, bool squared_albedo) {
    inputs.constants["probe_model"] = {model};
    inputs.constants["probe_linear"] = {linear_falloff ? 1u : 0u};
    inputs.constants["probe_low_def"] = {low_def ? 1u : 0u};
    inputs.constants["probe_squared_albedo"] = {squared_albedo ? 1u : 0u};
    return inputs;
  };
  for (const Variant& variant : VARIANTS) {
    const auto& [game_code, game_ps] = games[variant.index];
    const auto& [probe_code, probe_ps] = probes[variant.target];
    const uint32_t model = variant.skin ? MODEL_SKIN : MODEL_SLM;
    Distance total;
    for (size_t r = 0; r < runs.size(); ++r) {
      const auto game = Draw(game_ps.Get(), game_code.Get(), run_inputs[r]);
      const auto ours = Draw(probe_ps.Get(), probe_code.Get(),
                             probe_constants(run_inputs[r], model, variant.linear_falloff, variant.low_def, false));
      if (game.size() != 1 || ours.size() != 4) return setup_failed("a draw");
      total.Add(Compare(game[0], ours[0], false));
      game_outputs[variant.index].push_back(game[0]);
      if (read_back[r].empty()) {
        read_back[r] = {ours[1], ours[2], ours[3]};
      }
    }
    fxc_distances[variant.index] = total;
    const auto [within, text] = bar(variant, total);
    gate("W1 fxc " + Name(variant), within && total.lit > total.values / 16,
         text + Format(", %.0f%% of pixels lit", 100.0 * double(total.lit) / double(total.values / 4)));
    if (variant.shadow) {
      // The soft path (PCF over the lit map), information only.
      Distance soft;
      for (uint32_t seed = 1; seed <= 2; ++seed) {
        const Inputs inputs = MakeInputs(seed, true, true);
        const auto game = Draw(game_ps.Get(), game_code.Get(), inputs);
        const auto ours = Draw(probe_ps.Get(), probe_code.Get(),
                               probe_constants(inputs, model, variant.linear_falloff, variant.low_def, false));
        if (game.size() != 1 || ours.size() != 4) return setup_failed("a draw");
        soft.Add(Compare(game[0], ours[0], false));
      }
      soft_text[variant.index] = soft.Text();
      std::printf("INFO soft shadows (PCF, lit map) %s: %s\n", Name(variant).c_str(), soft.Text().c_str());
    }
    // Controls (rgb) on run 0's inputs; lowdef swapped on run 1's (SDR) with the colour x 16, so that the light goes
    // above 1 (the random lights seldom do). A draw that fails is a setup failure, not a control that fails.
    Inputs bright = run_inputs[1];
    for (int i = 0; i < 3; ++i) {
      bright.colour[i] *= 16.f;
    }
    const auto bright_game = Draw(game_ps.Get(), game_code.Get(), bright);
    if (bright_game.size() != 1) return setup_failed("a control draw");
    bool control_draw_failed = false;
    const auto control_draw = [&](const Inputs& inputs, const std::vector<float>& game, uint32_t control_model,
                                  bool linear_falloff, bool low_def, bool squared_albedo) {
      const auto ours = Draw(probe_ps.Get(), probe_code.Get(),
                             probe_constants(inputs, control_model, linear_falloff, low_def, squared_albedo));
      if (ours.size() != 4) {
        control_draw_failed = true;
        return Distance{};
      }
      return Compare(game, ours[0], true);
    };
    const auto& game = game_outputs[variant.index][0];
    const Distance swapped_kind = control_draw(run_inputs[0], game, model, !variant.linear_falloff, variant.low_def, false);
    const Distance swapped_model = control_draw(run_inputs[0], game, variant.skin ? MODEL_SLM : MODEL_SKIN,
                                                variant.linear_falloff, variant.low_def, false);
    const Distance swapped_low_def =
        control_draw(bright, bright_game[0], model, variant.linear_falloff, !variant.low_def, false);
    const Distance squared =
        variant.skin ? control_draw(run_inputs[0], game, model, variant.linear_falloff, variant.low_def, true) : Distance{};
    if (control_draw_failed) return setup_failed("a control draw");
    control("kind swapped " + Name(variant), swapped_kind.apart > 0, swapped_kind.Text());
    control("model swapped " + Name(variant), swapped_model.apart > 0, swapped_model.Text());
    control("lowdef swapped " + Name(variant), swapped_low_def.apart > 0, swapped_low_def.Text());
    control_text[variant.index] =
        Format("kind %zu, model %zu, lowdef %zu", swapped_kind.apart, swapped_model.apart, swapped_low_def.apart);
    if (variant.skin) {
      control("albedo squared on skinlm " + Name(variant), squared.apart > 0, squared.Text());
      control_text[variant.index] += Format(", squared albedo %zu", squared.apart);
    }
  }

  // The model: one draw of ours with stencil & 3 at random per pixel against the slm / skinlm pair.
  for (const Variant& slm : VARIANTS) {
    if (slm.skin) continue;
    const auto twin = std::find_if(VARIANTS.begin(), VARIANTS.end(), [&](const Variant& other) {
      return other.skin && other.linear_falloff == slm.linear_falloff && other.low_def == slm.low_def
             && other.shadow == slm.shadow && std::string(other.target) == slm.target;
    });
    if (twin == VARIANTS.end()) return setup_failed("an slm variant's skinlm twin");
    const auto& [probe_code, probe_ps] = probes[slm.target];
    Distance pair;
    size_t zero_apart = 0;
    for (size_t r = 0; r < 2; ++r) {
      const auto ours = Draw(probe_ps.Get(), probe_code.Get(), probe_constants(run_inputs[r], 0u, slm.linear_falloff, slm.low_def, false));
      if (ours.size() != 4) return setup_failed("a draw");
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const uint32_t model = run_inputs[r].models[pixel];
        for (int channel = 0; channel < 3; ++channel) {
          const float value = ours[0][pixel * 4 + channel];
          if (model == MODEL_SLM) {
            pair.Add(game_outputs[slm.index][r][pixel * 4 + channel], value);
          } else if (model == MODEL_SKIN) {
            pair.Add(game_outputs[twin->index][r][pixel * 4 + channel], value);
          } else {
            zero_apart += std::bit_cast<uint32_t>(value) != 0u ? 1 : 0;
          }
        }
      }
    }
    gate(Format("model stencil & 3 pointlight%02d / pointlight%02d", slm.index, twin->index), pair.apart == 0 && zero_apart == 0,
         pair.Text() + Format("; stencil 0 / 2: %zu rgb values not 0", zero_apart));
  }

  // W-L1 (stage 1): the inputs (sets ordered by seed, then HDR / SDR, then s as KIND_SSAO), the game's outputs, the
  // probe's reads for the dxc records, and the controls.
  struct KindRun {
    uint32_t seed;
    bool hdr;
    float ssao;
  };
  constexpr std::array<float, 4> KIND_SSAO = {1.f, 0.5f, 0.25f, 0.f};
  std::vector<KindRun> kind_runs;
  std::vector<Inputs> kind_inputs;
  for (uint32_t seed = 1; seed <= 2; ++seed) {
    for (const bool hdr : {true, false}) {
      for (const float ssao : KIND_SSAO) {
        kind_runs.push_back({.seed = seed, .hdr = hdr, .ssao = ssao});
        Inputs inputs = MakeInputs(seed, hdr, false);
        std::fill(inputs.ssao.begin(), inputs.ssao.end(), ssao);
        if (!hdr) {
          for (int i = 0; i < 3; ++i) {
            inputs.colour[i] *= 16.f;
          }
        }
        kind_inputs.push_back(std::move(inputs));
      }
    }
  }
  const auto kind_constants = [](Inputs inputs, uint32_t model, uint32_t kind, uint32_t decode) {
    inputs.constants["probe_model"] = {model};
    inputs.constants["probe_kind"] = {kind};
    inputs.constants["probe_decode"] = {decode};
    return inputs;
  };
  std::vector<std::vector<std::vector<float>>> kind_game_outputs(VARIANTS.size());
  std::vector<std::vector<std::vector<float>>> kind_read_back(kind_runs.size());
  std::vector<std::string> kind_fxc_text(VARIANTS.size());
  std::vector<std::string> kind_clip_text(VARIANTS.size(), "-");
  std::vector<std::string> kind_control_text(VARIANTS.size());
  for (const Variant& variant : VARIANTS) {
    const auto& [game_code, game_ps] = games[variant.index];
    const auto& [probe_code, probe_ps] = probes[variant.target];
    const uint32_t model = variant.skin ? MODEL_SKIN : MODEL_SLM;
    const uint32_t kind = KindWord(variant.linear_falloff, variant.skin, variant.low_def);
    Distance total;
    size_t clipped = 0;
    size_t clip_lit = 0;  // the lit rgb values of the SDR rows with s > 0
    std::vector<std::vector<float>> probe_outputs(kind_runs.size());
    for (size_t r = 0; r < kind_runs.size(); ++r) {
      const auto game = Draw(game_ps.Get(), game_code.Get(), kind_inputs[r]);
      const auto ours = Draw(probe_ps.Get(), probe_code.Get(), kind_constants(kind_inputs[r], model, kind, DECODE_DESIGN));
      if (game.size() != 1 || ours.size() != 4) return setup_failed("a W-L1 draw");
      total.Add(Compare(game[0], ours[0], false));
      if (!kind_runs[r].hdr && kind_runs[r].ssao > 0.f) {
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          for (int channel = 0; channel < 3; ++channel) {
            const float value = game[0][pixel * 4 + channel];
            clip_lit += (std::isfinite(value) && value > 0.f) ? 1 : 0;
            clipped += (value == 1.f) ? 1 : 0;
          }
        }
      }
      kind_game_outputs[variant.index].push_back(game[0]);
      probe_outputs[r] = ours[0];
      if (kind_read_back[r].empty()) {
        kind_read_back[r] = {ours[1], ours[2], ours[3]};
      }
    }
    const auto [within, text] = bar(variant, total);
    kind_fxc_text[variant.index] = text;
    // Lit: over the 16 sets (the slm ones at s 0 are dark), at least 1 / 8 of the pixels.
    gate("W-L1 fxc " + Name(variant), within && total.lit > total.values / 32,
         text + Format(", %.0f%% of pixels lit", 100.0 * double(total.lit) / double(total.values / 4)));
    if (variant.low_def) {
      const double share = (clip_lit == 0) ? 0.0 : double(clipped) / double(clip_lit);
      kind_clip_text[variant.index] = Format("%.1f%%", 100.0 * share);
      gate("W-L1 the clip in the positive gate " + Name(variant), share >= 0.01,
           Format("%zu of %zu lit SDR values (s > 0) clipped to exactly 1", clipped, clip_lit));
    }
    // Controls (rgb) on the SDR rows. C-W2's mutant: ours at s 1 (the same seed's SDR set) times s.
    Distance no_lowdef;
    Distance ssao_after;
    Distance bit0;
    Distance slm_bit;
    bool control_draw_failed = false;
    for (size_t r = 0; r < kind_runs.size(); ++r) {
      if (kind_runs[r].hdr) continue;
      const auto& game = kind_game_outputs[variant.index][r];
      const auto control_draw = [&](const Inputs& inputs) {
        const auto ours = Draw(probe_ps.Get(), probe_code.Get(), inputs);
        if (ours.size() != 4) {
          control_draw_failed = true;
          return Distance{};
        }
        return Compare(game, ours[0], true);
      };
      if (variant.low_def) {
        no_lowdef.Add(control_draw(probe_constants(kind_inputs[r], model, variant.linear_falloff, false, false)));
      }
      if (variant.low_def && !variant.skin && (kind_runs[r].ssao == 0.5f || kind_runs[r].ssao == 0.25f)) {
        const size_t at_one = r - (r % KIND_SSAO.size());
        if (kind_runs[at_one].ssao != 1.f) return setup_failed("W-L1's set order");
        std::vector<float> mutant = probe_outputs[at_one];
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          for (int channel = 0; channel < 3; ++channel) {
            mutant[pixel * 4 + channel] *= kind_runs[r].ssao;
          }
        }
        ssao_after.Add(Compare(game, mutant, true));
      }
      if (variant.low_def != variant.linear_falloff) {
        bit0.Add(control_draw(kind_constants(kind_inputs[r], model, kind, DECODE_MUTANT_BIT0)));
      }
      if (variant.low_def && variant.skin) {
        slm_bit.Add(control_draw(kind_constants(kind_inputs[r], model, kind, DECODE_MUTANT_SLM_BIT)));
      }
    }
    if (control_draw_failed) return setup_failed("a W-L1 control draw");
    std::string controls;
    const auto add_control = [&](const char* name, const Distance& distance, const char* short_name) {
      control(std::string(name) + " " + Name(variant), distance.apart > 0, distance.Text());
      controls += Format("%s%s %zu", controls.empty() ? "" : ", ", short_name, distance.apart);
    };
    if (variant.low_def) add_control("C-W1 lowdef forced false", no_lowdef, "C-W1");
    if (variant.low_def && !variant.skin) add_control("C-W2 the SSAO after the saturate", ssao_after, "C-W2");
    if (variant.low_def != variant.linear_falloff) add_control("C-W3 lowdef read from bit 0", bit0, "C-W3");
    if (variant.low_def && variant.skin) add_control("C-W5 the slm bit for every model", slm_bit, "C-W5");
    kind_control_text[variant.index] = controls.empty() ? "-" : controls;
  }

  // dxc (-O3 as the helper's build.ps1): cs_6_9 (the helper's OMM builds) compiled, cs_6_5 run on D3D12 WARP over the
  // records of every run x the 8 (model, falloff, lowdef) combinations.
  std::vector<std::string> dxc_text(VARIANTS.size(), "-");
  std::vector<std::string> kind_dxc_text(VARIANTS.size(), "-");
  {
    if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return setup_failed("no dxil.dll");
    const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
    if (dxc_module == nullptr) return setup_failed("no dxcompiler.dll");
    const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
    if (dxc_create == nullptr) return setup_failed("no DxcCreateInstance");
    ComPtr<IDxcUtils> utils;
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcIncludeHandler> includes;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) || FAILED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))
        || FAILED(utils->CreateDefaultIncludeHandler(&includes))) {
      return setup_failed("dxc instances");
    }
    if (FAILED(utils->LoadFile(probe_cs.c_str(), nullptr, &source))) return setup_failed("dxc probe source");
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    const auto compile = [&](const wchar_t* target, const char* name) {
      std::vector<LPCWSTR> arguments = {probe_cs.c_str(), L"-T", target, L"-E", L"main", L"-O3"};
      ComPtr<IDxcResult> result;
      HRESULT status = E_FAIL;
      ComPtr<IDxcBlob> object;
      if (FAILED(compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)))
          || FAILED(result->GetStatus(&status))) {
        std::printf("FAIL setup: dxc %s compile call\n", name);
        return object;
      }
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      const std::string error_text = (errors != nullptr && errors->GetStringLength() > 0) ? errors->GetStringPointer() : "";
      gate(std::string("static dxc ") + name + " -O3 compiles without warnings", SUCCEEDED(status) && error_text.empty(),
           error_text.empty() ? "clean" : error_text);
      if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
      return object;
    };
    if (compile(L"cs_6_9", "cs_6_9") == nullptr) return setup_failed("dxc cs_6_9");
    const ComPtr<IDxcBlob> object = compile(L"cs_6_5", "cs_6_5");
    if (object == nullptr) return setup_failed("dxc cs_6_5");

    // Records of set r's probe reads (`reads[r]`: the pixel probe's targets 1-3), combination c (bit 0 skinlm, bit 1
    // linear, bit 2 lowdef), pixel p at ((r * 8 + c) * PIXELS + p). `kinds`: W-L1's records carry the combination's v38
    // kind word (the probe decodes it), W1's NO_KIND.
    const auto make_records = [](const std::vector<Inputs>& sets, const std::vector<std::vector<std::vector<float>>>& reads, bool kinds) {
      std::vector<ProbeRecord> records(sets.size() * 8 * PIXELS);
      for (size_t r = 0; r < sets.size(); ++r) {
        const Inputs& inputs = sets[r];
        for (uint32_t c = 0; c < 8; ++c) {
          for (size_t p = 0; p < PIXELS; ++p) {
            ProbeRecord& record = records[(r * 8 + c) * PIXELS + p];
            std::memcpy(record.channel_1.data(), &inputs.channels[0][p * 4], 16);
            std::memcpy(record.channel_2.data(), &inputs.channels[1][p * 4], 16);
            std::memcpy(record.channel_3.data(), &inputs.channels[2][p * 4], 16);
            std::memcpy(record.position_ssao.data(), &reads[r][0][p * 4], 16);
            std::memcpy(record.light.data(), &reads[r][1][p * 4], 16);
            std::memcpy(record.colour_scale.data(), &reads[r][2][p * 4], 16);
            record.colour_scale[3] = std::bit_cast<float>(inputs.constants.at("probe_diffuse_scale")[0]);
            for (int i = 0; i < 3; ++i) {
              record.camera_position[i] = std::bit_cast<float>(inputs.constants.at("camera_position")[i]);
            }
            const bool skin = (c & 1u) != 0;
            record.model = skin ? MODEL_SKIN : MODEL_SLM;
            record.linear_falloff = (c >> 1) & 1u;
            record.low_def = (c >> 2) & 1u;
            record.kind = kinds ? KindWord(record.linear_falloff != 0, skin, record.low_def != 0) : NO_KIND;
          }
        }
      }
      return records;
    };
    static_assert((size_t(W) * H) % GROUP == 0);

    // D3D12CreateDevice(nullptr) would take the default adapter: no adapter is a setup failure.
    // WARP until R-626: as the D3D11 device above.
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(/*warp=*/true);
    if (adapter == nullptr) return setup_failed("no D3D12 adapter");
    ComPtr<ID3D12Device> device12;
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device12)))) return setup_failed("no D3D12 device");
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))
        || FAILED(device12->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) {
      return setup_failed("D3D12 root signature");
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
        .pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(device12->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))) return setup_failed("D3D12 pipeline");
    const auto buffer = [&](size_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
      const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1,
                                        .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
      ComPtr<ID3D12Resource> resource;
      device12->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
      return resource;
    };
    // The probe over `records`; the lights (rgba32f a record), empty on a failure (its reason printed).
    const auto dispatch = [&](const std::vector<ProbeRecord>& records) {
      std::vector<float> lights;
      const auto failed = [&](const char* what) {
        std::printf("FAIL setup: %s\n", what);
        return std::vector<float>{};
      };
      const size_t input_size = records.size() * sizeof(ProbeRecord);
      const size_t output_size = records.size() * 16;
      const ComPtr<ID3D12Resource> upload = buffer(input_size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
      const ComPtr<ID3D12Resource> output = buffer(output_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                   D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const ComPtr<ID3D12Resource> readback = buffer(output_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
      if (upload == nullptr || output == nullptr || readback == nullptr) return failed("D3D12 buffers");
      void* mapped = nullptr;
      if (FAILED(upload->Map(0, nullptr, &mapped))) return failed("D3D12 upload map");
      std::memcpy(mapped, records.data(), input_size);
      upload->Unmap(0, nullptr);
      ComPtr<ID3D12CommandQueue> queue;
      const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> list;
      ComPtr<ID3D12Fence> fence;
      if (FAILED(device12->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))
          || FAILED(device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
          || FAILED(device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)))
          || FAILED(device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
        return failed("D3D12 queue, allocator, list or fence");
      }
      list->SetComputeRootSignature(root.Get());
      list->SetComputeRootShaderResourceView(0, upload->GetGPUVirtualAddress());
      list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
      list->Dispatch(static_cast<UINT>(records.size() / GROUP), 1, 1);
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = output.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                             .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                             .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
      list->ResourceBarrier(1, &barrier);
      list->CopyResource(readback.Get(), output.Get());
      if (FAILED(list->Close())) return failed("D3D12 list close");
      ID3D12CommandList* lists[] = {list.Get()};
      queue->ExecuteCommandLists(1, lists);
      if (FAILED(queue->Signal(fence.Get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr))) return failed("D3D12 fence wait");
      if (FAILED(device12->GetDeviceRemovedReason())) return failed("D3D12 device removed");
      lights.resize(records.size() * 4);
      const D3D12_RANGE read_range = {.Begin = 0, .End = output_size};
      if (FAILED(readback->Map(0, &read_range, &mapped))) return failed("D3D12 readback map");
      std::memcpy(lights.data(), mapped, output_size);
      const D3D12_RANGE written = {.Begin = 0, .End = 0};
      readback->Unmap(0, &written);
      return lights;
    };
    // Each variant's rgb over its sets against the game's outputs (`outputs[variant][r]`).
    const auto variant_distance = [](const Variant& variant, const std::vector<float>& lights, size_t sets,
                                     const std::vector<std::vector<std::vector<float>>>& outputs) {
      const uint32_t c = (variant.skin ? 1u : 0u) | (variant.linear_falloff ? 2u : 0u) | (variant.low_def ? 4u : 0u);
      Distance total;
      for (size_t r = 0; r < sets; ++r) {
        const std::vector<float> ours(lights.begin() + ptrdiff_t((r * 8 + c) * PIXELS * 4), lights.begin() + ptrdiff_t((r * 8 + c + 1) * PIXELS * 4));
        total.Add(Compare(outputs[variant.index][r], ours, true));
      }
      return total;
    };

    const std::vector<float> lights = dispatch(make_records(run_inputs, read_back, false));
    if (lights.empty()) return setup_failed("the W1 dispatch");
    for (const Variant& variant : VARIANTS) {
      const auto [within, text] = bar(variant, variant_distance(variant, lights, runs.size(), game_outputs));
      dxc_text[variant.index] = text;
      gate("W1 dxc cs_6_5 (D3D12, rgb) " + Name(variant), within, text);
    }
    const std::vector<float> kind_lights = dispatch(make_records(kind_inputs, kind_read_back, true));
    if (kind_lights.empty()) return setup_failed("the W-L1 dispatch");
    for (const Variant& variant : VARIANTS) {
      const auto [within, text] = bar(variant, variant_distance(variant, kind_lights, kind_runs.size(), kind_game_outputs));
      kind_dxc_text[variant.index] = text;
      gate("W-L1 dxc cs_6_5 (D3D12, rgb) " + Name(variant), within, text);
    }
  }

  std::printf("\n| # | hash | target | variant | W1 fxc | dxc cs_6_5 (rgb) | soft PCF | controls apart |\n|---|---|---|---|---|---|---|---|\n");
  for (const Variant& variant : VARIANTS) {
    std::printf("| %02d | 0x%08X | %s | %s | %s | %s | %s | %s |\n", variant.index, variant.hash, variant.target,
                Label(variant).c_str(), bar(variant, fxc_distances[variant.index]).second.c_str(), dxc_text[variant.index].c_str(),
                soft_text[variant.index].empty() ? "-" : soft_text[variant.index].c_str(), control_text[variant.index].c_str());
  }
  std::printf("\n| # | hash | variant | W-L1 fxc | W-L1 dxc cs_6_5 (rgb) | clipped (SDR, s > 0) | controls apart |\n|---|---|---|---|---|---|---|\n");
  for (const Variant& variant : VARIANTS) {
    std::printf("| %02d | 0x%08X | %s | %s | %s | %s | %s |\n", variant.index, variant.hash, Label(variant).c_str(),
                kind_fxc_text[variant.index].c_str(), kind_dxc_text[variant.index].c_str(), kind_clip_text[variant.index].c_str(),
                kind_control_text[variant.index].c_str());
  }
  const bool all_ok = gates_failed == 0 && controls_passed == 0;
  std::printf("\n%s: %d gate(s) failed, %d control(s) passed that must fail\n", all_ok ? "ALL OK" : "NOT OK", gates_failed, controls_passed);
  return all_ok ? 0 : 1;
}
