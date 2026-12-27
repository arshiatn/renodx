/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce's screen-space trace denoised by NVIDIA's NRD inside the add-on (light_bounce_nrd.hpp BounceNrd, nrd/light_bounce_nrd*.hlsl), on a
// D3D11 device of feature level 11_0 with the debug layer, over scene.hlsl's picture. Bars set before the first run.
// P3  the pack: NRD takes one ray a pixel or the mean of several packed ones (NRD.hlsli REBLUR_FrontEnd_PackSh), the trace packs once, all 32
//     sectors of its slices: its eight numbers against the mean of the 32 x slices packs of the same trace (run.ps1 makes it hand out one
//     sector a pass, turns its direction to the world and takes its view depth another way, and its distance's parameters are the ones
//     NrdRadianceSettings gives NRD), within 1e-3 of the texel's luminance, the distance within 1e-3. Also where a unit is 25 m (the
//     campaign), and on the recorded frames given. A third of the own picture is leaves (scene.hlsl's stencil).
// P3b the resolve's place: a flat wall whose texels hold a linear ramp: every pixel its own place's value, within 1e-3, at scale 1, 2 and 4.
// D3  the resolve under the game's MSAA (4x, every sample the same) within 1 % of the single-sampled one, through BounceNrd.
// G   the guides BounceNrd writes, at every texel, the camera moving, turned and jittered: the view depth within 1e-3 of it, the world normal
//     within 1e-3 (1 - cosine), the material id, the motion within 0.02 texels, a surface's own motion where one is known (drawn again, or in
//     the game's own draw), the sky; the motion's z, how much further from the camera the surface was [NV: NRD README.md:442], within 2e-3 m of it.
// G2  the drawn motion without that channel: every z is 0, all else as in G.
// H   BounceNrd over 40 frames of 16.66 ms of a moving camera, a unit 2 m, one of them (12) without cameras, one (18) a cut:
//     H1 no message of the debug layer; every number finite, not black. Then the texels' light before the resolve, which is not linear in the
//        light's direction (a noisy one's mean is not the mean one's), denoised against undenoised: the mean .8 to 1.02 of it (REBLUR's own loss
//        with all wired right was 2.3 % at a texel's noise of .43 and 17 % at 1.63, the most seen, and it makes no light: a fault of ours that is
//        smaller is P3's, G's and H5's to find); the steps between neighbours at most 1 / sqrt(22) = .21 of it: the 22 frames of white noise
//        since the cut leave that by time alone, so less says that its passes over neighbours work too.
//     H2 the frame without cameras is the trace's own light resolved, bit for bit.
//     H3 what NRD is told (CommonSettings): the trace's grid as its rect and its textures, the frame's number, motion in texels of the rect,
//        its z in the view's units, both jitters in texels, from a texel's middle to its sample; a restart at the first frame, after the one without cameras and at the
//        cut, nowhere else; its metres (the distance's A, a strand's thickness) in the view's units.
//     H4 the compute stage's bindings are the game's again.
//     H5 the texels' light for Multi-Bounce: w the surface's distance within 1.1e-3 (a half cut off is up to 2^-10 = 9.8e-4 off, the rest is
//        the place's own), 0 in the sky; without cameras its luminance is the trace's own SH0.x within 2^-9 (two halves cut off). With them its
//        mean is .97 to 1.65 of the picture's: NVIDIA's resolve (NRD.hlsli NRD_SG_ResolveDiffuse) takes 1 of a light along the normal, .79 at
//        60 degrees, .62 at 90, so a texel's is 1 to 1.61 times its pixels', 3 % for the pixels between the texels.
//        Beside it the surface the next frame's history asks (Surfaces()): the G-buffer's world normal within 4e-3 a component (10 bits an
//        axis), the material exactly, all 0 in the sky.
//     T  the diffuse pre-pass is off and NRD hands out none; the specular one's radius, which nothing reads, is the library's.
// Q   how much of the light NRD keeps (--q, on recorded frames alone, 3840 x 2160, the camera still, the add-on's default rows, 16.66 ms a
//     frame): its input and its output (IN_ and OUT_DIFF_SH0's x), never behind the resolve. 128 frames to settle, 128 measured; the truth is
//     the mean of 512 other frames of the same trace. Bars [OURS OP-534: NVIDIA publishes none], set before the first run:
//     V  the test itself: the measured frames' input within .5 % of the truth, and NRD is told what it must be below Full 60 times a second (RIGHT_SETTINGS).
//     C  coded right: in KEPT's rectangles the light against the truth as processor ports of NVIDIA's shaders have it, within a window.
//     O  the light goes out: at most 15 % of it left after 20 frames.
//     H  the light falls to half, 30 frames later: at most 56.2 % of the step left, two plain averages of 20 frames behind each other, (20 / 21)^30 x
//        (1 + 30 / 21), as NVIDIA's history and stabilization are; in KEPT's rectangles what a processor port of her shaders leaves, within 4 points.
//     Told of each arm: the whole frame's light, its darkest and brightest quarter, the error of the mean picture and of one frame, the
//     flicker, what is left after 8, 16 and 30 frames, NRD's time on the card (no speed test) and its memory.
//     Arms: "A" the settings as they ship, "today" with the pre-pass (30, the library's), "F" A without anti-firefly; the program built with
//     TW_NRD_BOUNCE_32 has "A32" alone, A with every 16-bit store a 32-bit one (run.ps1 swaps the formats).
//     Rule: A ships unless its whole frames' light, the mean of the frames given, is over 1 point below "today"'s.
// W   a walking man (--q): scene.hlsl's box, 4 texels a frame with its own motion: the texels it left in the last 8 frames hold their light within
//     15 % of the truth there, the mean of 8 walks. Whether his own motion is right this row can not see (the ground under a still camera has none):
//     that is G's.
// tests.exe <folder of the .cso files> [--q [--a]] [folders of recorded frames]    --a: the arm that ships alone
#include <windows.h>

#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <NRD.h>

namespace {
nrd::CommonSettings told;
nrd::ReblurSettings told_denoiser;
int told_count = 0;
int told_dispatches = 0;  // the last frame's
int told_prepasses = 0;   // of them

// Part Q's arms: what they change of the settings on their way to NRD.
struct Arm {
  const char* name;
  std::optional<float> prepass_radius;
  bool anti_firefly = true;
} arm = {.name = "A"};
}  // namespace

namespace nrd {
inline Result KeepCommonSettings(Instance& instance, const CommonSettings& common) {
  told = common;
  ++told_count;
  return SetCommonSettings(instance, common);
}
inline Result KeepDenoiserSettings(Instance& instance, Identifier identifier, const void* settings) {
  told_denoiser = *static_cast<const ReblurSettings*>(settings);
  ReblurSettings changed = told_denoiser;
  changed.diffusePrepassBlurRadius = arm.prepass_radius.value_or(changed.diffusePrepassBlurRadius);
  changed.enableAntiFirefly = changed.enableAntiFirefly && arm.anti_firefly;
  return SetDenoiserSettings(instance, identifier, &changed);
}
inline Result KeepDispatches(Instance& instance, const Identifier* identifiers, uint32_t identifier_count, const DispatchDesc*& dispatches, uint32_t& count) {
  const Result result = GetComputeDispatches(instance, identifiers, identifier_count, dispatches, count);
  told_dispatches = static_cast<int>(count);
  told_prepasses = static_cast<int>(std::ranges::count_if(std::span(dispatches, count), [](const DispatchDesc& dispatch) {
    return std::string_view(dispatch.name).find("Pre-pass") != std::string_view::npos;
  }));
  return result;
}
}  // namespace nrd
#define SetCommonSettings KeepCommonSettings
#define SetDenoiserSettings KeepDenoiserSettings
#define GetComputeDispatches KeepDispatches
#include "light_bounce_nrd.hpp"
#undef SetCommonSettings
#undef SetDenoiserSettings
#undef GetComputeDispatches
#include "light_bounce.h"
#include "tw_device.hpp"

using Microsoft::WRL::ComPtr;
using twattila::light_bounce::BounceNrd;

extern "C" __declspec(dllexport) const char* const NAME = "NRD in Light Bounce test";

namespace {

using Registers = std::array<std::array<float, 4>, 30>;  // camera_VS_PS c0-c29 (light_bounce.hlsli)
using Size = std::array<uint32_t, 2>;
constexpr DXGI_FORMAT FLOATS = DXGI_FORMAT_R32G32B32A32_FLOAT;
constexpr Size RECORDED = {3840, 2160};

std::string folder;
bool all_passed = true;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11InfoQueue> messages;
ComPtr<ID3D11VertexShader> full_screen;
ComPtr<IDXGIAdapter3> card;

void Judge(const std::string& row, bool passed, const std::string& said) {
  std::printf("%s %s: %s\n", passed ? "PASS" : "FAIL", row.c_str(), said.c_str());
  all_passed = all_passed && passed;
}

template <typename... Values>
std::string Text(const char* format, Values... values) {
  std::array<char, 512> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

[[noreturn]] void Stop(const std::string& said) {
  std::printf("SETUP FAILED: %s\n", said.c_str());
  std::exit(2);
}

// Messages of the debug layer but for the plain information, the first ones printed, taken off.
size_t Messages() {
  size_t count = 0;
  for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
    SIZE_T bytes = 0;
    messages->GetMessage(index, nullptr, &bytes);
    std::vector<uint8_t> data(bytes);
    auto* const message = reinterpret_cast<D3D11_MESSAGE*>(data.data());
    if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity == D3D11_MESSAGE_SEVERITY_INFO) continue;
    if (++count <= 5) std::printf("  debug layer: %s\n", message->pDescription);
  }
  messages->ClearStoredMessages();
  return count;
}

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

template <typename Shader>
ComPtr<Shader> Load(const char* name) {
  const std::vector<char> code = ReadFile(folder + "\\" + name + ".cso");
  ComPtr<Shader> shader;
  HRESULT made = E_FAIL;
  if constexpr (std::is_same_v<Shader, ID3D11VertexShader>) {
    made = device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf());
  } else if constexpr (std::is_same_v<Shader, ID3D11PixelShader>) {
    made = device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf());
  } else {
    made = device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf());
  }
  if (FAILED(made)) Stop(std::string(name) + ".cso");
  return shader;
}

struct Texture {
  Size size = {};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> read;
  ComPtr<ID3D11UnorderedAccessView> write;
  std::vector<ComPtr<ID3D11RenderTargetView>> targets;  // each level's
  std::vector<ComPtr<ID3D11ShaderResourceView>> levels;
};

