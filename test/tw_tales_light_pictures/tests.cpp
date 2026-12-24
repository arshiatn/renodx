/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Tales of Arise's RGBA8 pictures of scene light (src/games/talesofarise/light_pictures.hpp) on the graphics card, as in the
 * game: the real ReShade (beside this program as dxgi.dll), the real add-on, and the game's own compiled shaders (-shaders: a
 * folder of 0x<hash>.<target>.cso, never in the repository) in Unreal's order, on RGBA8 typeless pictures at 3840 x 2160.
 * A room: a floor, a wall 3.4 m away; the reflection's rays leave the floor and meet the wall.
 *
 * Arms: `addon` with the bars below; `game` without the add-on (no dxgi.dll): the controls, what the game itself does.
 *  1 bright   scene light 3 comes out of each of the five passes as 2.1, from the first frame on (game: 1). In the first frame a
 *             pass that writes the left half alone leaves the right half empty, though the memory before was full of 7.
 *  2 dim      scene light 0.9 comes out of each pass as the same shaders keep it in 32-bit floats, never above, and below by what
 *             the 16-bit stores behind that pass cut (CUTS); the strength (alpha) too. Half an 8-bit step less light: found.
 *  3 colour   a saturation of 1.6 on a pure blue light: never below 0.
 *  4 lost     a frame with NaN and infinity in the scene's light: gone from the reflection 40 frames later.
 *  5 others   another compute pass's RGBA8 picture of the same size stays 8 bits.
 *  6 memory   (first, in a fresh process) freed with the game's pictures, no growth over five changes of the screen's size; the cost at 4K is printed.
 *             One picture kept alive (32 MB): found.
 *  7 sky      with a radial blur strength of 0 the three pictures stay the game's; with one, target 4 of the game's lighting
 *             shader, a later pass into the same picture, the half-size copy and the blur keep light above 1; the first frame's
 *             lighting over the left half alone leaves the right half empty.
 *  8 debug    no error of the Direct3D debug layer (where it is installed).
 *  9 same     (`game`) the add-on's 0xB81E220D against the game's into 32-bit floats, 12 rooms, cameras and settings.
 * `sparkle` (a report, no bar): one scene pixel of 50 in the dark, its largest value after each pass.
 * `-picture <file>`: a lamp-lit wall over water, 1920 x 1080 RGB floats, for the pair of pictures.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <d3d11sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "../no_dialogs.hpp"
#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

int failures = 0;

void Row(bool passed, const std::string& text) {
  std::printf("%s %s\n", passed ? "ok  " : "FAIL", text.c_str());
  failures += passed ? 0 : 1;
}

void Check(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(std::string(what) + ": " + std::to_string(result));
}

std::string Format(const char* format, auto... values) {
  std::array<char, 400> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
  uint32_t width = 0;
  uint32_t height = 0;
};

// The room, in cm from the camera: x ahead, y right, z up; the view 90 degrees high.
constexpr float FLOOR = -200.f;
constexpr float WALL = 340.f;
constexpr float ASPECT = 16.f / 9.f;

struct Room {
  float floor = FLOOR;
  float wall = WALL;
};

float Depth(const Room& room, float v) {
  const float ndc_y = 1.f - (2.f * v);
  return (ndc_y < 0.f) ? (std::min)(room.wall, room.floor / ndc_y) : room.wall;
}

struct Test {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain1> swap_chain;
  ComPtr<IDXGIAdapter3> adapter;
  ComPtr<ID3D11InfoQueue> messages;
  std::filesystem::path shaders;
  ComPtr<ID3D11SamplerState> point_sampler;
  ComPtr<ID3D11SamplerState> linear_sampler;
  ComPtr<ID3D11Buffer> view_constants;
  ComPtr<ID3D11ComputeShader> trace, blur_x, blur_y, small_x, small_y, reader, other;
  ComPtr<ID3D11VertexShader> screen;
  ComPtr<ID3D11PixelShader> lighting, half_copy, radial_blur, later_pass;

  std::vector<char> Bytes(const std::filesystem::path& file) const {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open " + file.string());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
  }

