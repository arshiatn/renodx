/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Modded Auto Exposure (src/games/twattila/scene_exposure.hpp, exposure_histogram.cs, exposure_shown_white.cs and Attila's points
 * pass autoexposure00) on the graphics card.
 * A. Measure on 128 x 128 RGBA16F pictures. Expected: the mean of NVIDIA Donut's own bins (exposure_cs.hlsl's walk, by hand, in
 *    nvpro_core2's range 2^-8 to 2^7), x 3 / 2^-0.5, within 1%. The part drawn (cb12), a stranger's buffer left at b12, the same
 *    picture twice, the game's compute bindings, a multisampled scene, Take once.
 * B. The points pass: the game's own .cso against ours. Row off, and on without a number: the game's bits. With a number: white at
 *    most the game's, black the game's bits (max_black_point 1, as many weathers have it), 2,048 random statistics.
 * tests.exe <folder with exposure_histogram.cso, exposure_shown_white.cso, points.cso> <the game's 0x00016F65.ps_4_0.cso>
 */

#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d11.h>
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
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/scene_exposure.hpp"
#include "src/games/twattila/shared.h"
#undef SI
#undef HDR

using Microsoft::WRL::ComPtr;
namespace scene_exposure = twattila::scene_exposure;

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

static int failures = 0;
#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP line %d: %s\n", __LINE__, #x); std::exit(3); } } while (false)
#define CHECK(bar, x, ...) do { const bool good = (x); failures += good ? 0 : 1; std::printf("%s %s ", good ? "ok  " : "FAIL", bar); std::printf(__VA_ARGS__); std::printf("\n"); } while (false)

constexpr float SHOWN = 4.2426407f;  // 3 / 2^-0.5

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!bytes.empty());
  return bytes;
}

static ComPtr<ID3D11Buffer> Constants(std::span<const float> values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(((values.size() * 4) + 15) & ~size_t{15}), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<float> filled(values.begin(), values.end());
  filled.resize(desc.ByteWidth / 4, 0.f);
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = filled.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
  return buffer;
}

// A read-only texture of `texels` (`stride` bytes each).
static ComPtr<ID3D11ShaderResourceView> Picture(UINT width, UINT height, DXGI_FORMAT format, const void* texels, UINT stride) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * stride};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
  return view;
}

// A grey RGBA16F scene.
static ComPtr<ID3D11ShaderResourceView> Scene(UINT width, UINT height, const std::vector<float>& light) {
  std::vector<std::array<uint16_t, 4>> texels(light.size());
  std::ranges::transform(light, texels.begin(), [](float value) {
    const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(value);
    return std::array<uint16_t, 4>{half, half, half, 0x3C00};
  });
  return Picture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, texels.data(), 8);
}

