/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Sharper Ground (src/games/twattila/ground_blend.hlsli) on the graphics card: with the new mix left out the shader is the game's;
 * with it, the paper's formula (Wronski, JCGT 14-1 2025, Listing 1) in double precision is the reference, over the mips read here
 * (row 3) or over each picture's levels as the card itself reads them (rows 6, 7, 11).
 * run.ps1 builds the shaders and the planted ones: each of those must turn its rows red.
 *
 * tests.exe <the game's 0x60A41D54.cso> <the game's 0x9AE10D4F.cso> <folder of run.ps1's .cso>
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <DirectXPackedVector.h>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;
using Texel = std::array<float, 4>;

constexpr int TILE = 1024;         // texels of a picture's side
constexpr int MIPS = 11;
constexpr int SLICES = 16;         // four a layer, the first two of each are drawn
constexpr double READ_BIAS = -0.66;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

[[noreturn]] static void Die(const char* what, HRESULT result = S_OK) {
  std::printf("SET-UP FAILED: %s (%08lx)\n", what, static_cast<unsigned long>(result));
  std::exit(3);
}

static void Check(HRESULT result, const char* what) {
  if (FAILED(result)) Die(what, result);
}

// ---- pictures ----

struct Picture {
  std::array<std::vector<Texel>, MIPS> mips;
};

struct PictureSet {
  std::vector<Picture> slices;
  int side = 0;
  ComPtr<ID3D11ShaderResourceView> view;
};

// Texels as the card has them (half precision), each mip the mean of the one before.
static PictureSet MakePictures(int side, const std::function<Texel(int slice, std::mt19937& random)>& texel_of) {
  PictureSet set = {.slices = std::vector<Picture>(SLICES), .side = side};
  const int mips = static_cast<int>(std::lround(std::log2(side))) + 1;
  std::vector<std::vector<DirectX::PackedVector::XMHALF4>> packed;
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  std::mt19937 random(7);
  for (int slice = 0; slice < SLICES; ++slice) {
    auto& picture = set.slices[slice];
    for (int mip = 0; mip < mips; ++mip) {
      const int size = side >> mip;
      auto& texels = picture.mips[mip];
      texels.resize(static_cast<size_t>(size) * size);
      auto& halves = packed.emplace_back(texels.size());
      for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
          Texel texel = {};
          if (mip == 0) {
            texel = texel_of(slice, random);
          } else {
            const auto& finer = picture.mips[mip - 1];
            for (const int corner : {0, 1, 2, 3}) {
              const Texel& from = finer[static_cast<size_t>(y * 2 + corner / 2) * (size * 2) + x * 2 + corner % 2];
              for (int channel = 0; channel < 4; ++channel) texel[channel] += from[channel] * 0.25f;
            }
          }
          auto& half = halves[static_cast<size_t>(y) * size + x];
          half = DirectX::PackedVector::XMHALF4(texel.data());
          texels[static_cast<size_t>(y) * size + x] = {DirectX::PackedVector::XMConvertHalfToFloat(half.x), DirectX::PackedVector::XMConvertHalfToFloat(half.y),
                                                       DirectX::PackedVector::XMConvertHalfToFloat(half.z), DirectX::PackedVector::XMConvertHalfToFloat(half.w)};
        }
      }
      data.push_back({.pSysMem = halves.data(), .SysMemPitch = static_cast<UINT>(size * sizeof(halves[0]))});
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = static_cast<UINT>(side), .Height = static_cast<UINT>(side), .MipLevels = static_cast<UINT>(mips), .ArraySize = SLICES,
                                     .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  Check(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "the pictures");
  Check(device->CreateShaderResourceView(texture.Get(), nullptr, set.view.GetAddressOf()), "the pictures' view");
  return set;
}

using Value = std::array<double, 4>;

// The mip by its number, wrapped, between texels and between mips.
static Value ReadPicture(const PictureSet& set, int slice, double u, double v, double lod) {
  const int last = static_cast<int>(std::lround(std::log2(set.side)));
  lod = std::clamp(lod, 0., static_cast<double>(last));
  const int lower = (std::min)(static_cast<int>(lod), last);
  Value sum = {};
  for (int mip = lower; mip <= (std::min)(lower + 1, last); ++mip) {
    const double share = (mip == lower ? 1. - (lod - lower) : lod - lower);
    if (share == 0.) continue;
    const int size = set.side >> mip;
    const double x = u * size - 0.5;
    const double y = v * size - 0.5;
    const auto left = static_cast<long long>(std::floor(x));
    const auto top = static_cast<long long>(std::floor(y));
    for (const int corner : {0, 1, 2, 3}) {
      const double part_x = (corner % 2 != 0 ? x - left : 1. - (x - left));
      const double part_y = (corner / 2 != 0 ? y - top : 1. - (y - top));
      const Texel& texel = set.slices[slice].mips[mip][static_cast<size_t>((top + corner / 2) & (size - 1)) * size + ((left + corner % 2) & (size - 1))];
      for (int channel = 0; channel < 4; ++channel) sum[channel] += share * part_x * part_y * texel[channel];
    }
  }
  return sum;
}

// ---- maps of the box ----

struct Map {
  int side = 1;
  std::vector<std::vector<Texel>> mips = {{Texel{}}};
};

static Map Constant(const Texel& texel) { return {.side = 1, .mips = {{texel}}}; }

static Map MapOf(int side, const std::function<Texel(int x, int y)>& texel_of) {
  Map map = {.side = side, .mips = {{}}};
  for (int y = 0; y < side; ++y) {
    for (int x = 0; x < side; ++x) map.mips[0].push_back(texel_of(x, y));
  }
  return map;
}

static ComPtr<ID3D11ShaderResourceView> Upload(const Map& map) {
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (size_t mip = 0; mip < map.mips.size(); ++mip) {
    data.push_back({.pSysMem = map.mips[mip].data(), .SysMemPitch = static_cast<UINT>((map.side >> mip) * sizeof(Texel))});
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = static_cast<UINT>(map.side), .Height = static_cast<UINT>(map.side), .MipLevels = static_cast<UINT>(map.mips.size()), .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Check(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "a map");
  Check(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "a map's view");
  return view;
}

// ---- a draw ----

struct Scene {
  int side = 256;                                          // pixels
  std::array<double, 4> sizes = {9., 9., 9., 9.};          // metres a layer's pictures cover
  std::array<double, 2> step = {9. / TILE, 9. / TILE};     // metres a pixel, along x and along y
  std::array<double, 2> middle = {4.5, 4.5};
  double bias = 0.;                                        // of both samplers of the pictures
  const PictureSet* pictures = nullptr;
  Map weights = Constant({1.f, 1.f, 1.f, 1.f});
  double weights_bias = 0.;                                // of the weights' sampler: an upscaler's -2
  Map index = Constant({0.001f, 0.001f, 0.001f, 0.001f});  // the first picture alone
  float alpha = 1.f;                                       // the alpha map's value
  float far_distance = 1e6f;
  bool added = true;                                       // ONE + ONE
  float cleared = 0.f;
  // The first row's: everything uneven.
  bool uneven = false;
  float turn = 0.f;
};

struct Pass {
  int side = 0;
  std::array<std::vector<Texel>, 3> targets;
  std::array<std::vector<DirectX::PackedVector::XMHALF4>, 3> halves;
};

static ComPtr<ID3D11VertexShader> vertex_shader;
static std::array<ComPtr<ID3D11PixelShader>, 2> read_shaders;  // a picture's level by the colour's sampler, by the normal's

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * sizeof(float)), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  Check(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()), "constants");
  return buffer;
}

