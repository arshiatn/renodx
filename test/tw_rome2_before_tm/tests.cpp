/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rome II's passes behind the tone mapper with the upscaler on either side of them, on the graphics card at a display of 3840x2160.
// The After place: the upscaler takes hdr_to_screen's output, so the passes draw at the render size's viewport over display-size
// targets (cb12: both shares); the new place: before the tone mapper, so they draw at the display's size over its result (cb12: 1 and
// the frame's share). The haze and the depth stay the 3D's, in their textures' render share. Bars, set before any run:
// R2  hdr_to_screen (t01-t08, t11-t14; Rendering Mode SDR and PsychoV35) and the depth of field's first pass (dof00, dof03):
//     100 %: the shader before the change, byte for byte.
//     After, 50 %: the shader before the change within 1e-3 of the value or of 1 (dof00: with the heat haze's width at 0).
//     New, 50 %, garbage in the textures beyond the share: the shader before the change at 100 % whose haze and depth textures are
//     only the render size's picture, within the same at every pixel: corners, last column and last row included.
//     dof00, After, 50 %: the same at 100 % on a display of half the size (the haze's width follows the share).
//     Controls (each over the bar): dof00 before the change there; the new place without the haze's share, and without the depth's.
// R2b The god rays' chain: the mask (ours), the game's two blurs with its own bytes, t03. At 100 % the mask is the game's, byte for
//     byte (three pictures of the sky, three places of the sun, one of them outside the view). After and new, 100 and 50 %: the light's
//     centre and a wall's edge beside the sun stand within 0.005 of the view of their places. (The game's blur is 0.0042 wide in the
//     view at After, 50 %.) Controls: the game's mask at After, 50 %; ours without the draw's share there; without the frame's at new.
// `tests.exe compile <folder with src before> <folder with src> <csos>`: the processor's part; `tests.exe run <csos> <the game's csos>`.
#include <windows.h>

