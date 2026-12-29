/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * R-2538 H1: Attila's three reflection blur shaders against the game's bytecode, the sky cube's copy, and the guides' marks and F0
 * for the whole reflections (B7, B8), on the GPU. The
 * bars and the controls are run.ps1's header (written before any data).
 * The scene: a G-buffer of 16 x 16 tiles with random reflectance, colour, gloss and material flags, a random normal a pixel
 * around its 2 x 2 tiles', random depths under a perspective camera, random light in the reflection buffer and in t47; of the
 * tiles, a quarter are cut (t47 0, 0, 0, 1), a quarter have no mark, the rest are traced; a quarter are water. The pass's
 * occlusion is as it writes it at half size: 1 where the mark or water is, anything elsewhere. B5's reflection is 1 with holes
 * (0) in half of the other tiles. B6's t47 is the same with the mark at 2 in half of the traced tiles, cut ones among them; on
 * water only while its own reflections are off (the ground's under it, then).
 * Arguments: the game's csos' folder, ours. Exit 0 only when every bar holds and every control fails.
 */

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
using Float4 = std::array<float, 4>;
using Half4 = std::array<uint16_t, 4>;
using Picture = std::vector<Float4>;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT TILE = 16;
constexpr uint32_t WATER = 4;       // the G-buffer's material flag
constexpr double TOLERANCE = 1.0 / 1024.0;  // B2

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

void Must(HRESULT result, const std::string& what) {
  if (FAILED(result)) throw std::runtime_error(what + " failed: " + std::to_string(result));
}

// A fixed hash of a place and a channel (Jenkins' one-at-a-time finish), and as 0 to 1.
uint32_t Hash(uint32_t x, uint32_t y, uint32_t channel) {
  uint32_t value = (x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ (channel * 0xC2B2AE3Du);
  value += value << 10;
  value ^= value >> 6;
  value += value << 3;
  value ^= value >> 11;
  value += value << 15;
  return value;
}
float Unit(uint32_t x, uint32_t y, uint32_t channel) {
  return static_cast<float>(Hash(x, y, channel) >> 8) / 16777215.f;
}

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("no " + path);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The render pixel a texel of the reflections stands for: at half size one of its 2 x 2 (twattila reflection_pixel.hlsli).
std::array<UINT, 2> RenderPixel(UINT x, UINT y, bool half) {
  return half ? std::array<UINT, 2>{2 * x + (y & 1), 2 * y + (x & 1)} : std::array<UINT, 2>{x, y};
}

ComPtr<ID3D11PixelShader> LoadPixelShader(const std::string& path) {
  const std::vector<char> code = ReadFile(path);
  ComPtr<ID3D11PixelShader> shader;
  Must(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), path);
  return shader;
}

ComPtr<ID3D11Buffer> MakeConstants(const void* data, UINT size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_IMMUTABLE,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "CreateBuffer");
  return buffer;
}

template <typename Texel>
ComPtr<ID3D11ShaderResourceView> MakeInput(UINT width, UINT height, DXGI_FORMAT format, const std::vector<Texel>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = width * UINT(sizeof(Texel))};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, &initial, texture.GetAddressOf()), "CreateTexture2D");
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "CreateShaderResourceView");
  return view;
}

Half4 ToHalf(float r, float g, float b, float a) {
  return {XMConvertFloatToHalf(r), XMConvertFloatToHalf(g), XMConvertFloatToHalf(b), XMConvertFloatToHalf(a)};
}

// What stands at a render pixel: the rays' light and mark (t47), and water (the G-buffer's flag).
struct Ground {
  Half4 traced;
  bool water;
};
Ground GroundAt(UINT x, UINT y) {
  const UINT tile_x = x / TILE;
  const UINT tile_y = y / TILE;
  const uint32_t kind = Hash(tile_x, tile_y, 1) % 4;
  Ground ground = {.water = Hash(tile_x, tile_y, 2) % 4 == 0};
  if (kind == 0) {
    ground.traced = ToHalf(0.f, 0.f, 0.f, 1.f);
  } else {
    // 2^-6 to 2^6: a dim street to a flame.
    const auto light = [&](uint32_t channel) { return std::exp2(Unit(x, y, channel) * 12.f - 6.f); };
    ground.traced = ToHalf(light(3), light(4), light(5), (kind == 1) ? 0.4f * Unit(tile_x, tile_y, 6) : 1.f);
  }
  return ground;
}

// B6: whether the rays' light there holds its material (a mark of 2). Never on water that was traced itself (rt_path.hlsli: its F0's
// alpha is 1); on water that was not, the guides and so the mark are the ground's under it.
bool HoldsMaterial(const Ground& ground, UINT x, UINT y, bool water_traced) {
  return XMConvertHalfToFloat(ground.traced[3]) > 0.5f && !(ground.water && water_traced) && Hash(x / TILE, y / TILE, 50) % 2 == 0;
}

struct Cell {
  std::string name;
  std::string game;
  std::string ours;
  bool first_pass;  // the X shader
  bool half;
  std::vector<std::string> faults;
};

struct Pass {
  int flags = 0;
  bool bound = true;   // t47, t48 and b10
  UINT water = 0;      // b10.x: the water's own reflections are traced
  UINT form = 0;       // b10.y: bit 1 whole reflections, bit 2 their lobe is Squared Lobe's
  UINT chain = 0;      // b10.z
  bool material = false;  // t47 with B6's marks
  bool flat = false;   // a reflection of 1 everywhere: the output is the game's factor
  bool shore = false;  // a reflection of 1 with holes beside the water (B5)
  bool open = false;   // the pass's occlusion 1 everywhere
};

struct Scene {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> reflection;  // full, half size
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> shore;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> steps;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> open_steps;
  ComPtr<ID3D11ShaderResourceView> flat;
  ComPtr<ID3D11ShaderResourceView> traced;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> traced_material;  // water not traced, traced
  std::vector<Ground> ground;
  std::vector<uint8_t> reflectances;  // the G-buffer's bytes B7 and B8 judge by
  std::vector<uint32_t> speculars;
  std::vector<uint32_t> facings;
  std::vector<uint32_t> colours;
  std::vector<std::array<float, 2>> faintness;  // B8: the larger of the specular albedo and the Fresnel; the shine's share of the reflectance
  std::vector<std::array<uint8_t, 2>> stencil;
  ComPtr<ID3D11ShaderResourceView> game_stencil;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11SamplerState> linear;
  ComPtr<ID3D11VertexShader> triangle;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11Texture2D> staging;

