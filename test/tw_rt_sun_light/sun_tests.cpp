/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Bar A-4b (R-2545, step A1), written before the first run: src/games/twattila/tw_sun_light.hlsli against Attila's own
// high-definition sun shaders on the graphics card. Each is drawn (D3D11) over the same surfaces with the whole sun (no
// shadow cascade: shadow 1) and with none (a shadow map that covers all: shadow 0); the difference is the sun's light, and
// the function's must be within one step of a 16-bit float of it (a step at the game's own value) on every surface.
// The surfaces: random texels, a third of them with the sun within 3 degrees of the horizon, a third past it, eight sun
// directions, HDR and SDR constants; once without ambient light (shadow 0 must then draw 0: the difference is exact), once
// with it (a step at the drawn sum).
// The shaders are drawn as shipped, and once more with refactoringAllowed cleared (test/tw_point_light says why): what the
// driver's fusing of their instructions costs is the difference of the two, printed in 32-bit steps (ulp).
// The skin's two parts apart (the whole sun shows only their sum): the same surfaces drawn in a half shadow of strength s must
// be rest x s + lobe x s x s within one step. s is measured at each pixel: the same surface without light from behind (channel
// 3's z 0: no lobe), in the half shadow over in the whole sun.
// Must fail: the skin's light past the horizon cut to 0; the sun's colour x 0.5; 2 % of the skin's rest counted as lobe (their
// sum stays right).
// The sun's share out of the torches' memory at the sun draws (R-2545, step A3): the same builds as the add-on patches them for Attila 64
// (screen_space_shadows.hpp Patch, `above_one`) with 1 - K at t49, in the whole sun and in a half shadow. K 0 to 1: the picture of the patch
// before, bit for bit; where the driver fuses once the saturate is gone (any pixel apart), at most one 16-bit float step as shipped and bit
// for bit without refactoringAllowed (rule of 12-25, before the first run). K 4: 4 times K 1's, relative 1e-4, the skins' light from behind
// included. Must fail: the patch before at K 4.
// The sun on cloth at the sun draws (R-2749; NVIDIA room: none has the game's own shader in it): the standard builds as the add-on patches them
// for Attila 64 (`through_sheets`), t50's alpha the share s. The bars, before the first run: alpha 0 (nothing bound) and 1 (an older helper's)
// as A3's K 0 to 1. Alpha 89 / 255: where the sun is in front, the picture without it less s x its matte light (the same surfaces without
// channel 3's rgb: no shine); where it is behind, s x K x (1 - reflectance) x albedo^2 x |cosine| x the sun; each within one 16-bit step of the
// game's value (at least 2^-20), at K 1 and 0.5; beside the ambient light the same light added, within two; at K 0 nothing. The memory's
// function (TW_POINT_LIGHT_THROUGH) within one step of the drawn light. Must fail: the patch without the split; the whole light x (1 - s), its
// shine too; the share x the cloth's colour, which the matte light has already.
// "patches" in the place of the dxc folder: only what needs no card: in every standard build of addon.cpp's table (the multisampled and
// low-definition ones too) the split is five instructions more and one operand changed; the water's two mirror views take no patch.
// SunLightWeight: above 0 wherever the game adds light, 0 for a texel without a normal (NaN), never below 0.
// Not drawn: the 12 multisampled builds (the same steps once a sample, read side by side with their twins here).

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/games/twattila/screen_space_shadows.hpp"
#include "../tw_particle_history/mock_reshade.hpp"
#include "../tw_rt_neeat/gpu.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Sun term test";  // utils/settings.hpp's, behind screen_space_shadows.hpp