#include <DirectXPackedVector.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twrome2/shared.h"

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::HALF;
using DirectX::PackedVector::XMConvertHalfToFloat;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr UINT RENDER_W = W / 2;
constexpr UINT RENDER_H = H / 2;
constexpr float BAR = 1e-3f;
constexpr float PLACE_BAR = 0.005f;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Screen { const char* name; const char* file; };
constexpr std::array<Screen, 14> SCREENS = {{
    {"t01", "t01_0x850AEE44.ps_4_0.hlsl"}, {"t02", "t02_0x56DE55F3.ps_4_0.hlsl"}, {"t03", "t03_0x2C229891.ps_4_0.hlsl"},
    {"t04", "t04_0x9BA371A3.ps_4_0.hlsl"}, {"t05", "t05_0x200D77F2.ps_4_0.hlsl"}, {"t06", "t06_0xCB9D771B.ps_4_0.hlsl"},
    {"t07", "t07_0x129A6955.ps_4_0.hlsl"}, {"t08", "t08_0x47B6D580.ps_4_0.hlsl"}, {"t11", "t11_0x70E194B5.ps_4_0.hlsl"},
    {"t12", "t12_0xB39E2228.ps_4_0.hlsl"}, {"t13", "t13_0x3281E5FF.ps_4_0.hlsl"}, {"t14", "t14_0x9A5D3C0B.ps_4_0.hlsl"},
    {"dof00", "dof00_0xA674585B.ps_4_0.hlsl"}, {"dof03", "dof03_0x25BD6591.ps_4_0.hlsl"},
}};
constexpr const char* RAYS_FILE = "godrays00_0xFA742BD3.ps_4_0.hlsl";
// A planted fault: `old_text`, every place of it, is `new_text` in the shader after the change.
struct Fault { const char* name; const char* file; const char* old_text; const char* new_text; };
constexpr std::array<Fault, 4> FAULTS = {{
    {"fault_haze", "t03_0x2C229891.ps_4_0.hlsl", "SceneUv(distortion_sampler, r0.xy)", "r0.xy"},
    {"fault_depth", "t03_0x2C229891.ps_4_0.hlsl", "SceneUv(gbuffer_channel_4_sampler, r0.xy)", "r0.xy"},
    {"fault_draw_share", RAYS_FILE, " / DrawRenderShare();", ";"},
    {"fault_frame_share", RAYS_FILE, "RenderShareUv(to_pixel + sun_position.xy, depth_size)", "to_pixel + sun_position.xy"},
}};

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int Compile(const std::filesystem::path& before, const std::filesystem::path& after, const std::filesystem::path& folder) {
  struct Job { std::string name; std::filesystem::path source; std::string old_text; std::string new_text; };
  const std::filesystem::path shaders = std::filesystem::path("src") / "games" / "twrome2" / "shaders";
  std::vector<Job> jobs;
  for (const auto& screen : SCREENS) {
    jobs.push_back({.name = std::string(screen.name) + "_before", .source = before / shaders / screen.file});
    jobs.push_back({.name = screen.name, .source = after / shaders / screen.file});
  }
  jobs.push_back({.name = "rays", .source = after / shaders / RAYS_FILE});
  for (const auto& fault : FAULTS) {
    jobs.push_back({.name = fault.name, .source = after / shaders / fault.file, .old_text = fault.old_text, .new_text = fault.new_text});
  }
  std::filesystem::create_directories(folder);
  std::atomic<size_t> next = 0;
  std::atomic<int> red = 0;
  const auto work = [&] {
    for (size_t index = next++; index < jobs.size(); index = next++) {
      const Job& job = jobs[index];
      std::filesystem::remove(folder / (job.name + ".cso"));
      const std::vector<char> bytes = ReadFile(job.source);
      std::string text(bytes.begin(), bytes.end());
      size_t replaced = 0;
      for (size_t at = 0; !job.old_text.empty() && (at = text.find(job.old_text, at)) != std::string::npos; at += job.new_text.size()) {
        text.replace(at, job.old_text.size(), job.new_text);
        ++replaced;
      }
      // As the build's fxc (CMakeLists.txt).
      constexpr std::array<D3D_SHADER_MACRO, 3> MACROS = {{{"__SHADER_TARGET_MAJOR", "4"}, {"__SHADER_TARGET_MINOR", "0"}, {}}};
      ComPtr<ID3DBlob> code;
      ComPtr<ID3DBlob> errors;
      if (text.empty() || (replaced == 0) != job.old_text.empty()
          || FAILED(D3DCompile(text.data(), text.size(), job.source.string().c_str(), MACROS.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_4_0",
                               D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
        std::printf("RED %s: %zu bytes of text, %zu replaced; %s\n", job.name.c_str(), text.size(), replaced,
                    errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
        ++red;
        continue;
      }
      std::ofstream(folder / (job.name + ".cso"), std::ios::binary).write(static_cast<const char*>(code->GetBufferPointer()), std::streamsize(code->GetBufferSize()));
    }
  };
  std::array<std::thread, 4> threads;
  for (auto& thread : threads) thread = std::thread(work);
  for (auto& thread : threads) thread.join();
  std::printf("%zu shaders, %d red\n", jobs.size(), red.load());
  return red.load();
}

struct Shader {
  ComPtr<ID3D11PixelShader> made;
  ComPtr<ID3D11ShaderReflection> reflection;
};

Shader Load(const std::filesystem::path& path) {
  const std::vector<char> code = ReadFile(path);
  Shader shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.made.GetAddressOf()))
      || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(shader.reflection.GetAddressOf())))) {
    std::printf("FAIL setup: %s\n", path.string().c_str());
    ++failures;
    return {};
  }
  return shader;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};

UINT TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R8_UNORM:           return 1;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    default:                             return 4;  // R8G8B8A8_UNORM, R32_FLOAT
  }
}

Texture Make(UINT width, UINT height, DXGI_FORMAT format, const void* texels = nullptr) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * TexelBytes(format)};
  Texture texture;
  device->CreateTexture2D(&desc, (texels != nullptr ? &data : nullptr), texture.texture.GetAddressOf());
  if (texture.texture) {
    device->CreateShaderResourceView(texture.texture.Get(), nullptr, texture.srv.GetAddressOf());
    device->CreateRenderTargetView(texture.texture.Get(), nullptr, texture.rtv.GetAddressOf());
  }
  if (!texture.rtv || !texture.srv) {
    std::printf("FAIL setup: a texture %u x %u\n", width, height);
    ++failures;
  }
  return texture;
}