  void Make() {
    const size_t pixels = size_t(WIDTH) * HEIGHT;
    std::vector<uint32_t> first(pixels);
    std::vector<uint32_t> second(pixels);
    std::vector<uint32_t> third(pixels);
    std::vector<float> depth(pixels);
    std::vector<Half4> rays(pixels);
    reflectances.resize(pixels);
    speculars.resize(pixels);
    stencil.resize(pixels);
    ground.resize(pixels);
    const auto pack = [](float r, float g, float b, float a) {
      const auto byte = [](float value) { return uint32_t(std::clamp(value, 0.f, 1.f) * 255.f + 0.5f); };
      return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
    };
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t pixel = size_t(y) * WIDTH + x;
        const UINT tile_x = x / TILE;
        const UINT tile_y = y / TILE;
        // The direction of 2 x 2 tiles and a bend of up to 0.1 a pixel: the taps' weights cover 0 to 1, also over a tile's edge.
        const auto axis = [&](uint32_t channel) {
          return (Unit(tile_x / 2, tile_y / 2, channel) * 2.f - 1.f) + (Unit(x, y, channel) - 0.5f) * 0.2f;
        };
        const float nx = axis(10);
        const float ny = axis(11);
        const float nz = -0.2f - std::abs(axis(12));  // toward the eye, head-on to grazing and a little past it
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        first[pixel] = pack(nx / length * 0.5f + 0.5f, ny / length * 0.5f + 0.5f, nz / length * 0.5f + 0.5f,
                            Unit(tile_x, tile_y, 13));
        // Reflectance 0 in one tile of eight, else 0.02 to 1.
        const float reflectance =
            (Hash(tile_x, tile_y, 14) % 8 == 0) ? 0.f : (0.02f + 0.98f * Unit(tile_x, tile_y, 15));
        second[pixel] = pack(0.5f, 0.5f, 0.5f, reflectance);
        ground[pixel] = GroundAt(x, y);
        const uint32_t material = (Hash(tile_x, tile_y, 16) & ~WATER & 0xFFu) | (ground[pixel].water ? WATER : 0u);
        // In one tile of three any of its channels 0.
        const uint32_t black = (Hash(tile_x, tile_y, 21) % 3 == 0) ? Hash(tile_x, tile_y, 22) : 0u;
        const auto specular = [&](uint32_t channel) { return ((black >> channel) & 1u) != 0u ? 0.f : Unit(tile_x, tile_y, 17 + channel); };
        third[pixel] = pack(specular(0), specular(1), specular(2), 0.f) | (material << 24);
        reflectances[pixel] = uint8_t(second[pixel] >> 24);
        speculars[pixel] = third[pixel];
        // Skin in half of the tiles, with and without the add-on's marks of its draws, the game's bits beside them.
        stencil[pixel] = {0, uint8_t((Hash(tile_x, tile_y, 23) & 0xF0u) | (Hash(tile_x, tile_y, 24) % 2 == 0 ? 3u : (Hash(tile_x, tile_y, 25) % 3u)))};
        depth[pixel] = 0.9f + 0.0999f * Unit(tile_x, tile_y, 20);
        rays[pixel] = ground[pixel].traced;
      }
    }
    gbuffer = {MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, first),
               MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, second),
               MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, third),
               MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, depth)};
    traced = MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, rays);
    game_stencil = MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8_UINT, stencil);
    facings = first;
    colours = second;
    Measure();
    for (const bool water_traced : {false, true}) {
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t pixel = size_t(y) * WIDTH + x;
          rays[pixel][3] = HoldsMaterial(ground[pixel], x, y, water_traced) ? XMConvertFloatToHalf(2.f) : ground[pixel].traced[3];
        }
      }
      traced_material[water_traced ? 1 : 0] = MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, rays);
    }
    for (UINT half = 0; half < 2; ++half) {
      const UINT width = WIDTH >> half;
      const UINT height = HEIGHT >> half;
      std::vector<Half4> light(size_t(width) * height);
      std::vector<Half4> holes(light.size(), ToHalf(1.f, 1.f, 1.f, 1.f));
      std::vector<std::array<uint8_t, 2>> step(light.size());
      std::vector<std::array<uint8_t, 2>> open_step(light.size());
      for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
          const size_t pixel = size_t(y) * width + x;
          light[pixel] = ToHalf(std::exp2(Unit(x, y, 30) * 12.f - 6.f), std::exp2(Unit(x, y, 31) * 12.f - 6.f),
                                std::exp2(Unit(x, y, 32) * 12.f - 6.f), 1.f);
          step[pixel] = {uint8_t(Hash(x / TILE, y / TILE, 33) & 0xFFu), uint8_t(Hash(x / TILE, y / TILE, 34) & 0xFFu)};
          open_step[pixel] = {step[pixel][0], 255};
          const auto [render_x, render_y] = RenderPixel(x, y, half == 1);
          const Ground& under = ground[size_t(render_y) * WIDTH + render_x];
          if (half == 1 && (under.water || XMConvertHalfToFloat(under.traced[3]) > 0.5f)) step[pixel][1] = 255;
          if (!under.water && Hash(render_x / TILE, render_y / TILE, 41) % 2 == 0) holes[pixel] = ToHalf(0.f, 0.f, 0.f, 1.f);
        }
      }
      reflection[half] = MakeInput(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, light);
      shore[half] = MakeInput(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, holes);
      steps[half] = MakeInput(width, height, DXGI_FORMAT_R8G8_UNORM, step);
      open_steps[half] = MakeInput(width, height, DXGI_FORMAT_R8G8_UNORM, open_step);
    }
    flat = MakeInput(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, std::vector<Half4>{ToHalf(1.f, 1.f, 1.f, 1.f)});

    // camera_VS_PS: the eye, the inverse view-projection's rows as the shader dots them (c21 on), the sizes.
    std::array<Float4, 36> values = {};
    constexpr double NEAR_PLANE = 0.5;
    constexpr double FAR_PLANE = 3000.0;
    constexpr std::array<double, 3> EYE = {-624.0, 11.7, 200.9};
    const double scale_y = 1.0 / std::tan(0.4);
    const double scale_x = scale_y * HEIGHT / WIDTH;
    const double a = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    const double b = -NEAR_PLANE * a;
    values[0] = {float(EYE[0]), float(EYE[1]), float(EYE[2]), 0.f};
    values[21] = {float(1.0 / scale_x), 0.f, float(EYE[0] / b), float(-EYE[0] * a / b)};
    values[22] = {0.f, float(1.0 / scale_y), float(EYE[1] / b), float(-EYE[1] * a / b)};
    values[23] = {0.f, 0.f, float(EYE[2] / b), float(1.0 - EYE[2] * a / b)};
    values[24] = {0.f, 0.f, float(1.0 / b), float(-a / b)};
    values[27] = {float(WIDTH), float(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
    values[29] = values[27];
    camera = MakeConstants(values.data(), sizeof(values));

    D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                  .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                  .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Must(device->CreateSamplerState(&sampler, point.GetAddressOf()), "CreateSamplerState");
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    Must(device->CreateSamplerState(&sampler, linear.GetAddressOf()), "CreateSamplerState");
    const char* source = "float4 main(uint id : SV_VertexID) : SV_Position {"
                         " return float4((id == 1) ? 3.f : -1.f, (id == 2) ? -3.f : 1.f, 0.f, 1.f); }";
    ComPtr<ID3DBlob> code;
    Must(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(),
                    nullptr),
         "D3DCompile");
    Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, triangle.GetAddressOf()),
         "CreateVertexShader");
    D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                 .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                 .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Must(device->CreateTexture2D(&desc, nullptr, target.GetAddressOf()), "CreateTexture2D target");
    Must(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf()), "CreateRenderTargetView");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D staging");
  }

  // B8's surfaces: a reflectance of 0 to 24 / 255, a matte colour from black to white, one tile in sixteen the sky; the rest as it is.
  void Dull() {
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t pixel = size_t(y) * WIDTH + x;
        const UINT tile_x = x / TILE;
        const UINT tile_y = y / TILE;
        if (Hash(tile_x, tile_y, 60) % 16 == 0) facings[pixel] &= 0xFF000000u;
        reflectances[pixel] = uint8_t(Hash(tile_x, tile_y, 61) % ((Hash(tile_x, tile_y, 64) % 3 == 0) ? 4 : 25));  // a third 0 to 3: the share's limit
        const uint32_t dark = (Hash(tile_x, tile_y, 65) % 2 == 0) ? 0 : (Hash(tile_x, tile_y, 62) % 9);  // the colour over 2 ^ 0 to 8, half of the tiles whole
        const uint32_t matte = Hash(tile_x, tile_y, 63);
        colours[pixel] = ((matte & 0xFFu) >> dark) | ((((matte >> 8) & 0xFFu) >> dark) << 8) | ((((matte >> 16) & 0xFFu) >> dark) << 16) | (uint32_t(reflectances[pixel]) << 24);
      }
    }
    gbuffer[0] = MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, facings);
    gbuffer[1] = MakeInput(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, colours);
    Measure();
  }

  // B8's two numbers of every pixel from the G-buffer's bytes, written apart from the shader: DLSS-RR's EnvBRDFApprox2 (the guide's appendix;
  // its bias x saturate(50 x F0.g)) and Schlick from F0 up to saturate(50 x F0.g), at the view of JudgeGuides' camera (its eye 3 behind the picture).
  void Measure() {
    faintness.resize(facings.size());
    const auto channel = [](uint32_t texel, int index) { return ((texel >> (8 * index)) & 255u) / 255.0; };
    constexpr std::array<double, 3> LUMINANCE = {0.2126, 0.7152, 0.0722};
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t pixel = size_t(y) * WIDTH + x;
        const std::array<double, 3> facing = {channel(facings[pixel], 0) * 2 - 1, channel(facings[pixel], 1) * 2 - 1, channel(facings[pixel], 2) * 2 - 1};
        const std::array<double, 3> way = {-((x + 0.5) / WIDTH * 2 - 1), (y + 0.5) / HEIGHT * 2 - 1, -3.5};
        const double lengths = std::sqrt((facing[0] * facing[0] + facing[1] * facing[1] + facing[2] * facing[2]) * (way[0] * way[0] + way[1] * way[1] + way[2] * way[2]));
        const double facing_view = (facing[0] * way[0] + facing[1] * way[1] + facing[2] * way[2]) / lengths;
        const double gloss = channel(facings[pixel], 3);
        const double rough = 1 - ((gloss <= 0.0031308) ? (12.92 * gloss) : (1.055 * std::pow(gloss, 1 / 2.4) - 0.055));
        const double a = (rough * rough < 0.0016) ? 0.0 : (rough * rough);  // under it a mirror, its guide 0
        const double c = std::abs(facing_view);
        const double bias = (0.99044 - 1.28514 * c + a * (1.29678 - 0.755907 * c))
                            / (1 + 2.92338 * c + 59.4188 * c * c * c + a * (20.3225 - 27.0302 * c + 222.592 * c * c * c) + a * a * a * (121.563 + 626.13 * c + 316.627 * c * c * c));
        const double scale = (0.0365463 + 3.32707 * c + a * (9.0632 - 9.04756 * c))
                             / (1 + 3.59685 * c * c - 1.36772 * c * c * c + a * (9.04401 - 16.3174 * c * c + 9.22949 * c * c * c)
                                + a * a * a * (5.56589 + 19.7886 * c * c - 20.2123 * c * c * c));
        const bool skin = (stencil[pixel][1] & 15u) == 3u;
        const double reflectance = reflectances[pixel] / 255.0;
        const auto head_on = [&](int index) { return reflectance * (skin ? 1.0 : channel(speculars[pixel], index)); };
        const double far_end = std::clamp(50 * head_on(1), 0.0, 1.0);
        double shine = 0;
        double fresnel = 0;
        double matte = 0;
        for (int index = 0; index < 3; ++index) {
          const double colour = channel(colours[pixel], index);
          shine += LUMINANCE[index] * std::clamp(head_on(index) * std::max(scale, 0.0) + std::max(bias * far_end, 0.0), 0.0, 1.0);
          fresnel += LUMINANCE[index] * (head_on(index) + (far_end - head_on(index)) * std::pow(1 - std::clamp(facing_view, 0.0, 1.0), 5));
          matte += LUMINANCE[index] * (skin ? colour : (colour * colour * (1 - reflectance)));
        }
        faintness[pixel] = {float(std::max(shine, fresnel)), (shine + matte > 0) ? float(shine / (shine + matte)) : 1.f};
      }
    }
  }

  // The pass over the target's top left `width` x `height`, read back.
  Picture Draw(ID3D11PixelShader* shader, const Cell& cell, const Pass& pass, UINT width, UINT height) const {
    context->ClearState();
    constexpr Float4 CLEAR = {-7.f, -7.f, -7.f, -7.f};
    context->ClearRenderTargetView(target_view.Get(), CLEAR.data());
    const D3D11_VIEWPORT viewport = {.Width = float(width), .Height = float(height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(triangle.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    std::vector<ID3D11ShaderResourceView*> views;
    if (cell.first_pass) {
      views = {gbuffer[0].Get()};
    } else if (cell.half) {
      views = {gbuffer[0].Get(), gbuffer[1].Get(), gbuffer[2].Get(), gbuffer[3].Get()};
    } else {
      views = {gbuffer[0].Get(), gbuffer[2].Get()};
    }
    std::vector<ID3D11SamplerState*> samplers(views.size(), point.Get());
    const size_t size = cell.half ? 1 : 0;
    const auto& picture_in = pass.shore ? shore[size] : reflection[size];
    views.push_back(pass.flat ? flat.Get() : picture_in.Get());
    views.push_back((pass.open ? open_steps : steps)[size].Get());
    samplers.insert(samplers.end(), 2, linear.Get());
    context->PSSetShaderResources(0, UINT(views.size()), views.data());
    context->PSSetSamplers(0, UINT(samplers.size()), samplers.data());
    struct {
      int flags;
      float min_normal_dot;
      float min_depth;
      float buffers_scale;
    } const parameters = {pass.flags, 0.98f, 0.5f, cell.half ? 0.5f : 1.f};  // the engine's own 0.98 and 0.5
    const ComPtr<ID3D11Buffer> own = MakeConstants(&parameters, sizeof(parameters));
    const std::array<ID3D11Buffer*, 2> buffers = {camera.Get(), own.Get()};
    context->PSSetConstantBuffers(0, 2, buffers.data());
    ComPtr<ID3D11Buffer> flags;
    if (pass.bound) {
      const std::array<UINT, 4> words = {pass.water, pass.form, pass.chain, 0};
      flags = MakeConstants(words.data(), sizeof(words));
      context->PSSetConstantBuffers(10, 1, flags.GetAddressOf());
      const std::array<ID3D11ShaderResourceView*, 2> rays = {(pass.material ? traced_material[pass.water] : traced).Get(), gbuffer[2].Get()};
      context->PSSetShaderResources(47, 2, rays.data());
    }
    context->Draw(3, 0);
    const D3D11_BOX box = {.right = width, .bottom = height, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, target.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
    Picture picture(size_t(width) * height);
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(picture.data() + size_t(y) * width, static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch,
                  width * sizeof(Float4));
    }
    context->Unmap(staging.Get(), 0);
    return picture;
  }
};

struct Verdict {
  size_t unbound = 0;  // B1: values that are not the game's bytes
  size_t light = 0;    // B2: traced values more than 1/1024 off, and cut values not 0
  size_t others = 0;   // B2: values of the other pixels that are not the game's bytes
  size_t flags = 0;    // B3
  size_t holes = 0;    // B5
  size_t material = 0;  // B6
  [[nodiscard]] size_t Total() const { return unbound + light + others + flags + holes + material; }
};

bool SameBytes(const Float4& left, const Float4& right) {
  return std::memcmp(left.data(), right.data(), 3 * sizeof(float)) == 0;
}

// Every bar on one of our shaders over the top left `width` x `height`; `largest`: B2's largest relative gap.
Verdict Judge(const Scene& scene, const Cell& cell, ID3D11PixelShader* game, ID3D11PixelShader* ours, UINT width, UINT height,
              double* largest, std::array<size_t, 6>* counts) {
  Verdict verdict;
  const Pass plain;
  const Picture reference = scene.Draw(game, cell, plain, width, height);
  const auto unlike = [&](const Picture& left, const Picture& right) {
    size_t off = 0;
    for (size_t pixel = 0; pixel < left.size(); ++pixel) off += SameBytes(left[pixel], right[pixel]) ? 0 : 1;
    return off;
  };
  if (unlike(reference, scene.Draw(game, cell, plain, width, height)) != 0) {
    throw std::runtime_error("the game's own shader came out in two ways");
  }
  verdict.unbound += unlike(reference, scene.Draw(ours, cell, {.bound = false}, width, height));
  verdict.unbound += unlike(reference, scene.Draw(ours, cell, {.water = 1}, width, height));
  verdict.unbound += unlike(reference, scene.Draw(ours, cell, {.water = 1, .form = 2, .material = true}, width, height));

  // Full size: the second pass reads a pixel's own o1.y, which holds the factor.
  const Picture factor = cell.first_pass ? Picture{} : scene.Draw(game, cell, {.flat = true, .open = cell.half}, width, height);
  const auto ground_at = [&](UINT x, UINT y) -> const Ground& {
    const auto [render_x, render_y] = RenderPixel(x, y, cell.first_pass && cell.half);  // the first pass runs at the reflections' size
    return scene.ground[size_t(render_y) * WIDTH + render_x];
  };
  for (const Pass& pass : {Pass{.form = 1}, Pass{.water = 1, .form = 3}, Pass{.flags = 2, .water = 1, .form = 1}}) {
    const Picture picture = scene.Draw(ours, cell, pass, width, height);
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t pixel = size_t(y) * width + x;
        const Ground& ground = ground_at(x, y);
        const bool taken = XMConvertHalfToFloat(ground.traced[3]) > 0.5f && !ground.water;  // water stays the game's to blur (ruled 12-25)
        if (!taken) {
          verdict.others += SameBytes(picture[pixel], reference[pixel]) ? 0 : 1;
          ++(*counts)[2];
          continue;
        }
        const bool cut = (ground.traced[0] | ground.traced[1] | ground.traced[2]) == 0;
        ++(*counts)[cut ? 1 : 0];
        for (size_t channel = 0; channel < 3; ++channel) {
          const double expected = double(XMConvertHalfToFloat(ground.traced[channel]))
                                  * (cell.first_pass ? 1.0 : double(factor[pixel][channel]));
          const double gap = std::abs(double(picture[pixel][channel]) - expected);
          if (expected != 0.0) *largest = (std::max)(*largest, gap / std::abs(expected));
          if (!(gap <= std::abs(expected) * TOLERANCE)) ++verdict.light;
        }
      }
    }
  }
  const Picture shore = scene.Draw(ours, cell, {.form = 1, .shore = true}, width, height);
  const Picture games_shore = scene.Draw(game, cell, {.shore = true}, width, height);
  const Picture full = scene.Draw(game, cell, {.flat = true}, width, height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t pixel = size_t(y) * width + x;
      const Ground& ground = ground_at(x, y);
      if (ground.water) {
        bool off = false;
        bool met = false;
        for (size_t channel = 0; channel < 3; ++channel) {
          off = off || !(std::abs(double(shore[pixel][channel]) - full[pixel][channel]) <= full[pixel][channel] * TOLERANCE);
          met = met || games_shore[pixel][channel] < 0.99f * full[pixel][channel];
        }
        verdict.holes += off ? 1 : 0;
        (*counts)[3] += met ? 1 : 0;
      } else if (XMConvertHalfToFloat(ground.traced[3]) <= 0.5f) {
        verdict.holes += SameBytes(shore[pixel], games_shore[pixel]) ? 0 : 1;
      }
    }
  }
  // B6: beside the marks of 2, and on water that keeps the game's own reflection, every pixel is as with a mark of 1, whatever the
  // screen-space chain (b10.z) asks for. The first blur leaves the marked light out: the second takes it from t47.
  for (UINT form = 0; form < 6; ++form) {
    const Pass pass = {.water = form % 2, .form = 3, .chain = form / 2};
    Pass marked = pass;
    marked.material = true;
    const Picture without = scene.Draw(ours, cell, pass, width, height);
    const Picture picture = scene.Draw(ours, cell, marked, width, height);
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t pixel = size_t(y) * width + x;
        const auto [render_x, render_y] = RenderPixel(x, y, cell.first_pass && cell.half);
        const Ground& ground = ground_at(x, y);
        const bool marked_here = HoldsMaterial(ground, render_x, render_y, pass.water != 0);
        if (marked_here && !ground.water) {
          Float4 light = {};
          for (size_t channel = 0; !cell.first_pass && channel < 3; ++channel) light[channel] = XMConvertHalfToFloat(ground.traced[channel]);
          verdict.material += SameBytes(picture[pixel], light) ? 0 : 1;
          ++(*counts)[4];
        } else {
          (*counts)[5] += marked_here ? 1 : 0;
          verdict.material += SameBytes(picture[pixel], without[pixel]) ? 0 : 1;
        }
      }
    }
  }
  // The centre alone (b10.z 2) on a flat reflection of 1: the game's factor; the rays' light nowhere.
  const Picture centre = scene.Draw(ours, cell, {.chain = 2, .flat = true}, width, height);
  for (size_t pixel = 0; pixel < centre.size(); ++pixel) {
    for (size_t channel = 0; channel < 3; ++channel) {
      verdict.material += (std::abs(double(centre[pixel][channel]) - full[pixel][channel]) <= full[pixel][channel] * TOLERANCE) ? 0 : 1;
    }
  }
  for (const int flags : {4, 8, 16}) {
    verdict.flags += unlike(scene.Draw(game, cell, {.flags = flags}, width, height),
                            scene.Draw(ours, cell, {.flags = flags, .water = 1, .form = 1, .material = true}, width, height));
  }
  return verdict;
}