static ComPtr<ID3D11SamplerState> Sampler(D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE address, double bias) {
  const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = address, .AddressV = address, .AddressW = address, .MipLODBias = static_cast<float>(bias),
                                   .MaxAnisotropy = (filter == D3D11_FILTER_ANISOTROPIC ? 16u : 1u), .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Check(device->CreateSamplerState(&desc, sampler.GetAddressOf()), "a sampler");
  return sampler;
}

static void Bind(const Scene& scene) {
  const auto at = [](std::vector<float>* values, size_t reg, std::initializer_list<float> four) { std::ranges::copy(four, values->begin() + reg * 4); };
  const auto extent_x = static_cast<float>(scene.step[0] * scene.side / 2.);
  const auto extent_y = static_cast<float>(scene.step[1] * scene.side / 2.);
  const auto texel = 1.f / static_cast<float>(scene.side);
  std::vector<float> camera(36 * 4);
  // A register a column: world = (dot(clip, c21), dot(clip, c22), dot(clip, c23)) / dot(clip, c24). Down the picture is +z.
  at(&camera, 21, {extent_x, 0.f, 0.f, static_cast<float>(scene.middle[0])});
  at(&camera, 23, {0.f, -extent_y, 0.f, static_cast<float>(scene.middle[1])});
  at(&camera, 24, {0.f, 0.f, 0.f, 1.f});
  at(&camera, 27, {static_cast<float>(scene.side), static_cast<float>(scene.side), texel, texel});
  at(&camera, 29, {static_cast<float>(scene.side), static_cast<float>(scene.side), texel, texel});
  std::vector<float> world(8 * 4);
  at(&world, 3, {1000.f, 700.f, 0.f, 0.f});
  std::vector<float> normals(8 * 4);
  at(&normals, 4, {1.f, 1.f, 1.f, 0.f});
  at(&normals, 5, {scene.far_distance, 0.f, 0.f, 0.f});
  std::vector<float> arrays(405 * 4);
  arrays[0] = 32.f;
  for (size_t layer = 0; layer < 4; ++layer) at(&arrays, 1 + layer, {static_cast<float>(scene.sizes[layer]), 0.f, 0.2f + 0.2f * static_cast<float>(layer), 0.f});
  at(&arrays, 403, {100.f, 100.f, 100.f, 100.f});
  std::vector<float> mapping(2048 * 4);  // an array's floats take a register each
  // The first four are the layers themselves; further on every four have an order that no wrong season, climate or section meets.
  for (size_t entry = 0; entry < 128; ++entry) mapping[entry * 4] = static_cast<float>((entry % 4 * (1 + 2 * (entry / 16 % 2)) + entry / 4) % 4);
  std::vector<float> box = {static_cast<float>(scene.middle[0]) - extent_x, static_cast<float>(scene.middle[1]) - extent_y,
                            static_cast<float>(scene.middle[0]) + extent_x, static_cast<float>(scene.middle[1]) + extent_y,
                            scene.turn, 0.f, 0.f, 0.f, 0.f, 1.f, 2.f, 3.f};
  constexpr float FLAT = 0.5f - 0.5f / 255.f;
  Map depth = Constant({0.5f, 0.f, 0.f, 0.f});
  Map tile_normal = Constant({FLAT, FLAT, FLAT, FLAT});
  Map large_normal = tile_normal;
  Map alpha = Constant({scene.alpha, 0.f, 0.f, 0.f});
  Map params = Constant({0.5f, 0.25f, 0.f, 0.f});
  if (scene.uneven) {
    std::mt19937 random(11);
    std::uniform_real_distribution<float> noise(0.f, 1.f);
    const auto noisy = [&](int, int) { return Texel{noise(random), noise(random), noise(random), noise(random)}; };
    // A slope seen at an angle, hills in the depth, one corner outside the box, one where the alpha is under 0.
    at(&camera, 0, {1.f, 5.f, -2.f, 0.f});
    at(&camera, 21, {extent_x, extent_x * 0.3f, extent_x * 0.2f, static_cast<float>(scene.middle[0])});
    at(&camera, 22, {0.1f, 0.4f, 2.f, 0.3f});
    at(&camera, 23, {extent_y * 0.1f, -extent_y, extent_y * 0.3f, static_cast<float>(scene.middle[1])});
    at(&camera, 24, {0.05f, 0.3f, 0.1f, 1.f});
    camera[28 * 4] = 0.25f;
    at(&normals, 4, {0.8f, 0.6f, 0.5f, 0.f});
    at(&normals, 5, {30.f, 0.f, 0.f, 0.f});
    at(&arrays, 401, {3.f, 2.f, 4.f, 0.f});
    at(&arrays, 402, {2.f, 1.f, 0.f, 0.f});
    at(&arrays, 403, {1.f, 100.f, 2.4f, 100.f});
    box[5] = 1.f;
    depth = MapOf(scene.side, [&](int x, int y) { return Texel{0.5f + 0.2f * std::sin(static_cast<float>(x) * 0.03f) * std::cos(static_cast<float>(y) * 0.05f)}; });
    tile_normal = MapOf(64, noisy);
    large_normal = MapOf(64, noisy);
    params = MapOf(32, noisy);
    alpha = MapOf(16, [&](int x, int y) { return Texel{x < 3 && y < 3 ? 0.05f : 0.3f + 0.7f * noise(random)}; });
  }
  const std::array<ComPtr<ID3D11Buffer>, 5> constants = {Constants(camera), Constants(world), Constants(normals), Constants(arrays), Constants(mapping)};
  for (UINT slot = 0; slot < constants.size(); ++slot) context->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  context->VSSetConstantBuffers(5, 1, Constants(box).GetAddressOf());
  const std::array<ComPtr<ID3D11ShaderResourceView>, 9> views = {Upload(depth), Upload(alpha), Upload(scene.weights), Upload(scene.index), Upload(tile_normal),
                                                                Upload(large_normal), Upload(params), scene.pictures->view, scene.pictures->view};
  const auto linear = Sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, 0.);
  for (UINT slot = 0; slot < views.size(); ++slot) {
    context->PSSetShaderResources(slot, 1, views[slot].GetAddressOf());
    context->PSSetSamplers(slot, 1, linear.GetAddressOf());
  }
  context->PSSetSamplers(1, 1, Sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, scene.weights_bias).GetAddressOf());
  context->PSSetSamplers(4, 1, Sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, 0.).GetAddressOf());
  context->PSSetSamplers(6, 1, Sampler(D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, scene.bias).GetAddressOf());
  context->PSSetSamplers(7, 1, Sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, scene.bias).GetAddressOf());
}