  ComPtr<ID3D11ComputeShader> GameCompute(const char* name) const {
    const auto code = Bytes(shaders / (std::string(name) + ".cs_5_0.cso"));
    ComPtr<ID3D11ComputeShader> shader;
    Check(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), name);
    return shader;
  }

  ComPtr<ID3D11PixelShader> GamePixel(const char* name) const {
    const auto code = Bytes(shaders / (std::string(name) + ".ps_5_0.cso"));
    ComPtr<ID3D11PixelShader> shader;
    Check(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), name);
    return shader;
  }

  static ComPtr<ID3DBlob> Compile(const std::string& text, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT result = D3DCompile(text.data(), text.size(), "test", nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf());
    if (errors) {
      std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    }
    Check(result, "compile");
    return code;
  }

  ComPtr<ID3D11ComputeShader> Compute(const std::string& text) const {
    const auto code = Compile(text, "cs_5_0");
    ComPtr<ID3D11ComputeShader> shader;
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()), "compute shader");
    return shader;
  }

  // As Unreal makes its pooled RGBA8 pictures: typeless, UNORM views (`target`: a render target too).
  Picture MakeRgba8(uint32_t width, uint32_t height, bool target) const {
    Picture picture = {.width = width, .height = height};
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_TYPELESS, .SampleDesc = {.Count = 1},
        .BindFlags = static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | (target ? D3D11_BIND_RENDER_TARGET : 0))};
    Check(device->CreateTexture2D(&desc, nullptr, picture.texture.GetAddressOf()), "picture");
    const CD3D11_SHADER_RESOURCE_VIEW_DESC srv(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1);
    Check(device->CreateShaderResourceView(picture.texture.Get(), &srv, picture.srv.GetAddressOf()), "picture's srv");
    const CD3D11_UNORDERED_ACCESS_VIEW_DESC uav(D3D11_UAV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    Check(device->CreateUnorderedAccessView(picture.texture.Get(), &uav, picture.uav.GetAddressOf()), "picture's uav");
    if (target) {
      const CD3D11_RENDER_TARGET_VIEW_DESC rtv(D3D11_RTV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
      Check(device->CreateRenderTargetView(picture.texture.Get(), &rtv, picture.rtv.GetAddressOf()), "picture's rtv");
    }
    return picture;
  }

  // 32-bit floats: an input with `texels`, or a picture that nothing cuts.
  Picture MakeFloat(uint32_t width, uint32_t height, const std::vector<Float4>* texels = nullptr) const {
    Picture picture = {.width = width, .height = height};
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = (texels != nullptr) ? texels->data() : nullptr, .SysMemPitch = width * 16u};
    Check(device->CreateTexture2D(&desc, (texels != nullptr) ? &data : nullptr, picture.texture.GetAddressOf()), "float picture");
    Check(device->CreateShaderResourceView(picture.texture.Get(), nullptr, picture.srv.GetAddressOf()), "float srv");
    Check(device->CreateUnorderedAccessView(picture.texture.Get(), nullptr, picture.uav.GetAddressOf()), "float uav");
    Check(device->CreateRenderTargetView(picture.texture.Get(), nullptr, picture.rtv.GetAddressOf()), "float rtv");
    return picture;
  }

  ComPtr<ID3D11Buffer> Constants(const std::vector<Float4>& rows) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size() * 16u), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rows.data()};
    ComPtr<ID3D11Buffer> buffer;
    Check(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()), "constants");
    return buffer;
  }

  // Unreal's View for the room's camera, still: last frame's place is this frame's.
  static std::vector<Float4> View(uint32_t frame) {
    std::vector<Float4> rows(134, Float4{});
    rows[0] = {0.f, 0.f, 0.f, 1.f};  // x ahead is clip w
    rows[1] = {1.f / ASPECT, 0.f, 0.f, 0.f};
    rows[2] = {0.f, 1.f, 0.f, 0.f};
    rows[26] = {0.f, 0.f, 1.f, 0.f};
    rows[27] = {0.f, 0.f, 0.f, 1.f};
    rows[44] = {0.f, ASPECT, 0.f, 0.f};
    rows[45] = {0.f, 0.f, 1.f, 0.f};
    rows[46] = {1.f, 0.f, 0.f, 0.f};
    rows[47] = {0.f, 0.f, 0.f, 1.f};
    rows[58] = {0.5f, -0.5f, 0.5f, 0.5f};
    rows[114] = {1.f, 0.f, 0.f, 0.f};
    rows[115] = {0.f, 1.f, 0.f, 0.f};
    rows[116] = {0.f, 0.f, 1.f, 0.f};
    rows[117] = {0.f, 0.f, 0.f, 1.f};
    std::memcpy(&rows[133][3], &frame, sizeof(frame));
    return rows;
  }

  // The five passes' own constants. `size`: the full picture's; `divisor`: this pass's.
  ComPtr<ID3D11Buffer> PassConstants(std::array<uint32_t, 2> size, float divisor, float saturation, bool history) const {
    std::vector<Float4> rows(24, Float4{});
    const std::array<int32_t, 4> rect = {0, 0, static_cast<int32_t>(size[0]), static_cast<int32_t>(size[1])};
    std::memcpy(rows[19].data(), rect.data(), sizeof(rect));
    rows[20] = {static_cast<float>(size[0]), static_cast<float>(size[1]), divisor, 0.f};
    rows[21] = {1.f, 1.f, 1.f, 1.f};
    rows[22] = {saturation, 1.f, 0.f, 0.f};
    rows[23] = {history ? 1.f : 0.f, 0.f, 0.f, 0.f};
    return Constants(rows);
  }

  void Dispatch(ID3D11ComputeShader* shader, const ComPtr<ID3D11Buffer>& constants, const std::vector<ID3D11ShaderResourceView*>& inputs,
                const Picture& output) const {
    const std::array<ID3D11Buffer*, 2> buffers = {constants.Get(), view_constants.Get()};
    const std::array<ID3D11SamplerState*, 3> samplers = {point_sampler.Get(), linear_sampler.Get(), linear_sampler.Get()};
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 2, buffers.data());
    context->CSSetSamplers(0, 3, samplers.data());
    context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
    context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    context->Dispatch((output.width + 7u) / 8u, (output.height + 7u) / 8u, 1);
    ID3D11UnorderedAccessView* const no_output = nullptr;
    const std::array<ID3D11ShaderResourceView*, 4> no_inputs = {};
    context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
    context->CSSetShaderResources(0, 4, no_inputs.data());
  }

  // What a later pass of the game reads through the picture's own view.
  std::vector<Float4> Read(const Picture& picture) const {
    const Picture copy = MakeFloat(picture.width, picture.height);
    Dispatch(reader.Get(), nullptr, {picture.srv.Get()}, copy);
    D3D11_TEXTURE2D_DESC desc = {};
    copy.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "staging");
    context->CopyResource(staging.Get(), copy.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<Float4> texels(static_cast<size_t>(picture.width) * picture.height);
    for (uint32_t y = 0; y < picture.height; ++y) {
      std::memcpy(&texels[static_cast<size_t>(y) * picture.width], static_cast<const std::byte*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch),
                  static_cast<size_t>(picture.width) * 16u);
    }
    context->Unmap(staging.Get(), 0);
    context->Flush();  // else Direct3D 11 keeps every 4K copy until the next present
    return texels;
  }

  void Present() const {
    Check(swap_chain->Present(0, 0), "present");
  }

  double VideoMemoryMb() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    Check(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info), "video memory");
    return static_cast<double>(info.CurrentUsage) / (1024.0 * 1024.0);
  }

  // Everything the last frames hold let go.
  void Settle() const {
    for (int frame = 0; frame < 6; ++frame) {
      context->ClearState();
      context->Flush();
      Present();
      Sleep(20);
    }
  }
};

// The pictures of one screen size, in Unreal's rotation: the last frame's reflection is this frame's history, and the traced
// light's picture takes the second blur.
struct Reflection {
  std::array<uint32_t, 2> size = {};
  std::array<Picture, 3> full;
  std::array<Picture, 2> twelfth;
  std::array<Picture, 2> smallest;
  uint32_t frame = 0;

  // `floats`: 32-bit pictures that nothing cuts and the add-on leaves alone.
  Reflection(const Test& test, std::array<uint32_t, 2> new_size, bool target, bool floats = false) : size(new_size) {
    const auto make = [&test, target, floats](uint32_t width, uint32_t height) {
      return floats ? test.MakeFloat(width, height) : test.MakeRgba8(width, height, target);
    };
    for (auto& picture : full) picture = make(size[0], size[1]);
    for (auto& picture : twelfth) picture = make(size[0] / 12u, size[1] / 12u);
    for (auto& picture : smallest) picture = make((size[0] + 47u) / 48u, (size[1] + 47u) / 48u);
  }

