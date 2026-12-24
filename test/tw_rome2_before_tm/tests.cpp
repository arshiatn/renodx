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
//     Controls (each over the bar): dof00 before the change there; the new place without the haze's share, and without the depth's,
//     and with the depth read a sixteenth of a texel beside.
//     The haze's line of the reference is the game's own (2C229891 and its five sisters: one `mad place, haze, 0.02, place`): the
//     shaders before the change multiplied by the sliders behind the constant, and fxc rounded haze x 0.02 once more.
//     Where the two read textures of different sizes (new; dof00 at half the display) D3D11 lets a sampler round a place near an edge
//     to either side: there a texel may be the reference's, its reads SAMPLER_STEP beside; at new for at most NEAR_AN_EDGE texels.
// R2b The god rays' chain: the mask (ours), the game's two blurs with its own bytes, t03. At 100 % the mask is the game's, byte for
//     byte (three pictures of the sky, three places of the sun, one of them outside the view). After and new, 100 and 50 %: the light's
//     centre and a wall's edge beside the sun stand within 0.005 of the view of their places. (The game's blur is 0.0042 wide in the
//     view at After, 50 %.) Controls: the game's mask at After, 50 %; ours without the draw's share there; without the frame's at new.
// R6  The constant tone mapper without bloom (t10, 682B15ED). Rendering Mode SDR, Vignette 1, 100 %: the game's bytes, byte for byte
//     (t09, 32F67EF7, over a black bloom too);
//     Vignette 2 is darker in the corner (the slider acts). At After, 50 %: the draw is the 100 % picture at half the size, within
//     1e-3 (an even picture, each pixel against the four of its place), SDR and PsychoV35; new, 50 %: the 100 % picture itself.
//     Planted: the vignette's place without the frame's share.
// R7  A dark sky, 1.6 times as bright at its right edge as at its left (3840 pixels), through t00 into the format the add-on's upgrade
//     table gives its R11G11B10 target: the largest step of the luminance between two pixels is at most half of what the game's
//     format gives. Planted: the table without that entry. (The jumps in HDR10 codes at a white of 203 nits: a report, no bar.)
// `tests.exe compile <folder with src before> <folder with src> <csos>`: the processor's part;
// `tests.exe run <csos> <the game's csos> <folder with src>`.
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
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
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
// D3D11.3's functional specification 3.2.4.1 + 7.18.7: a sampler takes a place as 16.8 fixed point, within 0.6 of a 256th of a texel
// where 0.5 is exact. So 0.1 to either side of an edge both answers are right, and a read 0.2 beside gives the other one.
constexpr float SAMPLER_STEP = 0.2f / 256.f;
constexpr float LAST_BIT = 1.f / 16777216.f;  // of a place in the view
constexpr size_t NEAR_AN_EDGE = size_t(2. * SAMPLER_STEP * W * H);  // both axes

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
constexpr const char* CONSTANT_FILE = "t10_0x682B15ED.ps_4_0.hlsl";
constexpr std::array<Fault, 6> FAULTS = {{
    {"fault_haze", "t03_0x2C229891.ps_4_0.hlsl", "SceneUv(distortion_sampler, r0.xy)", "r0.xy"},
    {"fault_depth", "t03_0x2C229891.ps_4_0.hlsl", "SceneUv(gbuffer_channel_4_sampler, r0.xy)", "r0.xy"},
    {"fault_beside", "t03_0x2C229891.ps_4_0.hlsl", "SceneUv(gbuffer_channel_4_sampler, r0.xy)", "SceneUv(gbuffer_channel_4_sampler, r0.xy) + 0.0625f * g_screen_size.zw"},
    {"fault_draw_share", RAYS_FILE, " * DrawRenderShare());", ");"},
    {"fault_frame_share", RAYS_FILE, "RenderShareUv(to_pixel + sun_position.xy, depth_size)", "to_pixel + sun_position.xy"},
    {"fault_vignette", CONSTANT_FILE, "v0.xy / share", "v0.xy"},
}};

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// An include beside the file that asks for it: D3D_COMPILE_STANDARD_FILE_INCLUDE loses the folder at the second one
// (tone_mapper.hlsli's "./shared.h").
class Includes final : public ID3DInclude {
 public:
  explicit Includes(std::filesystem::path folder) : folder_(std::move(folder)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto from = opened_.find(parent);
    const std::filesystem::path path = (from == opened_.end() ? folder_ : from->second.folder) / name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_[*data] = {.text = std::move(text), .folder = path.parent_path()};
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

 private:
  struct Opened {
    std::unique_ptr<std::vector<char>> text;
    std::filesystem::path folder;
  };
  std::filesystem::path folder_;
  std::map<LPCVOID, Opened> opened_;
};

int Compile(const std::filesystem::path& before, const std::filesystem::path& after, const std::filesystem::path& folder) {
  struct Job { std::string name; std::filesystem::path source; std::vector<std::pair<std::string, std::string>> edits; };
  const std::filesystem::path shaders = std::filesystem::path("src") / "games" / "twrome2" / "shaders";
  std::vector<Job> jobs;
  for (const auto& screen : SCREENS) {
    const std::string name = screen.name;
    std::vector<std::pair<std::string, std::string>> edits;
    // The game's own line of the haze; at After, 50 %, the draw's share is in its constant.
    const bool haze = (name == "t02" || name == "t03" || name == "t05" || name == "t07" || name == "t13" || name == "t14");
    if (haze) edits.emplace_back("* SI.uvdistort * DrawRenderShare()", "");
    jobs.push_back({.name = name + "_before", .source = before / shaders / screen.file, .edits = edits});
    // Its reads beside: the depth's by g_camera_temp0.xy, the depth of field's of the picture by .zw (a constant no shader here uses).
    edits.emplace_back("gbuffer_channel_4_sampler_s, r0.xy,", "gbuffer_channel_4_sampler_s, r0.xy + g_camera_temp0.xy,");
    if (name.starts_with("dof")) edits.emplace_back("input_sampler_s, r0.xy,", "input_sampler_s, r0.xy + g_camera_temp0.zw,");
    jobs.push_back({.name = name + "_beside", .source = before / shaders / screen.file, .edits = edits});
    edits.clear();
    if (haze) edits = {{"* SI.uvdistort * DrawRenderShare()", ""}, {"0.0199999996", "0.00999999978"}};
    jobs.push_back({.name = name + "_before_half", .source = before / shaders / screen.file, .edits = edits});
    jobs.push_back({.name = name, .source = after / shaders / screen.file});
  }
  jobs.push_back({.name = "rays", .source = after / shaders / RAYS_FILE});
  jobs.push_back({.name = "t10", .source = after / shaders / CONSTANT_FILE});
  jobs.push_back({.name = "t09", .source = after / shaders / "t09_0x32F67EF7.ps_4_0.hlsl"});
  jobs.push_back({.name = "t00", .source = after / shaders / "t00_0xEE1DA45C.ps_4_0.hlsl"});
  for (const auto& fault : FAULTS) {
    jobs.push_back({.name = fault.name, .source = after / shaders / fault.file, .edits = {{fault.old_text, fault.new_text}}});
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
      for (const auto& [old_text, new_text] : job.edits) {
        size_t at = text.find(old_text);
        if (at != std::string::npos) ++replaced;
        for (; at != std::string::npos; at = text.find(old_text, at + new_text.size())) text.replace(at, old_text.size(), new_text);
      }
      // As the build's fxc (CMakeLists.txt).
      constexpr std::array<D3D_SHADER_MACRO, 3> MACROS = {{{"__SHADER_TARGET_MAJOR", "4"}, {"__SHADER_TARGET_MINOR", "0"}, {}}};
      Includes includes(job.source.parent_path());
      ComPtr<ID3DBlob> code;
      ComPtr<ID3DBlob> errors;
      if (text.empty() || replaced != job.edits.size()
          || FAILED(D3DCompile(text.data(), text.size(), job.source.string().c_str(), MACROS.data(), &includes, "main", "ps_4_0",
                               D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
        std::printf("RED %s: %zu bytes of text, %zu of %zu edits; %s\n", job.name.c_str(), text.size(), replaced, job.edits.size(),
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
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    default:                             return 4;  // R8G8B8A8_UNORM, R32_FLOAT, R11G11B10_FLOAT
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

// Two RGBA16F pictures: the texels that are not the same bits, and the furthest value apart over the value or 1. `beside`: the
// truth with its reads SAMPLER_STEP beside; a texel is as far off as from the nearest of them all.
struct Off { size_t texels = 0; float furthest = 0.f; UINT x = 0; UINT y = 0; bool empty = true; };
Off Compare(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& truth, UINT width, std::span<const std::vector<uint8_t>> beside = {}) {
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
    const auto apart = [&have](const std::array<HALF, 4>& other) {
      float most = 0.f;
      for (size_t channel = 0; channel < 4; ++channel) {
        if (have[channel] == other[channel]) continue;
        const float b = XMConvertHalfToFloat(other[channel]);
        const float value = std::abs(XMConvertHalfToFloat(have[channel]) - b) / std::max(1.f, std::abs(b));
        most = (std::isnan(value) ? std::numeric_limits<float>::infinity() : std::max(most, value));
      }
      return most;
    };
    float nearest = apart(want);
    for (const auto& moved : beside) {
      if (nearest <= BAR || moved.size() != picture.size()) continue;
      std::memcpy(want.data(), &moved[texel * 8], 8);
      nearest = std::min(nearest, apart(want));
    }
    if (nearest > off.furthest) {
      off.furthest = nearest;
      off.x = static_cast<UINT>(texel % width);
      off.y = static_cast<UINT>(texel / width);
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
  if (part != "run" || count != 5) {
    std::printf("tests.exe compile <folder with src before> <folder with src> <csos> | run <csos> <the game's csos> <folder with src>\n");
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
  constexpr std::array<float, 4> WHOLE_SHARES = {1.f, 1.f, 1.f, 1.f};  // what ReplaceScene binds at the upscaler's place before the tone mapper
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
  // `draw`'s picture with the reference's reads beside, to the four corners; the haze's and the depth's textures have the render size.
  const auto beside = [](bool picture_too, const auto& draw) {
    std::array<std::vector<uint8_t>, 4> pictures;
    for (size_t corner = 0; corner < pictures.size(); ++corner) {
      const float x = ((corner & 1) != 0 ? 1.f : -1.f) * ((SAMPLER_STEP / float(RENDER_W)) + LAST_BIT);
      const float y = ((corner & 2) != 0 ? 1.f : -1.f) * ((SAMPLER_STEP / float(RENDER_H)) + LAST_BIT);
      pictures[corner] = draw(std::vector<float>{x, y, picture_too ? x : 0.f, picture_too ? y : 0.f});
    }
    return pictures;
  };
  const Shader fault_haze = Load(csos / "fault_haze.cso");
  const Shader fault_depth = Load(csos / "fault_depth.cso");
  const Shader fault_beside = Load(csos / "fault_beside.cso");
  for (const auto& screen : SCREENS) {
    const std::string name = screen.name;
    const Shader before = Load(csos / (name + "_before.cso"));
    const Shader before_half = Load(csos / (name + "_before_half.cso"));
    const Shader before_beside = Load(csos / (name + "_beside.cso"));
    const Shader after = Load(csos / (name + ".cso"));
    if (!before.made || !before_half.made || !before_beside.made || !after.made) continue;
    const bool depth_of_field = name.starts_with("dof");
    for (const float mode : {0.f, 3.f}) {
      if (depth_of_field && mode != 0.f) continue;
      ShaderInjectData sliders = injection;
      sliders.hdr = mode;
      const Off at_100 = Compare(drawn(after, screen_views(haze_held, depth_held, picture), whole, sliders, false),
                                 drawn(before, screen_views(haze_held, depth_held, picture), whole, sliders, false), W);
      CHECK("R2", at_100.texels == 0 && at_100.furthest == 0.f && !at_100.empty);
      const std::vector<uint8_t> truth = drawn(before, screen_views(haze_alone, depth_alone, picture), whole, sliders, false);
      const std::vector<uint8_t> picture_new = drawn(after, screen_views(haze_corner, depth_corner, picture), new_half, sliders, false);
      Off at_new = Compare(picture_new, truth, W);
      std::array<std::vector<uint8_t>, 4> truth_beside;
      if (at_new.texels != 0) {
        truth_beside = beside(false, [&](std::vector<float> moved) {
          Values values = whole;
          values["g_camera_temp0"] = std::move(moved);
          return drawn(before_beside, screen_views(haze_alone, depth_alone, picture), values, sliders, false);
        });
        at_new = Compare(picture_new, truth, W, truth_beside);
      }
      CHECK("R2", at_new.furthest <= BAR && at_new.texels <= NEAR_AN_EDGE && !at_new.empty);
      ShaderInjectData still = sliders;
      if (name == "dof00") still.uvdistort = 0.f;
      const Off at_after = Compare(drawn(after, screen_views(haze_held, depth_held, picture), after_half, still, true),
                                   drawn(before_half, screen_views(haze_held, depth_held, picture), after_half, still, true), RENDER_W);
      CHECK("R2", at_after.furthest <= BAR && !at_after.empty);
      std::printf("  R2 %s%s: 100 %%: %zu texels differ; new, 50 %%: %.6f off at %u, %u (%zu texels); After, 50 %%: %.6f off at %u, %u (%zu)\n", screen.name,
                  (depth_of_field ? "" : (mode == 0.f ? ", SDR" : ", PsychoV35")), at_100.texels, at_new.furthest, at_new.x, at_new.y, at_new.texels, at_after.furthest,
                  at_after.x, at_after.y, at_after.texels);
      if (name == "dof00") {
        const auto half_size_at = [&](std::vector<float> moved) {
          Values values = constants(RENDER_W, RENDER_H, nullptr);
          values["g_camera_temp0"] = std::move(moved);
          Draw(before_beside, screen_views(haze_alone, depth_alone, picture_alone), values, sliders, small_output, RENDER_W, RENDER_H);
          return Read(small_output, RENDER_W, RENDER_H);
        };
        const std::vector<uint8_t> half_size = half_size_at(std::vector<float>(4));
        const Off haze_width = Compare(drawn(after, screen_views(haze_held, depth_held, picture_held), after_half, sliders, true), half_size, RENDER_W, beside(true, half_size_at));
        const Off old_width = Compare(drawn(before, screen_views(haze_held, depth_held, picture_held), after_half, sliders, true), half_size, RENDER_W);
        std::printf("  R2 dof00, the haze's width at After, 50 %%: %.6f off a half-size display's, before the change %.6f\n", haze_width.furthest, old_width.furthest);
        CHECK("R2", haze_width.furthest <= BAR);
        CHECK("R2", old_width.furthest > 10.f * BAR);
      }
      if (name == "t03" && mode == 0.f) {
        for (const auto& [fault, shader] : {std::pair{"the haze", &fault_haze}, std::pair{"the depth", &fault_depth}}) {
          const Off off = Compare(drawn(*shader, screen_views(haze_corner, depth_corner, picture), new_half, sliders, false), truth, W, truth_beside);
          std::printf("  R2 planted: %s without the frame's share: %.6f off, %zu texels%s\n", fault, off.furthest, off.texels, off.furthest > 10.f * BAR ? ": killed" : "");
          CHECK("R2", off.furthest > 10.f * BAR);
        }
        const Off off = Compare(drawn(fault_beside, screen_views(haze_corner, depth_corner, picture), new_half, sliders, false), truth, W, truth_beside);
        std::printf("  R2 planted: the depth a sixteenth of a texel beside: %.6f off, %zu texels%s\n", off.furthest, off.texels, off.texels > NEAR_AN_EDGE ? ": killed" : "");
        CHECK("R2", off.texels > NEAR_AN_EDGE);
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
      // The mask looks up to a tenth of the view from the sun: at the corner all of that is behind the wall, no light at all.
      CHECK("R2b", differ == 0 && ((picture_index == 1 && sun[0] - 0.1f > WALL) ? lit == 0 : lit > 1000));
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

  // R6.
  {
    const Shader t10 = Load(csos / "t10.cso");
    const Shader fault_vignette = Load(csos / "fault_vignette.cso");
    const Shader game_t10 = Load(games / "0x682B15ED.ps_4_0.cso");
    const Texture curve = Make(256, 1, DXGI_FORMAT_R32_FLOAT, Fill<float>(256, 1, [](UINT x, UINT) {
                                 const float at = (float(x) + 0.5f) / 256.f;
                                 return at * at * (3.f - (2.f * at));
                               }).data());
    const Texture lit = Make(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, Fill<std::array<float, 4>>(W, H, [](UINT x, UINT y) {
                               return std::array<float, 4>{3.f * Noise(x, y, 12), 3.f * Noise(x, y, 13), 3.f * Noise(x, y, 14), Noise(x, y, 15)};
                             }).data());
    constexpr std::array<float, 4> GREY = {0.9f, 0.7f, 0.5f, 1.f};
    const Texture even_light = Make(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, GREY.data());
    const auto picture_of = [&](const Shader& shader, const Texture& light, float mode, float vignette, const std::array<float, 4>* share) {
      const bool draw_half = share != nullptr && (*share)[0] < 1.f;
      ShaderInjectData sliders = injection;
      sliders.hdr = mode;
      sliders.vignette = vignette;
      Values values = constants(W, H, share);
      const float view_w = float(share != nullptr ? RENDER_W : W);
      const float view_h = float(share != nullptr ? RENDER_H : H);
      values["g_viewport_dimensions"] = {view_w, view_h, 1.f / view_w, 1.f / view_h};
      values["g_recip_half_screen_diag"] = {2.f / std::sqrt((float(W) * float(W)) + (float(H) * float(H)))};
      values["g_vignette_enable"] = {1.f};
      values["g_log_Y_black_point"] = {std::log10(0.02f)};
      values["g_black_point"] = {0.02f};
      values["g_log_Y_white_point"] = {std::log10(4.f)};
      values["g_white_point"] = {4.f};
      const UINT width = (draw_half ? RENDER_W : W);
      const UINT height = (draw_half ? RENDER_H : H);
      Draw(shader, {{"g_hdr_rgb_texture_sampler", &light}, {"g_hdr_rgb_bloom_texture_sampler", &black}, {"g_scurve_texture_sampler", &curve}}, values, sliders, output,
           width, height);
      return Read(output, width, height);
    };
    const Shader t09 = Load(csos / "t09.cso");
    const Shader game_t09 = Load(games / "0x32F67EF7.ps_4_0.cso");
    for (const auto& [name, ours, game] : {std::tuple{"t10", &t10, &game_t10}, std::tuple{"t09", &t09, &game_t09}}) {
      const Off own = Compare(picture_of(*ours, lit, 0.f, 1.f, nullptr), picture_of(*game, lit, 0.f, 1.f, nullptr), W);
      std::printf("  R6 %s, SDR, 100 %%, Vignette 1: %zu texels are not the game's, %.6f off\n", name, own.texels, own.furthest);
      CHECK("R6", own.texels == 0 && own.furthest == 0.f && !own.empty);
    }
    const auto green = [](const std::vector<uint8_t>& texels, UINT width, UINT x, UINT y) {
      HALF value = 0;
      if (const size_t at = (((size_t{y} * width) + x) * 8) + 2; at + 2 <= texels.size()) std::memcpy(&value, &texels[at], 2);
      return XMConvertHalfToFloat(value);
    };
    for (const float mode : {0.f, 3.f}) {
      const std::vector<uint8_t> whole_picture = picture_of(t10, even_light, mode, 1.f, nullptr);
      CHECK("R6", green(picture_of(t10, even_light, mode, 2.f, nullptr), W, 0, 0) < 0.9f * green(whole_picture, W, 0, 0));
      const Off at_new = Compare(picture_of(t10, even_light, mode, 1.f, &WHOLE_SHARES), whole_picture, W);
      CHECK("R6", at_new.texels == 0 && at_new.furthest == 0.f && !at_new.empty);
      for (const auto& [name, shader] : {std::pair{"After, 50 %", &t10}, std::pair{"planted: without the frame's share", &fault_vignette}}) {
        const std::vector<uint8_t> small_picture = picture_of(*shader, even_light, mode, 1.f, &AFTER_HALF);
        float furthest = 0.f;
        for (UINT y = 0; y < RENDER_H; ++y) {
          for (UINT x = 0; x < RENDER_W; ++x) {
            const float place = 0.25f * (green(whole_picture, W, 2 * x, 2 * y) + green(whole_picture, W, (2 * x) + 1, 2 * y)
                                         + green(whole_picture, W, 2 * x, (2 * y) + 1) + green(whole_picture, W, (2 * x) + 1, (2 * y) + 1));
            furthest = std::max(furthest, std::abs(green(small_picture, RENDER_W, x, y) - place) / std::max(1.f, place));
          }
        }
        std::printf("  R6 %s, %s: %.6f off the 100 %% picture\n", (mode == 0.f ? "SDR" : "PsychoV35"), name, furthest);
        CHECK("R6", shader == &t10 ? furthest <= BAR : furthest > 10.f * BAR);
      }
    }
  }

  // R7.
  const Shader t00 = Load(csos / "t00.cso");
  const std::vector<char> addon_bytes = ReadFile(std::filesystem::path(arguments[4]) / "src" / "games" / "twrome2" / "addon.cpp");
  std::string addon(addon_bytes.begin(), addon_bytes.end());
  std::erase(addon, '\r');
  // What an upgrade table makes of the game's R11G11B10 target.
  const auto upgraded = [](const std::string& table) {
    const size_t entry = table.find(".old_format = reshade::api::format::r11g11b10_float,\n"
                                    "      .new_format = reshade::api::format::r16g16b16a16_float,\n");
    return (entry != std::string::npos ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R11G11B10_FLOAT);
  };
  std::string planted = addon;
  if (const size_t entry = planted.find(".old_format = reshade::api::format::r11g11b10_float,"); entry != std::string::npos) planted.erase(entry, 1);
  constexpr UINT ROWS = 16;
  const auto half4 = [](float r, float g, float b) {
    return std::array<HALF, 4>{DirectX::PackedVector::XMConvertFloatToHalf(r), DirectX::PackedVector::XMConvertFloatToHalf(g),
                               DirectX::PackedVector::XMConvertFloatToHalf(b), DirectX::PackedVector::XMConvertFloatToHalf(1.f)};
  };
  // A night sky's blue. 32-bit floats: the target's steps alone.
  const Texture ramp = Make(W, ROWS, DXGI_FORMAT_R32G32B32A32_FLOAT, Fill<std::array<float, 4>>(W, ROWS, [](UINT x, UINT) {
                              const float light = 0.05f * (1.f + (0.6f * (float(x) + 0.5f) / float(W)));
                              return std::array<float, 4>{0.45f * light, 0.7f * light, light, 1.f};
                            }).data());
  constexpr float BLACK_POINT = 0.02f;
  constexpr float WHITE_POINT = 1.f;
  const std::array<HALF, 4> point_values = {DirectX::PackedVector::XMConvertFloatToHalf(std::log10(BLACK_POINT)), DirectX::PackedVector::XMConvertFloatToHalf(BLACK_POINT),
                                            DirectX::PackedVector::XMConvertFloatToHalf(std::log10(WHITE_POINT)), DirectX::PackedVector::XMConvertFloatToHalf(WHITE_POINT)};
  const Texture sky_points = Make(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, point_values.data());
  const std::array<HALF, 4> no_light = half4(0.f, 0.f, 0.f);
  const Texture no_bloom = Make(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, no_light.data());
  const Texture straight_curve = Make(1024, 1, DXGI_FORMAT_R32_FLOAT, Fill<float>(1024, 1, [](UINT x, UINT) { return (float(x) + 0.5f) / 1024.f; }).data());
  // ST 2084's 10-bit code of a value whose 1 is 203 nits.
  const auto code = [](float value) {
    const double y = std::pow(std::max(0., double(value) * 203. / 10000.), 0.1593017578125);
    return static_cast<int>(std::lround(1023. * std::pow((0.8359375 + (18.8515625 * y)) / (1. + (18.6875 * y)), 78.84375)));
  };
  struct Steps { double luminance = 0.; int green = 0; int blue = 0; size_t levels = 0; };
  const auto steps = [&](DXGI_FORMAT format, float mode) {
    const Texture tone = Make(W, ROWS, format);
    ShaderInjectData sliders = injection;
    sliders.hdr = mode;
    Values values = constants(W, ROWS, nullptr);
    values["g_viewport_dimensions"] = {float(W), float(ROWS), 1.f / float(W), 1.f / float(ROWS)};
    Draw(t00, {{"g_black_and_white_points_sampler", &sky_points}, {"g_hdr_rgb_texture_sampler", &ramp}, {"g_hdr_rgb_bloom_texture_sampler", &no_bloom},
               {"g_scurve_texture_sampler", &straight_curve}},
         values, sliders, tone, W, ROWS);
    const std::vector<uint8_t> texels = Read(tone, W, 1);
    Steps found;
    std::array<float, 3> last = {};
    double last_luminance = 0.;
    for (UINT x = 0; x < W && !texels.empty(); ++x) {
      std::array<float, 3> colour = {};
      if (format == DXGI_FORMAT_R11G11B10_FLOAT) {
        DirectX::PackedVector::XMFLOAT3PK packed;
        std::memcpy(&packed, &texels[size_t{x} * 4], 4);
        DirectX::XMFLOAT3 unpacked;
        DirectX::XMStoreFloat3(&unpacked, DirectX::PackedVector::XMLoadFloat3PK(&packed));
        colour = {unpacked.x, unpacked.y, unpacked.z};
      } else {
        std::array<HALF, 4> packed = {};
        std::memcpy(packed.data(), &texels[size_t{x} * 8], 8);
        colour = {XMConvertHalfToFloat(packed[0]), XMConvertHalfToFloat(packed[1]), XMConvertHalfToFloat(packed[2])};
      }
      const double luminance = (0.2126 * colour[0]) + (0.7152 * colour[1]) + (0.0722 * colour[2]);
      if (x != 0 && last_luminance > 0.) {
        found.luminance = std::max(found.luminance, std::abs(luminance - last_luminance) / last_luminance);
        found.green = std::max(found.green, std::abs(code(colour[1]) - code(last[1])));
        found.blue = std::max(found.blue, std::abs(code(colour[2]) - code(last[2])));
      }
      if (x == 0 || colour != last) ++found.levels;
      last = colour;
      last_luminance = luminance;
    }
    return found;
  };
  for (const float mode : {0.f, 3.f}) {
    const Steps games_own = steps(DXGI_FORMAT_R11G11B10_FLOAT, mode);
    for (const auto& [name, table] : {std::pair{"the add-on's table", &addon}, std::pair{"planted: without the entry", &planted}}) {
      const DXGI_FORMAT format = upgraded(*table);
      const Steps ours = steps(format, mode);
      std::printf("  R7 %s, %s: %s: largest step %.3f %% (the game's R11G11B10 %.3f %%), HDR10 codes G / B %d / %d (%d / %d), levels in the row %zu (%zu)\n",
                  (mode == 0.f ? "SDR" : "PsychoV35"), name, (format == DXGI_FORMAT_R11G11B10_FLOAT ? "R11G11B10_FLOAT" : "R16G16B16A16_FLOAT"), 100. * ours.luminance,
                  100. * games_own.luminance, ours.green, ours.blue, games_own.green, games_own.blue, ours.levels, games_own.levels);
      const bool fine = ours.levels > games_own.levels && ours.luminance <= 0.5 * games_own.luminance;
      CHECK("R7", games_own.levels > 8 && fine == (table == &addon));
    }
  }

  std::printf(failures == 0 ? "ROME II BEHIND THE TONE MAPPER: ALL PASSED\n" : "ROME II BEHIND THE TONE MAPPER: %d FAILED\n", failures);
  return failures;
}