// The first `width` x `height` texels of a texture, row after row.
std::vector<uint8_t> Read(const Texture& texture, UINT width, UINT height) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture.texture->GetDesc(&desc);
  const UINT bytes = TexelBytes(desc.Format);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  std::vector<uint8_t> texels(size_t{width} * height * bytes);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
  if (!staging) return {};
  context->CopyResource(staging.Get(), texture.texture.Get());
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  for (UINT y = 0; y < height; ++y) {
    std::memcpy(&texels[size_t{y} * width * bytes], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * bytes);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

using Values = std::map<std::string, std::vector<float>, std::less<>>;
using Views = std::map<std::string, const Texture*, std::less<>>;

ComPtr<ID3D11VertexShader> whole_viewport;
ComPtr<ID3D11SamplerState> point_clamp;
ComPtr<ID3D11SamplerState> linear_clamp;
ComPtr<ID3D11SamplerState> linear_wrap;

// A full-screen draw of `shader`, its textures and constants by the names it was compiled with.
void Draw(const Shader& shader, const Views& views, const Values& values, const ShaderInjectData& injection, const Texture& target, UINT width, UINT height) {
  context->ClearState();
  D3D11_SHADER_DESC desc = {};
  shader.reflection->GetDesc(&desc);
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC input = {};
    shader.reflection->GetResourceBindingDesc(index, &input);
    const std::string_view name = input.Name;
    if (input.Type == D3D_SIT_TEXTURE) {
      const auto view = views.find(name);
      if (view == views.end()) {
        std::printf("FAIL setup: no texture %s\n", input.Name);
        ++failures;
        continue;
      }
      context->PSSetShaderResources(input.BindPoint, 1, view->second->srv.GetAddressOf());
    } else if (input.Type == D3D_SIT_SAMPLER) {
      const bool depth = name.starts_with("gbuffer_channel_4") || name.starts_with("depth_sampler");
      context->PSSetSamplers(input.BindPoint, 1, (depth ? point_clamp : (name.starts_with("grain") ? linear_wrap : linear_clamp)).GetAddressOf());
    } else if (input.Type == D3D_SIT_CBUFFER) {
      auto* const constants = shader.reflection->GetConstantBufferByName(input.Name);
      D3D11_SHADER_BUFFER_DESC layout = {};
      constants->GetDesc(&layout);
      std::vector<uint8_t> bytes((size_t{layout.Size} + 15) / 16 * 16);
      if (name == "shader_injection") {
        std::memcpy(bytes.data(), &injection, std::min(bytes.size(), sizeof(injection)));
      } else {
        // The render scale's stays unbound where the add-on binds none (100 %).
        if (name == "render_scale" && !values.contains("g_render_scale")) continue;
        for (UINT member = 0; member < layout.Variables; ++member) {
          D3D11_SHADER_VARIABLE_DESC variable = {};
          constants->GetVariableByIndex(member)->GetDesc(&variable);
          if (const auto value = values.find(std::string_view(variable.Name)); value != values.end()) {
            std::memcpy(&bytes[variable.StartOffset], value->second.data(), std::min<size_t>(variable.Size, value->second.size() * sizeof(float)));
          }
        }
      }
      const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
      device->CreateBuffer(&buffer_desc, &data, buffers.emplace_back().GetAddressOf());
      context->PSSetConstantBuffers(input.BindPoint, 1, buffers.back().GetAddressOf());
    }
  }
  constexpr std::array<float, 4> CLEAR = {};
  context->ClearRenderTargetView(target.rtv.Get(), CLEAR.data());
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->VSSetShader(whole_viewport.Get(), nullptr, 0);
  context->PSSetShader(shader.made.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

// Two RGBA16F pictures: the texels that are not the same bits, and the furthest value apart over the value or 1.
struct Off { size_t texels = 0; float furthest = 0.f; UINT x = 0; UINT y = 0; bool empty = true; };
Off Compare(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& truth, UINT width) {
  Off off;
  if (picture.empty() || picture.size() != truth.size()) return {.furthest = std::numeric_limits<float>::infinity()};
  for (size_t texel = 0; texel < picture.size() / 8; ++texel) {
    std::array<HALF, 4> have = {};
    std::array<HALF, 4> want = {};
    std::memcpy(have.data(), &picture[texel * 8], 8);
    std::memcpy(want.data(), &truth[texel * 8], 8);
    if (want[0] != 0 || want[3] != 0) off.empty = false;
    if (have == want) continue;
    ++off.texels;
    for (size_t channel = 0; channel < 4; ++channel) {
      const float a = XMConvertHalfToFloat(have[channel]);
      const float b = XMConvertHalfToFloat(want[channel]);
      const float apart = (have[channel] == want[channel]) ? 0.f : std::abs(a - b) / std::max(1.f, std::abs(b));
      if (apart > off.furthest || std::isnan(apart)) {
        off.furthest = (std::isnan(apart) ? std::numeric_limits<float>::infinity() : apart);
        off.x = static_cast<UINT>(texel % width);
        off.y = static_cast<UINT>(texel / width);
      }
    }
  }
  return off;
}

// What a texel holds that is its own: 0 - 1, no two neighbours alike.
float Noise(UINT x, UINT y, UINT seed) {
  uint32_t value = (x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ (seed * 0xC2B2AE3Du);
  value = (value ^ (value >> 15)) * 0x2C1B3C6Du;
  value = (value ^ (value >> 12)) * 0x297A2D39u;
  return static_cast<float>((value ^ (value >> 15)) & 0xFFFFu) / 65535.f;
}

template <typename Texel, typename Function>
std::vector<Texel> Fill(UINT width, UINT height, const Function& function) {
  std::vector<Texel> texels(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) texels[(size_t{y} * width) + x] = function(x, y);
  }
  return texels;
}

uint32_t Packed(float r, float g, float b, float a) {
  const auto unorm = [](float value) { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255.f)); };
  return unorm(r) | (unorm(g) << 8) | (unorm(b) << 16) | (unorm(a) << 24);
}

}  // namespace