  const Picture& Result() const {
    return full[(frame + 1u) % 2u];
  }
};

struct Scene {
  Picture depth;
  Picture light;
};

Scene MakeScene(const Test& test, std::array<uint32_t, 2> size, const Room& room, const std::function<Float4(float, float)>& light) {
  const uint32_t width = size[0] / 2u;
  const uint32_t height = size[1] / 2u;
  std::vector<Float4> depths(static_cast<size_t>(width) * height);
  std::vector<Float4> lights(depths.size());
  for (uint32_t y = 0; y < height; ++y) {
    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
    for (uint32_t x = 0; x < width; ++x) {
      const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
      depths[(static_cast<size_t>(y) * width) + x] = {Depth(room, v), 0.f, 0.f, 0.f};
      lights[(static_cast<size_t>(y) * width) + x] = light(u, v);
    }
  }
  return {.depth = test.MakeFloat(width, height, &depths), .light = test.MakeFloat(width, height, &lights)};
}

using Step = std::function<void(const char* pass, const Picture& picture)>;

// One frame of the game's five passes. `after`: each pass's picture, before the next one runs.
void Draw(Test& test, Reflection& reflection, const Scene& scene, float saturation, const Step& after = {}) {
  test.view_constants = test.Constants(Test::View(reflection.frame));
  const Picture& traced = reflection.full[reflection.frame % 2u];
  const Picture& history = reflection.full[(reflection.frame + 1u) % 2u];
  const Picture& blurred = reflection.full[2];
  const auto full = test.PassConstants(reflection.size, 1.f, saturation, reflection.frame != 0u);
  const auto show = [&after](const char* pass, const Picture& picture) {
    if (after) {
      after(pass, picture);
    }
  };
  test.Dispatch(test.trace.Get(), full, {scene.depth.srv.Get(), scene.light.srv.Get(), scene.depth.srv.Get()}, traced);
  show("B81E220D", traced);
  test.Dispatch(test.blur_x.Get(), full, {traced.srv.Get()}, blurred);
  show("91EC6207", blurred);
  test.Dispatch(test.blur_y.Get(), full, {scene.depth.srv.Get(), blurred.srv.Get(), history.srv.Get()}, traced);
  show("3222F1EF", traced);
  const std::array<const Picture*, 5> chain = {&traced, &reflection.twelfth[0], &reflection.twelfth[1], &reflection.smallest[0], &reflection.smallest[1]};
  for (size_t index = 1; index < chain.size(); ++index) {
    const float divisor = static_cast<float>(reflection.size[0]) / static_cast<float>(chain[index]->width);
    const auto constants = test.PassConstants(reflection.size, divisor, saturation, false);
    test.Dispatch((index % 2u == 1u) ? test.small_x.Get() : test.small_y.Get(), constants, {chain[index - 1u]->srv.Get()}, *chain[index]);
    show((index % 2u == 1u) ? "1408A232" : "CD0979EF", *chain[index]);
  }
  test.Present();
  ++reflection.frame;
}

// The floor's middle, where every ray meets the wall: 0.35 to 0.65 across, 0.86 to 0.94 down.
struct Range {
  Float4 low = {1e30f, 1e30f, 1e30f, 1e30f};
  Float4 high = {-1e30f, -1e30f, -1e30f, -1e30f};
  size_t lost = 0;  // NaN, infinity
};

Range Floor(const Picture& picture, const std::vector<Float4>& texels) {
  Range range;
  for (uint32_t y = picture.height * 86u / 100u; y < picture.height * 94u / 100u; ++y) {
    for (uint32_t x = picture.width * 35u / 100u; x < picture.width * 65u / 100u; ++x) {
      const Float4& texel = texels[(static_cast<size_t>(y) * picture.width) + x];
      for (size_t channel = 0; channel < 4; ++channel) {
        range.lost += std::isfinite(texel[channel]) ? 0u : 1u;
        range.low[channel] = (std::min)(range.low[channel], texel[channel]);
        range.high[channel] = (std::max)(range.high[channel], texel[channel]);
      }
    }
  }
  return range;
}

// Video memory full of 7, given back: what a picture without first data may find.
void LeaveSevens(const Test& test) {
  {
    std::array<ComPtr<ID3D11Texture2D>, 3> textures;
    const CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_R16G16B16A16_FLOAT, 3840, 2160, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET);
    constexpr Float4 SEVENS = {7.f, 7.f, 7.f, 7.f};
    for (auto& texture : textures) {
      Check(test.device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "sevens");
      ComPtr<ID3D11RenderTargetView> rtv;
      Check(test.device->CreateRenderTargetView(texture.Get(), nullptr, rtv.GetAddressOf()), "sevens' rtv");
      test.context->ClearRenderTargetView(rtv.Get(), SEVENS.data());
    }
  }
  test.Settle();
}

// A picture whose left half alone was written: `written` there, and 0 in every number of the right half.
void LeftHalfAlone(const char* row, const std::vector<Float4>& texels, const Picture& picture, float written) {
  size_t filled = 0;
  float largest = 0.f;
  for (size_t index = 0; index < texels.size(); ++index) {
    if (index % picture.width < picture.width / 2u) continue;
    for (const float value : texels[index]) {
      filled += (value == 0.f) ? 0u : 1u;
      largest = (std::max)(largest, std::abs(value));
    }
  }
  const float left = texels[(static_cast<size_t>(picture.height * 9u / 10u) * picture.width) + (picture.width * 2u / 5u)][0];
  Row(filled == 0u && std::abs(left - written) <= 0.01f * written, Format("%s: left half %.3f (%.1f wanted), right half %zu numbers not 0, up to %.3f", row, left, written, filled, largest));
}

Float4 Uniform(float r, float g, float b) {
  return {r, g, b, 1.f};
}

constexpr std::array<uint32_t, 2> SCREEN = {3840u, 2160u};