// B7, B8: the guides (aa_rr_guides_models) with g_shine_marks 0 to 4; `factor`: the game's own second blur (half size) on a flat
// reflection of 1 without occlusion; `plain`: what the shader without the rules of 3 and 4 writes with 0 (GuidesOut).
struct GuidesOut {
  std::vector<uint32_t> diffuse;
  std::vector<uint32_t> specular;
  std::vector<Half4> normals;
  std::vector<uint8_t> roughness;
  std::vector<uint16_t> hit_distance;
  std::vector<std::array<uint8_t, 4>> f0;
};
struct GuidesVerdict {
  size_t marks = 0;  // normals' fourth channel off
  size_t f0 = 0;     // the F0 texture off
  size_t others = 0;  // another guide than the marks not `plain`'s, byte for byte
  size_t near_limit = 0;  // within a rounding of a limit: not asked
  // Water, no shine for NVIDIA and for the game's look, for the game's look alone (skin), shining; B8: marked by RTX Remix's rule alone, by
  // NRD-Sample's alone, black-masked skin over the 1 %, sky.
  std::array<size_t, 9> seen = {};
  [[nodiscard]] size_t Total() const { return marks + f0 + others; }
};

GuidesOut DrawGuides(const Scene& scene, ID3D11ComputeShader* shader, uint32_t marks) {
  const auto storage = [](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    Must(device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf()), "CreateTexture2D guide");
    ComPtr<ID3D11UnorderedAccessView> view;
    Must(device->CreateUnorderedAccessView(texture->Get(), nullptr, view.GetAddressOf()), "CreateUnorderedAccessView guide");
    return view;
  };
  const auto read = [](ID3D11Texture2D* texture, auto* texels) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D guide staging");
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map guide");
    texels->resize(size_t(WIDTH) * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(texels->data() + size_t(y) * WIDTH, static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, WIDTH * sizeof((*texels)[0]));
    }
    context->Unmap(staging.Get(), 0);
  };
  std::array<ComPtr<ID3D11Texture2D>, 7> textures;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 7> outputs;
  constexpr std::array<DXGI_FORMAT, 7> FORMATS = {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM,
                                                  DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM};
  std::array<ID3D11UnorderedAccessView*, 7> bound = {};
  for (size_t slot = 0; slot < FORMATS.size(); ++slot) {
    if (FORMATS[slot] == DXGI_FORMAT_UNKNOWN) continue;
    outputs[slot] = storage(FORMATS[slot], &textures[slot]);
    bound[slot] = outputs[slot].Get();
  }
  const auto sun = MakeInput(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<Float4>{{0.3f, 0.8f, -0.52f, 0.f}});
  context->ClearState();
  constexpr Float4 UNTOUCHED = {0.5f, 0.5f, 0.5f, 0.5f};
  for (auto* view : bound) {
    if (view != nullptr) context->ClearUnorderedAccessViewFloat(view, UNTOUCHED.data());
  }
  // anti_aliasing.hpp GuidesCamera.
  struct {
    std::array<Float4, 4> inverse = {Float4{1.f, 0.f, 0.f, 0.f}, Float4{0.f, 1.f, 0.f, 0.f}, Float4{0.f, 0.f, 1.f, 0.f}, Float4{0.f, 0.f, 0.f, 1.f}};
    Float4 eye = {0.f, 0.f, -3.f, 0.f};
    std::array<float, 2> inverse_size = {1.f / WIDTH, 1.f / HEIGHT};
    float water_roughness = 0.f;
    uint32_t squared_lobe = 1;
    std::array<uint32_t, 4> water = {};  // the guide, its motion, the census, the late layers
    std::array<uint32_t, 4> marks = {};
  } values;
  values.marks[0] = marks;
  static_assert(sizeof(values) == 128);
  const ComPtr<ID3D11Buffer> constants = MakeConstants(&values, sizeof(values));
  const std::array<ID3D11ShaderResourceView*, 3> inputs = {scene.gbuffer[0].Get(), scene.gbuffer[1].Get(), scene.gbuffer[2].Get()};
  const std::array<ID3D11ShaderResourceView*, 2> own = {scene.game_stencil.Get(), sun.Get()};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, 3, inputs.data());
  context->CSSetShaderResources(11, 2, own.data());
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, UINT(bound.size()), bound.data(), nullptr);
  context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
  GuidesOut out;
  read(textures[0].Get(), &out.diffuse);
  read(textures[1].Get(), &out.specular);
  read(textures[2].Get(), &out.normals);
  read(textures[3].Get(), &out.roughness);
  read(textures[5].Get(), &out.hit_distance);
  read(textures[6].Get(), &out.f0);
  // D3D11 frees what a draw let go with a flush alone: without it sixty draws keep 190 MB each.
  context->ClearState();
  context->Flush();
  return out;
}