int main(int count, char** arguments) {
  const std::string_view part = (count > 1 ? arguments[1] : "");
  if (part == "compile" && count == 5) return Compile(arguments[2], arguments[3], arguments[4]);
  if (part != "run" || count != 4) {
    std::printf("tests.exe compile <folder with src before> <folder with src> <csos> | run <csos> <the game's csos>\n");
    return 1;
  }
  const std::filesystem::path csos = arguments[2];
  const std::filesystem::path games = arguments[3];
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  constexpr std::string_view VERTEX =
      "struct O { float4 position : SV_Position; float4 uv : TEXCOORD0; };"
      "O main(uint id : SV_VertexID) { O o; o.uv = float4((id << 1) & 2, id & 2, 0, 1); o.position = float4(o.uv.xy * float2(2, -2) + float2(-1, 1), 0, 1); return o; }";
  ComPtr<ID3DBlob> vertex;
  D3DCompile(VERTEX.data(), VERTEX.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, vertex.GetAddressOf(), nullptr);
  if (vertex) device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, whole_viewport.GetAddressOf());
  const auto sampler = [](D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE address, ComPtr<ID3D11SamplerState>* made) {
    const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = address, .AddressV = address, .AddressW = address, .MaxLOD = D3D11_FLOAT32_MAX};
    device->CreateSamplerState(&desc, made->GetAddressOf());
  };
  sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, &point_clamp);
  sampler(D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, &linear_clamp);
  sampler(D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_WRAP, &linear_wrap);
  CHECK("setup", whole_viewport && point_clamp && linear_clamp && linear_wrap);

  ShaderInjectData injection = {.peak_white_nits = 1000.f,
                                .diffuse_white_nits = 203.f,
                                .graphics_white_nits = 203.f,
                                .gamma_correction = 1.f,
                                .uvdistort = 1.f,
                                .bloom = 1.f,
                                .vignette = 1.f,
                                .godrays = 1.f,
                                .lensflare = 1.f,
                                .filmgrain = 1.f,
                                .exposure = 1.f,
                                .highlights = 1.f,
                                .shadows = 1.f,
                                .contrast = 1.f,
                                .saturation = 1.f,
                                .cone_response_exponent = 1.f,
                                .dof = 1.f,
                                .v35_exposure = 1.f,
                                .v35_highlights = 1.f,
                                .v35_shadows = ROME2_V35_SHADOWS,
                                .v35_contrast = ROME2_V35_CONTRAST,
                                .v35_highlight_contrast = ROME2_V35_HIGHLIGHT_CONTRAST,
                                .v35_shadow_contrast = 1.f,
                                .v35_saturation = ROME2_V35_SATURATION,
                                .v35_highlight_saturation = 1.f,
                                .v35_roll_off = 1.f,
                                .v35_gamut_compression = 1.f,
                                .units_per_metre = 1.f};
  constexpr std::array<float, 4> AFTER_HALF = {0.5f, 0.5f, 0.5f, 0.5f};
  constexpr std::array<float, 4> NEW_HALF = {1.f, 1.f, 0.5f, 0.5f};
  // The constants of a draw into a target of `width` x `height`; `share`: cb12, null: unbound.
  const auto constants = [](UINT width, UINT height, const std::array<float, 4>* share) {
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    Values values = {
        {"g_screen_size", {w, h, 1.f / w, 1.f / h}},
        {"g_vpos_texel_offset", {0.f}},
        // Column after column: z / w = 100 x the depth; a view of the ground some 1,800 units wide.
        {"inv_projection", {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 100.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
        {"inv_view_projection", {900.f, 50.f, 300.f, 100.f, 0.f, 0.f, 0.f, 0.f, 40.f, 900.f, -250.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
        {"g_brightness", {1.f}},
        {"g_gamma_output", {2.2f}},
        {"g_inv_gamma_output", {1.f / 2.2f}},
        {"g_fog_of_war_blend", {0.8f}},
        {"g_fog_of_war_outfield_blend", {0.4f}},
        {"focus_distance", {30.f}},
        {"focal_length", {10.f}},
        {"blur_kernel_scale", {0.7f}},
        {"grain_tex_offset", {0.13f, 0.37f}},
        {"colour_matrix", {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
        {"g_focus_distance", {30.f}},
        {"g_focal_length", {10.f}},
        {"g_coc_blur_kernel_scale", {1.2f}},
        {"g_input_size_ps", {w / 2.f, h / 2.f, 2.f / w, 2.f / h}},
    };
    // The depth of field's taps, in shares of the view: a square of `side` x `side`, 0.002 apart.
    for (const auto& [name, side] : {std::pair{"sample_data_5x5", 5}, std::pair{"sample_data_3x3", 3}}) {
      auto& taps = values[name];
      for (int index = 0; index < side * side; ++index) {
        const int x = (index % side) - (side / 2);
        const int y = (index / side) - (side / 2);
        taps.insert(taps.end(), {float(x) * 0.002f, float(y) * 0.002f, 1.f / float(1 + (x * x) + (y * y)), 0.f});
      }
    }
    if (share != nullptr) values["g_render_scale"] = {share->begin(), share->end()};
    return values;
  };

  // The heat haze (every texel its own) and the depth (in blocks of four) of a frame of 1920 x 1080: alone in a texture of their size, in the corner of a
  // display-size one with their last texels repeated beyond it, and there with garbage beyond it.
  const auto haze_texel = [](UINT x, UINT y) { return Packed(Noise(x, y, 1), Noise(x, y, 2), 0.5f + (0.5f * Noise(x, y, 3)), 1.f); };
  const auto depth_texel = [](UINT x, UINT y) { return 0.1f + (0.5f * float(x) / float(RENDER_W)) + (0.35f * Noise(x / 4, y / 4, 4)); };
  const Texture haze_alone = Make(RENDER_W, RENDER_H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(RENDER_W, RENDER_H, haze_texel).data());
  const Texture depth_alone = Make(RENDER_W, RENDER_H, DXGI_FORMAT_R32_FLOAT, Fill<float>(RENDER_W, RENDER_H, depth_texel).data());
  const auto held = [](const auto& texel) { return [&texel](UINT x, UINT y) { return texel(std::min(x, RENDER_W - 1), std::min(y, RENDER_H - 1)); }; };
  const Texture haze_held = Make(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(W, H, held(haze_texel)).data());
  const Texture depth_held = Make(W, H, DXGI_FORMAT_R32_FLOAT, Fill<float>(W, H, held(depth_texel)).data());
  const Texture haze_corner = Make(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(W, H, [&](UINT x, UINT y) {
                                     return (x < RENDER_W && y < RENDER_H) ? haze_texel(x, y) : Packed(float((x ^ y) & 1), float(y & 1), 1.f, 1.f);
                                   }).data());
  const Texture depth_corner = Make(W, H, DXGI_FORMAT_R32_FLOAT, Fill<float>(W, H, [&](UINT x, UINT y) {
                                      return (x < RENDER_W && y < RENDER_H) ? depth_texel(x, y) : (((x + y) & 1) != 0 ? 0.f : 1.f);
                                    }).data());
  // The picture (the display's size; dof00's half-size display: its corner), the god rays, the fog of war, the film grain.
  const auto picture_texel = [](UINT x, UINT y) { return Packed(Noise(x, y, 5), Noise(x / 3, y / 3, 6), float(x) / float(W), Noise(x, y, 7)); };
  const Texture picture = Make(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(W, H, picture_texel).data());
  const Texture picture_held = Make(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(W, H, held(picture_texel)).data());
  const Texture picture_alone = Make(RENDER_W, RENDER_H, DXGI_FORMAT_R8G8B8A8_UNORM, Fill<uint32_t>(RENDER_W, RENDER_H, picture_texel).data());
  const Texture rays_picture = Make(W, H, DXGI_FORMAT_R8_UNORM, Fill<uint8_t>(W, H, [](UINT x, UINT y) { return uint8_t(Noise(x / 8, y / 8, 8) * 255.f); }).data());
  const Texture fog = Make(1024, 1024, DXGI_FORMAT_R8_UNORM, Fill<uint8_t>(1024, 1024, [](UINT x, UINT y) { return uint8_t(Noise(x / 16, y / 16, 9) * 255.f); }).data());
  const Texture grain = Make(128, 128, DXGI_FORMAT_R8_UNORM, Fill<uint8_t>(128, 128, [](UINT x, UINT y) { return uint8_t(Noise(x, y, 10) * 255.f); }).data());
  const auto screen_views = [&](const Texture& haze, const Texture& depth, const Texture& frame) {
    return Views{{"distortion_sampler", &haze}, {"gbuffer_channel_4_sampler", &depth}, {"frame_sampler", &frame},
                 {"input_sampler", &frame}, {"god_rays_sampler", &rays_picture}, {"s_fog_of_war_mask", &fog}, {"grain_sampler", &grain}};
  };
  const Texture output = Make(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Texture small_output = Make(RENDER_W, RENDER_H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  if (failures != 0) return failures;

  // R2.
  const Values whole = constants(W, H, nullptr);
  const Values after_half = constants(W, H, &AFTER_HALF);
  const Values new_half = constants(W, H, &NEW_HALF);
  const auto drawn = [&](const Shader& shader, const Views& views, const Values& values, const ShaderInjectData& sliders, bool half) {
    const UINT width = (half ? RENDER_W : W);
    const UINT height = (half ? RENDER_H : H);
    Draw(shader, views, values, sliders, output, width, height);
    return Read(output, width, height);
  };
  const Shader fault_haze = Load(csos / "fault_haze.cso");
  const Shader fault_depth = Load(csos / "fault_depth.cso");
  for (const auto& screen : SCREENS) {
    const std::string name = screen.name;
    const Shader before = Load(csos / (name + "_before.cso"));
    const Shader after = Load(csos / (name + ".cso"));
    if (!before.made || !after.made) continue;
    const bool depth_of_field = name.starts_with("dof");
    for (const float mode : {0.f, 3.f}) {
      if (depth_of_field && mode != 0.f) continue;
      ShaderInjectData sliders = injection;
      sliders.hdr = mode;
      const Off at_100 = Compare(drawn(after, screen_views(haze_held, depth_held, picture), whole, sliders, false),
                                 drawn(before, screen_views(haze_held, depth_held, picture), whole, sliders, false), W);
      CHECK("R2", at_100.texels == 0 && at_100.furthest == 0.f && !at_100.empty);
      const std::vector<uint8_t> truth = drawn(before, screen_views(haze_alone, depth_alone, picture), whole, sliders, false);
      const Off at_new = Compare(drawn(after, screen_views(haze_corner, depth_corner, picture), new_half, sliders, false), truth, W);
      CHECK("R2", at_new.furthest <= BAR && !at_new.empty);
      ShaderInjectData still = sliders;
      if (name == "dof00") still.uvdistort = 0.f;
      const Off at_after = Compare(drawn(after, screen_views(haze_held, depth_held, picture), after_half, still, true),
                                   drawn(before, screen_views(haze_held, depth_held, picture), after_half, still, true), RENDER_W);
      CHECK("R2", at_after.furthest <= BAR && !at_after.empty);
      std::printf("  R2 %s%s: 100 %%: %zu texels differ; new, 50 %%: %.6f off at %u, %u (%zu texels); After, 50 %%: %.6f off at %u, %u (%zu)\n", screen.name,
                  (depth_of_field ? "" : (mode == 0.f ? ", SDR" : ", PsychoV35")), at_100.texels, at_new.furthest, at_new.x, at_new.y, at_new.texels, at_after.furthest,
                  at_after.x, at_after.y, at_after.texels);
      if (name == "dof00") {
        Draw(before, screen_views(haze_alone, depth_alone, picture_alone), constants(RENDER_W, RENDER_H, nullptr), sliders, small_output, RENDER_W, RENDER_H);
        const std::vector<uint8_t> half_size = Read(small_output, RENDER_W, RENDER_H);
        const Off haze_width = Compare(drawn(after, screen_views(haze_held, depth_held, picture_held), after_half, sliders, true), half_size, RENDER_W);
        const Off old_width = Compare(drawn(before, screen_views(haze_held, depth_held, picture_held), after_half, sliders, true), half_size, RENDER_W);
        std::printf("  R2 dof00, the haze's width at After, 50 %%: %.6f off a half-size display's, before the change %.6f\n", haze_width.furthest, old_width.furthest);
        CHECK("R2", haze_width.furthest <= BAR);
        CHECK("R2", old_width.furthest > 10.f * BAR);
      }
      if (name == "t03" && mode == 0.f) {
        for (const auto& [fault, shader] : {std::pair{"the haze", &fault_haze}, std::pair{"the depth", &fault_depth}}) {
          const Off off = Compare(drawn(*shader, screen_views(haze_corner, depth_corner, picture), new_half, sliders, false), truth, W);
          std::printf("  R2 planted: %s without the frame's share: %.6f off, %zu texels%s\n", fault, off.furthest, off.texels, off.furthest > 10.f * BAR ? ": killed" : "");
          CHECK("R2", off.furthest > 10.f * BAR);
        }
      }
    }
  }

  // R2b.
  const Shader rays = Load(csos / "rays.cso");
  const Shader fault_draw_share = Load(csos / "fault_draw_share.cso");
  const Shader fault_frame_share = Load(csos / "fault_frame_share.cso");
  const Shader game_rays = Load(games / "0xFA742BD3.ps_4_0.cso");
  const Shader blur_x = Load(games / "0xA5618BAA.ps_4_0.cso");
  const Shader blur_y = Load(games / "0x7B3141C7.ps_4_0.cso");
  const Shader t03 = Load(csos / "t03.cso");
  if (!rays.made || !fault_draw_share.made || !fault_frame_share.made || !game_rays.made || !blur_x.made || !blur_y.made || !t03.made) return std::max(failures, 1);
  constexpr float SUN_X = 0.6f;
  constexpr float SUN_Y = 0.4f;
  constexpr float WALL = 0.65f;  // from here on to the right
  const auto open = [](float, float) { return 1.f; };
  const auto wall = [](float x, float) { return (x < WALL) ? 1.f : 0.5f; };
  const auto trees = [](float x, float y) { return Noise(UINT(x * 480.f), UINT(y * 270.f), 11) < 0.6f ? 1.f : 0.9f; };
  // `view`'s depth over the whole texture, or in the render share with the near wall beyond it.
  const auto sky = [&](const auto& view, bool half) {
    return Make(W, H, DXGI_FORMAT_R32_FLOAT, Fill<float>(W, H, [&](UINT x, UINT y) {
                  const float u = (float(x) + 0.5f) / float(half ? RENDER_W : W);
                  const float v = (float(y) + 0.5f) / float(half ? RENDER_H : H);
                  return (u < 1.f && v < 1.f) ? view(u, v) : 0.5f;
                }).data());
  };
  const std::array<Texture, 3> skies = {sky(open, false), sky(wall, false), sky(trees, false)};
  const std::array<Texture, 2> half_skies = {sky(open, true), sky(wall, true)};
  const Texture mask = Make(W / 2, H / 2, DXGI_FORMAT_R8_UNORM);
  const Texture blurred_x = Make(W, H, DXGI_FORMAT_R8_UNORM);
  const Texture blurred = Make(W, H, DXGI_FORMAT_R8_UNORM);
  constexpr std::array<uint32_t, 1> BLACK = {0};
  constexpr std::array<uint8_t, 1> EVEN = {128};
  const Texture black = Make(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, BLACK.data());
  const Texture even = Make(1, 1, DXGI_FORMAT_R8_UNORM, EVEN.data());
  const auto draw_mask = [&](const Shader& shader, const Texture& depth, const std::array<float, 2>& sun, const std::array<float, 4>* share) {
    Values values = constants(W, H, share);
    values["sun_position"] = {sun[0], sun[1], 0.f};
    const UINT divisor = ((share != nullptr && (*share)[0] < 1.f) ? 4 : 2);
    Draw(shader, {{"depth_sampler", &depth}}, values, injection, mask, W / divisor, H / divisor);
  };
  for (size_t picture_index = 0; picture_index < skies.size(); ++picture_index) {
    for (const std::array<float, 2>& sun : {std::array{SUN_X, SUN_Y}, std::array{-0.2f, 0.5f}, std::array{0.97f, 1.02f}}) {
      draw_mask(game_rays, skies[picture_index], sun, nullptr);
      const std::vector<uint8_t> game = Read(mask, W / 2, H / 2);
      draw_mask(rays, skies[picture_index], sun, nullptr);
      const std::vector<uint8_t> ours = Read(mask, W / 2, H / 2);
      const size_t lit = game.size() - size_t(std::ranges::count(game, uint8_t{0}));
      size_t differ = 0;
      for (size_t texel = 0; texel < game.size(); ++texel) differ += (game[texel] != ours[texel]) ? 1 : 0;
      std::printf("  R2b 100 %%, sky %zu, the sun at %.2f, %.2f: %zu texels lit, %zu not the game's\n", picture_index, sun[0], sun[1], lit, differ);
      CHECK("R2b", differ == 0 && lit > 1000);
    }
  }
  // The chain's light on the screen, from black without haze, fog and grain's pattern: its centre in the open sky, and where it ends
  // toward the wall on the sun's row, both in the view (0 - 1).
  struct Places { float x = 0.f; float y = 0.f; float edge = 0.f; };
  const auto places = [&](const Shader& mask_shader, const std::array<float, 4>* share) {
    const bool frame_half = share != nullptr;
    const bool draw_half = frame_half && (*share)[0] < 1.f;
    const UINT width = (draw_half ? RENDER_W : W);
    const UINT height = (draw_half ? RENDER_H : H);
    ShaderInjectData sliders = injection;
    sliders.uvdistort = 0.f;
    Values values = constants(W, H, share);
    values["g_fog_of_war_blend"] = {0.f};
    Places found;
    for (const bool walled : {false, true}) {
      const Texture& depth = (frame_half ? std::span<const Texture>(half_skies) : std::span<const Texture>(skies))[walled ? 1 : 0];
      draw_mask(mask_shader, depth, {SUN_X, SUN_Y}, share);
      Draw(blur_x, {{"s_input_sampler", &mask}}, values, sliders, blurred_x, width, height);
      Draw(blur_y, {{"s_input_sampler", &blurred_x}}, values, sliders, blurred, width, height);
      Draw(t03, {{"distortion_sampler", &black}, {"gbuffer_channel_4_sampler", &depth}, {"frame_sampler", &black}, {"god_rays_sampler", &blurred},
                 {"s_fog_of_war_mask", &fog}, {"grain_sampler", &even}},
           values, sliders, output, width, height);
      const std::vector<uint8_t> screen = Read(output, width, height);
      std::vector<float> light(size_t{width} * height);
      for (size_t texel = 0; texel < light.size(); ++texel) {
        HALF value = 0;
        std::memcpy(&value, &screen[texel * 8], 2);
        light[texel] = std::pow(XMConvertHalfToFloat(value), 2.2f);
      }
      const float most = *std::ranges::max_element(light);
      if (most <= 0.f) return Places{-1.f, -1.f, -1.f};
      if (!walled) {
        double sum_x = 0.;
        double sum_y = 0.;
        double texels = 0.;
        for (UINT y = 0; y < height; ++y) {
          for (UINT x = 0; x < width; ++x) {
            if (light[(size_t{y} * width) + x] < 0.9f * most) continue;
            sum_x += x + 0.5;
            sum_y += y + 0.5;
            texels += 1.;
          }
        }
        found.x = float(sum_x / texels / width);
        found.y = float(sum_y / texels / height);
      } else {
        const float* const row = &light[size_t(SUN_Y * float(height)) * width];
        UINT x = UINT(SUN_X * float(width));
        while (x + 1 < width && row[x] >= 0.5f * most) ++x;
        found.edge = (float(x) + 0.5f) / float(width);
      }
    }
    return found;
  };
  const auto off_place = [](const Places& found) {
    return std::max({std::abs(found.x - SUN_X), std::abs(found.y - SUN_Y), std::abs(found.edge - WALL)});
  };
  const Places at_100 = places(rays, nullptr);  // the same draws at both places
  std::printf("  R2b 100 %%: the light's centre %.4f, %.4f, the wall %.4f\n", at_100.x, at_100.y, at_100.edge);
  CHECK("R2b", off_place(at_100) <= PLACE_BAR);
  for (const auto& [name, share] : {std::pair{"After", &AFTER_HALF}, std::pair{"new", &NEW_HALF}}) {
    const Places found = places(rays, share);
    std::printf("  R2b %s, 50 %%: the light's centre %.4f, %.4f, the wall %.4f\n", name, found.x, found.y, found.edge);
    CHECK("R2b", off_place(found) <= PLACE_BAR);
  }
  struct Control { const char* name; const Shader* shader; const std::array<float, 4>* share; };
  for (const Control& control : {Control{"the game's mask at After", &game_rays, &AFTER_HALF}, Control{"planted: without the draw's share at After", &fault_draw_share, &AFTER_HALF},
                                 Control{"planted: without the frame's share at the new place", &fault_frame_share, &NEW_HALF}}) {
    const Places found = places(*control.shader, control.share);
    const bool killed = off_place(found) > 4.f * PLACE_BAR;
    std::printf("  R2b %s, 50 %%: %.4f, %.4f, the wall %.4f%s\n", control.name, found.x, found.y, found.edge, killed ? ": killed" : "");
    CHECK("R2b", killed);
  }

  std::printf(failures == 0 ? "ROME II BEHIND THE TONE MAPPER: ALL PASSED\n" : "ROME II BEHIND THE TONE MAPPER: %d FAILED\n", failures);
  return failures;
}