void Bright(Test& test, bool addon, bool target) {
  const Scene scene = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(3.f, 3.f, 3.f); });
  Reflection reflection(test, SCREEN, target);
  const float wanted = addon ? 2.1f : 1.f;
  for (int frame = 0; frame < 4; ++frame) {
    Draw(test, reflection, scene, 1.f, [&](const char* pass, const Picture& picture) {
      const Range range = Floor(picture, test.Read(picture));
      const bool right = range.lost == 0u && range.low[0] > wanted * 0.99f && range.high[0] < wanted * 1.005f && range.low[3] > 0.3f;
      if (right && frame != 0 && frame != 3) return;
      Row(right, Format("1 bright, %s, frame %d, %s %ux%u: %.4f to %.4f (%.1f wanted), strength %.3f to %.3f", target ? "compute + target" : "compute only",
                        frame, pass, picture.width, picture.height, range.low[0], range.high[0], wanted, range.low[3], range.high[3]));
    });
  }
}

void MirrorFirstFrame(Test& test, bool addon) {
  const Scene scene = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(3.f, 3.f, 3.f); });
  const Picture picture = test.MakeRgba8(SCREEN[0], SCREEN[1], false);
  constexpr Float4 BLACK = {};
  test.context->ClearUnorderedAccessViewFloat(picture.uav.Get(), BLACK.data());
  LeaveSevens(test);
  Picture left_half = picture;
  left_half.width /= 2u;
  test.view_constants = test.Constants(Test::View(0));
  test.Dispatch(test.trace.Get(), test.PassConstants(SCREEN, 1.f, 1.f, false), {scene.depth.srv.Get(), scene.light.srv.Get(), scene.depth.srv.Get()}, left_half);
  LeftHalfAlone("1 bright, first frame", test.Read(picture), picture, addon ? 2.1f : 1.f);
}

// 16-bit stores behind each pass at the third frame; each cuts less than one step of the number (Direct3D 11.3 functional spec
// 3.2.2: float to float goes toward zero). The second blur: 0.4 x 2 + 0.6 x the last frame's + 1 = 3, 3.6, 3.96.
constexpr std::array<float, 7> CUTS = {1.f, 2.f, 3.96f, 4.96f, 5.96f, 6.96f, 7.96f};

// Below the cut the light is the game's. The game's own chain rounds at each pass. Right is what the same shaders keep in
// floats: their blurs darken a little by themselves (the 0.001 under the weights, and samples between a pixel with a ray's
// hit and one without). `planted`: the pictures get half an 8-bit step less red than the floats, which every pass must show.
void Dim(Test& test, bool addon, bool planted) {
  const Scene scene = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(0.9f, 0.45f, 0.02f); });
  const Scene darker = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(0.897199f, 0.45f, 0.02f); });
  Reflection exact(test, SCREEN, false, true);
  Reflection reflection(test, SCREEN, false);
  std::vector<std::vector<Float4>> exact_texels;
  for (int frame = 0; frame < 3; ++frame) {
    Draw(test, exact, scene, 1.f, [&](const char*, const Picture& picture) {
      if (frame == 2) {
        exact_texels.push_back(test.Read(picture));
      }
    });
  }
  size_t index = 0;
  for (int frame = 0; frame < 3; ++frame) {
    Draw(test, reflection, planted ? darker : scene, 1.f, [&](const char* pass, const Picture& picture) {
      if (frame != 2) return;
      const std::vector<Float4> texels = test.Read(picture);
      std::vector<Float4> off(texels.size());
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        for (size_t channel = 0; channel < 4; ++channel) off[texel][channel] = (texels[texel][channel] - exact_texels[index][texel][channel]) * 255.f;
      }
      const Range range = Floor(picture, off);
      const float worst = -(std::min)({range.low[0], range.low[1], range.low[2], range.low[3], -range.high[0], -range.high[1], -range.high[2], -range.high[3]});
      const Range wanted = Floor(picture, exact_texels[index]);
      bool right = range.lost == 0u && wanted.lost == 0u;
      for (size_t channel = 0; channel < 4; ++channel) {
        const float cut = std::exp2(std::floor(std::log2(wanted.high[channel])) - 10.f) * 255.f;
        right = right && range.low[channel] > (addon ? -((CUTS[index] * cut) + 0.01f) : -3.f) && range.high[channel] < (addon ? 0.01f : 3.f);
      }
      if (planted) {
        Row(!right, Format("2 dim, planted, %s: %.2f of an 8-bit step off is found", pass, worst));
        ++index;
        return;
      }
      Row(right, Format("2 dim, %s: %.2f of an 8-bit step off at most", pass, worst));
      std::printf("DIM %s: exact %.5f to %.5f, strength %.5f to %.5f; off %.3f to %.3f, strength %.3f to %.3f\n", pass, wanted.low[0], wanted.high[0],
                  wanted.low[3], wanted.high[3], range.low[0], range.high[0], range.low[3], range.high[3]);
      if (index == 0) {
        Row(std::abs(wanted.low[0] - 0.63f) * 255.f < 0.5f && std::abs(wanted.high[0] - 0.63f) * 255.f < 0.5f, Format("2 dim, floats: %.4f to %.4f (0.63 wanted)", wanted.low[0], wanted.high[0]));
      }
      ++index;
    });
  }
}

void Colour(Test& test) {
  const Scene scene = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(0.02f, 0.02f, 2.f); });
  Reflection reflection(test, SCREEN, false);
  for (int frame = 0; frame < 2; ++frame) {
    Draw(test, reflection, scene, 1.6f, [&](const char* pass, const Picture& picture) {
      const Range range = Floor(picture, test.Read(picture));
      if (frame == 0) return;
      Row(range.lost == 0u && range.low[0] >= 0.f && range.low[1] >= 0.f, Format("3 colour, %s: red from %.4f, blue to %.4f", pass, range.low[0], range.high[2]));
    });
  }
}

void Lost(Test& test) {
  const Scene clean = MakeScene(test, SCREEN, {}, [](float, float) { return Uniform(0.5f, 0.5f, 0.5f); });
  const Scene broken = MakeScene(test, SCREEN, {}, [](float u, float) {
    const float value = (u < 0.5f) ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    return Uniform(value, value, value);
  });
  Reflection reflection(test, SCREEN, false);
  Draw(test, reflection, clean, 1.f);
  Draw(test, reflection, broken, 1.f);
  // 60 % of the last frame stays: the largest number of 16 bits is below 0.0001 after 40 frames, a NaN never goes.
  size_t lost = 0;
  for (int frame = 0; frame < 40; ++frame) {
    Draw(test, reflection, clean, 1.f, [&](const char* pass, const Picture& picture) {
      if ((frame == 0 || frame == 39) && std::string(pass) == "3222F1EF") {
        const Range range = Floor(picture, test.Read(picture));
        lost = range.lost;
        std::printf("     lost, %d frames after the broken one: %zu values lost, largest %.3f\n", frame + 1, range.lost, range.high[0]);
        if (frame == 39) {
          Row(lost == 0u && range.high[0] < 0.36f, Format("4 lost, 40 frames later: %zu lost, %.4f to %.4f (0.35 wanted)", lost, range.low[0], range.high[0]));
        }
      }
    });
  }
}