Texture Make(const Size& size, DXGI_FORMAT format, UINT binds, UINT levels = 1, const void* data = nullptr, UINT row_bytes = 0, UINT samples = 1) {
  Texture made = {.size = size};
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = size[0],
      .Height = size[1],
      .MipLevels = levels,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = samples},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = binds | D3D11_BIND_SHADER_RESOURCE,
  };
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = row_bytes};
  if (FAILED(device->CreateTexture2D(&desc, (data != nullptr) ? &init : nullptr, made.texture.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.read.GetAddressOf()))
      || ((binds & D3D11_BIND_UNORDERED_ACCESS) != 0 && FAILED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.write.GetAddressOf())))) {
    Stop(Text("a texture of format %d", format));
  }
  for (UINT level = 0; (binds & D3D11_BIND_RENDER_TARGET) != 0 && level < levels; ++level) {
    D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = format, .ViewDimension = (samples > 1) ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D};
    if (samples == 1) target.Texture2D = {.MipSlice = level};
    if (FAILED(device->CreateRenderTargetView(made.texture.Get(), &target, made.targets.emplace_back().GetAddressOf()))) Stop("a target");
    if (samples > 1) continue;
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MostDetailedMip = level, .MipLevels = 1}};
    if (FAILED(device->CreateShaderResourceView(made.texture.Get(), &view, made.levels.emplace_back().GetAddressOf()))) Stop("a level's view");
  }
  return made;
}

struct Constants {
  ComPtr<ID3D11Buffer> buffer;

  void Set(const void* data, UINT bytes) {
    if (!buffer) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))) Stop("a constant buffer");
    }
    context->UpdateSubresource(buffer.Get(), 0, nullptr, data, 0, 0);
  }
};
Constants scene_constants;   // b0
Constants lab_constants;     // b8
Constants camera_constants;  // b11 (b10, last frame's, only Multi-Bounce reads)
Constants bounce_constants;  // b12

// Level 0's texels, four floats each: of a texture of floats, halves or R10G10B10A2_UNORM, a prepared texel's two words as they are, or one float a
// texel.
std::vector<std::array<float, 4>> ReadBack(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_TEXTURE2D_DESC desc = {};
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(resource.As(&texture))) Stop("no texture to read");
  texture->GetDesc(&desc);
  desc.MipLevels = 1;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) Stop("a staging texture");
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), 0, nullptr);
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) Stop("a map");
  std::vector<std::array<float, 4>> texels(size_t{desc.Width} * desc.Height);
  for (size_t y = 0; y < desc.Height; ++y) {
    const uint8_t* const row = static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch);
    auto* const into = texels.data() + (y * desc.Width);
    if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
      DirectX::PackedVector::XMConvertHalfToFloatStream(into->data(), sizeof(float), reinterpret_cast<const uint16_t*>(row), sizeof(uint16_t), size_t{desc.Width} * 4);
    } else if (desc.Format == FLOATS) {
      std::memcpy(into, row, desc.Width * sizeof(*into));
    } else if (desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM) {
      for (size_t x = 0; x < desc.Width; ++x) {
        uint32_t packed = 0;
        std::memcpy(&packed, row + (x * sizeof(packed)), sizeof(packed));
        into[x] = {static_cast<float>(packed & 1023u) / 1023.f, static_cast<float>((packed >> 10) & 1023u) / 1023.f, static_cast<float>((packed >> 20) & 1023u) / 1023.f,
                   static_cast<float>(packed >> 30) / 3.f};
      }
    } else if (desc.Format == DXGI_FORMAT_R32G32_UINT) {
      for (size_t x = 0; x < desc.Width; ++x) std::memcpy(into[x].data(), row + (x * 2 * sizeof(float)), 2 * sizeof(float));
    } else {
      for (size_t x = 0; x < desc.Width; ++x) std::memcpy(into[x].data(), row + (x * sizeof(float)), sizeof(float));
    }
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

using Views = std::vector<std::pair<UINT, ID3D11ShaderResourceView*>>;

// A full-screen triangle into `targets`, every other view slot empty and nothing bound after it.
void DrawInto(ID3D11PixelShader* shader, const std::vector<ID3D11RenderTargetView*>& targets, const Views& views, const Size& size, ID3D11BlendState* blend = nullptr,
              float factor = 1.f) {
  const std::array<float, 4> factors = {factor, factor, factor, factor};
  const std::array<ID3D11Buffer*, 1> scene = {scene_constants.buffer.Get()};
  const std::array<ID3D11Buffer*, 5> buffers = {lab_constants.buffer.Get(), nullptr, camera_constants.buffer.Get(), camera_constants.buffer.Get(), bounce_constants.buffer.Get()};
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size[0]), .Height = static_cast<float>(size[1]), .MaxDepth = 1.f};
  constexpr std::array<ID3D11ShaderResourceView*, 64> NO_VIEWS = {};
  context->PSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->OMSetBlendState(blend, factors.data(), 0xFFFFFFFFu);
  for (const auto& [slot, view] : views) context->PSSetShaderResources(slot, 1, &view);
  context->PSSetConstantBuffers(0, 1, scene.data());
  context->PSSetConstantBuffers(8, static_cast<UINT>(buffers.size()), buffers.data());
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
  context->PSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
}

// A compute pass by itself, as BounceNrd binds its own (b13: `guides`), nothing bound after it.
void Dispatch(ID3D11ComputeShader* shader, const Views& views, const std::vector<ID3D11UnorderedAccessView*>& writes, const Size& size, ID3D11Buffer* guides = nullptr) {
  const std::array<ID3D11Buffer*, 3> buffers = {camera_constants.buffer.Get(), bounce_constants.buffer.Get(), guides};
  constexpr std::array<ID3D11ShaderResourceView*, 64> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 4> NO_WRITES = {};
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
  for (const auto& [slot, view] : views) context->CSSetShaderResources(slot, 1, &view);
  context->CSSetConstantBuffers(0, 1, scene_constants.buffer.GetAddressOf());
  context->CSSetConstantBuffers(11, static_cast<UINT>(buffers.size()), buffers.data());
  context->CSSetShader(shader, nullptr, 0);
  context->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_WRITES.size()), NO_WRITES.data(), nullptr);
  context->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
}

ComPtr<ID3D11ComputeShader> Compute(std::span<const BYTE> code) {
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) Stop("a pass of the add-on's");
  return shader;
}

// A frame's camera: turned by `yaw` and `pitch` at `eye`, depth 1 the far plane; `jitter` in clip units a w, y up.
struct Camera {
  static constexpr float NEAR_PLANE = 0.1f;
  static constexpr float FAR_PLANE = 1000.f;
  std::array<std::array<float, 3>, 3> axes = {};  // right, up, forward
  std::array<float, 3> eye = {};
  std::array<float, 2> scale = {};
  std::array<float, 2> jitter = {};
};

Camera CameraAt(const Size& view, float yaw, float pitch, const std::array<float, 3>& eye, const std::array<float, 2>& jitter) {
  const std::array<float, 3> right = {std::cos(yaw), 0.f, -std::sin(yaw)};
  const std::array<float, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<float, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                   (forward[0] * right[1]) - (forward[1] * right[0])};
  return {.axes = {right, up, forward}, .eye = eye, .scale = {1.7f * static_cast<float>(view[1]) / static_cast<float>(view[0]), 1.7f}, .jitter = jitter};
}

// Frame `index` of the moving camera, its jitter within half a render pixel.
Camera MovingCamera(const Size& view, uint32_t index) {
  const auto time = static_cast<float>(index);
  return CameraAt(view, 0.05f + (0.004f * time), 0.02f, {0.3f + (0.03f * time), 2.4f, 0.04f * time},
                  {((static_cast<float>((index * 5) % 8) / 8.f) - 0.4f) / static_cast<float>(view[0]), ((static_cast<float>((index * 3) % 8) / 8.f) - 0.4f) / static_cast<float>(view[1])});
}

float Dot(const std::array<float, 3>& a, const std::array<float, 3>& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// Clip x, y, z, w of a place counted from `from`.
std::array<std::array<float, 4>, 4> ClipRows(const Camera& camera, const std::array<float, 3>& from, bool jittered) {
  constexpr float Q = Camera::FAR_PLANE / (Camera::FAR_PLANE - Camera::NEAR_PLANE);
  const std::array<float, 3> away = {from[0] - camera.eye[0], from[1] - camera.eye[1], from[2] - camera.eye[2]};
  const auto& [right, up, forward] = camera.axes;
  std::array<std::array<float, 4>, 4> rows = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    rows[0][axis] = (camera.scale[0] * right[axis]) + (jittered ? (camera.jitter[0] * forward[axis]) : 0.f);
    rows[1][axis] = (camera.scale[1] * up[axis]) + (jittered ? (camera.jitter[1] * forward[axis]) : 0.f);
    rows[2][axis] = Q * forward[axis];
    rows[3][axis] = forward[axis];
  }
  for (auto& row : rows) row[3] = Dot({row[0], row[1], row[2]}, away);
  rows[2][3] -= Q * Camera::NEAR_PLANE;
  return rows;
}

// A place counted from the eye, times w, of clip x, y, z over w.
std::array<std::array<float, 4>, 4> InverseRows(const Camera& camera) {
  constexpr float Q = Camera::FAR_PLANE / (Camera::FAR_PLANE - Camera::NEAR_PLANE);
  std::array<std::array<float, 4>, 4> rows = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    const float x = camera.axes[0][axis] / camera.scale[0];
    const float y = camera.axes[1][axis] / camera.scale[1];
    rows[axis] = {x, y, 0.f, camera.axes[2][axis] - (camera.jitter[0] * x) - (camera.jitter[1] * y)};
  }
  rows[3] = {0.f, 0.f, -1.f / (Q * Camera::NEAR_PLANE), 1.f / Camera::NEAR_PLANE};
  return rows;
}

void SetViewport(const Size& view, Registers* registers) {
  const std::array<float, 4> size = {static_cast<float>(view[0]), static_cast<float>(view[1]), 1.f / static_cast<float>(view[0]), 1.f / static_cast<float>(view[1])};
  (*registers)[27] = size;
  (*registers)[29] = size;
}

Registers RegistersOf(const Camera& camera, const Size& view) {
  Registers made = {};
  made[0] = {camera.eye[0], camera.eye[1], camera.eye[2], 0.f};
  for (size_t row = 0; row < 3; ++row) {
    const auto& axis = camera.axes[row];
    made[1 + row] = {axis[0], axis[1], axis[2], -Dot(axis, camera.eye)};
    made[13 + row] = {camera.axes[0][row], camera.axes[1][row], camera.axes[2][row], camera.eye[row]};
  }
  made[4][3] = 1.f;
  made[16][3] = 1.f;
  const Camera unturned = {.axes = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}}, .scale = camera.scale, .jitter = camera.jitter};
  std::ranges::copy(ClipRows(unturned, {}, true), made.begin() + 5);
  std::ranges::copy(ClipRows(camera, {}, true), made.begin() + 9);
  std::ranges::copy(InverseRows(unturned), made.begin() + 17);
  SetViewport(view, &made);
  return made;
}