template <typename T>
static std::vector<T> Texels(ID3D11Resource* resource) {
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf()))));
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> texels(static_cast<size_t>(desc.Width) * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (static_cast<size_t>(y) * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

static std::vector<uint8_t> histogram_code;
static std::vector<uint8_t> shown_white_code;

// Measure, Take, read back; NaN: no number.
static float Number(ID3D11ShaderResourceView* scene, ID3D11Buffer* share) {
  scene_exposure::Measure(context.Get(), scene, share, {.histogram = histogram_code, .shown_white = shown_white_code});
  const auto view = scene_exposure::Take();
  if (!view) return std::numeric_limits<float>::quiet_NaN();
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return Texels<float>(resource.Get())[0];
}

static bool Near(float value, float expected) { return std::isfinite(value) && std::abs(value - expected) <= 0.01f * expected; }
static bool SameBits(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }

constexpr UINT SIDE = 128;
constexpr size_t PIXELS = static_cast<size_t>(SIDE) * SIDE;

// 78% at 1, 19% at 4, 3% at 1000, their places mixed.
static std::vector<float> ThreeLights() {
  std::vector<float> light(PIXELS, 1.f);
  const auto fours = static_cast<size_t>(std::lround(0.19 * PIXELS));
  const auto fires = static_cast<size_t>(std::lround(0.03 * PIXELS));
  std::fill_n(light.begin(), fours, 4.f);
  std::fill_n(light.begin() + static_cast<ptrdiff_t>(fours), fires, 1000.f);
  std::mt19937 random(1);
  std::ranges::shuffle(light, random);
  return light;
}

static void TestMeasure() {
  CHECK("A0", scene_exposure::Take() == nullptr, "no number before a Measure");
  const auto three_lights = Scene(SIDE, SIDE, ThreeLights());
  const auto uniform = [](float value) { return Scene(SIDE, SIDE, std::vector<float>(PIXELS, value)); };
  struct Row {
    const char* bar;
    const char* name;
    ComPtr<ID3D11ShaderResourceView> scene;
    float expected;
  };
  const std::vector<Row> rows = {
      {"A1", "78 % at 1, 19 % at 4, 3 % at 1000", three_lights, 3.893f},
      {"A2", "all 1", uniform(1.f), 0.979f},
      {"A2", "all 30", uniform(30.f), 29.66f},
      {"A2", "all 50", uniform(50.f), 48.29f},
      {"A3", "all 0", uniform(0.f), 0.00390625f},
      {"A3", "all -1", uniform(-1.f), 0.00390625f},
      {"A3", "not a number", uniform(std::numeric_limits<float>::quiet_NaN()), 0.00390625f},
  };
  for (const auto& [bar, name, scene, expected] : rows) {
    const float mean = Number(scene.Get(), nullptr) / SHOWN;
    CHECK(bar, Near(mean, expected), "%s: %.5f, expected %.5f", name, mean, expected);
  }

  std::vector<float> corner(PIXELS, 50.f);
  for (UINT y = 0; y < SIDE / 2; ++y) std::fill_n(corner.begin() + (static_cast<ptrdiff_t>(y) * SIDE), SIDE / 2, 1.f);
  const auto corner_scene = Scene(SIDE, SIDE, corner);
  const auto half = Constants(std::array{1.f, 1.f, 0.5f, 0.5f});
  const float drawn = Number(corner_scene.Get(), half.Get()) / SHOWN;
  CHECK("A4", Near(drawn, 0.979f), "the drawn half alone (1; outside it 50): %.5f, expected .979", drawn);

  // A stranger's full buffer in the pixel and the compute stage's b12, no share handed over.
  const auto stranger = Constants(std::vector<float>(4096 * 4, 0.5f));
  const float alone = Number(corner_scene.Get(), nullptr);
  context->PSSetConstantBuffers(12, 1, stranger.GetAddressOf());
  context->CSSetConstantBuffers(12, 1, stranger.GetAddressOf());
  const float beside = Number(corner_scene.Get(), nullptr);
  context->ClearState();
  CHECK("A5", SameBits(alone, beside), "a stranger's buffer at b12: %.6f, without it %.6f", beside, alone);

  const float first = Number(three_lights.Get(), nullptr);
  const float second = Number(three_lights.Get(), nullptr);
  CHECK("A6", SameBits(first, second), "the same picture twice: %.6f, %.6f", first, second);

  // The game's compute bindings.
  ComPtr<ID3D11ComputeShader> game_shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(shown_white_code.data(), shown_white_code.size(), nullptr, game_shader.GetAddressOf())));
  const D3D11_BUFFER_DESC output_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  ComPtr<ID3D11Buffer> output;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&output_desc, nullptr, output.GetAddressOf())));
  ComPtr<ID3D11UnorderedAccessView> output_view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf())));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  context->CSSetShader(game_shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, corner_scene.GetAddressOf());
  context->CSSetConstantBuffers(0, 1, half.GetAddressOf());
  context->CSSetConstantBuffers(12, 1, stranger.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  scene_exposure::Measure(context.Get(), three_lights.Get(), nullptr, {.histogram = histogram_code, .shown_white = shown_white_code});
  ComPtr<ID3D11ComputeShader> shader_after;
  ComPtr<ID3D11ShaderResourceView> view_after;
  ComPtr<ID3D11Buffer> low_after;
  ComPtr<ID3D11Buffer> high_after;
  ComPtr<ID3D11UnorderedAccessView> output_after;
  ComPtr<ID3D11SamplerState> sampler_after;
  context->CSGetShader(shader_after.GetAddressOf(), nullptr, nullptr);
  context->CSGetShaderResources(0, 1, view_after.GetAddressOf());
  context->CSGetConstantBuffers(0, 1, low_after.GetAddressOf());
  context->CSGetConstantBuffers(12, 1, high_after.GetAddressOf());
  context->CSGetUnorderedAccessViews(0, 1, output_after.GetAddressOf());
  context->CSGetSamplers(0, 1, sampler_after.GetAddressOf());
  CHECK("A7", shader_after == game_shader && view_after == corner_scene && low_after == half && high_after == stranger && output_after == output_view && sampler_after == sampler,
        "the game's compute shader, t0, b0, b12, u0 and s0 are back");
  context->ClearState();
  CHECK("A8", scene_exposure::Take() != nullptr && scene_exposure::Take() == nullptr, "a number is taken once");

  const D3D11_TEXTURE2D_DESC multisampled_desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                  .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> multisampled;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&multisampled_desc, nullptr, multisampled.GetAddressOf())));
  ComPtr<ID3D11ShaderResourceView> multisampled_view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(multisampled.Get(), nullptr, multisampled_view.GetAddressOf())));
  CHECK("A9", std::isnan(Number(multisampled_view.Get(), nullptr)) && std::isnan(Number(nullptr, nullptr)), "no number of a multisampled scene or of none");

  // tw_shogun2_shaders part 14's picture and the number it hands its exposure pass.
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr UINT REACH = (8 * HEIGHT / 64) / 4;
  std::vector<float> fire(static_cast<size_t>(WIDTH) * HEIGHT, 0.2f);
  std::fill_n(fire.begin() + (static_cast<ptrdiff_t>(HEIGHT / 4) * WIDTH) + (WIDTH / 4) - REACH, (2 * REACH) + 1, 400.f);
  const float shogun = Number(Scene(WIDTH, HEIGHT, fire).Get(), nullptr);
  CHECK("A10", Near(shogun, 0.8518f), "Shogun 2's picture in tw_shogun2_shaders: %.5f, that test's number .8518", shogun);
}