namespace {

using gpu::ComPtr;

constexpr uint32_t WIDTH = 128;
constexpr uint32_t HEIGHT = 64;
constexpr uint32_t PIXELS = WIDTH * HEIGHT;
constexpr uint32_t SLM = 1;  // tw_point_light.hlsli's models
constexpr uint32_t SKIN = 3;
constexpr uint32_t NO_NORMAL = 5;  // this pixel's normal has no length
constexpr float SHEET_SHARE = 89.f / 255.f;  // rt_scene.hlsli THIN_TRANSMITTANCE as the filter's 8 bits keep it

struct Shader {
  uint32_t hash;
  const char* target;
  uint32_t model;
  bool shadow;  // false: the build without shadows, its sun always whole
};
constexpr std::array<Shader, 13> SHADERS = {{
    {0xC64DB947, "ps_5_0", SLM, true},
    {0xE7BAB48E, "ps_4_1", SLM, true},
    {0x4816852C, "ps_4_0", SLM, true},
    {0x95A706E4, "ps_4_0", SLM, true},
    {0xFE8DFAA1, "ps_4_0", SLM, true},
    {0x837C91EB, "ps_4_0", SLM, false},
    {0x9ECED7F8, "ps_4_0", SLM, false},  // reads no shadow and no overlay
    {0x00D1F51E, "ps_5_0", SKIN, true},
    {0x6202730B, "ps_4_1", SKIN, true},
    {0xBA04D236, "ps_4_0", SKIN, true},
    {0xCC911898, "ps_4_0", SKIN, true},
    {0xDF104626, "ps_4_0", SKIN, true},
    {0x592DA747, "ps_4_0", SKIN, false},
}};

using Float4 = std::array<float, 4>;

struct SurfaceRecord {
  Float4 channel_1;
  Float4 channel_2;
  Float4 channel_3;
  Float4 depth;
};
struct LightRecord {
  std::array<float, 3> light;
  float weight;
  std::array<float, 3> lobe;
  float n_dot_l;
};

struct Case {
  uint32_t model = SLM;
  bool hdr = true;
  bool ambient = false;
  std::array<float, 3> sun_direction = {};
  std::array<float, 3> sun_colour = {};
  std::vector<SurfaceRecord> surfaces;
};

// sun_cs.hlsl's, and the camera of every case.
struct Probe {
  std::array<Float4, 4> inv_view_projection = {{{90.f, 4.f, -7.f, 12.f}, {3.f, 40.f, 11.f, 20.f}, {-6.f, 25.f, 160.f, -30.f}, {0.01f, 0.02f, 0.05f, 1.f}}};
  std::array<float, 3> camera_position = {11.f, 37.f, -52.f};
  uint32_t model = 0;
  std::array<float, 3> sun_direction = {};
  float diffuse_scale = 0.f;
  std::array<float, 3> sun_colour = {};
  uint32_t width = WIDTH;
  uint32_t height = HEIGHT;
  std::array<uint32_t, 3> pad = {};
};

Case MakeCase(uint32_t seed, uint32_t model, bool hdr, bool ambient) {
  std::mt19937 generator(seed * 977 + model);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::normal_distribution<double> gauss;
  const auto direction = [&] {
    std::array<double, 3> value = {gauss(generator), gauss(generator), gauss(generator)};
    const double length = std::sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
    for (double& part : value) part /= length;
    return value;
  };
  Case result = {.model = model, .hdr = hdr, .ambient = ambient};
  std::array<double, 3> to_sun = direction();
  to_sun[1] = std::abs(to_sun[1]);
  for (int axis = 0; axis < 3; ++axis) {
    result.sun_direction[axis] = float(-to_sun[axis]);
    result.sun_colour[axis] = (hdr ? 900.f : 2.f) * (0.5f + 0.5f * unit(generator));  // the game's: hundreds with HDR
  }
  for (uint32_t index = 0; index < PIXELS; ++index) {
    std::array<double, 3> normal = direction();
    if (index % 3 != 0) {
      // Its angle to the sun: within 3 degrees of the horizon, or anywhere past it.
      double along = 0.0;
      for (int axis = 0; axis < 3; ++axis) along += normal[axis] * to_sun[axis];
      double across = 0.0;
      for (int axis = 0; axis < 3; ++axis) {
        normal[axis] -= along * to_sun[axis];
        across += normal[axis] * normal[axis];
      }
      const double wanted = (index % 3 == 1) ? std::sin((unit(generator) - 0.5) * 6.0 * std::numbers::pi / 180.0) : -double(unit(generator));
      for (int axis = 0; axis < 3; ++axis) normal[axis] = normal[axis] / std::sqrt(across) * std::sqrt(1.0 - wanted * wanted) + to_sun[axis] * wanted;
    }
    SurfaceRecord surface;
    for (int axis = 0; axis < 3; ++axis) surface.channel_1[axis] = float(normal[axis] * 0.5 + 0.5);
    for (int part = 0; part < 4; ++part) {
      surface.channel_2[part] = unit(generator);
      surface.channel_3[part] = unit(generator);
    }
    surface.channel_1[3] = unit(generator);
    if (index % 2 == 0) {  // as stored in 8 bits, the ends of the range among them
      for (Float4* channel : {&surface.channel_1, &surface.channel_2, &surface.channel_3}) {
        for (float& value : *channel) value = std::round(value * 255.f) / 255.f;
      }
    }
    if (model == SLM) {
      if (index % 5 != 0) surface.channel_2[3] *= 0.1f;
      surface.channel_3[3] = 0.f;  // no overlay on this pixel
    } else if (index % 7 == 0) {
      surface.channel_3[2] = 0.f;  // no light from behind: the rest alone
    }
    if (index == NO_NORMAL) surface.channel_1 = {0.5f, 0.5f, 0.5f, 0.5f};
    surface.depth = {unit(generator), 0.f, 0.f, 0.f};
    result.surfaces.push_back(surface);
  }
  return result;
}

// D3DCompile's own include handler looks beside the compiled file only; an include of an include lies beside its own parent.
class Includes : public ID3DInclude {
 public:
  explicit Includes(const std::filesystem::path& top) : folders_({top.parent_path()}) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* size) noexcept override {
    for (size_t index = folders_.size(); index-- > 0;) {
      const std::filesystem::path path = folders_[index] / name;
      std::ifstream file(path, std::ios::binary);
      if (!file) continue;
      folders_.push_back(path.parent_path());
      texts_.push_back(std::make_unique<std::string>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
      *data = texts_.back()->data();
      *size = static_cast<UINT>(texts_.back()->size());
      return S_OK;
    }
    return E_FAIL;
  }

  HRESULT __stdcall Close(LPCVOID) noexcept override {
    folders_.pop_back();
    return S_OK;
  }

 private:
  std::vector<std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

class Game {
 public:
  explicit Game(std::filesystem::path folder) : folder_(std::move(folder)) {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    if (adapter == nullptr) gpu::Fail("no adapter");
    Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_), "D3D11 device");
    static constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0.5, 1); }";
    ComPtr<ID3DBlob> code;
    Check(D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr), "vertex shader");
    Check(device_->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_), "vertex shader");
  }

  struct Loaded {
    ComPtr<ID3D11ShaderReflection> reflection;
    ComPtr<ID3D11PixelShader> pixel;
  };

  // What the add-on makes of the shader for the sun's occlusion at t49 (screen_space_shadows.hpp OnCreatePipeline for this row).
  enum class SunPatch { NONE, TO_ONE, ABOVE_ONE, SHEETS };

  Loaded Load(const Shader& shader, bool as_shipped, SunPatch patch = SunPatch::NONE) {
    std::ifstream file(folder_ / std::format("0x{:08X}.{}.cso", shader.hash, shader.target), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.empty()) gpu::Fail(std::format("no {:08X} in the dump", shader.hash));
    Loaded loaded;
    Check(D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(&loaded.reflection)), "reflection");
    if (patch != SunPatch::NONE) {
      const bool whole_light = shader.model == SKIN && shader.shadow;  // light_bounce::SunDraw::whole_light; without a shadow: shadowless
      bytes = twattila::screen_space_shadows::internal::Patch(bytes, false, 1, false, whole_light, whole_light || !shader.shadow, 0, {}, false,
                                                              patch != SunPatch::TO_ONE, patch == SunPatch::SHEETS);
      if (bytes.empty()) gpu::Fail(std::format("{:08X} takes no patch", shader.hash));
    }
    if (!as_shipped) {
      twattila::dxbc::Program program = twattila::dxbc::Read(bytes);
      // A shader without the declaration has no flag set: it is the unfused form already.
      if (program.tokens.size() > 2 && (program.tokens[2] & 0x7FF) == twattila::dxbc::OP_DCL_GLOBAL_FLAGS) {
        program.tokens[2] &= ~(uint32_t{1} << 11);
        bytes = twattila::dxbc::Write(bytes, program);
      }
    }
    Check(device_->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &loaded.pixel), "pixel shader");
    return loaded;
  }

  // The shader's rgb over the case's surfaces. `cascades` 0: shadow 1; else every pixel in the first one, at the middle of a
  // map whose neighbours, columns and channels, have the two depths by turns: the builds average four neighbours, four channels
  // of one texel, or (BA04D236) take the map's own number for the shadow.
  // `occlusion`: the patched builds' at t49 (0: the whole sun, as with nothing bound), `sheet_share` t50's alpha (0: nothing bound).
  std::vector<Float4> Draw(const Loaded& shader, const Case& surfaces, float cascades, std::array<float, 2> map_depths, float occlusion = 0.f, float sheet_share = 0.f) {
    context_->ClearState();
    std::vector<ComPtr<ID3D11Buffer>> buffers;
    std::vector<ComPtr<ID3D11SamplerState>> samplers;
    std::vector<ComPtr<ID3D11ShaderResourceView>> views;
    D3D11_SHADER_DESC shader_desc = {};
    shader.reflection->GetDesc(&shader_desc);
    // Two builds (95A706E4, DF104626) read four neighbours of the shadow map from one texel's channels (AMD's old Fetch4), so
    // the map has four; a comparing sampler takes one channel only.
    bool compares = false;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      shader.reflection->GetResourceBindingDesc(index, &bind);
      compares = compares || (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
    }
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      shader.reflection->GetResourceBindingDesc(index, &bind);
      const std::string name = bind.Name;
      if (bind.Type == D3D_SIT_CBUFFER) {
        ID3D11ShaderReflectionConstantBuffer* buffer = shader.reflection->GetConstantBufferByName(bind.Name);
        D3D11_SHADER_BUFFER_DESC desc = {};
        buffer->GetDesc(&desc);
        std::vector<uint8_t> bytes((desc.Size + 15u) & ~15u);
        for (const auto& [variable_name, value] : Constants(surfaces, cascades)) {
          D3D11_SHADER_VARIABLE_DESC variable = {};
          if (FAILED(buffer->GetVariableByName(variable_name.c_str())->GetDesc(&variable))) continue;
          std::memcpy(bytes.data() + variable.StartOffset, value.data(), std::min<size_t>(variable.Size, value.size() * sizeof(float)));
        }
        const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = UINT(bytes.size()), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
        Check(device_->CreateBuffer(&buffer_desc, &data, &buffers.emplace_back()), "constants");
        context_->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
      } else if (bind.Type == D3D_SIT_SAMPLER) {
        D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
        if ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        Check(device_->CreateSamplerState(&desc, &samplers.emplace_back()), "sampler");
        context_->PSSetSamplers(bind.BindPoint, 1, samplers.back().GetAddressOf());
      } else {
        const bool shadow_map = name.find("ShadowBuffer") != std::string::npos;
        std::vector<Float4> texels(PIXELS, Float4{1.f, 1.f, 1.f, 1.f});
        for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
          for (uint32_t channel = 0; shadow_map && channel < 4; ++channel) texels[pixel][channel] = map_depths[(pixel + channel) % 2];
          const SurfaceRecord& surface = surfaces.surfaces[pixel];
          if (name.find("channel_1") != std::string::npos) texels[pixel] = surface.channel_1;
          if (name.find("channel_2") != std::string::npos) texels[pixel] = surface.channel_2;
          if (name.find("channel_3") != std::string::npos) texels[pixel] = surface.channel_3;
          if (name.find("channel_4") != std::string::npos) texels[pixel] = surface.depth;
        }
        views.push_back(View(texels, bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE, shadow_map && compares));
        context_->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
      }
    }
    if (occlusion != 0.f) {
      views.push_back(View(std::vector<Float4>(PIXELS, Float4{occlusion, occlusion, occlusion, occlusion}), false, true));
      context_->PSSetShaderResources(twattila::screen_space_shadows::internal::MASK_SLOT, 1, views.back().GetAddressOf());
    }
    if (sheet_share != 0.f) {
      views.push_back(View(std::vector<Float4>(PIXELS, Float4{0.f, 0.f, 0.f, sheet_share}), false, false));
      context_->PSSetShaderResources(twattila::screen_space_shadows::internal::TINT_SLOT, 1, views.back().GetAddressOf());
    }
    const D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> target_view;
    Check(device_->CreateTexture2D(&target_desc, nullptr, &target), "target");
    Check(device_->CreateRenderTargetView(target.Get(), nullptr, &target_view), "target view");
    const D3D11_VIEWPORT viewport = {.Width = float(WIDTH), .Height = float(HEIGHT), .MaxDepth = 1.f};
    context_->RSSetViewports(1, &viewport);
    context_->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_.Get(), nullptr, 0);
    context_->PSSetShader(shader.pixel.Get(), nullptr, 0);
    context_->Draw(3, 0);
    D3D11_TEXTURE2D_DESC staging_desc = target_desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(device_->CreateTexture2D(&staging_desc, nullptr, &staging), "staging");
    context_->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<Float4> result(PIXELS);
    for (uint32_t y = 0; y < HEIGHT; ++y) std::memcpy(&result[size_t(y) * WIDTH], static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, WIDTH * sizeof(Float4));
    context_->Unmap(staging.Get(), 0);
    return result;
  }

  // sun_cs.hlsl by fxc.
  std::vector<LightRecord> Probe11(ID3D11ComputeShader* shader, const Probe& probe, const Case& surfaces) {
    context_->ClearState();
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Probe), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = &probe};
    const D3D11_BUFFER_DESC input_desc = {.ByteWidth = PIXELS * sizeof(SurfaceRecord), .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(SurfaceRecord)};
    const D3D11_SUBRESOURCE_DATA input_data = {.pSysMem = surfaces.surfaces.data()};
    const D3D11_BUFFER_DESC output_desc = {.ByteWidth = PIXELS * sizeof(LightRecord), .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(LightRecord)};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = PIXELS * sizeof(LightRecord), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Buffer> input;
    ComPtr<ID3D11Buffer> output;
    ComPtr<ID3D11Buffer> staging;
    ComPtr<ID3D11ShaderResourceView> input_view;
    ComPtr<ID3D11UnorderedAccessView> output_view;
    Check(device_->CreateBuffer(&constants_desc, &constants_data, &constants), "probe constants");
    Check(device_->CreateBuffer(&input_desc, &input_data, &input), "probe input");
    Check(device_->CreateBuffer(&output_desc, nullptr, &output), "probe output");
    Check(device_->CreateBuffer(&staging_desc, nullptr, &staging), "probe staging");
    Check(device_->CreateShaderResourceView(input.Get(), nullptr, &input_view), "probe input view");
    Check(device_->CreateUnorderedAccessView(output.Get(), nullptr, &output_view), "probe output view");
    context_->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context_->CSSetShaderResources(0, 1, input_view.GetAddressOf());
    context_->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
    context_->CSSetShader(shader, nullptr, 0);
    context_->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
    context_->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "probe map");
    std::vector<LightRecord> result(PIXELS);
    std::memcpy(result.data(), mapped.pData, PIXELS * sizeof(LightRecord));
    context_->Unmap(staging.Get(), 0);
    return result;
  }

  ComPtr<ID3D11ComputeShader> CompileProbe(const std::string& path, const char* define) {
    const std::array<D3D_SHADER_MACRO, 2> macros = {{{define, (define != nullptr) ? "1" : nullptr}, {nullptr, nullptr}}};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    Includes includes(path);
    if (FAILED(D3DCompileFromFile(std::wstring(path.begin(), path.end()).c_str(), macros.data(), &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
      gpu::Fail(std::string("fxc: ") + ((errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no file"));
    }
    ComPtr<ID3D11ComputeShader> shader;
    Check(device_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "probe shader");
    return shader;
  }

 private:
  static void Check(HRESULT result, const char* what) {
    if (FAILED(result)) gpu::Fail(std::format("{} ({:08X})", what, static_cast<uint32_t>(result)));
  }

  // The game's constants by name. The rest stays 0.
  static std::map<std::string, std::vector<float>> Constants(const Case& surfaces, float cascades) {
    const Probe camera;
    std::map<std::string, std::vector<float>> values;
    values["camera_position"] = {camera.camera_position.begin(), camera.camera_position.end()};
    for (const Float4& row : camera.inv_view_projection) values["inv_view_projection"].insert(values["inv_view_projection"].end(), row.begin(), row.end());
    for (const char* size : {"g_screen_size", "g_viewport_dimensions"}) values[size] = {float(WIDTH), float(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
    values["view_projection"] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5.f};  // every pixel 5 metres away
    values["sun_direction"] = {surfaces.sun_direction.begin(), surfaces.sun_direction.end()};
    values["sun_colour"] = {surfaces.sun_colour.begin(), surfaces.sun_colour.end()};
    values["g_hdr_on"] = {surfaces.hdr ? 1.f : 0.f};
    if (surfaces.ambient) {
      for (const char* cube : {"ambient_cube_lr", "ambient_cube_tb", "ambient_cube_fb"}) values[cube] = {0.3f, 0.4f, 0.6f, 0.f, 0.2f, 0.25f, 0.3f, 0.f};
    }
    // The shadow: its middle for every pixel (uv 0.5, 0.5; depth 0.5) in each of the four cascades.
    for (int cascade = 0; cascade < 4; ++cascade) {
      const std::vector<float> matrix = {0, 0, 0, 0.5f, 0, 0, 0, 0.5f, 0, 0, 0, 0.5f, 0, 0, 0, 1.f};
      values["g_amHardSplit"].insert(values["g_amHardSplit"].end(), matrix.begin(), matrix.end());
      values["g_split_uv_texture_bounds"].insert(values["g_split_uv_texture_bounds"].end(), {0.f, 0.f, 1.f, 1.f});
    }
    values["g_iSplitCount"] = {cascades};
    values["g_vHardShadowBufferSize"] = {float(WIDTH), float(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
    values["g_fFadeRange"] = {0.1f, 0.1f};
    // 16 bytes apart; pixels at 5 metres are in the first.
    values["g_split_distances"] = {1.f, 0, 0, 0, 100.f, 0, 0, 0, 200.f, 0, 0, 0, 300.f, 0, 0, 0, 400.f};
    return values;
  }

  ComPtr<ID3D11ShaderResourceView> View(const std::vector<Float4>& texels, bool cube, bool one_channel) {
    std::vector<float> reds;
    for (const Float4& texel : texels) reds.push_back(texel[0]);
    const std::array<Float4, 6> black = {};
    D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = one_channel ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    std::array<D3D11_SUBRESOURCE_DATA, 6> data = {};
    data[0] = {.pSysMem = texels.data(), .SysMemPitch = WIDTH * sizeof(Float4)};
    if (one_channel) data[0] = {.pSysMem = reds.data(), .SysMemPitch = WIDTH * sizeof(float)};
    if (cube) {
      desc.Width = 1;
      desc.Height = 1;
      desc.ArraySize = 6;
      desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
      for (int face = 0; face < 6; ++face) data[face] = {.pSysMem = &black[face], .SysMemPitch = sizeof(Float4)};
    }
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Check(device_->CreateTexture2D(&desc, data.data(), &texture), "texture");
    Check(device_->CreateShaderResourceView(texture.Get(), nullptr, &view), "texture view");
    return view;
  }

  std::filesystem::path folder_;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<ID3D11VertexShader> vertex_;
};

// The step of a 16-bit float at `value`.
double HalfStep(double value) {
  if (std::abs(value) < std::ldexp(1.0, -14)) return std::ldexp(1.0, -24);
  return std::ldexp(1.0, std::ilogb(value) - 10);
}

uint64_t Ulp(float a, float b) {
  const auto order = [](float value) {
    const int32_t bits = std::bit_cast<int32_t>(value);
    return int64_t((bits < 0) ? (INT32_MIN - int64_t(bits)) : bits);
  };
  return uint64_t(std::llabs(order(a) - order(b)));
}

struct Tally {
  size_t surfaces = 0;
  size_t past_horizon = 0;  // of them lit by the game
  size_t outside = 0;       // of the bar
  double worst = 0.0;       // in 16-bit steps
  uint64_t worst_ulp = 0;   // without ambient light, where the light is at least 2^-14
  size_t parted = 0;        // surfaces in a half shadow whose lobe weighs at least a step there
  size_t parts_outside = 0;
  double parts_worst = 0.0;
  double least_shadow = 1.0;
  double most_shadow = 0.0;
};

std::string TextOf(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (text.empty()) gpu::Fail("no " + path.string());
  std::erase(text, '\r');
  return text;
}

// The instructions of a shader as text.
std::vector<std::string> Instructions(const std::vector<uint8_t>& bytes) {
  ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(bytes.data(), bytes.size(), 0, nullptr, &text))) gpu::Fail("no disassembly");
  std::istringstream lines(static_cast<const char*>(text->GetBufferPointer()));
  std::vector<std::string> result;
  for (std::string line; std::getline(lines, line);) {
    const size_t begin = line.find_first_not_of(" \r");
    if (begin != std::string::npos && line[begin] != '/') result.push_back(line.substr(begin, line.find_last_not_of(" \r") + 1 - begin));
  }
  return result;
}

// What the split changes in each standard sun shader of the add-on's table.
bool PatchesHold(const std::filesystem::path& addon, const std::filesystem::path& folder) {
  const std::string text = TextOf(addon);
  const std::regex row(R"(\{\.shader_hash = 0x([0-9A-F]{8}), \.standard = true([^\n]*))");
  size_t rows = 0;
  size_t split = 0;
  size_t mirrors = 0;
  size_t wrong = 0;
  size_t ambient_too = 0;
  for (std::sregex_iterator found(text.begin(), text.end(), row); found != std::sregex_iterator(); ++found) {
    ++rows;
    std::vector<uint8_t> bytes;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      if (entry.path().extension() != ".cso" || !entry.path().filename().string().starts_with("0x" + (*found)[1].str() + ".ps_")) continue;
      std::ifstream file(entry.path(), std::ios::binary);
      bytes.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    }
    if (bytes.empty()) gpu::Fail("no " + (*found)[1].str() + " in the dump");
    const bool shadowless = (*found)[2].str().find(".shadowless = true") != std::string::npos;
    const auto patch = [&](bool through_sheets) {
      return twattila::screen_space_shadows::internal::Patch(bytes, false, 1, false, false, shadowless, 0, {}, false, true, through_sheets);
    };
    const std::vector<uint8_t> before = patch(false);
    const std::vector<uint8_t> after = patch(true);
    if (before.empty() || after.empty()) {
      ++mirrors;
      if (before.size() != after.size() || (*found)[2].str().find(".mirror_view = true") == std::string::npos) ++wrong;
      continue;
    }
    const std::vector<std::string> shipped = Instructions(bytes);
    const auto temps = std::ranges::find_if(shipped, [](const std::string& line) { return line.starts_with("dcl_temps "); });
    const uint32_t temp = (temps == shipped.end()) ? 0u : static_cast<uint32_t>(std::stoul(temps->substr(10)));
    const std::string shadow = std::format("r{}", temp);
    const std::string share = std::format("r{}\\.w", temp + 1);
    const std::array<std::regex, 5> added = {std::regex("lt " + shadow + "\\.y, " + share + ", l\\(0\\.500000\\)"),
                                             std::regex("and " + share + ", " + share + ", " + shadow + "\\.yyyy"),
                                             std::regex("max " + shadow + R"(\.y, -r\d+\.[xyzw], l\(0(\.0+)?\))"),
                                             std::regex("mad " + shadow + "\\.z, -" + share + R"(, (r\d+\.[xyzw]), \1)"),
                                             std::regex("mad " + shadow + "\\.y, " + shadow + "\\.y, " + share + ", " + shadow + "\\.z")};
    const auto split_alone = [&](const std::vector<uint8_t>& from, const std::vector<uint8_t>& to) {
      const std::vector<std::string> old_lines = Instructions(from);
      size_t next = 0;     // of `added`, in this order
      size_t changed = 0;  // operands
      size_t at = 0;
      bool holds = true;
      for (const std::string& line : Instructions(to)) {
        if (at < old_lines.size() && line == old_lines[at]) {
          ++at;
        } else if (next < added.size() && std::regex_match(line, added[next])) {
          ++next;
        } else if (at < old_lines.size() && next == added.size() && line.starts_with("mul ")
                   && line == std::regex_replace(old_lines[at], std::regex(R"(r\d+\.([xyzw])\1\1\1)"), shadow + ".yyyy")) {
          ++changed;
          ++at;
        } else {
          if (holds) std::printf("INFO %s: %s\n", (*found)[1].str().c_str(), line.c_str());
          holds = false;
        }
      }
      return holds && at == old_lines.size() && next == added.size() && changed == 1;
    };
    // And with the ambient light's patch behind it, as the add-on makes the shader.
    std::array<bool, 2> foliage = {};
    const std::vector<uint8_t> ambient_before = twattila::screen_space_shadows::internal::PatchAmbient(before, std::addressof(foliage[0]));
    const std::vector<uint8_t> ambient_after = twattila::screen_space_shadows::internal::PatchAmbient(after, std::addressof(foliage[1]));
    ambient_too += ambient_after.empty() ? 0 : 1;
    if (split_alone(before, after) && ambient_before.empty() == ambient_after.empty() && foliage[0] == foliage[1] && (ambient_after.empty() || split_alone(ambient_before, ambient_after))) {
      ++split;
    } else {
      ++wrong;
    }
  }
  const bool passed = rows == 26 && split == 24 && mirrors == 2 && wrong == 0;
  std::printf("%s the split in the %zu standard sun shaders: %zu with five instructions more and one operand changed (%zu of them with the ambient light's patch behind it), %zu mirror views without a patch, %zu other\n", passed ? "PASS" : "FAIL", rows, split, ambient_too, mirrors, wrong);
  return passed;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) gpu::Fail("usage: <sun_cs.hlsl> <dxc folder> <the dump's cso folder>");
  const std::string source = argv[1];
  const std::filesystem::path twattila_folder = std::filesystem::path(source).parent_path() / "../../src/games/twattila";
  const bool patches_hold = PatchesHold(twattila_folder / "addon.cpp", argv[3]);
  if (std::string_view(argv[2]) == "patches") return patches_hold ? 0 : 1;
  Game game(argv[3]);
  gpu::Device device(argv[2]);
  const auto fxc = game.CompileProbe(source, nullptr);
  struct Fault {
    const char* name;
    ComPtr<ID3D11ComputeShader> shader;
    uint32_t model;  // 0: both
    size_t outside = 0;
  };
  const auto parts_mixed = game.CompileProbe(source, "REST_IN_LOBE");
  size_t parts_mixed_outside = 0;
  std::array<Fault, 2> faults = {{{"the skin's light past the horizon cut to 0", game.CompileProbe(source, "HORIZON_CUT"), SKIN},
                                  {"the sun's colour x 0.5", game.CompileProbe(source, "COLOUR_HALF"), 0}}};
  gpu::Pass dxc = device.Compile(source, "main", {});
  const auto output = device.Buffer(PIXELS * sizeof(LightRecord));

  bool passed = patches_hold;
  const auto report = [&passed](bool ok, const std::string& text) {
    passed = passed && ok;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", text.c_str());
  };
  size_t weights_wrong = 0;
  size_t weights = 0;
  uint64_t fxc_dxc_ulp = 0;
  for (const Shader& shader : SHADERS) {
    const std::array<Game::Loaded, 2> loaded = {game.Load(shader, true), game.Load(shader, false)};
    std::array<Tally, 2> tallies = {};
    bool dark = true;  // shadow 0 without ambient light draws 0
    for (uint32_t seed = 0; seed < 8; ++seed) {
      for (const bool ambient : {false, true}) {
        const Case surfaces = MakeCase(seed, shader.model, seed % 4 != 3, ambient);
        Probe probe;
        probe.model = shader.model;
        probe.sun_direction = surfaces.sun_direction;
        probe.sun_colour = surfaces.sun_colour;
        probe.diffuse_scale = surfaces.hdr ? 0.004f : 1.f;
        const std::vector<LightRecord> ours = game.Probe11(fxc.Get(), probe, surfaces);
        const auto input = device.Upload(surfaces.surfaces.data(), surfaces.surfaces.size() * sizeof(SurfaceRecord));
        device.Bind(&dxc, {{"surfaces", {.resource = input.Get(), .elements = PIXELS, .stride = sizeof(SurfaceRecord)}}, {"lights", {.resource = output.Get(), .elements = PIXELS, .stride = sizeof(LightRecord)}}});
        std::memcpy(dxc.constants["Probe"].data(), &probe, sizeof(probe));
        device.Dispatch(&dxc, WIDTH / 8, HEIGHT / 8, 1);
        device.Execute();
        const std::vector<LightRecord> ours_dxc = device.Read<LightRecord>(output.Get(), PIXELS);
        std::array<std::vector<LightRecord>, 2> wrong;
        for (size_t fault = 0; fault < faults.size(); ++fault) wrong[fault] = game.Probe11(faults[fault].shader.Get(), probe, surfaces);
        for (size_t form = 0; form < loaded.size(); ++form) {
          const std::vector<Float4> lit = game.Draw(loaded[form], surfaces, 0.f, {1.f, 1.f});
          std::vector<Float4> shaded(PIXELS);
          if (shader.shadow) {
            // A map in front of every pixel; which end of the range that is differs between the builds.
            shaded = game.Draw(loaded[form], surfaces, 4.f, {0.f, 0.f});
            const std::vector<Float4> other = game.Draw(loaded[form], surfaces, 4.f, {1.f, 1.f});
            double sum = 0.0;
            double other_sum = 0.0;
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              if (pixel == NO_NORMAL) continue;
              sum += shaded[pixel][1];
              other_sum += other[pixel][1];
            }
            if (other_sum < sum) shaded = other;
          } else if (ambient) {
            continue;  // no shadow to take the ambient light away with
          }
          Tally& tally = tallies[form];
          if (shader.model == SKIN && shader.shadow && !ambient) {
            Case without_lobe = surfaces;
            for (SurfaceRecord& surface : without_lobe.surfaces) surface.channel_3[2] = 0.f;
            const std::vector<Float4> half = game.Draw(loaded[form], surfaces, 4.f, {0.25f, 0.75f});
            const std::vector<Float4> plain_half = game.Draw(loaded[form], without_lobe, 4.f, {0.25f, 0.75f});
            const std::vector<Float4> plain_lit = game.Draw(loaded[form], without_lobe, 0.f, {1.f, 1.f});
            const std::vector<LightRecord> mixed = game.Probe11(parts_mixed.Get(), probe, surfaces);
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              const auto brightest = std::max_element(plain_lit[pixel].begin(), plain_lit[pixel].begin() + 3) - plain_lit[pixel].begin();
              if (pixel == NO_NORMAL || !(plain_lit[pixel][brightest] >= std::ldexp(1.0, -14))) continue;
              const double shadow = double(plain_half[pixel][brightest]) / plain_lit[pixel][brightest];
              tally.least_shadow = std::min(tally.least_shadow, shadow);
              tally.most_shadow = std::max(tally.most_shadow, shadow);
              const auto steps_off = [&half, shadow, pixel](const std::vector<LightRecord>& parts) {
                double worst = 0.0;
                for (int channel = 0; channel < 3; ++channel) {
                  const double lobe = parts[pixel].lobe[channel];
                  const double wanted = (double(parts[pixel].light[channel]) - lobe) * shadow + lobe * shadow * shadow;
                  worst = std::max(worst, std::abs(wanted - half[pixel][channel]) / HalfStep(half[pixel][channel]));
                }
                return worst;
              };
              const double off = std::max(steps_off(ours), steps_off(ours_dxc));
              tally.parts_worst = std::max(tally.parts_worst, off);
              if (off > 1.0) ++tally.parts_outside;
              if (off <= 1.0 && steps_off(mixed) > 1.0) ++parts_mixed_outside;
              // Taken as rest, the lobe would add this much here.
              if (ours[pixel].lobe[0] * (shadow - shadow * shadow) >= HalfStep(half[pixel][0])) ++tally.parted;
            }
          }
          for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
            if (pixel == NO_NORMAL) {
              if (ours[pixel].weight != 0.f || ours_dxc[pixel].weight != 0.f) ++weights_wrong;
              continue;
            }
            ++tally.surfaces;
            bool any_light = false;
            bool inside = true;
            std::array<bool, 2> fault_inside = {true, true};
            for (int channel = 0; channel < 3; ++channel) {
              const double sun = double(lit[pixel][channel]) - double(shaded[pixel][channel]);
              if (!ambient && shaded[pixel][channel] != 0.f) dark = false;
              any_light = any_light || sun > 0.0;
              const double step = HalfStep(ambient ? double(lit[pixel][channel]) : sun);
              for (const std::vector<LightRecord>* function : {&ours, &ours_dxc}) {
                const double off = std::abs(double((*function)[pixel].light[channel]) - sun) / step;
                inside = inside && off <= 1.0;
                if (!(off <= tally.worst)) tally.worst = off;
                if (!ambient && sun >= std::ldexp(1.0, -14)) tally.worst_ulp = std::max(tally.worst_ulp, Ulp(float(sun), (*function)[pixel].light[channel]));
              }
              fxc_dxc_ulp = std::max(fxc_dxc_ulp, Ulp(ours[pixel].light[channel], ours_dxc[pixel].light[channel]));
              for (size_t fault = 0; fault < faults.size(); ++fault) fault_inside[fault] = fault_inside[fault] && std::abs(double(wrong[fault][pixel].light[channel]) - sun) / step <= 1.0;
            }
            if (!inside) ++tally.outside;
            for (size_t fault = 0; fault < faults.size(); ++fault) {
              if (!fault_inside[fault] && inside && (faults[fault].model == 0 || faults[fault].model == shader.model)) ++faults[fault].outside;
            }
            if (any_light && ours[pixel].n_dot_l < 0.f) ++tally.past_horizon;
            if (!ambient) {
              ++weights;
              for (const std::vector<LightRecord>* function : {&ours, &ours_dxc}) {
                const float weight = (*function)[pixel].weight;
                if (!(weight >= 0.f) || !std::isfinite(weight) || (any_light && !(weight > 0.f))) ++weights_wrong;
              }
            }
          }
        }
      }
    }
    for (size_t form = 0; form < tallies.size(); ++form) {
      const Tally& tally = tallies[form];
      const std::string text = std::format("A-4b {:08X} {} {} {}: {} surfaces, {} lit past the horizon, {} outside, worst {:.4f} half steps, {} ulp", shader.hash, shader.target, (shader.model == SLM) ? "slm " : "skin", (form == 0) ? "as shipped" : "unfused   ", tally.surfaces, tally.past_horizon, tally.outside, tally.worst, tally.worst_ulp);
      report(tally.surfaces >= 4096 && tally.outside == 0 && dark && (shader.model == SLM || tally.past_horizon > 0), text + (dark ? "" : ", shadow 0 is not dark"));
      if (shader.model == SKIN && shader.shadow) {
        report(tally.parted >= 1000 && tally.parts_outside == 0 && tally.least_shadow > 0.1 && tally.most_shadow < 0.9, std::format("A-4b {:08X} the skin's parts, {}: shadow {:.4f} to {:.4f}, {} surfaces with a lobe, {} outside, worst {:.4f} half steps", shader.hash, (form == 0) ? "as shipped" : "unfused   ", tally.least_shadow, tally.most_shadow, tally.parted, tally.parts_outside, tally.parts_worst));
      }
    }
  }
  size_t cut_at_one = 0;  // channels the patch before draws wrong at K 4
  for (const Shader& shader : SHADERS) {
    if (shader.hash == 0x9ECED7F8) continue;  // the water's mirror view: never given a share
    const Game::Loaded before = game.Load(shader, true, Game::SunPatch::TO_ONE);
    const Game::Loaded now = game.Load(shader, true, Game::SunPatch::ABOVE_ONE);
    const Game::Loaded before_unfused = game.Load(shader, false, Game::SunPatch::TO_ONE);
    const Game::Loaded now_unfused = game.Load(shader, false, Game::SunPatch::ABOVE_ONE);
    size_t compared = 0;
    size_t apart = 0;          // K 0 to 1: pixels, as shipped
    size_t apart_wide = 0;     // channels of them more than one 16-bit float step apart
    size_t apart_unfused = 0;  // pixels of the same draws without refactoringAllowed
    size_t lit = 0;
    size_t not_four = 0;  // K 4
    double worst = 0.0;
    for (uint32_t seed = 0; seed < 4; ++seed) {
      for (const float cascades : {0.f, 4.f}) {
        const std::array<float, 2> map = (cascades == 0.f) ? std::array{1.f, 1.f} : std::array{0.25f, 0.75f};
        for (const bool ambient : {false, true}) {
          const Case surfaces = MakeCase(seed, shader.model, seed % 4 != 3, ambient);
          for (const float share : {0.f, 0.3f, 0.75f, 1.f}) {
            const std::vector<Float4> old_picture = game.Draw(before, surfaces, cascades, map, 1.f - share);
            const std::vector<Float4> picture = game.Draw(now, surfaces, cascades, map, 1.f - share);
            const size_t apart_so_far = apart;
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              ++compared;
              if (std::memcmp(&old_picture[pixel], &picture[pixel], sizeof(Float4)) == 0) continue;
              ++apart;
              if (pixel == NO_NORMAL) continue;
              for (int channel = 0; channel < 4; ++channel) {
                const double wanted = old_picture[pixel][channel];
                if (!(std::abs(double(picture[pixel][channel]) - wanted) <= HalfStep(wanted))) ++apart_wide;
              }
            }
            if (apart == apart_so_far) continue;
            const std::vector<Float4> old_unfused = game.Draw(before_unfused, surfaces, cascades, map, 1.f - share);
            const std::vector<Float4> unfused = game.Draw(now_unfused, surfaces, cascades, map, 1.f - share);
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              if (std::memcmp(&old_unfused[pixel], &unfused[pixel], sizeof(Float4)) != 0) ++apart_unfused;
            }
          }
          if (ambient) {  // beside the game's ambient light: K 4 adds 4 times what K 1 adds
            const std::vector<Float4> none = game.Draw(now, surfaces, cascades, map, 1.f);
            const std::vector<Float4> one = game.Draw(now, surfaces, cascades, map);
            const std::vector<Float4> four = game.Draw(now, surfaces, cascades, map, -3.f);
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              if (pixel == NO_NORMAL) continue;
              for (int channel = 0; channel < 3; ++channel) {
                const double step = double(one[pixel][channel]) - double(none[pixel][channel]);
                const double off = std::abs(double(four[pixel][channel]) - double(none[pixel][channel]) - (4.0 * step));
                if (!(off <= 1e-4 * std::max(4.0 * std::abs(step), std::abs(double(none[pixel][channel]))))) ++not_four;
              }
            }
            continue;
          }
          const std::vector<Float4> once = game.Draw(now, surfaces, cascades, map);
          const std::vector<Float4> four = game.Draw(now, surfaces, cascades, map, -3.f);
          const std::vector<Float4> old_four = game.Draw(before, surfaces, cascades, map, -3.f);
          for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
            if (pixel == NO_NORMAL) continue;
            for (int channel = 0; channel < 3; ++channel) {
              const double wanted = 4.0 * double(once[pixel][channel]);
              if (!(wanted >= std::ldexp(1.0, -14))) continue;
              ++lit;
              const double off = std::abs(double(four[pixel][channel]) - wanted) / wanted;
              worst = std::max(worst, off);
              if (!(off <= 1e-4)) ++not_four;
              if (!(std::abs(double(old_four[pixel][channel]) - wanted) / wanted <= 1e-4)) ++cut_at_one;
            }
          }
        }
      }
    }
    report(apart_wide == 0 && apart_unfused == 0 && not_four == 0 && lit >= PIXELS, std::format("A3 {:08X} the sun's share at the draw: {} pixels at K 0 to 1, {} not as before ({} channels by more than a 16-bit step, {} pixels without refactoringAllowed); {} channels at K 4, {} not 4 times K 1's, worst {:.2e}", shader.hash, compared, apart, apart_wide, apart_unfused, lit, not_four, worst));
  }
  report(cut_at_one > 0, std::format("planted, must be caught: the shadow still cut at 1: {} channels outside at K 4", cut_at_one));

  // The memory's function of a cloth, with the helper's own cosine of both sides.
  const std::string scene = TextOf(twattila_folder / "dlaa_helper/rt_scene.hlsli");
  const size_t cosine_at = scene.find("float SideCosine(");
  std::string side_cosine = scene.substr(cosine_at, scene.find("\n}", cosine_at) + 2 - cosine_at);
  std::ranges::replace(side_cosine, '\n', ' ');
  gpu::Pass cloth = device.Compile(source, "main", {"-D", "THROUGH_SHARE=(89.f / 255.f)", "-D", "SIDE_COSINE=" + side_cosine});
  size_t unsplit_front = 0;  // channels each fault draws wrong
  size_t unsplit_behind = 0;
  size_t shine_through = 0;
  size_t coloured_twice = 0;
  for (const Shader& shader : SHADERS) {
    if (shader.model != SLM || shader.hash == 0x9ECED7F8) continue;
    const std::array<Game::Loaded, 2> before = {game.Load(shader, true, Game::SunPatch::ABOVE_ONE), game.Load(shader, false, Game::SunPatch::ABOVE_ONE)};
    const std::array<Game::Loaded, 2> split = {game.Load(shader, true, Game::SunPatch::SHEETS), game.Load(shader, false, Game::SunPatch::SHEETS)};
    size_t apart_wide = 0;  // without a share: channels of the shipped form more than a step off, pixels of the other not the same bits
    size_t apart_unfused = 0;
    size_t in_front = 0;
    size_t behind = 0;
    size_t outside = 0;
    size_t not_beside = 0;
    size_t function_outside = 0;
    double worst = 0.0;
    double function_worst = 0.0;
    for (uint32_t seed = 0; seed < 4; ++seed) {
      const Case surfaces = MakeCase(seed, SLM, seed % 4 != 3, false);
      const Case beside_ambient = MakeCase(seed, SLM, seed % 4 != 3, true);
      Case matte_only = surfaces;
      for (SurfaceRecord& surface : matte_only.surfaces) surface.channel_3 = {};
      for (const Case* one : {&surfaces, &beside_ambient}) {
        for (const float alpha : {0.f, 1.f}) {
          for (size_t form = 0; form < split.size(); ++form) {
            const std::vector<Float4> old_picture = game.Draw(before[form], *one, 0.f, {1.f, 1.f});
            const std::vector<Float4> picture = game.Draw(split[form], *one, 0.f, {1.f, 1.f}, 0.f, alpha);
            for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
              if (std::memcmp(&old_picture[pixel], &picture[pixel], sizeof(Float4)) == 0) continue;
              if (form == 1) ++apart_unfused;
              if (pixel == NO_NORMAL) continue;
              for (int channel = 0; channel < 4; ++channel) {
                const double wanted = old_picture[pixel][channel];
                if (!(std::abs(double(picture[pixel][channel]) - wanted) <= HalfStep(wanted))) ++apart_wide;
              }
            }
          }
        }
      }
      Probe probe;
      probe.model = SLM;
      probe.sun_direction = surfaces.sun_direction;
      probe.sun_colour = surfaces.sun_colour;
      probe.diffuse_scale = surfaces.hdr ? 0.004f : 1.f;
      const auto input = device.Upload(surfaces.surfaces.data(), surfaces.surfaces.size() * sizeof(SurfaceRecord));
      device.Bind(&cloth, {{"surfaces", {.resource = input.Get(), .elements = PIXELS, .stride = sizeof(SurfaceRecord)}}, {"lights", {.resource = output.Get(), .elements = PIXELS, .stride = sizeof(LightRecord)}}});
      std::memcpy(cloth.constants["Probe"].data(), &probe, sizeof(probe));
      device.Dispatch(&cloth, WIDTH / 8, HEIGHT / 8, 1);
      device.Execute();
      const std::vector<LightRecord> function = device.Read<LightRecord>(output.Get(), PIXELS);
      const std::vector<Float4> ambient_alone = game.Draw(split[0], beside_ambient, 0.f, {1.f, 1.f}, 1.f, SHEET_SHARE);
      const std::vector<Float4> ambient_before = game.Draw(split[0], beside_ambient, 0.f, {1.f, 1.f}, 1.f);
      for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (std::memcmp(&ambient_alone[pixel], &ambient_before[pixel], sizeof(Float4)) != 0) ++not_beside;
      }
      for (const float share_of_sun : {1.f, 0.5f}) {
        const float occlusion = 1.f - share_of_sun;
        const std::vector<Float4> whole = game.Draw(before[0], surfaces, 0.f, {1.f, 1.f}, occlusion);
        const std::vector<Float4> matte = game.Draw(before[0], matte_only, 0.f, {1.f, 1.f}, occlusion);
        const std::vector<Float4> picture = game.Draw(split[0], surfaces, 0.f, {1.f, 1.f}, occlusion, SHEET_SHARE);
        const std::vector<Float4> beside = game.Draw(split[0], beside_ambient, 0.f, {1.f, 1.f}, occlusion, SHEET_SHARE);
        const std::vector<Float4> unsplit = game.Draw(before[0], surfaces, 0.f, {1.f, 1.f}, occlusion, SHEET_SHARE);
        const std::vector<Float4> all_through = game.Draw(before[0], surfaces, 0.f, {1.f, 1.f}, 1.f - (share_of_sun * (1.f - SHEET_SHARE)));
        // The matte term has the cloth's colour already: the share times a usual sail's (.19) in the alpha.
        const std::vector<Float4> twice = game.Draw(split[0], surfaces, 0.f, {1.f, 1.f}, occlusion, SHEET_SHARE * 0.19f);
        for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
          if (pixel == NO_NORMAL) continue;
          const double cosine = function[pixel].n_dot_l;
          const SurfaceRecord& surface = surfaces.surfaces[pixel];
          for (int channel = 0; channel < 3; ++channel) {
            const double albedo = double{surface.channel_2[channel]} * surface.channel_2[channel];
            const double wanted = (cosine > 0.0) ? double(whole[pixel][channel]) - (double{SHEET_SHARE} * matte[pixel][channel])
                                                 : double{SHEET_SHARE} * share_of_sun * (1.0 - surface.channel_2[3]) * albedo * -cosine * surfaces.sun_colour[channel] * probe.diffuse_scale;
            const double step = std::max(HalfStep((cosine > 0.0) ? double(whole[pixel][channel]) : wanted), std::ldexp(1.0, -20));
            const auto off = [&](const std::vector<Float4>& drawn) { return std::abs(double(drawn[pixel][channel]) - wanted) / step; };
            if (wanted >= std::ldexp(1.0, -10)) ++((cosine > 0.0) ? in_front : behind);
            worst = std::max(worst, off(picture));
            if (!(off(picture) <= 1.0)) ++outside;
            if (!(std::abs(double(beside[pixel][channel]) - ambient_before[pixel][channel] - wanted) <= 2.0 * std::max(HalfStep(beside[pixel][channel]), std::ldexp(1.0, -20)))) ++not_beside;
            if (!(off(unsplit) <= 1.0)) ++((cosine > 0.0) ? unsplit_front : unsplit_behind);
            if (!(off(all_through) <= 1.0)) ++shine_through;
            if (!(off(twice) <= 1.0)) ++coloured_twice;
            if (share_of_sun != 1.f) continue;
            const double function_off = std::abs(double(function[pixel].light[channel]) - picture[pixel][channel]) / step;
            function_worst = std::max(function_worst, function_off);
            if (!(function_off <= 1.0) || (picture[pixel][channel] > 0.f && !(function[pixel].weight > 0.f))) ++function_outside;
          }
        }
      }
    }
    report(apart_wide == 0 && apart_unfused == 0, std::format("the sun on cloth, {:08X}: without a share and at an older helper's 1 as before: {} channels by more than a 16-bit step, {} pixels without refactoringAllowed", shader.hash, apart_wide, apart_unfused));
    report(outside == 0 && not_beside == 0 && in_front >= PIXELS && behind >= PIXELS, std::format("the sun on cloth, {:08X}: {} channels lit from in front, {} from behind, {} outside, worst {:.4f} steps; {} wrong beside the ambient light", shader.hash, in_front, behind, outside, worst, not_beside));
    report(function_outside == 0, std::format("the sun on cloth, {:08X}: the memory's function against the drawn light: {} outside, worst {:.4f} steps", shader.hash, function_outside, function_worst));
  }
  report(unsplit_front > 0 && unsplit_behind > 0, std::format("planted, must be caught: the patch without the split: {} channels in front, {} behind outside", unsplit_front, unsplit_behind));
  report(shine_through > 0, std::format("planted, must be caught: the shine x (1 - s) too: {} channels outside", shine_through));
  report(coloured_twice > 0, std::format("planted, must be caught: the share x the cloth's colour: {} channels outside", coloured_twice));
  std::printf("INFO fxc and dxc apart by at most %llu ulp\n", static_cast<unsigned long long>(fxc_dxc_ulp));
  report(weights_wrong == 0 && weights > 0, std::format("SunLightWeight: {} surfaces, {} wrong", weights, weights_wrong));
  for (const Fault& fault : faults) report(fault.outside > 0, std::format("planted, must be caught: {}: {} surfaces outside", fault.name, fault.outside));
  report(parts_mixed_outside > 0, std::format("planted, must be caught: 2 % of the skin's rest counted as lobe: {} surfaces outside", parts_mixed_outside));
  std::printf("%s\n", passed ? "PASSED" : "NOT PASSED");
  return passed ? 0 : 1;
}