GuidesVerdict JudgeGuides(const Scene& scene, ID3D11ComputeShader* shader, const Picture& factor, const GuidesOut& plain) {
  GuidesVerdict verdict;
  std::vector<Half4> without;
  for (const uint32_t marks : {0u, 1u, 2u, 3u, 4u}) {
    const GuidesOut out = DrawGuides(scene, shader, marks);
    const auto& [diffuse, specular_albedo, normals, roughness, hit_distance, f0] = out;
    if (marks == 0) without = normals;
    for (size_t pixel = 0; pixel < normals.size(); ++pixel) {
      verdict.others += (diffuse[pixel] == plain.diffuse[pixel] && specular_albedo[pixel] == plain.specular[pixel] && roughness[pixel] == plain.roughness[pixel]
                         && hit_distance[pixel] == plain.hit_distance[pixel] && f0[pixel] == plain.f0[pixel]) ? 0 : 1;
      const bool sky = (scene.facings[pixel] & 0xFFFFFFu) == 0u;
      const uint32_t stencil = scene.stencil[pixel][1];
      const uint32_t model = stencil & 15u;  // aa_rr_guides.cs_5_0.hlsl `model`: the G-buffer's surface kinds
      const bool skin = model == 3u;
      const bool water = !sky && scene.ground[pixel].water && model <= 1u;
      const uint32_t colour = scene.speculars[pixel] & 0xFFFFFFu;
      const bool dark = scene.reflectances[pixel] == 0 || (!skin && colour == 0u);
      const bool game_dark = factor[pixel][0] == 0.f && factor[pixel][1] == 0.f && factor[pixel][2] == 0.f;
      const float today = XMConvertHalfToFloat(without[pixel][3]);
      float expected = 0.f;
      if (marks == 0) {
        // A sheet's 64 beside its 2 (GUIDE_SHEET): all three of the add-on's marks on what the game's slm model lights.
        const float id = ((stencil & 0x7Fu) == 0x71u) ? 66.f : (((stencil & 0x10u) != 0u) ? 2.f : (((stencil & 0x20u) != 0u) ? 3.f : 0.f));
        expected = (skin && today == id + 4.f) ? today : id;
      } else if (water) {
        expected = -1.f;
      } else if (sky) {
        expected = today;
      } else {
        const auto& [largest, share] = scene.faintness[pixel];
        const std::array<bool, 5> unlit = {false, dark, game_dark, dark || largest <= 0.01f, dark || share < 0.005f};
        // The shader's single precision against this double: 0.2 % of either limit.
        if (!dark && ((marks == 3u && std::abs(largest - 0.01f) <= 2.e-5f) || (marks == 4u && std::abs(share - 0.005f) <= 1.e-5f))) {
          ++verdict.near_limit;
          continue;
        }
        expected = today + (unlit[marks] ? 8.f : 0.f);
        verdict.seen[5] += (marks == 3u && unlit[3] && !dark) ? 1 : 0;
        verdict.seen[6] += (marks == 4u && unlit[4] && !dark) ? 1 : 0;
        verdict.seen[7] += (marks == 3u && skin && colour == 0u && !unlit[3]) ? 1 : 0;
      }
      verdict.marks += (XMConvertHalfToFloat(normals[pixel][3]) == expected && normals[pixel][0] == without[pixel][0]
                        && normals[pixel][1] == without[pixel][1] && normals[pixel][2] == without[pixel][2]) ? 0 : 1;
      bool right = f0[pixel][3] == (water ? 255 : 0);
      for (int channel = 0; channel < 3; ++channel) {
        const double specular = sky ? 0.0 : (skin ? 1.0 : double((colour >> (8 * channel)) & 255u) / 255.0);
        right = right && std::abs(f0[pixel][channel] / 255.0 - std::pow(scene.reflectances[pixel] / 255.0 * specular, 1.0 / 2.2)) <= 1.0 / 255.0;
      }
      verdict.f0 += right ? 0 : 1;
      if (marks == 0 && sky) {
        ++verdict.seen[8];
      } else if (marks == 0) {
        ++verdict.seen[water ? 0 : (dark ? 1 : 4)];
        verdict.seen[2] += (!water && game_dark) ? 1 : 0;
        verdict.seen[3] += (!water && game_dark && !dark) ? 1 : 0;
      }
    }
  }
  return verdict;
}