// A frame's draws added up, each times the blend factor.
ComPtr<ID3D11BlendState> Sum() {
  D3D11_BLEND_DESC sum = {};
  sum.RenderTarget[0] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_BLEND_FACTOR,
      .DestBlend = D3D11_BLEND_ONE,
      .BlendOp = D3D11_BLEND_OP_ADD,
      .SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR,
      .DestBlendAlpha = D3D11_BLEND_ONE,
      .BlendOpAlpha = D3D11_BLEND_OP_ADD,
      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL,
  };
  ComPtr<ID3D11BlendState> blend;
  if (FAILED(device->CreateBlendState(&sum, blend.GetAddressOf()))) Stop("the sum's blend state");
  return blend;
}

Texture Zeros(const Size& size) {
  Texture made = Make(size, FLOATS, D3D11_BIND_RENDER_TARGET);
  constexpr std::array<float, 4> NOTHING = {};
  context->ClearRenderTargetView(made.targets[0].Get(), NOTHING.data());
  return made;
}

LightBounceConstants BounceSettings(const Size& view, uint32_t scale, uint32_t frame, uint32_t slices, float units_per_metre = 1.f) {
  const Size grid = {(view[0] + scale - 1) / scale, (view[1] + scale - 1) / scale};
  return {
      .strength = 1.f,
      .radius = 3.f,
      .thickness = 0.15f,
      .steps = 16.f,
      .slices = static_cast<float>(slices),
      .scale = static_cast<float>(scale),
      .frame = static_cast<float>(frame),
      .backface = 1.f,
      .region_width = static_cast<float>(grid[0]),
      .region_height = static_cast<float>(grid[1]),
      .level0_width = static_cast<float>(grid[0]),
      .texel_centre = -1.f,
      .units_per_metre = units_per_metre,
  };
}

// scene.hlsl's G-buffer.
struct Drawn {
  Texture light, normal, depth, stencil, motion, drawn_motion, drawn_depth;