void Others(Test& test) {
  const Picture picture = test.MakeRgba8(SCREEN[0], SCREEN[1], false);
  for (int frame = 0; frame < 2; ++frame) {
    test.Dispatch(test.other.Get(), nullptr, {}, picture);
    test.Present();
  }
  const Range range = Floor(picture, test.Read(picture));
  Row(range.low[0] == 1.f && range.high[0] == 1.f, Format("5 others: 3 written by another pass reads %.3f", range.high[0]));
}

void Memory(Test& test, bool addon) {
  test.Settle();
  const double start = test.VideoMemoryMb();
  const auto screen = [&test](std::array<uint32_t, 2> size, double* pictures, double* running) {
    const Scene scene = MakeScene(test, size, {}, [](float, float) { return Uniform(3.f, 3.f, 3.f); });
    test.Settle();
    const double before = test.VideoMemoryMb();
    Reflection reflection(test, size, false);
    // The driver gives a picture its memory at the first use: the game's own count before the add-on's.
    const Float4 black = {};
    for (const Picture& picture : reflection.full) test.context->ClearUnorderedAccessViewFloat(picture.uav.Get(), black.data());
    for (const Picture& picture : reflection.twelfth) test.context->ClearUnorderedAccessViewFloat(picture.uav.Get(), black.data());
    for (const Picture& picture : reflection.smallest) test.context->ClearUnorderedAccessViewFloat(picture.uav.Get(), black.data());
    test.Settle();
    *pictures = test.VideoMemoryMb() - before;
    for (int frame = 0; frame < 4; ++frame) {
      Draw(test, reflection, scene, 1.f);
    }
    test.Settle();
    *running = test.VideoMemoryMb() - before - *pictures;
  };
  // The driver gives a whole screen size's memory back late now and then, without the add-on too: the lowest of 5 s of readings.
  // What is never given back stays in every one of them.
  const auto lowest = [&test](const char* when) {
    test.Settle();
    const double soon = test.VideoMemoryMb();
    double least = soon;
    int last_fall = 0;
    for (int reading = 1; reading <= 40; ++reading) {
      test.Settle();
      const double now = test.VideoMemoryMb();
      if (now < least - 1.0) {
        last_fall = reading;
      }
      least = std::min(least, now);
    }
    std::printf("MB %s: %.0f at once, %.0f at the lowest (reading %d of 40)\n", when, soon, least, last_fall);
    return least;
  };
  double first_end = 0.0;
  double last_end = 0.0;
  for (int change = 0; change < 5; ++change) {
    double pictures = 0.0;
    double running = 0.0;
    screen((change % 2 == 0) ? SCREEN : std::array<uint32_t, 2>{2560u, 1440u}, &pictures, &running);
    if (change == 0) {
      first_end = lowest("after the first screen size");
      std::printf("MB at 3840x2160: the game's pictures %.0f, more with the add-on running %.0f\n", pictures, running);
      Row(addon ? (running > 150.0 && running < 230.0) : (running < 20.0), Format("6 memory: %.0f MB more at 3840x2160", running));
    }
  }
  last_end = lowest("after five");
  Row(last_end - first_end < 12.0, Format("6 memory: %.0f MB after the first screen size, %.0f after five (%.0f before)", first_end, last_end, start));
  const Picture kept = test.MakeRgba8(SCREEN[0], SCREEN[1], false);
  constexpr Float4 BLACK = {};
  test.context->ClearUnorderedAccessViewFloat(kept.uav.Get(), BLACK.data());  // its memory comes at the first use
  const double with_kept = lowest("with one picture kept alive");
  Row(with_kept - first_end >= 12.0, Format("6 memory, planted: one picture kept alive is found (%.0f MB)", with_kept));
}