// The sky cube's copy: texels off. `side` x `side` x 6 of `format` into a 512 x 512 x 6 R16G16B16A16F texture. `seen_kind`: what its alpha
// holds, 0 and 1 themselves, 2 a texture's texel, another in every face.
size_t JudgeCopy(ID3D11ComputeShader* shader, DXGI_FORMAT format, UINT side, UINT seen_kind) {
  constexpr UINT COPY_SIDE = 512;
  constexpr UINT FACES = 6;
  const bool blocks = format == DXGI_FORMAT_BC1_UNORM;
  const UINT words = blocks ? (side / 4) * (side / 4) * 2 : side * side;
  const UINT pitch = blocks ? (side / 4) * 8 : side * 4;
  std::vector<uint32_t> texels(size_t(words) * FACES);
  for (UINT word = 0; word < texels.size(); ++word) texels[word] = Hash(word, side, 40);
  if (!blocks) texels[5] = 0x7C0u | 0x3Fu;  // red NaN, green and blue 0
  std::array<D3D11_SUBRESOURCE_DATA, FACES> initial;
  for (UINT face = 0; face < FACES; ++face) initial[face] = {.pSysMem = texels.data() + size_t(face) * words, .SysMemPitch = pitch};
  D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = FACES, .Format = format,
                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
                               .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> cube;
  Must(device->CreateTexture2D(&desc, initial.data(), cube.GetAddressOf()), "CreateTexture2D cube");
  const D3D11_SHADER_RESOURCE_VIEW_DESC faces = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                 .Texture2DArray = {.MipLevels = 1, .ArraySize = FACES}};
  ComPtr<ID3D11ShaderResourceView> cube_view;
  Must(device->CreateShaderResourceView(cube.Get(), &faces, cube_view.GetAddressOf()), "CreateShaderResourceView cube");
  desc = {.Width = COPY_SIDE, .Height = COPY_SIDE, .MipLevels = 1, .ArraySize = FACES, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> copy;
  Must(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()), "CreateTexture2D copy");
  ComPtr<ID3D11UnorderedAccessView> copy_view;
  Must(device->CreateUnorderedAccessView(copy.Get(), nullptr, copy_view.GetAddressOf()), "CreateUnorderedAccessView");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D staging");
  const auto seen_level = [](UINT x, UINT y, UINT face) { return static_cast<uint8_t>((40 * face) + ((x + (3 * y)) % 32) + 1); };
  std::vector<uint8_t> seen_texels(size_t{side} * side * FACES);
  std::array<D3D11_SUBRESOURCE_DATA, FACES> seen_initial;
  for (UINT face = 0; face < FACES; ++face) {
    uint8_t* of_face = seen_texels.data() + (size_t{face} * side * side);
    for (UINT at = 0; at < side * side; ++at) of_face[at] = seen_level(at % side, at / side, face);
    seen_initial[face] = {.pSysMem = of_face, .SysMemPitch = side};
  }
  const D3D11_TEXTURE2D_DESC seen_desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = FACES, .Format = DXGI_FORMAT_R8_UNORM,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> seen;
  Must(device->CreateTexture2D(&seen_desc, seen_initial.data(), seen.GetAddressOf()), "CreateTexture2D seen");
  ComPtr<ID3D11ShaderResourceView> seen_view;
  Must(device->CreateShaderResourceView(seen.Get(), nullptr, seen_view.GetAddressOf()), "CreateShaderResourceView seen");
  const std::array<UINT, 4> constants = {side, 0, 0, seen_kind};
  const ComPtr<ID3D11Buffer> buffer = MakeConstants(constants.data(), sizeof(constants));
  context->ClearState();
  constexpr Float4 UNTOUCHED = {7.f, 7.f, 7.f, 7.f};
  context->ClearUnorderedAccessViewFloat(copy_view.Get(), UNTOUCHED.data());
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, 1, cube_view.GetAddressOf());
  context->CSSetShaderResources(1, 1, seen_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, copy_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->Dispatch((side + 7) / 8, (side + 7) / 8, 1);
  context->CopyResource(staging.Get(), copy.Get());

  // An unsigned small float (R11G11B10F's; 5-bit exponent): a half with fewer fraction bits.
  const auto small_float = [](uint32_t bits, int fraction_bits) { return XMConvertHalfToFloat(uint16_t(bits << (10 - fraction_bits))); };
  size_t off = 0;
  for (UINT face = 0; face < FACES; ++face) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), face, D3D11_MAP_READ, 0, &mapped), "Map copy");
    const uint32_t* source = texels.data() + size_t(face) * words;
    for (UINT y = 0; y < COPY_SIDE; ++y) {
      const auto* row = reinterpret_cast<const Half4*>(static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch);
      for (UINT x = 0; x < COPY_SIDE; ++x) {
        Float4 expected = UNTOUCHED;
        std::array<float, 3> tolerance = {};
        if (x < side && y < side && blocks) {
          const uint32_t* block = source + size_t(y / 4) * (side / 4) * 2 + size_t(x / 4) * 2;
          const uint32_t low = block[0] & 0xFFFFu;
          const uint32_t high = block[0] >> 16;
          const uint32_t index = (block[1] >> (2 * ((y % 4) * 4 + x % 4))) & 3u;
          for (int channel = 0; channel < 3; ++channel) {
            constexpr std::array<int, 3> SHIFT = {11, 5, 0};
            constexpr std::array<uint32_t, 3> MASK = {31, 63, 31};
            const float first = float((low >> SHIFT[channel]) & MASK[channel]) / float(MASK[channel]);
            const float second = float((high >> SHIFT[channel]) & MASK[channel]) / float(MASK[channel]);
            const std::array<float, 4> palette =
                (low > high) ? std::array<float, 4>{first, second, (2.f * first + second) / 3.f, (first + 2.f * second) / 3.f}
                             : std::array<float, 4>{first, second, (first + second) / 2.f, 0.f};
            expected[channel] = palette[index];
            // D3D11.3 19.5.2: 1/255 for the ends' expansion, + 3 % of the ends' distance for the ones between.
            tolerance[channel] = 1.f / 255.f + 0.03f * std::abs(first - second);
          }
        } else if (x < side && y < side) {
          const uint32_t word = source[size_t(y) * side + x];
          expected = {small_float(word & 0x7FFu, 6), small_float((word >> 11) & 0x7FFu, 6), small_float(word >> 22, 5), 0.f};
          for (float& value : expected) value = std::isnan(value) ? 0.f : value;
        }
        if (x < side && y < side) {
          expected[3] = (seen_kind == 2) ? (seen_level(x, y, face) / 255.f) : static_cast<float>(seen_kind);
        }
        for (int channel = 0; channel < 4; ++channel) {
          const float got = XMConvertHalfToFloat(row[x][channel]);
          const float half_step = ((seen_kind == 2) ? (1.f / 1024.f) : 0.f);  // of an R8 level in a half float
          const float allowed = (channel < 3) ? tolerance[channel] : half_step;
          if (got != expected[channel] && !(std::abs(got - expected[channel]) <= allowed)) ++off;
        }
      }
    }
    context->Unmap(staging.Get(), face);
  }
  return off;
}