struct Points {
  float black = 0.f;
  float white = 0.f;
};

struct Statistics {
  std::array<float, 4> values;  // minimum, maximum, mean
  std::array<float, 4> limits;  // least black, most black, least white, most white
  float number;                 // 0: none
};

// One draw of the points pass a statistic, each into its own texel.
static std::vector<Points> DrawPoints(ID3D11PixelShader* shader, bool row, const std::vector<Statistics>& statistics, ID3D11ShaderResourceView* measured = nullptr) {
  constexpr char VERTEX[] =
      "struct Out { float4 position : SV_Position; float2 uv : TEXCOORD0; };"
      "Out main(uint id : SV_VertexID) { Out o; o.uv = float2((id << 1) & 2, id & 2); o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX, sizeof(VERTEX) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr)));
  ComPtr<ID3D11VertexShader> vertex_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
  const auto count = static_cast<UINT>(statistics.size());
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = count, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf())));
  ComPtr<ID3D11RenderTargetView> target_view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf())));
  ShaderInjectData injection = {};
  injection.auto_exposure_highlight_protection = row ? 1.f : 0.f;
  std::vector<float> registers(sizeof(injection) / 4);
  std::memcpy(registers.data(), &injection, sizeof(injection));
  const auto injected = Constants(registers);
  const auto speed = Constants(std::array{1.f, 1.f / 60.f});  // speed 1: nothing of the last frame's points stays
  constexpr std::array<float, 4> LAST = {0.3f, 7.f, 0.f, 0.f};
  const auto last = Picture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, LAST.data(), 16);
  context->ClearState();
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetConstantBuffers(1, 1, speed.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
  context->PSSetShaderResources(0, 1, last.GetAddressOf());
  for (UINT index = 0; index < count; ++index) {
    const auto& statistic = statistics[index];
    const auto limits = Constants(statistic.limits);
    const auto values = Picture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, statistic.values.data(), 16);
    ComPtr<ID3D11ShaderResourceView> number = measured;
    if (measured == nullptr && statistic.number != 0.f) number = Picture(1, 1, DXGI_FORMAT_R32_FLOAT, &statistic.number, 4);
    const D3D11_VIEWPORT viewport = {.TopLeftX = static_cast<float>(index), .Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->PSSetConstantBuffers(0, 1, limits.GetAddressOf());
    context->PSSetShaderResources(1, 1, values.GetAddressOf());
    context->PSSetShaderResources(2, 1, number.GetAddressOf());
    context->Draw(3, 0);
  }
  context->ClearState();
  const auto texels = Texels<std::array<float, 4>>(target.Get());
  std::vector<Points> points(count);
  std::ranges::transform(texels, points.begin(), [](const std::array<float, 4>& texel) { return Points{.black = texel[0], .white = texel[1]}; });
  return points;
}