void Sky(Test& test, bool addon) {
  const std::vector<Float4> white(1, Uniform(1.f, 1.f, 1.f));
  const Picture ones = test.MakeFloat(1, 1, &white);
  // Every row 1, then: far (500 m), fully in a fog of 9, 10, 12 that the lighting shader puts over what it lit.
  std::vector<Float4> lighting_rows(79, Float4{1.f, 1.f, 1.f, 1.f});
  lighting_rows[48] = {0.f, 1.f, 0.f, 0.f};
  lighting_rows[49] = {9.f, 10.f, 12.f, 0.f};
  std::vector<Float4> view_rows(134, Float4{1.f, 1.f, 1.f, 1.f});
  view_rows[57] = {0.f, 50000.f, 0.f, -1.f};
  view_rows[122] = {1920.f, 1080.f, 0.f, 0.f};
  view_rows[123] = {1920.f, 1080.f, 1.f / 1920.f, 1.f / 1080.f};
  const auto view = test.Constants(view_rows);
  const auto lighting_constants = test.Constants(lighting_rows);

  const auto draw = [&test, &view](ID3D11PixelShader* shader, const ComPtr<ID3D11Buffer>& constants, const std::vector<ID3D11ShaderResourceView*>& inputs,
                                   const std::vector<ID3D11RenderTargetView*>& targets, uint32_t width, uint32_t height) {
    const std::array<ID3D11Buffer*, 3> buffers = {constants.Get(), view.Get(), view.Get()};
    const std::vector<ID3D11SamplerState*> samplers(8, test.linear_sampler.Get());
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
    test.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    test.context->VSSetShader(test.screen.Get(), nullptr, 0);
    test.context->PSSetShader(shader, nullptr, 0);
    test.context->PSSetConstantBuffers(0, 3, buffers.data());
    test.context->PSSetSamplers(0, 8, samplers.data());
    test.context->RSSetViewports(1, &viewport);
    test.context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    test.context->PSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    test.context->Draw(3, 0);
    const std::array<ID3D11ShaderResourceView*, 19> no_inputs = {};
    test.context->OMSetRenderTargets(0, nullptr, nullptr);
    test.context->PSSetShaderResources(0, 19, no_inputs.data());
  };

  // The lighting shader's volumes and cube: 1 everywhere.
  const D3D11_TEXTURE3D_DESC volume_desc = {.Width = 1, .Height = 1, .Depth = 1, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA volume_data = {.pSysMem = white.data(), .SysMemPitch = 16, .SysMemSlicePitch = 16};
  ComPtr<ID3D11Texture3D> volume;
  ComPtr<ID3D11ShaderResourceView> volume_srv;
  Check(test.device->CreateTexture3D(&volume_desc, &volume_data, volume.GetAddressOf()), "volume");
  Check(test.device->CreateShaderResourceView(volume.Get(), nullptr, volume_srv.GetAddressOf()), "volume srv");
  const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                          .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  const std::array<D3D11_SUBRESOURCE_DATA, 6> cube_data = {volume_data, volume_data, volume_data, volume_data, volume_data, volume_data};
  ComPtr<ID3D11Texture2D> cube;
  ComPtr<ID3D11ShaderResourceView> cube_srv;
  Check(test.device->CreateTexture2D(&cube_desc, cube_data.data(), cube.GetAddressOf()), "cube");
  const CD3D11_SHADER_RESOURCE_VIEW_DESC cube_view(D3D11_SRV_DIMENSION_TEXTURECUBE, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 1);
  Check(test.device->CreateShaderResourceView(cube.Get(), &cube_view, cube_srv.GetAddressOf()), "cube srv");
  std::vector<ID3D11ShaderResourceView*> lighting_inputs(19, ones.srv.Get());
  lighting_inputs[6] = lighting_inputs[7] = lighting_inputs[8] = volume_srv.Get();
  lighting_inputs[15] = cube_srv.Get();

  for (const float strength : {0.f, 0.5f, 0.f}) {
    // Target 4 and the two half-size pictures anew each time, as after a change of the screen's size.
    const std::array<Picture, 3> lit = {test.MakeRgba8(SCREEN[0], SCREEN[1], true), test.MakeRgba8(SCREEN[0] / 2u, SCREEN[1] / 2u, true),
                                        test.MakeRgba8(SCREEN[0] / 2u, SCREEN[1] / 2u, true)};
    const std::array<Picture, 4> rest = {test.MakeFloat(SCREEN[0], SCREEN[1]), test.MakeRgba8(SCREEN[0], SCREEN[1], true),
                                         test.MakeRgba8(SCREEN[0], SCREEN[1], true), test.MakeRgba8(SCREEN[0], SCREEN[1], true)};
    std::vector<Float4> blur_rows(29, Float4{});
    blur_rows[27] = {1.f, 0.f, 0.f, 0.f};
    blur_rows[28] = {strength, 1.f, 0.5f, 0.5f};
    const auto blur_constants = test.Constants(blur_rows);
    std::array<Range, 4> seen;
    if (strength > 0.f) {
      LeaveSevens(test);
    }
    for (int frame = 0; frame < 12; ++frame) {
      // The first frame's lighting leaves the right half to what was there: the game's clear, as at the toon passes' pixels.
      const bool half = (strength > 0.f && frame == 0);
      if (half) {
        constexpr Float4 BLACK = {};
        test.context->ClearRenderTargetView(lit[0].rtv.Get(), BLACK.data());
      }
      draw(test.lighting.Get(), lighting_constants, lighting_inputs,
           {rest[0].rtv.Get(), rest[1].rtv.Get(), rest[2].rtv.Get(), rest[3].rtv.Get(), lit[0].rtv.Get()}, half ? SCREEN[0] / 2u : SCREEN[0], SCREEN[1]);
      if (half) {
        LeftHalfAlone("7 sky, first frame", test.Read(lit[0]), lit[0], addon ? 4.5f : 1.f);
      }
      if (frame == 11) {
        seen[0] = Floor(lit[0], test.Read(lit[0]));
      }
      draw(test.later_pass.Get(), blur_constants, {}, {lit[0].rtv.Get()}, SCREEN[0], SCREEN[1]);
      draw(test.half_copy.Get(), blur_constants, {lit[0].srv.Get()}, {lit[1].rtv.Get()}, SCREEN[0] / 2u, SCREEN[1] / 2u);
      draw(test.radial_blur.Get(), blur_constants, {lit[1].srv.Get()}, {lit[2].rtv.Get()}, SCREEN[0] / 2u, SCREEN[1] / 2u);
      if (frame == 11) {
        seen[1] = Floor(lit[0], test.Read(lit[0]));
        seen[2] = Floor(lit[1], test.Read(lit[1]));
        seen[3] = Floor(lit[2], test.Read(lit[2]));
      }
      test.Present();
      Sleep(5);
    }
    const bool raised = addon && strength > 0.f;
    // The fog's 9, 10, 12 x 0.5; the later pass's 4, 5, 6; the blur's x 0.5.
    const std::array<Float4, 4> bright = {Float4{4.5f, 5.f, 6.f}, Float4{4.f, 5.f, 6.f}, Float4{4.f, 5.f, 6.f}, Float4{2.f, 2.5f, 3.f}};
    constexpr std::array<const char*, 4> NAMES = {"F2A6E883's target 4", "a later pass into it", "3672E8C3", "A5AFEAB4"};
    for (size_t index = 0; index < seen.size(); ++index) {
      bool right = seen[index].lost == 0u;
      for (size_t channel = 0; channel < 3; ++channel) {
        const float cut = (index == 3 && strength == 0.f) ? 0.f : ((index == 3 && !raised) ? 0.5f : 1.f);
        const float wanted = raised ? bright[index][channel] : cut;
        right = right && std::abs(seen[index].low[channel] - wanted) <= 0.01f * wanted + 0.002f && std::abs(seen[index].high[channel] - wanted) <= 0.01f * wanted + 0.002f;
      }
      Row(right, Format("7 sky, strength %.1f, %s: %.3f %.3f %.3f", strength, NAMES[index], seen[index].high[0], seen[index].high[1], seen[index].high[2]));
    }
    // The last strength reaches the add-on some frames later: the next pictures start with it known.
    for (int frame = 0; frame < 6; ++frame) {
      std::vector<Float4> next_rows = blur_rows;
      next_rows[28][0] = (strength > 0.f) ? 0.f : 0.5f;
      const Picture scratch = test.MakeFloat(8, 8);
      draw(test.radial_blur.Get(), test.Constants(next_rows), {ones.srv.Get()}, {scratch.rtv.Get()}, 8, 8);
      test.Present();
      Sleep(5);
    }
  }
}

void Sparkle(Test& test) {
  constexpr std::array<uint32_t, 2> SIZE = {1920u, 1080u};
  // The wall behind the floor's middle, one pixel of the half-size scene.
  const Scene scene = MakeScene(test, SIZE, {}, [](float u, float v) {
    const bool lamp = std::abs(u - 0.5f) < 0.5f / 960.f && std::abs(v - 0.70f) < 0.5f / 540.f;
    return lamp ? Uniform(50.f, 50.f, 50.f) : Uniform(0.02f, 0.02f, 0.02f);
  });
  Reflection reflection(test, SIZE, false);
  std::vector<float> largest;
  for (int frame = 0; frame < 12; ++frame) {
    std::string line = Format("SPARKLE frame %d:", frame);
    Draw(test, reflection, scene, 1.f, [&](const char* pass, const Picture& picture) {
      float highest = 0.f;
      for (const Float4& texel : test.Read(picture)) highest = (std::max)(highest, texel[0]);
      line += Format(" %s %.3f", pass, highest);
      if (std::string(pass) == "3222F1EF") {
        largest.push_back(highest);
      }
    });
    if (frame == 0 || frame >= 9) {
      std::printf("%s\n", line.c_str());
    }
  }
  const auto [low, high] = std::minmax_element(largest.end() - 6, largest.end());
  std::printf("SPARKLE the finished reflection's brightest pixel over the last 6 frames: %.3f to %.3f\n", *low, *high);
}

void Same(Test& test, const std::filesystem::path& ours) {
  const std::vector<char> text = test.Bytes(ours);
  const auto our_trace = test.Compute(std::string(text.begin(), text.end()));
  std::mt19937 random(83);
  const auto pick = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  constexpr std::array<uint32_t, 2> SIZE = {1280u, 720u};
  for (uint32_t round = 0; round < 12; ++round) {
    const Room room = {.floor = pick(-260.f, -40.f), .wall = pick(120.f, 900.f)};
    const float bumps = pick(0.f, 0.3f);
    const Scene scene = [&] {
      Scene made = MakeScene(test, SIZE, room, [&pick](float, float) { return Uniform(pick(0.f, 20.f), pick(0.f, 20.f), pick(0.f, 20.f)); });
      // Pillars before the wall, so that rays end at edges too.
      std::vector<Float4> depths(static_cast<size_t>(SIZE[0] / 2u) * (SIZE[1] / 2u));
      for (uint32_t y = 0; y < SIZE[1] / 2u; ++y) {
        for (uint32_t x = 0; x < SIZE[0] / 2u; ++x) {
          const float depth = Depth(room, (static_cast<float>(y) + 0.5f) / static_cast<float>(SIZE[1] / 2u));
          depths[(static_cast<size_t>(y) * (SIZE[0] / 2u)) + x] = {depth * (((x / 23u) % 3u == 0u) ? 1.f - bumps : 1.f), 0.f, 0.f, 0.f};
        }
      }
      made.depth = test.MakeFloat(SIZE[0] / 2u, SIZE[1] / 2u, &depths);
      return made;
    }();
    test.view_constants = test.Constants(Test::View(round));
    const auto constants = test.PassConstants(SIZE, 1.f, (round % 3u == 0u) ? 1.f : pick(0.2f, 1.f), false);
    const std::vector<ID3D11ShaderResourceView*> inputs = {scene.depth.srv.Get(), scene.light.srv.Get(), scene.depth.srv.Get()};
    const Picture game = test.MakeFloat(SIZE[0], SIZE[1]);
    const Picture mine = test.MakeFloat(SIZE[0], SIZE[1]);
    test.Dispatch(test.trace.Get(), constants, inputs, game);
    test.Dispatch(our_trace.Get(), constants, inputs, mine);
    const auto a = test.Read(game);
    const auto b = test.Read(mine);
    size_t hits = 0;
    size_t apart = 0;
    for (size_t index = 0; index < a.size(); ++index) {
      hits += (a[index][3] > 0.f) ? 1u : 0u;
      float worst = 0.f;
      for (size_t channel = 0; channel < 4; ++channel) worst = (std::max)(worst, std::abs(a[index][channel] - b[index][channel]));
      apart += (worst > 1e-3f) ? 1u : 0u;
    }
    // A ray right at the depth test's edge may round to the other side.
    Row(hits > 20000u && apart * 2000u < hits, Format("9 same, room %u: %zu pixels with a ray's hit, %zu differ", round, hits, apart));
  }
}

void DrawPicture(Test& test, const std::filesystem::path& file) {
  constexpr std::array<uint32_t, 2> SIZE = {1920u, 1080u};
  // Lanterns low on a dark wall, each with a dim halo; warm, blue and a small very bright one.
  struct Lamp {
    float u, v, radius;
    std::array<float, 3> light;
  };
  constexpr std::array<Lamp, 5> LAMPS = {{{0.16f, 0.695f, 0.016f, {9.f, 4.2f, 1.1f}},
                                          {0.34f, 0.685f, 0.010f, {3.f, 2.1f, 1.0f}},
                                          {0.52f, 0.700f, 0.018f, {2.2f, 5.f, 12.f}},
                                          {0.70f, 0.690f, 0.006f, {24.f, 20.f, 14.f}},
                                          {0.86f, 0.690f, 0.014f, {7.f, 1.6f, 0.8f}}}};
  const auto light = [&LAMPS](float u, float v) {
    Float4 sum = {0.004f + (0.010f * u), 0.005f + (0.008f * u), 0.009f + (0.012f * (1.f - u)), 1.f};
    for (const Lamp& lamp : LAMPS) {
      const float distance = std::hypot((u - lamp.u) * ASPECT, v - lamp.v);
      const float share = (distance < lamp.radius) ? 1.f : 0.006f * std::exp(-(distance - lamp.radius) * 9.f);
      for (size_t channel = 0; channel < 3; ++channel) sum[channel] += lamp.light[channel] * share;
    }
    return sum;
  };
  const Scene scene = MakeScene(test, SIZE, {}, light);
  Reflection reflection(test, SIZE, false);
  for (int frame = 0; frame < 12; ++frame) {
    Draw(test, reflection, scene, 1.f);
  }
  const auto mirrored = test.Read(reflection.Result());
  std::ofstream output(file, std::ios::binary);
  for (uint32_t y = 0; y < SIZE[1]; ++y) {
    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(SIZE[1]);
    for (uint32_t x = 0; x < SIZE[0]; ++x) {
      Float4 pixel = light((static_cast<float>(x) + 0.5f) / static_cast<float>(SIZE[0]), v);
      if (Depth({}, v) < WALL) {
        // Water that is all mirror: the game's water shader multiplies by the picture's strength too (0xE214B025).
        const Float4& texel = mirrored[(static_cast<size_t>(y) * SIZE[0]) + x];
        for (size_t channel = 0; channel < 3; ++channel) pixel[channel] = texel[channel] * texel[3];
      }
      output.write(reinterpret_cast<const char*>(pixel.data()), 12);
    }
  }
}

}  // namespace