// The copy of the cube the game's fog reads (rt_scene.hpp OnFogDraw's constants): texels off. `cube_side` x `cube_side` x 6, each texel
// its own place, at 256 a side into slices 6 to 11 of a 512 x 512 x 12 texture; slices 0 to 5 and the texels past the side untouched.
size_t JudgeFogCopy(ID3D11ComputeShader* shader, UINT cube_side) {
  constexpr UINT SIDE = 256;
  constexpr UINT COPY_SIDE = 512;
  constexpr UINT FACES = 6;
  constexpr Float4 UNTOUCHED = {7.f, 7.f, 7.f, 7.f};
  std::vector<Float4> texels(size_t{cube_side} * cube_side * FACES);
  std::array<D3D11_SUBRESOURCE_DATA, FACES> initial;
  for (UINT face = 0; face < FACES; ++face) {
    Float4* of_face = texels.data() + (size_t{face} * cube_side * cube_side);
    for (UINT at = 0; at < cube_side * cube_side; ++at) of_face[at] = {(at % cube_side) + 0.5f, (at / cube_side) + 0.5f, face + 1.f, 0.f};
    initial[face] = {.pSysMem = of_face, .SysMemPitch = cube_side * static_cast<UINT>(sizeof(Float4))};
  }
  D3D11_TEXTURE2D_DESC desc = {.Width = cube_side, .Height = cube_side, .MipLevels = 1, .ArraySize = FACES, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
                               .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> cube;
  Must(device->CreateTexture2D(&desc, initial.data(), cube.GetAddressOf()), "CreateTexture2D the fog's cube");
  const D3D11_SHADER_RESOURCE_VIEW_DESC faces = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                 .Texture2DArray = {.MipLevels = 1, .ArraySize = FACES}};
  ComPtr<ID3D11ShaderResourceView> cube_view;
  Must(device->CreateShaderResourceView(cube.Get(), &faces, cube_view.GetAddressOf()), "CreateShaderResourceView the fog's cube");
  desc = {.Width = COPY_SIDE, .Height = COPY_SIDE, .MipLevels = 1, .ArraySize = 2 * FACES, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> copy;
  Must(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()), "CreateTexture2D both copies");
  ComPtr<ID3D11UnorderedAccessView> copy_view;
  Must(device->CreateUnorderedAccessView(copy.Get(), nullptr, copy_view.GetAddressOf()), "CreateUnorderedAccessView both copies");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D staging of both copies");
  const std::array<UINT, 4> constants = {SIDE, cube_side, FACES, 1};
  const ComPtr<ID3D11Buffer> buffer = MakeConstants(constants.data(), sizeof(constants));
  context->ClearState();
  context->ClearUnorderedAccessViewFloat(copy_view.Get(), UNTOUCHED.data());
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, 1, cube_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, copy_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->Dispatch(SIDE / 8, SIDE / 8, 1);
  context->CopyResource(staging.Get(), copy.Get());

  // A larger cube: the mean of the places in the texel's block. A smaller one: its texel there.
  const auto place = [cube_side](UINT at) {
    return (cube_side >= SIDE) ? ((at + 0.5f) * float(cube_side / SIDE)) : (float(at * cube_side / SIDE) + 0.5f);
  };
  size_t off = 0;
  for (UINT slice = 0; slice < 2 * FACES; ++slice) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), slice, D3D11_MAP_READ, 0, &mapped), "Map both copies");
    for (UINT y = 0; y < COPY_SIDE; ++y) {
      const auto* row = reinterpret_cast<const Half4*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < COPY_SIDE; ++x) {
        const bool written = slice >= FACES && x < SIDE && y < SIDE;
        const Float4 expected = written ? Float4{place(x), place(y), float(slice - FACES) + 1.f, 1.f} : UNTOUCHED;
        for (int channel = 0; channel < 4; ++channel) {
          const float allowed = (written && channel < 2) ? (expected[channel] / 1024.f) : 0.f;  // a half float's step
          off += (std::abs(XMConvertHalfToFloat(row[x][channel]) - expected[channel]) <= allowed) ? 0 : 1;
        }
      }
    }
    context->Unmap(staging.Get(), slice);
  }
  return off;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: reflect_blur.exe <the game's csos> <our csos>\n");
    return 2;
  }
  int failures = 0;
  try {
    Must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    const std::string game_folder = std::string(argv[1]) + "\\";
    const std::string our_folder = std::string(argv[2]) + "\\";
    Scene scene;
    scene.Make();
    const std::vector<std::string> shared = {"weight", "unwhole", "flags", "water", "mark", "empty",
                                             "material_late", "material_centre", "material_split", "material_factor", "material_water"};
    std::vector<Cell> cells = {
        {.name = "X, full size", .game = "0xAEA114D4", .ours = "x", .first_pass = true, .half = false, .faults = shared},
        {.name = "X, half size", .game = "0xAEA114D4", .ours = "x", .first_pass = true, .half = true, .faults = {"corner"}},
        {.name = "Y, full size", .game = "0xEAF8F13B", .ours = "y", .first_pass = false, .half = false, .faults = shared},
        {.name = "Y, half size", .game = "0x81D33CEF", .ours = "y_half", .first_pass = false, .half = true, .faults = shared},
    };
    cells[2].faults.push_back("factor");
    cells[3].faults.insert(cells[3].faults.end(), {"factor", "fresnel", "occlusion"});
    for (const Cell& cell : cells) {
      const ComPtr<ID3D11PixelShader> game = LoadPixelShader(game_folder + cell.game + ".ps_4_0.cso");
      const bool small_target = cell.first_pass && cell.half;
      double largest = 0.0;
      std::array<size_t, 6> counts = {};
      const Verdict verdict = Judge(scene, cell, game.Get(), LoadPixelShader(our_folder + cell.ours + ".cso").Get(),
                                    small_target ? WIDTH / 2 : WIDTH, small_target ? HEIGHT / 2 : HEIGHT, &largest, &counts);
      const bool enough = *std::ranges::min_element(counts) >= 100000;
      std::printf("%s %s: B1 %zu pixels off; B2 %zu values off (largest gap %.6f; bar 0.000977), other pixels %zu off; B3 %zu off; "
                  "B5 %zu off; B6 %zu off (traced %zu, cut %zu, others %zu, water whose taps meet a hole %zu, with the material %zu, water over it %zu)\n",
                  (verdict.Total() == 0 && enough) ? "PASS" : "FAIL", cell.name.c_str(), verdict.unbound, verdict.light, largest,
                  verdict.others, verdict.flags, verdict.holes, verdict.material, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5]);
      failures += (verdict.Total() == 0 && enough) ? 0 : 1;
      for (const std::string& fault : cell.faults) {
        const Verdict planted = Judge(scene, cell, game.Get(), LoadPixelShader(our_folder + cell.ours + "." + fault + ".cso").Get(),
                                      960, 540, &largest, &counts);
        std::printf("  %s control %s: B1 %zu, B2 %zu + %zu, B3 %zu, B5 %zu, B6 %zu\n", (planted.Total() != 0) ? "FAILS as it must," : "NOT CAUGHT:",
                    fault.c_str(), planted.unbound, planted.light, planted.others, planted.flags, planted.holes, planted.material);
        failures += (planted.Total() != 0) ? 0 : 1;
      }
    }
    {
      const ComPtr<ID3D11PixelShader> game = LoadPixelShader(game_folder + cells[3].game + ".ps_4_0.cso");
      const auto load_guides = [&](const std::string& name) {
        const std::vector<char> code = ReadFile(our_folder + name + ".cso");
        ComPtr<ID3D11ComputeShader> shader;
        Must(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), name);
        return shader;
      };
      const auto judge = [&](const char* bar, const Scene& surfaces, size_t kinds, const std::vector<std::string>& names) {
        const Picture factor = surfaces.Draw(game.Get(), cells[3], {.flat = true, .open = true}, WIDTH, HEIGHT);
        const GuidesOut plain = DrawGuides(surfaces, load_guides("guides.plain").Get(), 0);
        for (const std::string& name : names) {
          const GuidesVerdict verdict = JudgeGuides(surfaces, load_guides(name).Get(), factor, plain);
          const bool enough = *std::min_element(verdict.seen.begin(), verdict.seen.begin() + kinds) >= 100000 && verdict.near_limit <= WIDTH * HEIGHT / 100;
          const bool told = name == "guides.f0_twice";  // hangs on the driver's rounding: told, not judged
          const size_t moved = (name == "guides.albedo_dark") ? verdict.others : ((name == "guides.gamma" || name == "guides.water") ? verdict.f0 : verdict.marks);
          const bool right = (name == "guides") ? (verdict.Total() == 0 && enough) : (told || moved != 0);
          std::printf("%s %s %s: marks %zu off, F0 %zu off, the other guides %zu off, at a limit %zu (water %zu, no shine %zu, in the game's look %zu, there alone %zu, "
                      "shining %zu; by the 1 %% alone %zu, by the share alone %zu, black-masked skin that shines %zu, sky %zu)%s\n",
                      right ? "PASS" : "FAIL", bar, name.c_str(), verdict.marks, verdict.f0, verdict.others, verdict.near_limit, verdict.seen[0], verdict.seen[1],
                      verdict.seen[2], verdict.seen[3], verdict.seen[4], verdict.seen[5], verdict.seen[6], verdict.seen[7], verdict.seen[8], (name == "guides") ? "" : (told ? " (told, not judged)" : " (a control)"));
          failures += right ? 0 : 1;
        }
      };
      judge("B7", scene, 5, {"guides", "guides.red", "guides.f0", "guides.gamma", "guides.water", "guides.sheet"});
      Scene dull = scene;
      dull.Dull();
      judge("B8", dull, 9, {"guides", "guides.faint_albedo", "guides.faint_limit", "guides.faint_far", "guides.faint_alpha", "guides.share_limit", "guides.share_matte",
                            "guides.albedo_dark", "guides.f0_twice", "guides.skin", "guides.sky", "guides.water_left"});
    }
    for (const std::string& name : {"copy", "copy.face", "copy.side", "copy.seen_one", "copy.seen_face", "copy.block", "copy.first", "copy.slice", "copy.small"}) {
      const std::vector<char> code = ReadFile(our_folder + name + ".cso");
      ComPtr<ID3D11ComputeShader> shader;
      Must(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), name);
      const size_t battle = JudgeCopy(shader.Get(), DXGI_FORMAT_R11G11B10_FLOAT, 256, 1);
      const size_t odd = JudgeCopy(shader.Get(), DXGI_FORMAT_R11G11B10_FLOAT, 100, 2);
      const size_t campaign = JudgeCopy(shader.Get(), DXGI_FORMAT_BC1_UNORM, 512, 0);
      // The fog's own cube: 1024 a side in battle, 1 on the campaign map, and one between.
      const size_t fog_battle = JudgeFogCopy(shader.Get(), 1024);
      const size_t fog_campaign = JudgeFogCopy(shader.Get(), 1);
      const size_t fog_small = JudgeFogCopy(shader.Get(), 100);
      const bool clean = battle + odd + campaign + fog_battle + fog_campaign + fog_small == 0;
      const bool right = clean == (name == "copy");
      std::printf("%s B4 %s: R11G11B10F 256 %zu off, 100 %zu off, BC1 512 %zu off; the fog's cube 1024 %zu off, 1 %zu off, 100 %zu off%s\n",
                  right ? "PASS" : "FAIL", name.c_str(), battle, odd, campaign, fog_battle, fog_campaign, fog_small, (name == "copy") ? "" : " (a control)");
      failures += right ? 0 : 1;
    }
    std::printf("peak private bytes %.2f GB\n", tw_test::PrivateGb(true));
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
  std::printf("%s\n", (failures == 0) ? "ALL PASS" : "FAILED");
  return (failures == 0) ? 0 : 1;
}