// Three RGBA16F targets, as the game's; single: one RGBA32F.
static Pass DrawBound(const Scene& scene, ID3D11PixelShader* shader, bool single = false) {
  Pass pass = {.side = scene.side};
  const UINT count = (single ? 1u : 3u);
  std::array<ComPtr<ID3D11Texture2D>, 3> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 3> views;
  D3D11_TEXTURE2D_DESC desc = {.Width = static_cast<UINT>(scene.side), .Height = static_cast<UINT>(scene.side), .MipLevels = 1, .ArraySize = 1,
                               .Format = (single ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT), .SampleDesc = {.Count = 1},
                               .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::array<ID3D11RenderTargetView*, 3> bound = {};
  for (UINT target = 0; target < count; ++target) {
    Check(device->CreateTexture2D(&desc, nullptr, targets[target].GetAddressOf()), "a target");
    Check(device->CreateRenderTargetView(targets[target].Get(), nullptr, views[target].GetAddressOf()), "a target's view");
    context->ClearRenderTargetView(views[target].Get(), std::array<float, 4>{scene.cleared, scene.cleared, scene.cleared, scene.cleared}.data());
    bound[target] = views[target].Get();
  }
  const D3D11_BLEND_DESC blend_desc = {.RenderTarget = {{.BlendEnable = (scene.added && !single), .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD,
                                                         .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                                         .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  ComPtr<ID3D11BlendState> blend;
  Check(device->CreateBlendState(&blend_desc, blend.GetAddressOf()), "the blend state");
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> raster;
  Check(device->CreateRasterizerState(&raster_desc, raster.GetAddressOf()), "the rasterizer state");
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(scene.side), .Height = static_cast<float>(scene.side), .MaxDepth = 1.f};
  context->OMSetRenderTargets(count, bound.data(), nullptr);
  context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFFu);
  context->RSSetState(raster.Get());
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  for (UINT target = 0; target < count; ++target) {
    ComPtr<ID3D11Texture2D> copy;
    Check(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()), "a copy");
    context->CopyResource(copy.Get(), targets[target].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a copy's read");
    for (int y = 0; y < scene.side; ++y) {
      const auto* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
      for (int x = 0; x < scene.side; ++x) {
        if (single) {
          pass.targets[target].push_back(reinterpret_cast<const Texel*>(row)[x]);
          continue;
        }
        const auto& half = reinterpret_cast<const DirectX::PackedVector::XMHALF4*>(row)[x];
        pass.halves[target].push_back(half);
        pass.targets[target].push_back({DirectX::PackedVector::XMConvertHalfToFloat(half.x), DirectX::PackedVector::XMConvertHalfToFloat(half.y),
                                        DirectX::PackedVector::XMConvertHalfToFloat(half.z), DirectX::PackedVector::XMConvertHalfToFloat(half.w)});
      }
    }
    context->Unmap(copy.Get(), 0);
  }
  return pass;
}

static Pass Draw(const Scene& scene, ID3D11PixelShader* shader) {
  Bind(scene);
  return DrawBound(scene, shader);
}

// ---- the reference: brief section 3 in double precision ----

// What the shader makes of the box's maps at a pixel, one texel a pixel or one for all.
struct Mix {
  std::array<double, 4> weight;    // over their length
  std::array<double, 4> fraction;
  std::array<int, 4> slice;
};

static Mix MixAt(const Scene& scene, int x, int y) {
  const auto texel_at = [&](const Map& map) { return map.mips[0][map.side == 1 ? 0 : static_cast<size_t>(y) * map.side + x]; };
  const Texel weights = texel_at(scene.weights);
  const Texel index = texel_at(scene.index);
  Mix mix = {};
  double square = 0.;
  for (const float weight : weights) square += static_cast<double>(weight) * weight;
  for (int layer = 0; layer < 4; ++layer) {
    mix.weight[layer] = weights[layer] / std::sqrt(square);
    const double place = (std::max)(static_cast<double>(index[layer]) - 0.001, 0.) * 3.;
    mix.fraction[layer] = place - std::floor(place);
    mix.slice[layer] = layer * 4 + static_cast<int>(place);
  }
  return mix;
}

static Value Unpacked(const Value& texel) {
  const double x = (texel[3] + 0.5 / 255.) * 2. - 1.;
  const double z = (texel[1] + 0.5 / 255.) * 2. - 1.;
  return {x, std::sqrt((std::max)(1. - x * x - z * z, 0.)), z, 0.};
}

struct Bands {
  double finest = 0.;                 // on the ground: 0 is the smallest picture's finest mip
  double size_step = 0.;
  double sampler_level = 0.;          // the spec's formula and the sampler's bias
  std::array<double, 5> level = {};   // on the ground
};

static Bands BandsOf(const Scene& scene, int layer, bool is_normal) {
  Bands bands;
  const double texels_x = scene.step[0] / scene.sizes[layer] * scene.pictures->side;
  const double texels_y = scene.step[1] / scene.sizes[layer] * scene.pictures->side;
  // D3D11.3 spec 7.18.11: the long side over the ratio (at most 16) with anisotropy, the long side without.
  const double major = (std::max)(texels_x, texels_y);
  const double minor = (std::min)(texels_x, texels_y);
  bands.sampler_level = std::log2(is_normal ? major : (std::max)(minor, major / 16.)) + scene.bias;
  bands.size_step = std::log2(scene.sizes[layer] / *std::ranges::min_element(scene.sizes));
  bands.finest = (std::max)(bands.sampler_level + (is_normal ? 0. : READ_BIAS), 0.) + bands.size_step;
  for (int band = 0; band < 5; ++band) bands.level[band] = (std::max)(bands.finest, (std::min)(bands.finest + band, 4.));
  return bands;
}

// read(layer, second, band): that picture's level of the band.
static Value Blend(const Mix& mix, const std::array<Bands, 4>& bands, bool is_normal, const std::function<Value(int layer, int second, int band)>& read) {
  std::array<double, 8> weights;
  double sum = 0.;
  for (int picture = 0; picture < 8; ++picture) {
    weights[picture] = mix.weight[picture / 2] * (picture % 2 != 0 ? mix.fraction[picture / 2] : 1. - mix.fraction[picture / 2]);
    sum += weights[picture];
  }
  const double largest = *std::ranges::max_element(weights);
  Value blended = {};
  for (int picture = 0; picture < 8; ++picture) {
    if (weights[picture] <= 0.) continue;
    const Bands& own = bands[picture / 2];
    std::array<Value, 6> levels = {};
    for (int band = 0; band < 5; ++band) levels[band] = (is_normal ? Unpacked(read(picture / 2, picture % 2, band)) : read(picture / 2, picture % 2, band));
    for (int band = 0; band < 5; ++band) {
      const double power = std::exp2((std::max)(4. - own.level[band], 0.));
      double powers = 0.;
      for (const double weight : weights) powers += std::pow(weight / largest, power);
      for (int channel = 0; channel < 3; ++channel) blended[channel] += (levels[band][channel] - levels[band + 1][channel]) * std::pow(weights[picture] / largest, power) / powers;
    }
  }
  for (int channel = 0; channel < 3; ++channel) blended[channel] = sum * std::clamp(blended[channel], (is_normal ? -1. : 0.), 1.);
  return blended;
}

// A picture of a layer at one of the blend's levels by the card alone, bound as `scene` is: at the level that the sampler's by the spec's
// formula and its bias ask for, never by the query.
static std::vector<Texel> CardRead(const Scene& scene, const Bands& bands, int layer, int second, int band, bool is_normal) {
  // The first is the game's own read.
  const double scale = (band == 0 ? 0. : std::exp2(bands.level[band] - bands.size_step - bands.sampler_level));
  context->PSSetConstantBuffers(6, 1, Constants({static_cast<float>(scale), static_cast<float>(scene.sizes[layer]), static_cast<float>(layer * 4 + second), 0.f}).GetAddressOf());
  return DrawBound(scene, read_shaders[is_normal ? 1 : 0].Get(), true).targets[0];
}

// The colour's target and the normal's, for a flat tile and large normal and no far fade. by_card: the levels as the card reads them.
// The mips read here in double precision are up to .0024 from what a card gives that keeps to the spec (place and level in steps of
// 1 / 256, D3D11.3 7.18.16.1; most where the pictures are magnified), and the colour's 16x sampler is the maker's own.
static std::array<std::vector<Value>, 2> Reference(const Scene& scene, bool by_card) {
  std::array<std::vector<Value>, 2> result;
  for (const bool is_normal : {false, true}) {
    std::array<Bands, 4> bands;
    for (int layer = 0; layer < 4; ++layer) bands[layer] = BandsOf(scene, layer, is_normal);
    std::array<std::array<std::array<std::vector<Texel>, 5>, 2>, 4> reads;
    if (by_card) {
      Bind(scene);
      for (int layer = 0; layer < 4; ++layer) {
        for (int second = 0; second < 2; ++second) {
          for (int band = 0; band < 5; ++band) {
            // Not read twice: the shader keeps the finer one there.
            const bool is_new = band == 0 || bands[layer].level[band] > bands[layer].level[band - 1];
            reads[layer][second][band] = (is_new ? CardRead(scene, bands[layer], layer, second, band, is_normal) : reads[layer][second][band - 1]);
          }
        }
      }
    }
    for (int y = 0; y < scene.side; ++y) {
      for (int x = 0; x < scene.side; ++x) {
        const Mix mix = MixAt(scene, x, y);
        const double world_x = scene.middle[0] + (x + 0.5 - scene.side / 2) * scene.step[0];
        const double world_z = scene.middle[1] + (y + 0.5 - scene.side / 2) * scene.step[1];
        Value value = Blend(mix, bands, is_normal, [&](int layer, int second, int band) {
          if (by_card) {
            const Texel& texel = reads[layer][second][band][static_cast<size_t>(y) * scene.side + x];
            return Value{texel[0], texel[1], texel[2], texel[3]};
          }
          return ReadPicture(*scene.pictures, mix.slice[layer] + second, world_x / scene.sizes[layer], world_z / scene.sizes[layer],
                             bands[layer].level[band] - bands[layer].size_step);
        });
        if (is_normal) {
          const double length = std::sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
          value = {value[0] / length, 1., -value[2] / length, 0.};
        }
        result[is_normal ? 1 : 0].push_back(value);
      }
    }
  }
  return result;
}

// ---- the rows ----

static bool quiet = false;  // the planted runs say one line a row

static bool Row(const char* row, const std::string& what, double value, double bar, bool at_least = false) {
  const bool passes = (at_least ? value >= bar : value <= bar);  // a NaN fails
  if (!quiet || !passes) std::printf("  %s row %s: %s: %.3g (bar: %s %.3g)\n", (passes ? "ok  " : "RED "), row, what.c_str(), value, (at_least ? "at least" : "at most"), bar);
  return passes;
}

// The largest difference over the colour (target 0) or the normal (target 1).
template <typename Other>
static double Largest(const Pass& pass, int target, const Other& other) {
  double largest = 0.;
  for (size_t pixel = 0; pixel < pass.targets[target].size(); ++pixel) {
    for (int channel = 0; channel < 3; ++channel) {
      const double difference = std::abs(static_cast<double>(pass.targets[target][pixel][channel]) - static_cast<double>(other[pixel][channel]));
      if (!(difference <= largest)) largest = (std::isnan(difference) ? INFINITY : difference);
    }
  }
  return largest;
}

static bool IsFinite(const Pass& pass) {
  return std::ranges::all_of(pass.targets, [](const auto& target) {
    return std::ranges::all_of(target, [](const Texel& texel) { return std::ranges::all_of(texel, [](float value) { return std::isfinite(value); }); });
  });
}

struct Shaders {
  ComPtr<ID3D11PixelShader> blend;
  ComPtr<ID3D11PixelShader> levels;  // the sampler's levels written out: colour in target 0, normal in target 1
};

static PictureSet soft;     // noise .4 to .6, a colour each
static PictureSet strong;   // noise 0 to 1
static PictureSet even;     // one value everywhere
static PictureSet far_rock; // the first layer one value, the others noise
static ComPtr<ID3D11PixelShader> game;
static std::map<std::string, std::array<std::vector<Value>, 2>> references;

static const std::array<std::vector<Value>, 2>& ReferenceOf(const std::string& name, const Scene& scene, bool by_card) {
  const auto found = references.find(name);
  return (found != references.end() ? found : references.emplace(name, Reference(scene, by_card)).first)->second;
}

static Map AllMixes(int side) {
  std::mt19937 random(3);
  std::uniform_real_distribution<float> value(0.02f, 1.f);
  return MapOf(side, [&](int, int) { return Texel{value(random), value(random), value(random), value(random)}; });
}

// Between a layer's first two pictures, anywhere.
static Map AllFractions(int side) {
  std::mt19937 random(5);
  std::uniform_real_distribution<float> value(0.0015f, 0.333f);
  return MapOf(side, [&](int, int) { return Texel{value(random), value(random), value(random), value(random)}; });
}

// Four pictures that take turns over the target, as the design's processor check had them; the least part is 1e-4 (the
// game reads a picture of under 1e-5 at one place).
static Map Ramps(int side) {
  return MapOf(side, [=](int x, int y) {
    const float a = 0.01f + 0.98f * std::abs(2.f * static_cast<float>(x) / static_cast<float>(side) - 1.f);
    const float b = 0.01f + 0.98f * std::abs(2.f * static_cast<float>(y) / static_cast<float>(side) - 1.f);
    return Texel{(1.f - a) * (1.f - b), a * (1.f - b), (1.f - a) * b, a * b};
  });
}

static std::string Text(const char* format, auto... values) {
  std::array<char, 160> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

static bool AgainstReference(const char* row, const std::string& name, const Scene& scene, const Shaders& shaders, bool by_card) {
  const Pass pass = Draw(scene, shaders.blend.Get());
  const auto& reference = ReferenceOf(std::string(row) + name, scene, by_card);
  const bool color = Row(row, name + ", colour against the reference", Largest(pass, 0, reference[0]), 2e-3);
  return Row(row, name + ", normal against the reference", Largest(pass, 1, reference[1]), 2e-3) && color;
}

static bool Row2(const Shaders& shaders) {
  bool passes = true;
  for (const double lod : {0., 1.3, -2.}) {
    Scene scene = {.step = {9. / TILE * std::exp2(lod), 9. / TILE * std::exp2(lod)}, .pictures = &soft, .weights = Constant({0.f, 0.7f, 0.f, 0.f})};
    const Pass theirs = Draw(scene, game.Get());
    const Pass ours = Draw(scene, shaders.blend.Get());
    passes = Row("2", Text("one picture alone, lod %.1f, colour against the game's", lod), Largest(ours, 0, theirs.targets[0]), 1e-3) && passes;
    passes = Row("2", Text("one picture alone, lod %.1f, normal against the game's", lod), Largest(ours, 1, theirs.targets[1]), 1e-3) && passes;
  }
  return passes;
}

static bool Row3(const Shaders& shaders) {
  return AgainstReference("3", "every mix of four, one texel a pixel", {.side = 512, .pictures = &soft, .weights = AllMixes(512), .index = AllFractions(512)}, shaders, false);
}

static Scene WholePicture() { return {.side = TILE, .pictures = &soft, .weights = Ramps(TILE)}; }

static bool Row4(const Shaders& shaders) {
  const Scene scene = WholePicture();
  const Pass theirs = Draw(scene, game.Get());
  const Pass ours = Draw(scene, shaders.blend.Get());
  double most = 0.;
  for (int channel = 0; channel < 3; ++channel) {
    double sums[2] = {};
    for (size_t pixel = 0; pixel < ours.targets[0].size(); ++pixel) {
      sums[0] += ours.targets[0][pixel][channel];
      sums[1] += theirs.targets[0][pixel][channel];
    }
    most = (std::max)(most, std::abs(sums[0] / sums[1] - 1.) * 100.);
  }
  return Row("4", "average colour of a whole picture against the game's, per cent", most, 0.5);
}

// The card's reads that rows 6, 7 and 11 are judged by, against the mips by their numbers: the first layer's first picture, every level.
// The bar for the trilinear sampler: steps of 1 / 256 in x, in y and between mips, each of the noise's .2 (.0024), and the .005 of a
// level that the card's own level is off (row 7b) of the .1 between two mips. For the colour's 16x sampler: half a level off gives .012
// (lod 3.5) to .06, .01 is under it. It may take a square pixel for one a little longer on one side (7.18.11 allows approximations of the
// footprint for that filter alone): .004 at lod .5 with bias -2.
static bool ReadsAreTheMips(const std::string& name, const Scene& scene) {
  std::array<double, 2> most = {};
  Bind(scene);
  for (const int is_normal : {0, 1}) {
    const Bands bands = BandsOf(scene, 0, is_normal != 0);
    for (int band = 0; band < 5; ++band) {
      const auto read = CardRead(scene, bands, 0, 0, band, is_normal != 0);
      for (int y = 0; y < scene.side; ++y) {
        for (int x = 0; x < scene.side; ++x) {
          const Value mip = ReadPicture(*scene.pictures, 0, (scene.middle[0] + (x + 0.5 - scene.side / 2) * scene.step[0]) / scene.sizes[0],
                                        (scene.middle[1] + (y + 0.5 - scene.side / 2) * scene.step[1]) / scene.sizes[0], bands.level[band] - bands.size_step);
          for (int channel = 0; channel < 4; ++channel) {
            most[is_normal] = (std::max)(most[is_normal], std::abs(read[static_cast<size_t>(y) * scene.side + x][channel] - mip[channel]));
          }
        }
      }
    }
  }
  const bool is_color_right = Row("6", name + ", the 16x sampler's reads against the mips", most[0], 1e-2);
  return Row("6", name + ", the trilinear sampler's reads against the mips", most[1], 3e-3) && is_color_right;
}

// What is left of a picture's finest band: the pixels less their means of 2 x 2, enlarged between the means.
static double FinestBand(const std::vector<double>& pixels, int side) {
  const int half = side / 2;
  std::vector<double> means(static_cast<size_t>(half) * half);
  for (int y = 0; y < side; ++y) {
    for (int x = 0; x < side; ++x) means[static_cast<size_t>(y / 2) * half + x / 2] += pixels[static_cast<size_t>(y) * side + x] / 4.;
  }
  double sum = 0.;
  double square = 0.;
  for (int y = 0; y < side; ++y) {
    for (int x = 0; x < side; ++x) {
      const int near_x = x / 2;
      const int near_y = y / 2;
      const int far_x = (near_x + (x % 2 != 0 ? 1 : -1) + half) % half;
      const int far_y = (near_y + (y % 2 != 0 ? 1 : -1) + half) % half;
      const auto mean = [&](int at_x, int at_y) { return means[static_cast<size_t>(at_y) * half + at_x]; };
      const double value = pixels[static_cast<size_t>(y) * side + x]
                           - (0.5625 * mean(near_x, near_y) + 0.1875 * (mean(far_x, near_y) + mean(near_x, far_y)) + 0.0625 * mean(far_x, far_y));
      sum += value;
      square += value * value;
    }
  }
  const double count = static_cast<double>(side) * side;
  return square / count - (sum / count) * (sum / count);
}

static bool Row5(const Shaders& shaders) {
  const Scene scene = WholePicture();
  const auto luminance = [](const auto& texel) { return 0.2126 * texel[0] + 0.7152 * texel[1] + 0.0722 * texel[2]; };
  const auto contrast = [&](const Pass& pass, bool by_weights) {
    std::vector<double> pixels;
    double own = 0.;
    std::array<double, 4> shares = {};
    for (int y = 0; y < scene.side; ++y) {
      for (int x = 0; x < scene.side; ++x) {
        const Mix mix = MixAt(scene, x, y);
        const double sum = mix.weight[0] + mix.weight[1] + mix.weight[2] + mix.weight[3];
        pixels.push_back(luminance(pass.targets[0][pixels.size()]) / sum);
        for (int layer = 0; layer < 4; ++layer) shares[layer] += mix.weight[layer] / sum / (static_cast<double>(scene.side) * scene.side);
      }
    }
    if (!by_weights) return FinestBand(pixels, scene.side);
    for (int layer = 0; layer < 4; ++layer) {
      std::vector<double> alone;
      for (const Texel& texel : scene.pictures->slices[static_cast<size_t>(layer) * 4].mips[0]) alone.push_back(luminance(texel));
      own += shares[layer] * FinestBand(alone, scene.side);
    }
    return own;
  };
  const Pass theirs = Draw(scene, game.Get());
  const Pass ours = Draw(scene, shaders.blend.Get());
  const double own = contrast(ours, true);
  if (!quiet) std::printf("  the game's mix keeps %.2f of the finest band's contrast\n", std::sqrt(contrast(theirs, false) / own));
  return Row("5", "contrast of the finest band against one picture alone", std::sqrt(contrast(ours, false) / own), 0.90, true);
}

static bool Row6(const Shaders& shaders) {
  bool passes = true;
  for (const double bias : {0., -2.}) {
    // 0.4 beside 0.5: a pixel's side of 2.085 or 8.34 texels in place of 2.235 or 8.94, which lie on half a step of 1 / 64 of their power of two.
    for (const double lod : {0.4, 0.5, 1.3, 3.5, 5., -2., -5.}) {
      const double step = 9. / TILE * std::exp2(lod - READ_BIAS - bias);
      const Scene scene = {.step = {step, step}, .bias = bias, .pictures = &soft, .weights = AllMixes(256), .index = AllFractions(256)};
      const std::string name = Text("colour at lod %.1f, sampler bias %.0f", lod, bias);
      passes = AgainstReference("6", name, scene, shaders, true) && passes;
      if (!quiet) passes = ReadsAreTheMips(name, scene) && passes;  // nothing of the shader's in it
      if (!quiet && lod == 0.5) {
        // The mix against the mips by their numbers, not the card's reads. The 16x sampler takes this square pixel for one of 65 : 64: two
        // reads 1 / 128 pixel to either side, the level by the area. Worked out: .0032, with bias -2 .0091. The bar adds .0028, the most
        // that steps of 1 / 256 give at row 6's other levels.
        const double expected = (bias == 0. ? 0.0032 : 0.0091);
        passes = Row("6", name + Text(", colour against the mips, %.4f expected", expected), Largest(Draw(scene, shaders.blend.Get()), 0, ReferenceOf("6 mips " + name, scene, false)[0]), expected + 0.0028) && passes;
      }
      if (lod == 5.) {
        const Pass theirs = Draw(scene, game.Get());
        passes = Row("6", Text("lod 5, sampler bias %.0f, colour against the game's", bias), Largest(Draw(scene, shaders.blend.Get()), 0, theirs.targets[0]), 2e-3) && passes;
      }
    }
  }
  return passes;
}

static Scene FlatView(double lod, double bias, const PictureSet* pictures = &strong) {
  const double step = 9. / TILE * std::exp2(lod - READ_BIAS - bias);
  return {.step = {step, step * 8.}, .bias = bias, .pictures = pictures, .weights = AllMixes(256)};
}

static bool Row7(const Shaders& shaders) {
  bool passes = true;
  for (const double bias : {0., -2.}) {
    for (const double lod : {-5., -2., 0., 1.3}) {
      const Scene scene = FlatView(lod, bias);
      const std::string name = Text("seen flat 1 : 8, colour at lod %.1f, sampler bias %.0f", lod, bias);
      // The game's own read has its line of reads as long as the pixel, whatever its bias: a bias moves the mip alone (spec 7.18.11).
      const auto& reference = ReferenceOf("7" + name, scene, true);
      passes = Row("7", name + ", against the reference", Largest(Draw(scene, shaders.blend.Get()), 0, reference[0]), 1e-2) && passes;
      // The normals, whose levels go by the pixel's long side; over pictures whose normals never lie flat (y is a root).
      const Scene slopes = FlatView(lod, bias, &soft);
      const auto& slopes_reference = ReferenceOf("7 normal " + name, slopes, true);
      passes = Row("7", name + ", the normal against the reference", Largest(Draw(slopes, shaders.blend.Get()), 1, slopes_reference[1]), 1e-2) && passes;
    }
  }
  return passes;
}

static bool Row7b(const Shaders& shaders) {
  bool passes = true;
  for (const double bias : {0., -2.}) {
    for (const double lod : {-5., -2., 0., 1.3}) {
      const Scene scene = FlatView(lod, bias);
      const Pass pass = Draw(scene, shaders.levels.Get());
      for (const int target : {0, 1}) {
        const double expected = BandsOf(scene, 0, target == 1).sampler_level;
        double most = 0.;
        for (const Texel& texel : pass.targets[target]) most = (std::max)(most, std::abs(texel[0] - expected));
        passes = Row("7b", Text("the query for the %s's sampler, level %.2f by the spec, bias %.0f", (target == 1 ? "normal" : "colour"), expected, bias), most, 0.1) && passes;
      }
    }
  }
  return passes;
}

// One texel without any weight, the coarser mips with the third layer's alone.
static Scene Hole() {
  Scene scene = {.pictures = &soft, .weights = AllMixes(256)};
  scene.weights.mips[0][100 * 256 + 100] = {};
  for (int side = 128; side != 0; side /= 2) scene.weights.mips.emplace_back(static_cast<size_t>(side) * side, Texel{0.f, 0.f, 0.6f, 0.f});
  return scene;
}

static bool Row8(const Shaders& shaders) {
  bool passes = true;
  const auto finite = [&](const char* name, const Pass& pass) { passes = Row("8", std::string(name) + ": values that are not finite", (IsFinite(pass) ? 0. : 1.), 0.) && passes; };
  const auto largest_color = [](const Pass& pass) { return Largest(pass, 0, std::vector<Value>(pass.targets[0].size())); };
  Scene scene = {.pictures = &soft, .weights = Constant({})};
  Pass pass = Draw(scene, shaders.blend.Get());
  finite("no weight in any mip", pass);
  passes = Row("8", "no weight in any mip: colour", largest_color(pass), 0.) && passes;
  // An alpha of 0 to the bit: the card's own rounding of 1.1 x - 0.1 decides at which value.
  scene = {.pictures = &soft, .weights = AllMixes(256), .added = false, .cleared = 7.f};
  int drawn = 0;
  scene.alpha = 1.f / 11.f;
  for (int step = 0; step < 4; ++step) scene.alpha = std::nextafter(scene.alpha, 0.f);
  for (int step = 0; step < 9; ++step, scene.alpha = std::nextafter(scene.alpha, 1.f)) {
    pass = Draw(scene, shaders.blend.Get());
    if (pass.targets[0][0][3] == 7.f) continue;  // thrown away
    drawn += (pass.targets[0][0][3] == 0.f ? 1 : 0);
    finite("alpha at 1 / 11", pass);
    passes = Row("8", "alpha at 1 / 11: colour", largest_color(pass), 1e-6) && passes;
  }
  passes = Row("8", "draws with an alpha of 0 that are kept", drawn, 1., true) && passes;
  scene = Hole();
  pass = Draw(scene, shaders.blend.Get());
  finite("a hole of one texel", pass);
  scene.weights = Constant({0.f, 0.f, 0.6f, 0.f});
  const Pass filled = Draw(scene, game.Get());
  double most = 0.;
  for (int target : {0, 1}) {
    for (int channel = 0; channel < 3; ++channel) most = (std::max)(most, std::abs(static_cast<double>(pass.targets[target][100 * 256 + 100][channel]) - filled.targets[target][100 * 256 + 100][channel]));
  }
  passes = Row("8", "a hole of one texel: against the picture that the next mip's weights give", most, 2e-3) && passes;
  // As wide as the map: its last mip alone has weights, which a sampler biased by -2 gives at level 10.
  scene = {.pictures = &soft, .weights = {.side = 256, .mips = {}}, .weights_bias = -2.};
  for (int side = 256; side != 0; side /= 2) scene.weights.mips.emplace_back(static_cast<size_t>(side) * side, Texel{0.f, 0.f, (side == 1 ? 0.6f : 0.f), 0.f});
  pass = Draw(scene, shaders.blend.Get());
  finite("a hole as wide as the map", pass);
  passes = Row("8", "a hole as wide as the map, its sampler biased by -2: colour against the picture that the last mip's weights give", Largest(pass, 0, filled.targets[0]), 2e-3) && passes;
  for (const auto& [name, weights, sum] : {std::tuple{"one weight", Texel{0.f, 0.f, 0.3f, 0.f}, 1.}, std::tuple{"two equal", Texel{0.3f, 0.f, 0.3f, 0.f}, std::sqrt(2.)},
                                           std::tuple{"four equal", Texel{0.3f, 0.3f, 0.3f, 0.3f}, 2.}}) {
    pass = Draw({.pictures = &even, .weights = Constant(weights), .index = AllFractions(256)}, shaders.blend.Get());
    finite(name, pass);
    passes = Row("8", std::string(name) + ": pictures of .5 give .5 x the sum of the weights", Largest(pass, 0, std::vector<Value>(pass.targets[0].size(), Value{sum / 2, sum / 2, sum / 2, 0.})), 1e-3) && passes;
  }
  return passes;
}

static bool Row10(const Shaders& shaders) {
  bool passes = true;
  for (const float share : {0.6f, 0.4f}) {
    for (const double lod : {0., 2., 4.5}) {
      const double step = 9. / TILE * std::exp2(lod - READ_BIAS);
      const Scene scene = {.sizes = {9., 1200.1, 1200.1, 1200.1}, .step = {step, step}, .pictures = &far_rock, .weights = Constant({share, 1.f - share, 0.f, 0.f})};
      const Pass theirs = Draw(scene, game.Get());
      const Pass ours = Draw(scene, shaders.blend.Get());
      for (const int target : {0, 1}) {
        passes = Row("10", Text("9 m beside 1200.1 m, %.1f of it 9 m at lod %.1f, %s against the game's mix", share, lod, (target == 1 ? "normal" : "colour")), Largest(ours, target, theirs.targets[target]), 1e-3) && passes;
      }
    }
  }
  return passes;
}

static bool Row11(const Shaders& shaders) {
  bool passes = true;
  for (const float share : {0.6f, 0.4f}) {
    for (const double lod : {0., 1.3, 2., 3.5, 4.5}) {
      const double step = 9. / TILE * std::exp2(lod - READ_BIAS);
      passes = AgainstReference("11", Text("9 m beside 40.1 m, %.1f of it 9 m at lod %.1f", share, lod),
                                {.sizes = {9., 40.1, 40.1, 40.1}, .step = {step, step}, .pictures = &soft, .weights = Constant({share, 1.f - share, 0.f, 0.f})}, shaders, true) && passes;
    }
  }
  return passes;
}

static bool Row12(const Shaders& shaders) {
  std::array<Pass, 2> passes;
  for (const int large : {0, 1}) {
    const double factor = (large != 0 ? 64. : 1.);
    const double step = 8. / TILE * 1.5 * factor;
    passes[large] = Draw({.sizes = {8. * factor, 8. * factor, 8. * factor, 8. * factor}, .step = {step, step}, .middle = {4. * factor, 4. * factor}, .pictures = &soft,
                          .weights = AllMixes(256), .index = AllFractions(256), .far_distance = 65536.f * static_cast<float>(factor)}, shaders.blend.Get());
  }
  int differences = 0;
  for (const int target : {0, 1, 2}) {
    for (size_t pixel = 0; pixel < passes[0].halves[target].size(); ++pixel) differences += (std::memcmp(&passes[0].halves[target][pixel], &passes[1].halves[target][pixel], 8) == 0 ? 0 : 1);
  }
  return Row("12", "all sizes 512 against all sizes 8: pixels that differ", differences, 0.);
}

static bool Row13(const Shaders& shaders) {
  // The second layer ends between the two columns of a block.
  const double step = 9. / TILE * 3.;
  const Scene scene = {.step = {step, step}, .pictures = &soft, .weights = MapOf(256, [](int x, int) { return Texel{1.f, (x > 100 ? 0.5f : 0.f), 0.f, 0.f}; })};
  const Pass pass = Draw(scene, shaders.levels.Get());
  bool passes = true;
  for (const int target : {0, 1}) {
    double most = 0.;
    for (int y = 0; y < scene.side; ++y) {
      const auto level = [&](int x) { return pass.targets[target][static_cast<size_t>(y) * scene.side + x][1]; };
      for (int x = 98; x < 104; ++x) most = (std::max)(most, static_cast<double>(std::abs(level(x) - level(110))));
    }
    passes = Row("13", Text("where a layer ends, the %s's level against a block further in", (target == 1 ? "normal" : "colour")), most, 0.01) && passes;
  }
  return passes;
}

// A half's place in the order of all halves; -0 is 0.
static int Order(uint16_t half) { return ((half & 0x8000u) != 0 ? -static_cast<int>(half & 0x7FFFu) : static_cast<int>(half)); }

static bool Row1(const std::string& name, ID3D11PixelShader* theirs, ID3D11PixelShader* without, ID3D11PixelShader* ours) {
  bool passes = true;
  for (const int turn : {0, 1, 2, 3}) {
    Scene scene = {.side = 512, .sizes = {9., 40.1, 9., 1200.1}, .step = {0.05, 0.07}, .bias = (turn % 2 != 0 ? -2. : 0.), .pictures = &soft, .uneven = true, .turn = static_cast<float>(turn)};
    scene.weights = AllMixes(128);
    scene.index = MapOf(128, [random = std::mt19937(9)](int, int) mutable {
      std::uniform_real_distribution<float> value(0.f, 0.66f);
      return Texel{value(random), value(random), value(random), value(random)};
    });
    const Pass game_pass = Draw(scene, theirs);
    const Pass own_pass = Draw(scene, without);
    std::array<int, 3> most = {};
    std::array<size_t, 3> apart = {};
    size_t drawn = 0;
    for (const int target : {0, 1, 2}) {
      for (size_t pixel = 0; pixel < game_pass.halves[target].size(); ++pixel) {
        const auto& a = game_pass.halves[target][pixel];
        const auto& b = own_pass.halves[target][pixel];
        const int steps = (std::max)({std::abs(Order(a.x) - Order(b.x)), std::abs(Order(a.y) - Order(b.y)), std::abs(Order(a.z) - Order(b.z)), std::abs(Order(a.w) - Order(b.w))});
        most[target] = (std::max)(most[target], steps);
        apart[target] += (steps > 1 ? 1 : 0);
        drawn += (target == 0 && a.w != 0 ? 1 : 0);
      }
      passes = Row("1", Text("%s, turn %d, target %d, new part left out: steps of the format from the game's (%zu pixels over 1)", name.c_str(), turn, target, apart[target]), most[target], 1.) && passes;
    }
    passes = Row("1", "the part of the picture that is drawn", static_cast<double>(drawn) / (512. * 512.), 0.3, true) && passes;
    passes = Row("1", "the part that is thrown away", 1. - static_cast<double>(drawn) / (512. * 512.), 0.01, true) && passes;
    passes = Row("1", "the game's own values finite", (IsFinite(game_pass) ? 0. : 1.), 0.) && passes;
  }
  const Scene hole = Hole();
  passes = Row("1", name + ": the game's colour at a hole is no number", (std::isnan(Draw(hole, theirs).targets[0][100 * 256 + 100][0]) ? 1. : 0.), 1., true) && passes;
  return Row("1", name + ": ours is one", (IsFinite(Draw(hole, ours)) ? 1. : 0.), 1., true) && passes;
}

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) Die(path.c_str());
  return {std::istreambuf_iterator<char>(file), {}};
}

static ComPtr<ID3D11PixelShader> PixelShader(const std::string& path) {
  const auto code = ReadFile(path);
  ComPtr<ID3D11PixelShader> shader;
  Check(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), path.c_str());
  return shader;
}