static void TestPoints(const std::vector<uint8_t>& game_code, const std::vector<uint8_t>& our_code) {
  ComPtr<ID3D11PixelShader> game;
  ComPtr<ID3D11PixelShader> ours;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(game_code.data(), game_code.size(), nullptr, game.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(our_code.data(), our_code.size(), nullptr, ours.GetAddressOf())));
  constexpr std::array<float, 4> DAY = {.001f, .001f, .5f, 19.f};
  constexpr std::array<float, 4> OPEN_BLACK = {.001f, 1.f, .5f, 19.f};

  // The measured number itself, from the picture to the points.
  const auto three_lights = Scene(SIDE, SIDE, ThreeLights());
  scene_exposure::Measure(context.Get(), three_lights.Get(), nullptr, {.histogram = histogram_code, .shown_white = shown_white_code});
  const auto measured = scene_exposure::Take();
  REQUIRE(measured != nullptr);
  const std::vector<Statistics> day = {{.values = {1.f, 19.f, 2.1105f}, .limits = DAY}};
  const Points day_game = DrawPoints(game.Get(), false, day)[0];
  const Points day_ours = DrawPoints(ours.Get(), true, day, measured.Get())[0];
  CHECK("B1", Near(day_ours.white, 16.517f) && Near(day_game.white, 18.16f) && SameBits(day_ours.black, day_game.black),
        "78 / 19 / 3 %% measured: white %.4f (expected 16.517), the game's %.4f (18.16), black %.5f, the game's %.5f", day_ours.white, day_game.white, day_ours.black, day_game.black);

  struct Row {
    const char* bar;
    Statistics statistics;
    Points expected;
    float game_white;
  };
  const std::array<Row, 4> rows = {{
      {"B2", {.values = {.1f, 19.f, .8556f}, .limits = OPEN_BLACK, .number = .432f}, {.black = .1f, .white = .5f}, 17.49f},
      {"B2", {.values = {.001f, 19.f, .8556f}, .limits = OPEN_BLACK, .number = .432f}, {.black = .001f, .white = .5f}, 17.63f},
      {"B2", {.values = {.1f, 19.f, .8556f}, .limits = OPEN_BLACK, .number = 2.f}, {.black = .1f, .white = 2.f}, 17.49f},
      {"B3", {.values = {.1f, 2.f, 1.5f}, .limits = OPEN_BLACK, .number = 1.f}, {.black = .226f, .white = 1.f}, 2.615f},
  }};
  for (const auto& [bar, statistics, expected, game_white] : rows) {
    const Points from_game = DrawPoints(game.Get(), false, {statistics})[0];
    const Points from_ours = DrawPoints(ours.Get(), true, {statistics})[0];
    CHECK(bar, Near(from_ours.black, expected.black) && Near(from_ours.white, expected.white) && SameBits(from_ours.black, from_game.black) && Near(from_game.white, game_white),
          "min %.3f max %.0f mean %.4f number %.3f: black %.4f white %.4f (expected %.3f, %.3f), the game's %.4f, %.4f (expected white %.3f)", statistics.values[0], statistics.values[1],
          statistics.values[2], statistics.number, from_ours.black, from_ours.white, expected.black, expected.white, from_game.black, from_game.white, game_white);
  }

  // Random statistics and limits (log scale): minimum <= mean <= maximum.
  std::mt19937 random(7);
  const auto between = [&random](float low, float high) { return std::exp(std::uniform_real_distribution<float>(std::log(low), std::log(high))(random)); };
  std::vector<Statistics> many(2048);
  for (auto& statistic : many) {
    const float least = between(.001f, 1.f);
    const float most = between(least * 1.01f, 50.f);
    const float mean = between(least, most);
    const float least_white = between(.5f, 10.f);
    statistic = {.values = {least, most, mean}, .limits = {.001f, between(.001f, 5.f), least_white, between(least_white, 50.f)}, .number = between(.017f, 200.f)};
  }
  std::vector<Statistics> no_number = many;
  for (auto& statistic : no_number) statistic.number = 0.f;
  const auto from_game = DrawPoints(game.Get(), false, many);
  const auto row_off = DrawPoints(ours.Get(), false, many);
  const auto no_measure = DrawPoints(ours.Get(), true, no_number);
  const auto row_on = DrawPoints(ours.Get(), true, many);
  size_t off_apart = 0;
  size_t none_apart = 0;
  size_t black_apart = 0;
  size_t brighter_white = 0;
  size_t wrong_white = 0;
  size_t lower = 0;
  for (size_t index = 0; index < many.size(); ++index) {
    const auto& stock = from_game[index];
    const auto& mine = row_on[index];
    off_apart += (SameBits(row_off[index].black, stock.black) && SameBits(row_off[index].white, stock.white)) ? 0 : 1;
    none_apart += (SameBits(no_measure[index].black, stock.black) && SameBits(no_measure[index].white, stock.white)) ? 0 : 1;
    black_apart += SameBits(mine.black, stock.black) ? 0 : 1;
    brighter_white += (mine.white > stock.white) ? 1 : 0;
    // The number below the game's white: that number, not under the weather's least white.
    const float expected = std::min(stock.white, std::max(many[index].number, many[index].limits[2]));
    wrong_white += (std::abs(mine.white - expected) > 1e-6f * expected) ? 1 : 0;
    lower += (mine.white < stock.white) ? 1 : 0;
  }
  CHECK("B4", off_apart == 0, "row off: %zu of %zu not the game's bits", off_apart, many.size());
  CHECK("B4", none_apart == 0, "row on, no number: %zu of %zu not the game's bits", none_apart, many.size());
  CHECK("B5", black_apart == 0 && brighter_white == 0 && wrong_white == 0 && lower > many.size() / 8,
        "row on: black not the game's bits %zu, white over the game's %zu, not the number %zu; white lowered in %zu of %zu", black_apart, brighter_white, wrong_white, lower, many.size());
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("tests <folder of our .cso> <the game's 0x00016F65.ps_4_0.cso>\n");
    return 3;
  }
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
  const std::filesystem::path folder = argv[1];
  histogram_code = ReadFile(folder / "exposure_histogram.cso");
  shown_white_code = ReadFile(folder / "exposure_shown_white.cso");
  TestMeasure();
  TestPoints(ReadFile(argv[2]), ReadFile(folder / "points.cso"));
  scene_exposure::Release();
  std::printf(failures == 0 ? "SCENE EXPOSURE: PASS\n" : "SCENE EXPOSURE: FAILED %d\n", failures);
  return failures == 0 ? 0 : 1;
}