  explicit Drawn(const Size& view, UINT samples = 1)
      : light(Make(view, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        normal(Make(view, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        depth(Make(view, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        stencil(Make(view, DXGI_FORMAT_R8G8_UINT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        motion(Make(view, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        drawn_motion(Make(view, FLOATS, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)),
        drawn_depth(Make(view, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET, 1, nullptr, 0, samples)) {}

  // `walked`: part W's box, metres from its place and of them since the last frame.
  void Draw(const Camera& now, const Camera& last, bool flat_wall, bool own_further = false, const std::optional<std::array<float, 2>>& walked = {}) const {
    static const ComPtr<ID3D11PixelShader> shader = Load<ID3D11PixelShader>("draw");
    struct {
      std::array<std::array<float, 4>, 3> now;
      std::array<std::array<float, 4>, 3> last;
      uint32_t flat_wall;
      uint32_t own_further;
      uint32_t walks;
      std::array<float, 2> walked;
      std::array<uint32_t, 3> padding;
    } constants = {.flat_wall = (flat_wall ? 1u : 0u), .own_further = (own_further ? 1u : 0u), .walks = (walked ? 1u : 0u), .walked = walked.value_or(std::array{0.f, 0.f})};
    const auto now_rows = ClipRows(now, {}, false);
    const auto last_rows = ClipRows(last, {}, false);
    constants.now = {now_rows[0], now_rows[1], now_rows[3]};
    constants.last = {last_rows[0], last_rows[1], last_rows[3]};
    scene_constants.Set(&constants, sizeof(constants));
    DrawInto(shader.Get(),
             {light.targets[0].Get(), normal.targets[0].Get(), depth.targets[0].Get(), stencil.targets[0].Get(), motion.targets[0].Get(), drawn_motion.targets[0].Get(),
              drawn_depth.targets[0].Get()},
             {}, light.size);
  }
};

// The prepared light, the planes with their levels and the geometry, as light_bounce.hpp draws them.
struct Prepared {
  UINT level_count;
  Texture light, geometry, planes;

  explicit Prepared(const Size& grid, UINT levels = 5)
      : level_count(levels),
        light(Make(grid, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET, levels)),
        geometry(Make(grid, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET, levels)),
        planes(Make(grid, DXGI_FORMAT_R32G32_UINT, D3D11_BIND_RENDER_TARGET, levels)) {}

  void Draw(ID3D11ShaderResourceView* game_light, ID3D11ShaderResourceView* normal, ID3D11ShaderResourceView* depth, ID3D11ShaderResourceView* stencil = nullptr) const {
    static const ComPtr<ID3D11PixelShader> prepare = Load<ID3D11PixelShader>("prepare");
    static const ComPtr<ID3D11PixelShader> plane = Load<ID3D11PixelShader>("planes");
    static const ComPtr<ID3D11PixelShader> level_below = Load<ID3D11PixelShader>("levels");
    const Views inputs = {{40, game_light}, {42, normal}, {45, depth}};
    DrawInto(prepare.Get(), {light.targets[0].Get(), geometry.targets[0].Get()}, inputs, light.size);
    DrawInto(plane.Get(), {planes.targets[0].Get()}, {{40, game_light}, {42, normal}, {45, depth}, {48, stencil}}, light.size);
    for (UINT level = 1; level < level_count; ++level) {
      DrawInto(level_below.Get(), {light.targets[level].Get(), planes.targets[level].Get()}, {{46, light.levels[level - 1].Get()}, {47, planes.levels[level - 1].Get()}},
               {std::max(light.size[0] >> level, 1u), std::max(light.size[1] >> level, 1u)});
    }
  }

  // The trace's inputs.
  Views Inputs() const { return {{46, light.read.Get()}, {47, planes.read.Get()}, {48, geometry.read.Get()}}; }
};

void Pack(const std::string& name, const Prepared& prepared, uint32_t slices, float units_per_metre = 1.f) {
  const Size grid = prepared.light.size;
  const nrd::ReblurHitDistanceParameters hit =
      twattila::NrdRadianceSettings(60.f, 0, units_per_metre, true, twattila::NRD_LIGHT_SECONDS, twattila::NRD_RESOLVED_LOBE_FACTOR).hitDistanceParameters;
  ComPtr<ID3D11PixelShader> once;
  if (FAILED(device->CreatePixelShader(__light_bounce_nrd_trace, sizeof(__light_bounce_nrd_trace), nullptr, once.GetAddressOf()))) Stop("the trace");
  const ComPtr<ID3D11PixelShader> ray = Load<ID3D11PixelShader>("lab");
  const ComPtr<ID3D11BlendState> blend = Sum();
  const std::array<Texture, 4> packs = {Zeros(grid), Zeros(grid), Zeros(grid), Zeros(grid)};  // the trace's two, the rays' mean's two
  DrawInto(once.Get(), {packs[0].targets[0].Get(), packs[1].targets[0].Get()}, prepared.Inputs(), grid);
  for (uint32_t slice = 0; slice < slices; ++slice) {
    for (uint32_t sector = 0; sector < 32; ++sector) {
      const struct {
        std::array<uint32_t, 4> ray;
        std::array<float, 4> hit;
      } lab = {.ray = {slice, sector}, .hit = {hit.A, hit.B, hit.C}};
      lab_constants.Set(&lab, sizeof(lab));
      DrawInto(ray.Get(), {packs[2].targets[0].Get(), packs[3].targets[0].Get()}, prepared.Inputs(), grid, blend.Get(), 1.f / static_cast<float>(32 * slices));
    }
  }
  const std::array<std::vector<std::array<float, 4>>, 4> read = {ReadBack(packs[0].read.Get()), ReadBack(packs[1].read.Get()), ReadBack(packs[2].read.Get()),
                                                                 ReadBack(packs[3].read.Get())};
  double mean = 0.0;
  size_t lit = 0;
  for (const auto& texel : read[2]) {
    mean += texel[0] / static_cast<double>(read[2].size());
    lit += (texel[0] > 0.f) ? 1 : 0;
  }
  double worst_light = 0.0;
  double worst_distance = 0.0;
  for (size_t index = 0; index < read[0].size(); ++index) {
    // A light under a millionth of the picture's is judged as that.
    const double bar = std::max(double{read[2][index][0]}, 1.e-6 * mean);
    for (size_t channel = 0; channel < 7; ++channel) {
      const size_t pack = (channel < 3) ? 0 : 1;
      const size_t at = (channel < 3) ? channel : (channel - 3);
      const double apart = std::abs(double{read[pack][index][at]} - double{read[pack + 2][index][at]}) / bar;
      worst_light = (apart <= worst_light) ? worst_light : apart;  // not a number: kept
    }
    const double apart = std::abs(double{read[0][index][3]} - double{read[2][index][3]});
    worst_distance = (apart <= worst_distance) ? worst_distance : apart;
  }
  Judge("P3 " + name, lit * 50 > read[2].size() && worst_light <= 1.e-3 && worst_distance <= 1.e-3,
        Text("%u rays a texel, %.3f of the texels lit (at least .02), mean luminance %.4g; the largest difference %.2e of the texel's (at most 1e-3), its distance %.2e (at most 1e-3)",
             32 * slices, static_cast<double>(lit) / static_cast<double>(read[2].size()), mean, worst_light, worst_distance));
}

// A recorded frame's folder: the camera's registers and the G-buffer the light and the bounce read.
struct Recorded {
  std::string name;
  std::vector<char> camera, light, normal, depth;

  explicit Recorded(const std::string& frame)
      : name(frame.substr(frame.find_last_of("\\/") + 1)),
        camera(ReadFile(frame + "\\camera.bin")),
        light(ReadFile(frame + "\\light.bin")),
        normal(ReadFile(frame + "\\normal.bin")),
        depth(ReadFile(frame + "\\depth.bin")) {}

  bool Whole() const {
    constexpr size_t PIXELS = size_t{RECORDED[0]} * RECORDED[1];
    return camera.size() == sizeof(Registers) && light.size() == PIXELS * 4 && normal.size() == PIXELS * 16 && depth.size() == PIXELS * 4;
  }
  Texture Light() const { return Make(RECORDED, DXGI_FORMAT_R11G11B10_FLOAT, 0, 1, light.data(), RECORDED[0] * 4); }
  Texture Normal() const { return Make(RECORDED, FLOATS, 0, 1, normal.data(), RECORDED[0] * 16); }
  Texture Depth() const { return Make(RECORDED, DXGI_FORMAT_R32_FLOAT, 0, 1, depth.data(), RECORDED[0] * 4); }
};

void P3(const std::vector<std::string>& frames) {
  constexpr Size VIEW = {1920, 1080};
  constexpr uint32_t SCALE = 2;
  const Camera camera = MovingCamera(VIEW, 0);
  const Registers registers = RegistersOf(camera, VIEW);
  camera_constants.Set(registers.data(), sizeof(registers));
  const Drawn drawn(VIEW);
  const Prepared prepared({VIEW[0] / SCALE, VIEW[1] / SCALE});
  for (const auto& [name, units_per_metre] : {std::pair("own picture", 1.f), std::pair("own picture, a unit of 25 m", 0.04f)}) {
    const LightBounceConstants settings = BounceSettings(VIEW, SCALE, 7, 2, units_per_metre);
    bounce_constants.Set(&settings, sizeof(settings));
    drawn.Draw(camera, camera, false);
    prepared.Draw(drawn.light.read.Get(), drawn.normal.read.Get(), drawn.depth.read.Get(), drawn.stencil.read.Get());
    const auto planes = ReadBack(prepared.planes.read.Get());
    const double leaves = static_cast<double>(std::ranges::count_if(planes, [](const auto& texel) { return std::signbit(texel[0]); })) / static_cast<double>(planes.size());
    std::printf("  %s: %.3f of the texels are leaves\n", name, leaves);
    if (leaves == 0.0) Judge("P3 leaves", false, "the picture has none");
    Pack(name, prepared, 2, units_per_metre);
  }
  for (const std::string& frame : frames) {
    const Recorded file(frame);
    if (!file.Whole()) {
      Judge("P3 " + file.name, false, "its files are not whole");
      continue;
    }
    camera_constants.Set(file.camera.data(), sizeof(Registers));
    const LightBounceConstants recorded = BounceSettings(RECORDED, SCALE, 7, 1);
    bounce_constants.Set(&recorded, sizeof(recorded));
    const Prepared from_file({RECORDED[0] / SCALE, RECORDED[1] / SCALE});
    from_file.Draw(file.Light().read.Get(), file.Normal().read.Get(), file.Depth().read.Get());
    Pack(file.name, from_file, 1);
  }
}

void P3b() {
  constexpr Size VIEW = {640, 360};
  const Camera camera = CameraAt(VIEW, 0.f, 0.f, {}, {});
  const Registers registers = RegistersOf(camera, VIEW);
  camera_constants.Set(registers.data(), sizeof(registers));
  const Drawn drawn(VIEW);
  drawn.Draw(camera, camera, true);
  const ComPtr<ID3D11ComputeShader> resolve = Compute(__light_bounce_nrd_resolve);
  for (const uint32_t scale : {1u, 2u, 4u}) {
    const Size grid = {VIEW[0] / scale, VIEW[1] / scale};
    const LightBounceConstants settings = BounceSettings(VIEW, scale, 0, 1);
    bounce_constants.Set(&settings, sizeof(settings));
    const auto ramp = [](size_t x, size_t y) { return 1.f + (0.002f * static_cast<float>(x)) + (0.001f * static_cast<float>(y)); };
    // The same wall lit evenly and by the ramp: their ratio is the ramp, whatever the resolve makes of a light's direction.
    std::array<std::vector<std::array<float, 4>>, 2> resolved;
    for (size_t picture = 0; picture < resolved.size(); ++picture) {
      std::vector<std::array<float, 4>> sh0(size_t{grid[0]} * grid[1]);
      std::vector<std::array<float, 4>> sh1(sh0.size());
      for (size_t index = 0; index < sh0.size(); ++index) {
        const float light = (picture == 0) ? 1.f : ramp((index % grid[0]) * scale, (index / grid[0]) * scale);
        sh0[index] = {light, 0.f, 0.f, 0.5f};
        sh1[index] = {0.f, 0.f, -0.5f * light, 0.f};
      }
      const std::vector<float> view_z(sh0.size(), 10.f);
      const Texture written = Make(VIEW, FLOATS, D3D11_BIND_UNORDERED_ACCESS);
      Dispatch(resolve.Get(),
               {{0, Make(grid, FLOATS, 0, 1, sh0.data(), grid[0] * 16).read.Get()},
                {1, Make(grid, FLOATS, 0, 1, sh1.data(), grid[0] * 16).read.Get()},
                {2, Make(grid, DXGI_FORMAT_R32_FLOAT, 0, 1, view_z.data(), grid[0] * 4).read.Get()},
                {42, drawn.normal.read.Get()},
                {45, drawn.depth.read.Get()}},
               {written.write.Get()}, VIEW);
      resolved[picture] = ReadBack(written.read.Get());
    }
    double worst = 0.0;
    // Not the last block's pixels, past the last texel's place.
    for (size_t y = 0; y < VIEW[1] - scale; ++y) {
      for (size_t x = 0; x < VIEW[0] - scale; ++x) {
        const size_t index = (y * VIEW[0]) + x;
        const double apart = std::abs((double{resolved[1][index][1]} / double{resolved[0][index][1]} / ramp(x, y)) - 1.0);
        worst = (apart <= worst) ? worst : apart;
      }
    }
    Judge("P3b scale " + std::to_string(scale), worst <= 1.e-3, Text("a pixel's light is its own place's within %.2e (at most 1e-3)", worst));
  }
}

twattila::frame_history::HistoryCameras CamerasOf(const Camera& now, const Camera& last) {
  const auto flat = [](const std::array<std::array<float, 4>, 4>& rows) {
    std::array<float, 16> made = {};
    std::memcpy(made.data(), rows.data(), sizeof(made));
    return made;
  };
  return {
      .view_projection = flat(ClipRows(now, now.eye, false)),
      .previous_view_projection = flat(ClipRows(last, now.eye, false)),
      .inverse_view_projection = flat(InverseRows(now)),
      .jitter = now.jitter,
      .previous_jitter = last.jitter,
  };
}

void G() {
  constexpr Size VIEW = {1280, 720};
  constexpr uint32_t SCALE = 2;
  constexpr Size GRID = {VIEW[0] / SCALE, VIEW[1] / SCALE};
  const Camera now = MovingCamera(VIEW, 9);
  const Camera last = MovingCamera(VIEW, 8);
  const Registers registers = RegistersOf(now, VIEW);
  camera_constants.Set(registers.data(), sizeof(registers));
  const LightBounceConstants settings = BounceSettings(VIEW, SCALE, 0, 1);
  bounce_constants.Set(&settings, sizeof(settings));
  const Drawn drawn(VIEW);
  drawn.Draw(now, last, false, true);
  const Prepared prepared(GRID);
  prepared.Draw(drawn.light.read.Get(), drawn.normal.read.Get(), drawn.depth.read.Get());
  const auto cameras = CamerasOf(now, last);
  // The drawn motion's third channel read, then a set without it.
  for (const bool motion_depth : {true, false}) {
    const char* const row = (motion_depth ? "G guides" : "G2 flat motion");
    BounceNrd nrd;
    std::string error;
    if (!nrd.Create(device.Get(), VIEW, SCALE, &error)) return Judge(row, false, error);
    // Two frames alike: in the first, a restart, NRD clears the motion after it was written.
    for (const uint32_t index : {0u, 1u}) {
      nrd.Draw(context.Get(),
               {
                   .gbuffer = {drawn.normal.read.Get(), nullptr, nullptr, drawn.depth.read.Get()},
                   .geometry = prepared.geometry.read.Get(),
                   .stencil = drawn.stencil.read.Get(),
                   .motion = {drawn.motion.read.Get(), drawn.drawn_motion.read.Get(), drawn.drawn_depth.read.Get()},
                   .motion_depth = motion_depth,
                   .camera = camera_constants.buffer.Get(),
                   .constants = bounce_constants.buffer.Get(),
                   .cameras = &cameras,
                   .index = index,
               },
               &error);
    }
    const Texture judged = Make(GRID, FLOATS, D3D11_BIND_UNORDERED_ACCESS);
    const Texture judged_further = Make(GRID, FLOATS, D3D11_BIND_UNORDERED_ACCESS);
    const auto guides = nrd.Guides();
    Dispatch(Load<ID3D11ComputeShader>("judge").Get(), {{0, guides[0]}, {1, guides[1]}, {2, guides[2]}}, {judged.write.Get(), judged_further.write.Get()}, GRID);
    std::array<double, 4> worst = {};
    size_t sky = 0;
    size_t surfaces = 0;
    for (const auto& texel : ReadBack(judged.read.Get())) {
      if (texel[0] < 0.f) {
        ++sky;
        continue;
      }
      ++surfaces;
      for (size_t channel = 0; channel < worst.size(); ++channel) worst[channel] = (texel[channel] <= worst[channel]) ? worst[channel] : texel[channel];
    }
    std::array<double, 2> further = {};
    for (const auto& texel : ReadBack(judged_further.read.Get())) {
      for (size_t channel = 0; channel < further.size(); ++channel) further[channel] = (texel[channel] <= further[channel]) ? further[channel] : texel[channel];
    }
    const bool further_right = (motion_depth ? (further[0] <= 2.e-3) : (further[1] == 0.0));
    Judge(row, error.empty() && sky > 1000 && surfaces > 1000 && worst[0] <= 1.e-3 && worst[1] <= 1.e-3 && worst[2] <= 0.01 && worst[3] <= 0.02 && further_right,
          Text("%zu surfaces, %zu of the sky; the largest difference: view depth %.2e (at most 1e-3), normal %.2e (1e-3), material %.2f (0), motion %.4f texels (.02), its z %.2e m (%s), at most %.3f m; %s",
               surfaces, sky, worst[0], worst[1], worst[2], worst[3], further[0], (motion_depth ? "2e-3" : "not judged, all 0"), further[1], error.c_str()));
  }
}

double Luminance(const std::array<float, 4>& light) { return (0.25 * light[0]) + (0.5 * light[1]) + (0.25 * light[2]); }

// A picture's mean luminance, its mean step between neighbours in a row, and whether every number is one.
struct Picture {
  double mean = 0.0;
  double step = 0.0;
  bool finite = true;

  Picture(const std::vector<std::array<float, 4>>& pixels, size_t width) {
    for (size_t index = 0; index < pixels.size(); ++index) {
      finite = finite && std::ranges::all_of(pixels[index], [](float value) { return std::isfinite(value); });
      mean += Luminance(pixels[index]) / static_cast<double>(pixels.size());
      if (index % width != 0) step += std::abs(Luminance(pixels[index]) - Luminance(pixels[index - 1])) / static_cast<double>(pixels.size());
    }
  }
};

// What is bound to the compute stage where BounceNrd binds its own.
struct Bound {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, 64> views;
  std::array<ComPtr<ID3D11Buffer>, 14> constants;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 8> writes;
  std::array<ComPtr<ID3D11SamplerState>, 4> samplers;

  Bound() {
    context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    for (UINT slot = 0; slot < views.size(); ++slot) context->CSGetShaderResources(slot, 1, views[slot].GetAddressOf());
    for (UINT slot = 0; slot < constants.size(); ++slot) context->CSGetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
    for (UINT slot = 0; slot < writes.size(); ++slot) context->CSGetUnorderedAccessViews(slot, 1, writes[slot].GetAddressOf());
    for (UINT slot = 0; slot < samplers.size(); ++slot) context->CSGetSamplers(slot, 1, samplers[slot].GetAddressOf());
  }
  bool operator==(const Bound&) const = default;
};

void H() {
  constexpr Size VIEW = {1920, 1080};
  constexpr uint32_t SCALE = 2;
  constexpr Size GRID = {VIEW[0] / SCALE, VIEW[1] / SCALE};
  constexpr uint32_t FRAMES = 40;
  constexpr uint32_t WITHOUT_CAMERAS = 12;
  constexpr uint32_t CUT = 18;
  constexpr uint32_t FIRST_INDEX = 100;
  constexpr float FRAME_MS = 16.66f;
  constexpr float UNITS_PER_METRE = 0.5f;
  Messages();
  BounceNrd nrd;
  std::string error;
  if (!nrd.Create(device.Get(), VIEW, SCALE, &error)) return Judge("H1 setup", false, error);
  nrd.SetFixedFrameMs(FRAME_MS);
  const Drawn drawn(VIEW);
  const Prepared prepared(GRID);

  // A game's bindings: something of its own in every slot.
  const Texture game_view = Make({8, 8}, FLOATS, 0);
  const Texture game_write = Make({8, 8}, FLOATS, D3D11_BIND_UNORDERED_ACCESS);
  Constants game_constants;
  constexpr std::array<float, 64> NUMBERS = {};
  game_constants.Set(NUMBERS.data(), sizeof(NUMBERS));
  const ComPtr<ID3D11ComputeShader> game_shader = Load<ID3D11ComputeShader>("judge");
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_ANISOTROPIC,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .MaxAnisotropy = 4,
                                           .ComparisonFunc = D3D11_COMPARISON_NEVER};
  ComPtr<ID3D11SamplerState> game_sampler;
  if (FAILED(device->CreateSamplerState(&sampler_desc, game_sampler.GetAddressOf()))) Stop("a sampler");

  bool told_right = true;
  bool prepass_off = true;
  bool bindings_kept = true;
  bool raw_kept = false;
  for (uint32_t index = 0; index < FRAMES; ++index) {
    const Camera now = MovingCamera(VIEW, index);
    const Camera last = MovingCamera(VIEW, (index == 0) ? 0 : (index - 1));
    const Registers registers = RegistersOf(now, VIEW);
    camera_constants.Set(registers.data(), sizeof(registers));
    const LightBounceConstants settings = BounceSettings(VIEW, SCALE, index, 1, UNITS_PER_METRE);
    bounce_constants.Set(&settings, sizeof(settings));
    drawn.Draw(now, last, false);
    prepared.Draw(drawn.light.read.Get(), drawn.normal.read.Get(), drawn.depth.read.Get());
    const auto targets = nrd.Targets();
    DrawInto(nrd.Trace(), {targets[0], targets[1]}, prepared.Inputs(), GRID);

    context->CSSetShader(game_shader.Get(), nullptr, 0);
    for (UINT slot = 0; slot < 64; ++slot) context->CSSetShaderResources(slot, 1, game_view.read.GetAddressOf());
    for (UINT slot = 0; slot < 14; ++slot) context->CSSetConstantBuffers(slot, 1, game_constants.buffer.GetAddressOf());
    for (UINT slot = 0; slot < 4; ++slot) context->CSSetSamplers(slot, 1, game_sampler.GetAddressOf());
    context->CSSetUnorderedAccessViews(1, 1, game_write.write.GetAddressOf(), nullptr);
    const Bound before;
    const auto cameras = CamerasOf(now, last);
    BounceNrd::Frame frame = {
        .gbuffer = {drawn.normal.read.Get(), nullptr, nullptr, drawn.depth.read.Get()},
        .geometry = prepared.geometry.read.Get(),
        .stencil = drawn.stencil.read.Get(),
        .motion = {drawn.motion.read.Get(), drawn.drawn_motion.read.Get(), drawn.drawn_depth.read.Get()},
        .motion_depth = true,
        .camera = camera_constants.buffer.Get(),
        .constants = bounce_constants.buffer.Get(),
        .cameras = ((index == WITHOUT_CAMERAS) ? nullptr : &cameras),
        .index = FIRST_INDEX + index,
        .restart = index == CUT,
        .texels = true,
        .units_per_metre = UNITS_PER_METRE,
    };
    // The history's length goes by the add-on's clock, whose first tick of a frame counts: this one, not the test's own pace.
    twattila::nrd11_clock.Tick(FIRST_INDEX + index, double{FRAME_MS} * index);
    const int told_before = told_count;
    nrd.Draw(context.Get(), frame, &error);
    bindings_kept = bindings_kept && before == Bound();
    context->ClearState();
    if (index == WITHOUT_CAMERAS) {
      told_right = told_right && told_count == told_before;
      // The trace's own light through the resolve by itself.
      const auto resolved = ReadBack(nrd.Resolved().Get());
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> traced;
      for (size_t target = 0; target < traced.size(); ++target) {
        ComPtr<ID3D11Resource> resource;
        targets[target]->GetResource(resource.GetAddressOf());
        if (FAILED(device->CreateShaderResourceView(resource.Get(), nullptr, traced[target].GetAddressOf()))) Stop("the trace's view");
      }
      const Texture view_z = Make(GRID, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
      const Texture normal = Make(GRID, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_UNORDERED_ACCESS);
      const Texture motion = Make(GRID, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
      const Texture alone = Make(VIEW, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
      Dispatch(Compute(__light_bounce_nrd_guides).Get(), {{47, prepared.geometry.read.Get()}}, {view_z.write.Get(), normal.write.Get(), motion.write.Get()}, GRID,
               game_constants.buffer.Get());
      Dispatch(Compute(__light_bounce_nrd_resolve).Get(),
               {{0, traced[0].Get()}, {1, traced[1].Get()}, {2, view_z.read.Get()}, {42, drawn.normal.read.Get()}, {45, drawn.depth.read.Get()}}, {alone.write.Get()}, VIEW);
      raw_kept = std::ranges::equal(resolved, ReadBack(alone.read.Get()));
    } else {
      const bool restarts = index == 0 || index == WITHOUT_CAMERAS + 1 || index == CUT;
      const auto sample_place = [&](const Camera& camera, const float (&jitter)[2]) {
        return std::abs(jitter[0] + (0.5f * camera.jitter[0] * static_cast<float>(GRID[0]))) < 1.e-4f
               && std::abs(jitter[1] - (0.5f * camera.jitter[1] * static_cast<float>(GRID[1]))) < 1.e-4f;
      };
      const bool metres = std::abs((told_denoiser.hitDistanceParameters.A / (3.f * UNITS_PER_METRE)) - 1.f) < 1.e-5f
                          && std::abs((told.strandThickness / (80.e-6f * UNITS_PER_METRE)) - 1.f) < 1.e-5f;
      const bool right = metres && sample_place(now, told.cameraJitter) && sample_place(last, told.cameraJitterPrev)
                         && told_count == told_before + 1 && told.rectSize[0] == GRID[0] && told.rectSize[1] == GRID[1] && told.resourceSize[0] == GRID[0]
                         && told.resourceSize[1] == GRID[1] && told.frameIndex == FIRST_INDEX + index && !told.isMotionVectorInWorldSpace
                         && std::abs((told.motionVectorScale[0] * static_cast<float>(GRID[0])) - 1.f) < 1.e-5f && std::abs((told.motionVectorScale[1] * static_cast<float>(GRID[1])) - 1.f) < 1.e-5f && told.motionVectorScale[2] == 1.f
                         && told.accumulationMode == (restarts ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE);
      if (!right && told_right) {
        std::printf("  frame %u: rect %u x %u in %u x %u, index %u, mode %d, motion x %g z %g, jitter %g %g, A %g, strand %g\n", index, told.rectSize[0], told.rectSize[1],
                    told.resourceSize[0], told.resourceSize[1], told.frameIndex, static_cast<int>(told.accumulationMode), told.motionVectorScale[0], told.motionVectorScale[2], told.cameraJitter[0],
                    told.cameraJitter[1], told_denoiser.hitDistanceParameters.A, told.strandThickness);
      }
      told_right = told_right && right;
      prepass_off = prepass_off && told_denoiser.diffusePrepassBlurRadius == 0.f && told_denoiser.specularPrepassBlurRadius == nrd::ReblurSettings{}.specularPrepassBlurRadius
                    && told_dispatches > 0 && told_prepasses == 0;
    }
    if (index + 1 != FRAMES) continue;

    const auto denoised_pixels = ReadBack(nrd.Resolved().Get());
    const auto texels = ReadBack(nrd.Texels());
    const auto depth = ReadBack(drawn.depth.read.Get());
    frame.cameras = nullptr;
    nrd.Draw(context.Get(), frame, &error);
    context->ClearState();
    const size_t said = Messages();
    const Picture picture(denoised_pixels, VIEW[0]);
    const auto raw_texels = ReadBack(nrd.Texels());
    const auto traced_sh0 = ReadBack(targets[0]);
    const Picture denoised(texels, GRID[0]);
    const Picture raw(raw_texels, GRID[0]);
    Judge("H1 the host",
          error.empty() && said == 0 && picture.finite && picture.mean > 1.e-4 && denoised.finite && denoised.mean >= 0.8 * raw.mean && denoised.mean <= 1.02 * raw.mean
              && denoised.step * std::sqrt(static_cast<double>(FRAMES - CUT)) <= raw.step,
          Text("%u frames, %zu messages, '%s'; the picture's mean %.5f; the texels' %.5f against %.5f undenoised (.8 to 1.02), a neighbour's step %.6f against %.6f (at most .21)",
               FRAMES, said, error.c_str(), picture.mean, denoised.mean, raw.mean, denoised.step, raw.step));
    double worst = 0.0;
    size_t sky_wrong = 0;
    double worst_light = 0.0;
    double worst_normal = 0.0;
    size_t material_wrong = 0;
    const auto surfaces = ReadBack(nrd.Surfaces());
    const auto drawn_normals = ReadBack(drawn.normal.read.Get());
    for (size_t at = 0; at < texels.size(); ++at) {
      const size_t x = (at % GRID[0]) * SCALE;
      const size_t y = (at / GRID[0]) * SCALE;
      const float drawn_depth = depth[(y * VIEW[0]) + x][0];
      if (drawn_depth == 1.f) {
        sky_wrong += (texels[at] == std::array<float, 4>{} && surfaces[at] == std::array<float, 4>{}) ? 0 : 1;
        continue;
      }
      // scene.hlsl's stencil: 0, 0x10 (plants and cloth, NRD's 2) and 0x20 (soldiers, 3) in stripes of 16 pixels.
      material_wrong += (surfaces[at][3] == std::array{0.f, 2.f / 3.f, 1.f}[(x / 16) % 3]) ? 0 : 1;
      const std::array<double, 2> across = {(surfaces[at][0] * 2.0) - 1.0, (surfaces[at][1] * 2.0) - 1.0};
      std::array<double, 3> kept = {across[0], across[1], 1.0 - std::abs(across[0]) - std::abs(across[1])};
      if (kept[2] < 0.0) {
        kept[0] = std::copysign(1.0 - std::abs(across[1]), across[0]);
        kept[1] = std::copysign(1.0 - std::abs(across[0]), across[1]);
      }
      const double kept_length = std::hypot(kept[0], kept[1], kept[2]);
      for (size_t axis = 0; axis < kept.size(); ++axis) {
        const double normal_apart = std::abs((kept[axis] / kept_length) - ((drawn_normals[(y * VIEW[0]) + x][axis] * 2.0) - 1.0));
        worst_normal = (normal_apart <= worst_normal) ? worst_normal : normal_apart;
      }
      const auto rows = InverseRows(now);
      const std::array<float, 4> clip = {((static_cast<float>(x) + 0.5f) / VIEW[0] * 2.f) - 1.f, 1.f - ((static_cast<float>(y) + 0.5f) / VIEW[1] * 2.f), drawn_depth, 1.f};
      std::array<float, 4> place = {};
      for (size_t row = 0; row < 4; ++row) place[row] = Dot({rows[row][0], rows[row][1], rows[row][2]}, {clip[0], clip[1], clip[2]}) + rows[row][3];
      const double distance = std::sqrt(Dot({place[0], place[1], place[2]}, {place[0], place[1], place[2]})) / place[3];
      const double apart = std::abs((texels[at][3] / distance) - 1.0);
      worst = (apart <= worst) ? worst : apart;
      // A light under a thousandth of the picture's is judged as that.
      const double light_apart = std::abs(Luminance(raw_texels[at]) - double{traced_sh0[at][0]}) / std::max(double{traced_sh0[at][0]}, 1.e-3 * raw.mean);
      worst_light = (light_apart <= worst_light) ? worst_light : light_apart;
    }
    const double share = denoised.mean / picture.mean;
    Judge("H5 the texels", worst <= 1.1e-3 && sky_wrong == 0 && worst_light <= 0x1p-9 && share >= 0.97 && share <= 1.65 && worst_normal <= 4.e-3 && material_wrong == 0,
          Text("the distance within %.2e (at most 1.1e-3), %zu of the sky not 0, the trace's own light within %.2e (at most 1.95e-3), the mean %.3f of the picture's (.97 to 1.65); "
               "the kept normal within %.2e (at most 4e-3), %zu materials wrong",
               worst, sky_wrong, worst_light, share, worst_normal, material_wrong));
  }
  Judge("H2 no cameras", raw_kept, "the trace's own light resolved, bit for bit");
  Judge("H3 told", told_right, "the grid, the frame's number, the motion's scale, both jitters, the metres, three restarts");
  Judge("T the pre-pass", prepass_off,
        Text("the diffuse radius %g (0), the specular one's %g (the library's), %d of the last frame's %d passes a pre-pass", told_denoiser.diffusePrepassBlurRadius,
             told_denoiser.specularPrepassBlurRadius, told_prepasses, told_dispatches));
  Judge("H4 bindings", bindings_kept, "the compute stage's, after every frame");
}

void D3() {
  constexpr Size VIEW = {1280, 720};
  constexpr uint32_t SCALE = 2;
  const Camera camera = MovingCamera(VIEW, 0);
  const Registers registers = RegistersOf(camera, VIEW);
  camera_constants.Set(registers.data(), sizeof(registers));
  const LightBounceConstants settings = BounceSettings(VIEW, SCALE, 0, 1);
  bounce_constants.Set(&settings, sizeof(settings));
  const Drawn single(VIEW);
  const Drawn four(VIEW, 4);
  single.Draw(camera, camera, false);
  four.Draw(camera, camera, false);
  const Prepared prepared({VIEW[0] / SCALE, VIEW[1] / SCALE});
  prepared.Draw(single.light.read.Get(), single.normal.read.Get(), single.depth.read.Get());
  BounceNrd nrd;
  std::string error;
  if (!nrd.Create(device.Get(), VIEW, SCALE, &error)) return Judge("D3 setup", false, error);
  const auto targets = nrd.Targets();
  DrawInto(nrd.Trace(), {targets[0], targets[1]}, prepared.Inputs(), prepared.light.size);
  std::array<std::vector<std::array<float, 4>>, 2> resolved;
  for (const bool msaa : {false, true}) {
    const Drawn& drawn = (msaa ? four : single);
    nrd.Draw(context.Get(),
             {
                 .gbuffer = {drawn.normal.read.Get(), nullptr, nullptr, drawn.depth.read.Get()},
                 .geometry = prepared.geometry.read.Get(),
                 .camera = camera_constants.buffer.Get(),
                 .constants = bounce_constants.buffer.Get(),
                 .msaa = msaa,
             },
             &error);
    resolved[msaa ? 1 : 0] = ReadBack(nrd.Resolved().Get());
  }
  const double mean = Picture(resolved[0], VIEW[0]).mean;
  double worst = 0.0;
  for (size_t index = 0; index < resolved[0].size(); ++index) {
    const double apart = std::abs(Luminance(resolved[1][index]) - Luminance(resolved[0][index])) / std::max(Luminance(resolved[0][index]), 1.e-3 * mean);
    worst = (apart <= worst) ? worst : apart;
  }
  Judge("D3 msaa", mean > 1.e-4 && worst <= 0.01, Text("every pixel within %.2e of the single-sampled resolve's (at most .01), mean %.5f", worst, mean));
}

// The add-on's default rows (lighting_settings.hpp gi_defaults and ssao_thickness; 8 x 2^quality steps) as light_bounce.hpp sends them for NRD:
// one direction, 32 steps, 20 m, .1 m thick, both of the back-face test and Auto Thickness on, the noise one of 64 frames'.
LightBounceConstants DefaultRows(const Size& view, uint32_t scale, uint32_t noise) {
  LightBounceConstants rows = BounceSettings(view, scale, noise, 1);
  rows.radius = 20.f;
  rows.thickness = 0.1f;
  rows.steps = 32.f;
  rows.auto_thickness = 1.f;
  return rows;
}
constexpr UINT DEFAULT_LEVELS = 6;  // light_bounce.hpp's below Full

// BounceNrd at the default rows, frame after frame of 16.66 ms, and what goes into NRD and comes out of it.
class Denoised {
 public:
  Denoised(const Size& view, uint32_t scale) : view_(view), scale_(scale), grid_{(view[0] + scale - 1) / scale, (view[1] + scale - 1) / scale} {
    std::string error;
    if (!nrd_.Create(device.Get(), view, scale, &error)) Stop(error);
    nrd_.SetFixedFrameMs(FRAME_MS);
    ComPtr<ID3D11Resource> given;
    nrd_.Light()[1]->GetResource(given.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc = {};
    if (FAILED(given.As(&texture))) Stop("NRD's output");
    texture->GetDesc(&desc);
    last_ = Make(grid_, desc.Format, 0);
    D3D11_QUERY_DESC query = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    if (FAILED(device->CreateQuery(&query, disjoint_.GetAddressOf()))) Stop("a query");
    query.Query = D3D11_QUERY_TIMESTAMP;
    for (ComPtr<ID3D11Query>& stamp : stamps_) {
      if (FAILED(device->CreateQuery(&query, stamp.GetAddressOf()))) Stop("a query");
    }
  }

  const Size& Grid() const { return grid_; }
  std::vector<std::array<float, 4>> Given() const { return ReadBack(nrd_.Light()[1]); }

  void Trace(const Prepared& prepared, uint32_t noise) const {
    const LightBounceConstants rows = DefaultRows(view_, scale_, noise);
    bounce_constants.Set(&rows, sizeof(rows));
    const auto targets = nrd_.Targets();
    DrawInto(nrd_.Trace(), {targets[0], targets[1]}, prepared.Inputs(), grid_);
  }

  // This frame's input and last output, into `sums`.
  void Watch(const Texture& sums) const {
    static const ComPtr<ID3D11PixelShader> watch = Load<ID3D11PixelShader>("watch");
    static const ComPtr<ID3D11BlendState> sum = Sum();
    const auto light = nrd_.Light();
    DrawInto(watch.Get(), {sums.targets[0].Get()}, {{3, light[0]}, {4, light[1]}, {5, last_.read.Get()}}, grid_, sum.Get());
  }

  // The next frame. `seen`: its G-buffer, motion, cameras and whether the history begins anew. `times`: the card's milliseconds for NRD's part.
  void Frame(const Prepared& prepared, BounceNrd::Frame seen, std::vector<double>* times = nullptr) {
    static uint32_t next_index = 1000;  // one count for every denoiser: the add-on's clock goes by it
    const uint32_t index = next_index++;
    Trace(prepared, index % 64);
    ComPtr<ID3D11Resource> given;
    ComPtr<ID3D11Resource> last;
    nrd_.Light()[1]->GetResource(given.GetAddressOf());
    last_.read->GetResource(last.GetAddressOf());
    context->CopyResource(last.Get(), given.Get());
    seen.geometry = prepared.geometry.read.Get();
    seen.camera = camera_constants.buffer.Get();
    seen.constants = bounce_constants.buffer.Get();
    seen.index = index;
    twattila::nrd11_clock.Tick(index, double{FRAME_MS} * index);
    std::string error;
    if (times != nullptr) {
      context->Begin(disjoint_.Get());
      context->End(stamps_[0].Get());
    }
    nrd_.Draw(context.Get(), seen, &error);
    if (!error.empty()) Stop(error);
    if (times == nullptr) return;
    context->End(stamps_[1].Get());
    context->End(disjoint_.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    std::array<UINT64, 2> at = {};
    while (context->GetData(disjoint_.Get(), &clock, sizeof(clock), 0) == S_FALSE) Sleep(0);
    for (size_t stamp = 0; stamp < at.size(); ++stamp) {
      while (context->GetData(stamps_[stamp].Get(), &at[stamp], sizeof(at[stamp]), 0) == S_FALSE) Sleep(0);
    }
    times->push_back(1000.0 * static_cast<double>(at[1] - at[0]) / static_cast<double>(clock.Frequency));
  }

 private:
  static constexpr float FRAME_MS = 16.66f;
  Size view_;
  uint32_t scale_;
  Size grid_;
  BounceNrd nrd_;
  Texture last_;
  ComPtr<ID3D11Query> disjoint_;
  std::array<ComPtr<ID3D11Query>, 2> stamps_;
};

#if defined(TW_NRD_BOUNCE_32)
const std::vector<Arm> ARMS = {{.name = "A32"}};
#else
const std::vector<Arm> ARMS = {{.name = "A"}, {.name = "today", .prepass_radius = 30.f}, {.name = "F", .anti_firefly = false}};
#endif

constexpr uint32_t SETTLE = 128;
constexpr uint32_t MEASURED = 128;
constexpr uint32_t TRUTH = 512;

// The mean of TRUTH frames' input with other noise than Denoised::Frame's, a texel each.
std::vector<std::array<float, 4>> Truth(const Denoised& denoised, const Prepared& prepared) {
  const Texture sums = Zeros(denoised.Grid());
  for (uint32_t frame = 0; frame < TRUTH; ++frame) {
    denoised.Trace(prepared, 64 + frame);
    denoised.Watch(sums);
  }
  std::vector<std::array<float, 4>> truth = ReadBack(sums.read.Get());
  for (auto& texel : truth) texel[0] /= static_cast<float>(TRUTH);
  return truth;
}

// What NRD must be told of the Light Bounce below Full, 60 times a second, a unit 1 m, its history full: NrdRadianceSettings' numbers as
// BounceNrd's own call has to ask for them (nrd_settings.hpp names NVIDIA's lines), the pre-pass off, the rest the library's.
const nrd::ReblurSettings RIGHT_SETTINGS = {
    .hitDistanceParameters = {.A = 3.f},
    .antilagSettings = {.luminanceSigmaScale = 4.f},
    .maxAccumulatedFrameNum = 20,
    .maxFastAccumulatedFrameNum = 4,
    .maxStabilizedFrameNum = 20,
    .fastHistoryClampingSigmaScale = 1.5f,
    .diffusePrepassBlurRadius = 0.f,
    .lobeAngleFraction = nrd::ReblurSettings{}.lobeAngleFraction * 1.333f,
    .minMaterialForDiffuse = 0.f,
    .minMaterialForSpecular = 2.f,
};

// What a recorded frame's light keeps, by processor ports of NVIDIA's shaders over the same frames (percent off the truth, and how far the card may
// stand from that): 128 x 128 texels from `corner` of the 960 x 540, with 64 more on each side for what the blurs carry over the border, and the light as
// light_bounce_prepare.hlsli makes it, a texel's the mean of its 4 x 4 pixels. `halved`: bar H's, of the arm that ships.
struct KeptWindow {
  std::string_view scene;
  Size corner;
  std::array<double, 2> ships;
  std::array<double, 2> today;
  double halved;
};
constexpr std::array<KeptWindow, 4> KEPT = {{
    {"day1_battle", {420, 168}, {-8.0, 5.0}, {-10.0, 5.0}, 46.0},
    {"sea1_battle", {640, 270}, {-9.0, 5.0}, {-8.0, 5.0}, 47.0},
    {"night_c2", {640, 280}, {-2.5, 2.0}, {-3.0, 2.0}, 43.0},
    {"night_a1", {330, 200}, {-3.0, 2.0}, {-4.0, 2.0}, 38.0},
}};

// R11G11B10_FLOAT texels at half their light.
std::vector<char> Halved(std::vector<char> light) {
  const auto half = [](uint32_t bits, uint32_t mantissa) { return ((bits >> mantissa) >= 2) ? (bits - (1u << mantissa)) : (bits >> 1); };
  for (size_t at = 0; at < light.size(); at += sizeof(uint32_t)) {
    uint32_t texel = 0;
    std::memcpy(&texel, light.data() + at, sizeof(texel));
    texel = half(texel & 0x7FFu, 6) | (half((texel >> 11) & 0x7FFu, 6) << 11) | (half(texel >> 22, 5) << 22);
    std::memcpy(light.data() + at, &texel, sizeof(texel));
  }
  return light;
}

// One recorded frame at 1 / `scale`: the whole frame's light of each of `arms`, percent off the truth. Bars at Quarter alone, NVIDIA's ports' size.
std::vector<double> Q(const Recorded& file, uint32_t scale, std::span<const Arm> arms) {
  std::vector<double> kept_whole;
  const std::string at = file.name + ((scale == 4) ? "" : " Half");
  camera_constants.Set(file.camera.data(), sizeof(Registers));
  const LightBounceConstants rows = DefaultRows(RECORDED, scale, 0);
  bounce_constants.Set(&rows, sizeof(rows));
  const Texture light = file.Light();
  const Texture half_light = Make(RECORDED, DXGI_FORMAT_R11G11B10_FLOAT, 0, 1, Halved(file.light).data(), RECORDED[0] * 4);
  const Texture no_light = Make(RECORDED, DXGI_FORMAT_R11G11B10_FLOAT, 0, 1, std::vector<char>(file.light.size()).data(), RECORDED[0] * 4);
  const Texture normal = file.Normal();
  const Texture depth = file.Depth();
  // The camera's rows (c9 to c12) for places from its own eye (c0), the same last frame. Their jitter, if any, stays in them: NrdCamera takes it
  // from there. The inverse is the guides' for things that move, of which there are none.
  Registers registers;
  std::memcpy(registers.data(), file.camera.data(), sizeof(registers));
  twattila::frame_history::HistoryCameras cameras;
  for (size_t row = 0; row < 4; ++row) {
    const auto& from = registers[9 + row];
    const std::array<float, 4> to = {from[0], from[1], from[2], from[3] + Dot({from[0], from[1], from[2]}, {registers[0][0], registers[0][1], registers[0][2]})};
    std::ranges::copy(to, cameras.view_projection.begin() + (static_cast<ptrdiff_t>(row) * 4));
  }
  cameras.previous_view_projection = cameras.view_projection;
  const BounceNrd::Frame seen = {.gbuffer = {normal.read.Get(), nullptr, nullptr, depth.read.Get()}, .cameras = &cameras};

  const Size grid = {RECORDED[0] / scale, RECORDED[1] / scale};
  const Prepared prepared(grid, DEFAULT_LEVELS);
  const auto lit_by = [&](const Texture& source) { prepared.Draw(source.read.Get(), normal.read.Get(), depth.read.Get()); };
  lit_by(light);
  const auto geometry = ReadBack(prepared.geometry.read.Get());
  const std::vector<std::array<float, 4>> truth = Truth(Denoised(RECORDED, scale), prepared);
  // Means of `value` over the texels with a surface that `in` takes.
  const auto mean_of = [&](const auto& value, const auto& in) {
    double sum = 0.0;
    size_t count = 0;
    for (size_t index = 0; index < truth.size(); ++index) {
      if (geometry[index][0] == 1.f || !in(index)) continue;
      sum += value(index);
      ++count;
    }
    return sum / static_cast<double>(std::max(count, size_t{1}));
  };
  const auto everywhere = [](size_t) { return true; };
  const auto true_light = [&](size_t index) { return double{truth[index][0]}; };
  const double true_mean = mean_of(true_light, everywhere);
  std::vector<float> order;
  for (size_t index = 0; index < truth.size(); ++index) {
    if (geometry[index][0] != 1.f) order.push_back(truth[index][0]);
  }
  if (order.empty() || !(true_mean > 0.0)) {
    Judge("V " + at, false, "the frame has no light");
    return {};
  }
  std::ranges::sort(order);
  const std::array<float, 2> quarters = {order[order.size() / 4], order[order.size() * 3 / 4]};
  const auto window = std::ranges::find(KEPT, file.name, &KeptWindow::scene);
  const auto in_window = [&](size_t index) {
    const uint32_t x = static_cast<uint32_t>(index % grid[0]) * scale / 4;
    const uint32_t y = static_cast<uint32_t>(index / grid[0]) * scale / 4;
    return window != KEPT.end() && x >= window->corner[0] && x < window->corner[0] + 128 && y >= window->corner[1] && y < window->corner[1] + 128;
  };

  for (const Arm& tried : arms) {
    arm = tried;
    lit_by(light);
    Denoised denoised(RECORDED, scale);
    for (uint32_t frame = 0; frame < SETTLE; ++frame) denoised.Frame(prepared, seen);
    const bool passes_right = (told_prepasses > 0) == arm.prepass_radius.has_value();
    // Up to its last field: what the compiler leaves behind that is anything.
    const bool settings_right =
        std::memcmp(&told_denoiser, &RIGHT_SETTINGS, offsetof(nrd::ReblurSettings, returnHistoryLengthInsteadOfOcclusion) + sizeof(RIGHT_SETTINGS.returnHistoryLengthInsteadOfOcclusion)) == 0;
    const Texture sums = Zeros(grid);
    std::vector<double> times;
    for (uint32_t frame = 0; frame < MEASURED; ++frame) {
      denoised.Frame(prepared, seen, (frame + 16 >= MEASURED) ? &times : nullptr);
      denoised.Watch(sums);
    }
    std::ranges::sort(times);
    const auto summed = ReadBack(sums.read.Get());
    const auto taken = [&](size_t index) { return summed[index][0] / double{MEASURED}; };
    const auto given = [&](size_t index) { return summed[index][1] / double{MEASURED}; };
    const auto percent = [&](const auto& value, const auto& in) { return 100.0 * ((mean_of(value, in) / mean_of(true_light, in)) - 1.0); };
    const double whole = percent(given, everywhere);
    kept_whole.push_back(whole);
    const std::array<double, 2> by_quarter = {percent(given, [&](size_t index) { return truth[index][0] <= quarters[0]; }),
                                              percent(given, [&](size_t index) { return truth[index][0] > quarters[1]; })};
    const double frame_error = 100.0 * std::sqrt(std::max(mean_of([&](size_t index) {
                                 return (summed[index][2] / double{MEASURED}) - (2.0 * given(index) * truth[index][0]) + (double{truth[index][0]} * truth[index][0]);
                               }, everywhere), 0.0)) / true_mean;
    const double flicker = 100.0 * mean_of([&](size_t index) { return summed[index][3] / double{MEASURED}; }, everywhere) / true_mean;
    double block_error = 0.0;
    const Size blocks = {grid[0] / 8, grid[1] / 8};
    for (size_t block = 0; block < size_t{blocks[0]} * blocks[1]; ++block) {
      double apart = 0.0;
      for (size_t texel = 0; texel < 64; ++texel) {
        const size_t index = (((block / blocks[0] * 8) + (texel / 8)) * grid[0]) + (block % blocks[0] * 8) + (texel % 8);
        if (geometry[index][0] != 1.f) apart += (given(index) - truth[index][0]) / 64.0;
      }
      block_error += apart * apart / static_cast<double>(size_t{blocks[0]} * blocks[1]);
    }
    block_error = 100.0 * std::sqrt(block_error) / true_mean;

    // What is left of the way from the settled light to `share` of it, percent, after 8, 16, 20 and 30 frames; then the same in the rectangle.
    const std::array<double, 2> settled = {mean_of(given, everywhere), mean_of(given, in_window)};
    const auto left_of = [&](const Texture& source, double share) {
      std::array<double, 8> left = {};
      size_t reached = 0;
      lit_by(source);
      for (uint32_t frame = 1; frame <= 30; ++frame) {
        denoised.Frame(prepared, seen);
        if (frame != std::array{8u, 16u, 20u, 30u}[reached]) continue;
        const auto shown = denoised.Given();
        const auto light_now = [&](size_t index) { return double{shown[index][0]}; };
        left[reached] = 100.0 * ((mean_of(light_now, everywhere) / settled[0]) - share) / (1.0 - share);
        left[reached + 4] = ((window == KEPT.end()) ? std::nan("") : 100.0 * ((mean_of(light_now, in_window) / settled[1]) - share) / (1.0 - share));
        ++reached;
      }
      return left;
    };
    const std::array<double, 8> out = left_of(no_light, 0.0);
    lit_by(light);
    for (uint32_t frame = 0; frame < SETTLE; ++frame) denoised.Frame(prepared, seen);
    const std::array<double, 8> halved = left_of(half_light, 0.5);

    const std::string row = at + " " + arm.name;
    const double in_rectangle = ((window == KEPT.end()) ? std::nan("") : percent(given, in_window));
    std::printf("  %s: light %+.2f %% (the rectangle %+.2f), darkest quarter %+.1f, brightest %+.1f | 8 x 8 picture %.1f %% off, a frame %.1f | flicker %.2f %% | "
                "out: left after 8, 16, 20, 30 frames %.1f %.1f %.1f %.1f %% | half: %.1f %.1f %.1f %.1f %% (the rectangle %.1f %.1f %.1f %.1f) | %.2f ms (not a speed number)\n",
                row.c_str(), whole, in_rectangle, by_quarter[0], by_quarter[1], block_error, frame_error, flicker, out[0], out[1], out[2], out[3], halved[0], halved[1], halved[2],
                halved[3], halved[4], halved[5], halved[6], halved[7], times[times.size() / 2]);
    // Its ms, then out and half, 8 numbers each.
    std::printf("@kept\t%s\t%u\t%s\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.3f", file.name.c_str(), scale, arm.name, whole, in_rectangle, by_quarter[0], by_quarter[1],
                block_error, frame_error, flicker, times[times.size() / 2]);
    for (const auto& left : {out, halved}) {
      for (const double value : left) std::printf("\t%.3f", value);
    }
    std::printf("\n");
    const double input = percent(taken, everywhere);
    Judge("V " + row, std::abs(input) <= 0.5 && passes_right && settings_right,
          Text("the measured frames' input %+.3f %% off the truth (at most .5; in the rectangle %+.3f, told), %d pre-passes, NRD's settings %s (%u, %u and %u frames, "
               "antilag's sigma %g, the lobe %g)",
               input, (window == KEPT.end()) ? std::nan("") : percent(taken, in_window), told_prepasses, settings_right ? "as they must be" : "WRONG",
               told_denoiser.maxAccumulatedFrameNum, told_denoiser.maxFastAccumulatedFrameNum, told_denoiser.maxStabilizedFrameNum,
               told_denoiser.antilagSettings.luminanceSigmaScale, told_denoiser.lobeAngleFraction));
    const std::string_view name = arm.name;
    if (scale != 4 || (name != "A" && name != "today")) continue;
    if (window != KEPT.end()) {
      const auto& [middle, width] = ((name == "A") ? window->ships : window->today);
      Judge("C " + row, std::abs(in_rectangle - middle) <= width, Text("%+.2f %% off the truth in the rectangle (%+.1f within %.0f)", in_rectangle, middle, width));
    }
    if (name != "A") continue;
    Judge("O " + row, out[2] <= 15.0, Text("%.1f %% of the light left 20 frames after it went out (at most 15)", out[2]));
    Judge("H " + row, halved[3] <= 56.2 && (window == KEPT.end() || std::abs(halved[7] - window->halved) <= 4.0),
          Text("%.1f %% of the step left 30 frames after the light fell to half (at most 56.2); in the rectangle %.1f (%.0f within 4)", halved[3], halved[7],
               (window == KEPT.end()) ? std::nan("") : window->halved));
  }
  arm = {.name = "A"};
  return kept_whole;
}

void W(std::span<const Arm> arms) {
  constexpr Size VIEW = {1920, 1080};
  constexpr uint32_t SCALE = 2;
  constexpr uint32_t WALKS = 8;
  constexpr uint32_t STANDS = 64;  // frames before a walk
  constexpr uint32_t STEPS = 24;
  constexpr uint32_t LEFT_FOR = 8;
  const Camera camera = CameraAt(VIEW, 0.f, 0.f, {0.f, 2.4f, 0.f}, {});
  const float step = 4.f * SCALE * (2.f / static_cast<float>(VIEW[0])) * 7.f / camera.scale[0];  // 4 texels of the front side, 7 m away
  const Registers registers = RegistersOf(camera, VIEW);
  camera_constants.Set(registers.data(), sizeof(registers));
  const LightBounceConstants rows = DefaultRows(VIEW, SCALE, 0);
  bounce_constants.Set(&rows, sizeof(rows));
  const auto cameras = CamerasOf(camera, camera);
  const Drawn drawn(VIEW);
  Denoised denoised(VIEW, SCALE);
  const Prepared prepared(denoised.Grid(), DEFAULT_LEVELS);
  // The box `steps` steps before the end of its way.
  const auto stand = [&](uint32_t steps, bool walking) {
    drawn.Draw(camera, camera, false, false, std::array{-step * static_cast<float>(steps), walking ? step : 0.f});
    prepared.Draw(drawn.light.read.Get(), drawn.normal.read.Get(), drawn.depth.read.Get(), drawn.stencil.read.Get());
  };
  stand(LEFT_FOR, false);
  const auto before = ReadBack(drawn.drawn_depth.read.Get());
  stand(0, false);
  const auto now = ReadBack(drawn.drawn_depth.read.Get());
  const auto truth = Truth(denoised, prepared);
  std::vector<size_t> left;  // texels where it stood LEFT_FOR frames ago and no more
  for (size_t index = 0; index < truth.size(); ++index) {
    const size_t pixel = ((index / denoised.Grid()[0]) * SCALE * VIEW[0]) + ((index % denoised.Grid()[0]) * SCALE);
    if (before[pixel][0] != 0.f && now[pixel][0] == 0.f) left.push_back(index);
  }
  const auto light_there = [&](const std::vector<std::array<float, 4>>& picture) {
    double sum = 0.0;
    for (const size_t index : left) sum += picture[index][0] / static_cast<double>(left.size());
    return sum;
  };
  const BounceNrd::Frame seen = {
      .gbuffer = {drawn.normal.read.Get(), nullptr, nullptr, drawn.depth.read.Get()},
      .stencil = drawn.stencil.read.Get(),
      .motion = {drawn.motion.read.Get(), drawn.drawn_motion.read.Get(), drawn.drawn_depth.read.Get()},
      .cameras = &cameras,
  };
  for (const Arm& tried : arms) {
    arm = tried;
    std::array<double, WALKS> kept = {};
    for (double& walk : kept) {
      stand(STEPS, false);
      for (uint32_t frame = 0; frame < STANDS; ++frame) {
        BounceNrd::Frame standing = seen;
        standing.restart = frame == 0;
        denoised.Frame(prepared, standing);
      }
      for (uint32_t steps = STEPS; steps-- > 0;) {
        stand(steps, true);
        denoised.Frame(prepared, seen);
      }
      walk = 100.0 * ((light_there(denoised.Given()) / light_there(truth)) - 1.0);
    }
    double mean = 0.0;
    for (const double walk : kept) mean += walk / WALKS;
    const std::string said = Text("%zu texels the walking man left in %u frames: their light %+.1f %% off the truth, the walks %+.1f to %+.1f", left.size(), LEFT_FOR, mean,
                                  std::ranges::min(kept), std::ranges::max(kept));
    std::printf("@walk\t%s\t%.4f\n", arm.name, mean);
    if (std::string_view(arm.name) == "A") {
      Judge("W A", left.size() > 1000 && std::abs(mean) <= 15.0, said + " (at most 15)");
    } else {
      std::printf("  W %s: %s\n", arm.name, said.c_str());
    }
  }
  arm = {.name = "A"};
}

// Part Q over the frames, then part W. `ships_alone`: arm A alone.
void KeptLight(const std::vector<std::string>& frames, bool ships_alone) {
  Messages();
  // The add-on's clock has run a while: its smoothed frame time starts at 1 ms.
  for (uint32_t index = 1; index < 1000; ++index) twattila::nrd11_clock.Tick(index, 16.66 * index);
  {
    // Before anything is let go of, which the card's count notices late: one size after the other, both kept.
    std::array<std::optional<Denoised>, 2> made;
    const auto memory = [] {
      const D3D11_QUERY_DESC query = {.Query = D3D11_QUERY_EVENT};
      ComPtr<ID3D11Query> idle;
      if (FAILED(device->CreateQuery(&query, idle.GetAddressOf()))) Stop("a query");
      context->ClearState();
      context->End(idle.Get());
      BOOL done = FALSE;
      while (context->GetData(idle.Get(), &done, sizeof(done), 0) == S_FALSE) Sleep(0);
      context->Flush();
      DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
      if (FAILED(card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) Stop("the card's memory");
      return static_cast<double>(info.CurrentUsage) / 1048576.0;
    };
    for (size_t index = 0; index < made.size(); ++index) {
      const uint32_t scale = (index == 0) ? 4 : 2;
      const double before = memory();
      made[index].emplace(RECORDED, scale);
      std::printf("  1 / %u of 3840 x 2160: NRD with our inputs, outputs and resolved pictures takes %.0f MiB\n", scale, memory() - before);
    }
  }
  const std::span<const Arm> arms(ARMS.data(), ships_alone ? 1 : ARMS.size());
  std::vector<double> means(arms.size());
  for (const std::string& frame : frames) {
    const Recorded file(frame);
    if (!file.Whole()) {
      Judge("V " + file.name, false, "its files are not whole");
      continue;
    }
    const std::vector<double> kept = Q(file, 4, arms);
    for (size_t index = 0; index < kept.size(); ++index) means[index] += kept[index] / static_cast<double>(frames.size());
    if (!ships_alone && (file.name == "day1_battle" || file.name == "night_c2")) Q(file, 2, arms);
  }
  for (size_t index = 0; index < arms.size(); ++index) std::printf("@mean\t%s\t%zu\t%.4f\n", arms[index].name, frames.size(), means[index]);
  if (arms.size() > 1) {
    std::printf("RULE 1: the whole frames' light, mean of %zu: A %+.2f %%, today %+.2f %%: %s\n", frames.size(), means[0], means[1],
                (means[0] < means[1] - 1.0) ? "30 STAYS" : "A SHIPS");
  }
  W(arms);
  const size_t said = Messages();
  Judge("T the debug layer", said == 0, Text("%zu messages over parts Q and W", said));
}

}  // namespace

int main(int count, char** arguments) {
  if (count < 2) return 2;
  folder = arguments[1];
  bool kept_light = false;
  bool ships_alone = false;
  std::vector<std::string> frames;
  for (const std::string argument : std::span(arguments + 2, arguments + count)) {
    if (argument == "--q") {
      kept_light = true;
    } else if (argument == "--a") {
      ships_alone = true;
    } else {
      frames.push_back(argument);
    }
  }
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;  // the Total War games' own
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))
      || FAILED(device.As(&messages)) || FAILED(adapter.As(&card))) {
    Stop("no D3D11 device with the debug layer");
  }
  messages->SetMessageCountLimit(~UINT64{0});
  full_screen = Load<ID3D11VertexShader>("vs");
  if (kept_light) {
    KeptLight(frames, ships_alone);
  } else {
    P3(frames);
    P3b();
    G();
    H();
    D3();
  }
  std::printf("%s\n", all_passed ? "ALL PASS" : "FAILED");
  return all_passed ? 0 : 1;
}