int main(int argc, char** argv) try {
  std::string arm;
  std::filesystem::path picture;
  std::filesystem::path ours;
  Test test;
  for (int index = 1; index + 1 < argc; index += 2) {
    const std::string name = argv[index];
    if (name == "-arm") arm = argv[index + 1];
    if (name == "-shaders") test.shaders = argv[index + 1];
    if (name == "-ours") ours = argv[index + 1];
    if (name == "-picture") picture = argv[index + 1];
  }
  if (arm != "addon" && arm != "game") throw std::runtime_error("-arm addon or game");
  const bool addon = (arm == "addon");

  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"tw_tales_light_pictures"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowW(window_class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 1280, 720, nullptr, nullptr, window_class.hInstance, nullptr);
  const auto card = tw_test::Adapter();
  Check(card.As(&test.adapter), "adapter");
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(card.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION,
                               test.device.GetAddressOf(), nullptr, test.context.GetAddressOf()))) {
    Check(D3D11CreateDevice(card.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, test.device.GetAddressOf(), nullptr,
                            test.context.GetAddressOf()), "device");
  }
  test.device.As(&test.messages);
  ComPtr<IDXGIFactory2> factory;
  Check(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "factory");
  const DXGI_SWAP_CHAIN_DESC1 chain = {.Width = SCREEN[0], .Height = SCREEN[1], .Format = DXGI_FORMAT_R10G10B10A2_UNORM, .SampleDesc = {.Count = 1},
                                       .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 2, .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD};
  Check(factory->CreateSwapChainForHwnd(test.device.Get(), window, &chain, nullptr, nullptr, test.swap_chain.GetAddressOf()), "swap chain");

  CD3D11_SAMPLER_DESC sampler(CD3D11_DEFAULT{});
  Check(test.device->CreateSamplerState(&sampler, test.linear_sampler.GetAddressOf()), "sampler");
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  Check(test.device->CreateSamplerState(&sampler, test.point_sampler.GetAddressOf()), "sampler");
  test.trace = test.GameCompute("0xB81E220D");
  test.blur_x = test.GameCompute("0x91EC6207");
  test.blur_y = test.GameCompute("0x3222F1EF");
  test.small_x = test.GameCompute("0x1408A232");
  test.small_y = test.GameCompute("0xCD0979EF");
  test.lighting = test.GamePixel("0xF2A6E883");
  test.half_copy = test.GamePixel("0x3672E8C3");
  test.radial_blur = test.GamePixel("0xA5AFEAB4");
  test.reader = test.Compute("Texture2D<float4> source : register(t0); RWTexture2D<float4> target : register(u0);\n"
                             "[numthreads(8, 8, 1)] void main(uint2 pixel : SV_DispatchThreadID) { target[pixel] = source.Load(int3(pixel, 0)); }");
  test.other = test.Compute("RWTexture2D<unorm float4> target : register(u0);\n"
                            "[numthreads(8, 8, 1)] void main(uint2 pixel : SV_DispatchThreadID) { target[pixel] = 3.f; }");
  // TEXCOORD0 whole, as the game's own vertex shader of the lighting pass (0x69A75D34) gives it.
  const auto screen_code = Test::Compile("struct Output { float4 uv : TEXCOORD0; float4 ray : TEXCOORD1; float4 position : SV_Position; };\n"
                                         "Output main(uint id : SV_VertexID) { Output o; o.uv = float4(id == 1 ? 2 : 0, id == 2 ? 2 : 0, 0, 1); o.ray = float4(1, 0.1f, 0.1f, 0);\n"
                                         "o.position = float4(o.uv.xy * float2(2, -2) + float2(-1, 1), 0, 1); return o; }", "vs_5_0");
  Check(test.device->CreateVertexShader(screen_code->GetBufferPointer(), screen_code->GetBufferSize(), nullptr, test.screen.GetAddressOf()), "vertex shader");
  const auto later_code = Test::Compile("float4 main() : SV_Target { return float4(4, 5, 6, 1); }", "ps_5_0");
  Check(test.device->CreatePixelShader(later_code->GetBufferPointer(), later_code->GetBufferSize(), nullptr, test.later_pass.GetAddressOf()), "pixel shader");
  test.Present();

  Memory(test, addon);  // first: later the driver hands out memory that earlier tests gave back
  Bright(test, addon, false);
  Bright(test, addon, true);
  MirrorFirstFrame(test, addon);
  Dim(test, addon, false);
  if (addon) {
    Dim(test, addon, true);
  }
  Colour(test);
  Lost(test);
  Others(test);
  Sky(test, addon);
  Sparkle(test);
  if (!addon && !ours.empty()) {
    Same(test, ours);
  }
  if (!picture.empty()) {
    DrawPicture(test, picture);
  }
  if (test.messages) {
    size_t errors = 0;
    for (UINT64 index = 0; index < test.messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      test.messages->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> storage(bytes);
      auto* const message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      if (FAILED(test.messages->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
      if (errors++ < 5) {
        std::printf("     %s\n", message->pDescription);
      }
    }
    Row(errors == 0u, Format("8 debug: %zu errors", errors));
  } else {
    std::printf("OPEN 8 debug: no Direct3D debug layer here\n");
  }
  std::printf("%s tw_tales_light_pictures %s: %d failed\n", (failures == 0) ? "PASS" : "FAIL", arm.c_str(), failures);
  return (failures == 0) ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAIL tw_tales_light_pictures: %s\n", error.what());
  return 2;
}