int main(int count, char** arguments) {
  if (count != 4) Die("tests.exe <0x60A41D54.cso> <0x9AE10D4F.cso> <folder>");
  const std::string folder = std::string(arguments[3]) + "/";
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  Check(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()),
        "the device with the debug layer");
  ComPtr<ID3D11InfoQueue> messages;
  Check(device.As(&messages), "the debug layer's messages");
  const auto vertex_code = ReadFile(folder + "vs.cso");
  Check(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf()), "the vertex shader");
  read_shaders = {PixelShader(folder + "read_color.cso"), PixelShader(folder + "read_normal.cso")};
  game = PixelShader(arguments[1]);

  std::uniform_real_distribution<float> noise(0.f, 1.f);
  soft = MakePictures(TILE, [&](int slice, std::mt19937& random) {
    // A colour each: the grey of the noise and up to a tenth to either side.
    const auto tint = [&](int channel) { return 0.1f * std::sin(static_cast<float>(slice * 3 + channel) * 1.7f); };
    return Texel{0.4f + 0.2f * noise(random) + tint(0), 0.4f + 0.2f * noise(random) + tint(1) * 0.5f, 0.4f + 0.2f * noise(random) + tint(2), 0.4f + 0.2f * noise(random)};
  });
  strong = MakePictures(TILE, [&](int, std::mt19937& random) { return Texel{noise(random), noise(random), noise(random), noise(random)}; });
  even = MakePictures(4, [](int, std::mt19937&) { return Texel{0.5f, 0.5f, 0.5f, 0.5f}; });
  far_rock = MakePictures(TILE, [&](int slice, std::mt19937& random) { return (slice < 4 ? Texel{0.1f, 0.5f, 0.1f, 0.5f} : Texel{noise(random), 0.4f + 0.2f * noise(random), noise(random), 0.4f + 0.2f * noise(random)}); });

  int failures = 0;
  const auto judge = [&](const char* name, bool passes) {
    std::printf("%s row %s\n", (passes ? "PASS" : "FAIL"), name);
    failures += (passes ? 0 : 1);
  };
  const Shaders ours = {.blend = PixelShader(folder + "new_60A41D54.cso"), .levels = PixelShader(folder + "levels.cso")};
  judge("1 (60A41D54)", Row1("60A41D54", game.Get(), PixelShader(folder + "off_60A41D54.cso").Get(), ours.blend.Get()));
  judge("1 (9AE10D4F)", Row1("9AE10D4F", PixelShader(arguments[2]).Get(), PixelShader(folder + "off_9AE10D4F.cso").Get(), PixelShader(folder + "new_9AE10D4F.cso").Get()));
  const std::map<std::string, bool (*)(const Shaders&)> rows = {{"2", Row2}, {"3", Row3}, {"4", Row4}, {"5", Row5}, {"6", Row6}, {"7", Row7}, {"7b", Row7b}, {"8", Row8}, {"10", Row10}, {"11", Row11}, {"12", Row12}, {"13", Row13}};
  for (const auto& [name, row] : rows) judge(name.c_str(), row(ours));

  // run.ps1's planted faults and the rows that must see them. own_power: row 11 alone, a picture of 1200 m has no detail left to sharpen.
  const std::vector<std::pair<std::string, std::vector<std::string>>> faults = {
      {"each_weight_alone", {"5"}}, {"no_finest_mip", {"6"}}, {"lod_for_level", {"3", "6"}}, {"normal_as_color", {"6"}}, {"normal_by_color_sampler", {"7"}}, {"no_sum", {"4"}}, {"level_by_number", {"7"}},
      {"query_3_off", {"7", "7b"}}, {"own_power", {"11"}}, {"no_size_step", {"10", "11"}}, {"late_places", {"13"}}, {"no_hole_loop", {"8"}}, {"short_hole_loop", {"8"}}};
  for (const auto& [fault, seen_by] : faults) {
    const Shaders planted = {.blend = PixelShader(folder + "fault_" + fault + ".cso"), .levels = (std::ranges::any_of(seen_by, [](const auto& row) { return row == "7b" || row == "13"; }) ? PixelShader(folder + "fault_" + fault + "_levels.cso") : nullptr)};
    std::printf("planted %s\n", fault.c_str());
    quiet = true;
    for (const auto& row : seen_by) judge(("planted " + fault + " is red in row " + row).c_str(), !rows.at(row)(planted));
    quiet = false;
  }
  std::printf("planted no_climate\n");
  quiet = true;
  judge("planted no_climate is red in row 1", !Row1("60A41D54", game.Get(), PixelShader(folder + "fault_no_climate.cso").Get(), ours.blend.Get()));
  quiet = false;

  context->ClearState();
  context->Flush();
  const UINT64 said = messages->GetNumStoredMessages();
  for (UINT64 index = 0; index < (std::min)(said, UINT64{10}); ++index) {
    SIZE_T length = 0;
    messages->GetMessage(index, nullptr, &length);
    std::vector<uint8_t> bytes(length);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
    if (SUCCEEDED(messages->GetMessage(index, message, &length))) std::printf("  the debug layer: %s\n", message->pDescription);
  }
  judge("9 (the debug layer says nothing)", said == 0 && device->GetDeviceRemovedReason() == S_OK);
  std::printf("%s: %d\n", (failures == 0 ? "ALL PASSED" : "FAILED"), failures);
  return (failures == 0 ? 0 : 1);
}
