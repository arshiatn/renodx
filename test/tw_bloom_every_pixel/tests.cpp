/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The bloom's bright pass over every pixel (src/games/twattila/bloom_every_pixel.hpp, a test switch that is off; bloom00_0xCB39FE73 with
 * BLOOM_EVERY_PIXEL) on the graphics card, through its own callbacks and ReShade's stand-in.
 * NVIDIA room: none. nv_rooms has light, mirrors and noise, but neither a bloom nor a bar for one. The form is NVIDIA's forest sample's
 * (compositing.comp.hlsl:629-690): the bright part and the cap of each full-size pixel, then the block's mean.
 * Bars, set before any run:
 * O   off (the variable unset, or 0): the shader handed over is the shipped one, and no draw is hooked.
 * L   a lamp of n x n pixels (1 to 16) at 4, 20 and 100 times the cutoff on a dark ground, at 4K, at all its 15 x 68 places over the bloom's
 *     blocks: the glow of all texels together is n x n x the bright pass of one pixel, within 0.2%, at every place.
 *     CONTROL: the game's own shrink and the shipped bright pass: the 2 x 2 lamp at 20 comes and goes (its least place under 1% of its best).
 * E   a picture of one light: every texel, the border's too, that light's bright pass within 1e-4: nothing darker, nothing red. At 1080p to
 *     8K, and at 58% render scale with red light outside the part that is drawn.
 * P   a random coloured picture (light below 0 in it): each of the 65,536 texels = the same sums by hand in double, within 2e-3; not a number and
 *     infinite pixels leave every texel finite.
 * S   Rendering Mode SDR: the shipped shader's bits. A frame whose scene is not known: the shipped shader's picture within 1e-5 (its
 *     instructions are the same, but the driver compiles the whole shader: today the same bits, 3.9e-5 apart in an earlier form of it).
 * W1  the game's t2 and b12 are back after the draw, t1 is never touched.  W2 the share is the one the shrink was drawn with, whatever was
 *     bound since; at 100% it is 1, whatever the game left at b12.  W3 a bright pass of another picture gets no scene.
 * tests.exe <folder with every_pixel.cso and shipped.cso> <the game's 0x781681E4.ps_4_0.cso>
 */

#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <format>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/bloom_every_pixel.hpp"
#include "src/games/twattila/shared.h"
#undef SI
#undef HDR
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Bloom test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertFloatToHalf;
namespace every_pixel = twattila::bloom_every_pixel;
namespace view_share = twattila::view_share;
using DrawContext = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments>;

int failures = 0;
#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP line %d: %s\n", __LINE__, #x); std::exit(3); } } while (false)
#define CHECK(bar, x, ...) do { const bool good = (x); failures += good ? 0 : 1; std::printf("%s %s ", good ? "ok  " : "FAIL", bar); std::printf(__VA_ARGS__); std::printf("\n"); } while (false)

constexpr UINT SIDE = 256;  // the bloom's
constexpr float CUTOFF = 1.f;
constexpr std::array<double, 3> LUMINANCE = {0.2126, 0.7152, 0.0722};

using Texel = std::array<float, 4>;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device mock_device;
mock::CommandList commands;

struct Picture {
  UINT width = 0;
  UINT height = 0;
  std::vector<Texel> texels;
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
};

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!bytes.empty());
  return bytes;
}

ComPtr<ID3D11PixelShader> PixelShader(const std::vector<uint8_t>& code) {
  ComPtr<ID3D11PixelShader> shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf())));
  return shader;
}

ComPtr<ID3D11Buffer> Constants(std::vector<float> values) {
  values.resize((values.size() + 3) / 4 * 4, 0.f);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
  return buffer;
}

// The lit scene: RGBA16F as the upscaler's result (its alpha 0.25: nobody's luminance).
ComPtr<ID3D11ShaderResourceView> Upload(const Picture& picture) {
  std::vector<std::array<uint16_t, 4>> halves(picture.texels.size());
  std::ranges::transform(picture.texels, halves.begin(), [](const Texel& texel) {
    return std::array<uint16_t, 4>{XMConvertFloatToHalf(texel[0]), XMConvertFloatToHalf(texel[1]), XMConvertFloatToHalf(texel[2]), XMConvertFloatToHalf(0.25f)};
  });
  const D3D11_TEXTURE2D_DESC desc = {.Width = picture.width, .Height = picture.height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = halves.data(), .SysMemPitch = picture.width * 8};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
  return view;
}

Target MakeTarget() {
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  Target target;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&DESC, nullptr, target.texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf())));
  return target;
}

std::vector<Texel> Texels(const Target& target) {
  D3D11_TEXTURE2D_DESC desc = {};
  target.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Texel> texels(size_t{SIDE} * SIDE);
  for (UINT y = 0; y < SIDE; ++y) {
    std::memcpy(&texels[size_t{y} * SIDE], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), SIDE * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// The bright pass of one pixel by hand (bloom.hlsli, bloom_cap.hlsli in the HDR modes).
std::array<double, 3> BrightPart(const Texel& texel) {
  std::array<double, 3> color = {};
  double luminance = 0.;
  for (size_t channel = 0; channel < 3; ++channel) {
    color[channel] = std::max(DirectX::PackedVector::XMConvertHalfToFloat(XMConvertFloatToHalf(texel[channel])), 0.f);
    luminance += color[channel] * LUMINANCE[channel];
  }
  if (luminance < CUTOFF) return {};
  const double scale = (luminance / CUTOFF) - 1.;
  const double light = luminance * scale;
  const double cap = (light > 25.) ? (25. + (25. * std::log2(light / 25.))) / light : 1.;
  return {color[0] * scale * cap, color[1] * scale * cap, color[2] * scale * cap};
}

struct Rig {
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> shrink;
  ComPtr<ID3D11PixelShader> shipped;
  ComPtr<ID3D11PixelShader> every_pixel;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11ShaderResourceView> points;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> target_size;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> settings_sdr;
  ComPtr<ID3D11Buffer> stranger;                 // the game's at b12
  ComPtr<ID3D11ShaderResourceView> strangers_view;  // the game's at t2
  Target shrunk;
  Target result;
};

Rig MakeRig(const std::filesystem::path& folder, const std::filesystem::path& game_shrink) {
  Rig rig;
  constexpr char VERTEX[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 1u ? 3.f : -1.f, id == 2u ? -3.f : 1.f, 0.f, 1.f); }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX, sizeof(VERTEX) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, rig.vertex_shader.GetAddressOf())));
  rig.shrink = PixelShader(ReadFile(game_shrink));
  rig.shipped = PixelShader(ReadFile(folder / "shipped.cso"));
  rig.every_pixel = PixelShader(ReadFile(folder / "every_pixel.cso"));
  constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&SAMPLER, rig.sampler.GetAddressOf())));
  // Black = white: the cutoff is that value.
  rig.points = Upload({.width = 1, .height = 1, .texels = {{CUTOFF, CUTOFF, 0.f, 0.f}}});
  rig.camera = Constants(std::vector<float>(36 * 4, 0.f));  // g_vpos_texel_offset (c28.x) 0, as in Direct3D 11
  rig.target_size = Constants({1.f / SIDE, 1.f / SIDE});
  const auto injected = [](float hdr) {
    ShaderInjectData data = {};
    data.hdr = hdr;
    std::vector<float> values(sizeof(data) / sizeof(float));
    std::memcpy(values.data(), &data, values.size() * sizeof(float));
    return Constants(values);
  };
  rig.settings = injected(1.f);
  rig.settings_sdr = injected(0.f);
  rig.stranger = Constants({0.5f, 0.5f, 0.5f, 0.5f});
  rig.strangers_view = Upload({.width = 2, .height = 2, .texels = std::vector<Texel>(4, {9.f, 0.f, 0.f, 0.f})});
  rig.shrunk = MakeTarget();
  rig.result = MakeTarget();
  return rig;
}

void Draw(const Rig& rig, ID3D11PixelShader* shader, const Target& target, std::array<ID3D11ShaderResourceView*, 3> views, ID3D11Buffer* settings, bool draw = true) {
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = SIDE, .Height = SIDE, .MaxDepth = 1.f};
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->PSSetShaderResources(0, 3, views.data());
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  context->RSSetViewports(1, &VIEWPORT);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(rig.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetSamplers(0, 1, rig.sampler.GetAddressOf());
  context->PSSetSamplers(1, 1, rig.sampler.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, rig.camera.GetAddressOf());
  context->PSSetConstantBuffers(1, 1, rig.target_size.GetAddressOf());
  context->PSSetConstantBuffers(12, 1, rig.stranger.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, &settings);
  if (draw) context->Draw(3, 0);
}

// What the game and the add-on do in a frame: the shrink of `scene` with what view_share binds for it (`share`, unset at 100%), the bright
// pass of `read` (the shrunk picture) after another draw with cb12.
struct Frame {
  ID3D11ShaderResourceView* scene = nullptr;
  std::optional<std::array<float, 4>> share;
  bool sdr = false;
  bool other_picture = false;
  bool known = true;  // the shrink's draw was seen
};

std::vector<Texel> BrightPass(const Rig& rig, const Frame& frame, bool* bindings_back = nullptr) {
  Draw(rig, rig.shrink.Get(), rig.shrunk, {frame.scene, nullptr, nullptr}, rig.settings.Get());
  if (frame.known) {
    view_share::Update(nullptr, frame.share.has_value(), {2227, 1253}, {3840, 2160});
    if (frame.share) view_share::internal::Bind(context.Get(), *frame.share, reshade::api::pipeline_stage::pixel_shader);
    every_pixel::Keep(context.Get(), frame.scene);
    // Another draw of the frame between them, with the whole picture for its share: the red light of TestBorder lies there.
    if (frame.share) view_share::internal::Bind(context.Get(), {1.f, 1.f, 1.f, 1.f}, reshade::api::pipeline_stage::pixel_shader);
  }
  const Target other = MakeTarget();
  if (frame.other_picture) context->CopyResource(other.texture.Get(), rig.shrunk.texture.Get());
  ID3D11ShaderResourceView* shrunk = (frame.other_picture ? other : rig.shrunk).srv.Get();
  Draw(rig, rig.every_pixel.Get(), rig.result, {rig.points.Get(), shrunk, rig.strangers_view.Get()}, (frame.sdr ? rig.settings_sdr : rig.settings).Get(), false);
  DrawContext command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
  const auto hooked = every_pixel::internal::OnBrightPassDraw(command);
  REQUIRE(hooked.finalize_callback != nullptr && !hooked.bypass);
  context->Draw(3, 0);
  hooked.finalize_callback(command, hooked.post_data);
  if (bindings_back != nullptr) {
    std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
    for (UINT slot = 0; slot < 3; ++slot) context->PSGetShaderResources(slot, 1, views[slot].GetAddressOf());
    ComPtr<ID3D11Buffer> constants;
    context->PSGetConstantBuffers(12, 1, constants.GetAddressOf());
    *bindings_back = views[0] == rig.points && views[1].Get() == shrunk && views[2] == rig.strangers_view && constants == rig.stranger;
  }
  return Texels(rig.result);
}

std::vector<Texel> Shipped(const Rig& rig, ID3D11ShaderResourceView* scene, bool sdr) {
  Draw(rig, rig.shrink.Get(), rig.shrunk, {scene, nullptr, nullptr}, rig.settings.Get());
  Draw(rig, rig.shipped.Get(), rig.result, {rig.points.Get(), rig.shrunk.srv.Get(), nullptr}, (sdr ? rig.settings_sdr : rig.settings).Get());
  return Texels(rig.result);
}

bool SameBits(const std::vector<Texel>& a, const std::vector<Texel>& b) { return std::memcmp(a.data(), b.data(), a.size() * sizeof(Texel)) == 0; }

// The largest difference of a channel, of the shipped value; endless where only one of the two is a number.
double Apart(const std::vector<Texel>& ours, const std::vector<Texel>& shipped) {
  double apart = 0.;
  for (size_t texel = 0; texel < ours.size(); ++texel) {
    for (size_t channel = 0; channel < 4; ++channel) {
      const double a = ours[texel][channel];
      const double b = shipped[texel][channel];
      if (a == b || (std::isnan(a) && std::isnan(b))) continue;
      const double difference = std::abs(a - b) / std::max(std::abs(b), 1e-3);
      apart = std::isfinite(difference) ? std::max(apart, difference) : std::numeric_limits<double>::infinity();
    }
  }
  return apart;
}

void TestSwitch() {
  const std::vector<uint8_t> shipped = {1};
  const std::vector<uint8_t> ours = {2};
  for (const auto* value : {static_cast<const wchar_t*>(nullptr), L"0", L"1"}) {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_BLOOM_PIXELS", value);
    renodx::mods::shader::CustomShaders shaders;
    shaders[every_pixel::BRIGHT_PASS_SHADER].code = shipped;
    every_pixel::SetUp(&shaders, ours);
    const bool on = value != nullptr && value[0] == L'1';
    CHECK("O", every_pixel::asked == on && shaders[every_pixel::BRIGHT_PASS_SHADER].code.data() == (on ? ours : shipped).data(), "the variable %ls: %s", value == nullptr ? L"unset" : value,
          on ? "on" : "off, the shipped shader");
  }
}

void TestLamps(const Rig& rig) {
  constexpr UINT CELL_X = 60;   // 4 texels
  constexpr UINT CELL_Y = 135;  // 16
  constexpr UINT CELLS_X = 64;
  constexpr UINT PLACES = 15 * 68;
  constexpr double PIXELS = (3840. / SIDE) * (2160. / SIDE);  // a texel
  for (const UINT side : {1u, 2u, 4u, 8u, 16u}) {
    for (const float light : {4.f, 20.f, 100.f}) {
      Picture picture = {.width = 3840, .height = 2160, .texels = std::vector<Texel>(size_t{3840} * 2160, {0.2f, 0.2f, 0.2f, 1.f})};
      for (UINT place = 0; place < PLACES; ++place) {
        const UINT left = ((place % CELLS_X) * CELL_X) + 20 + (place % 15);
        const UINT top = ((place / CELLS_X) * CELL_Y) + 40 + (place / 15);
        for (UINT y = 0; y < side; ++y) std::fill_n(picture.texels.begin() + (static_cast<ptrdiff_t>(top + y) * 3840) + left, side, Texel{light, light, light, 1.f});
      }
      const auto scene = Upload(picture);
      const auto glow = [&](const std::vector<Texel>& texels) {
        std::array<double, 2> range = {std::numeric_limits<double>::max(), 0.};
        for (UINT place = 0; place < PLACES; ++place) {
          double sum = 0.;
          for (UINT y = 0; y < 16; ++y) {
            for (UINT x = 0; x < 4; ++x) sum += texels[((((place / CELLS_X) * 16) + y) * size_t{SIDE}) + ((place % CELLS_X) * 4) + x][1];
          }
          range = {std::min(range[0], sum * PIXELS), std::max(range[1], sum * PIXELS)};
        }
        return range;
      };
      const double expected = side * side * BrightPart({light, light, light, 1.f})[1];
      const auto ours = glow(BrightPass(rig, {.scene = scene.Get()}));
      const auto old = glow(Shipped(rig, scene.Get(), false));
      CHECK("L", ours[0] >= expected * 0.998 && ours[1] <= expected * 1.002, "a %u x %u lamp at %g: %.2f to %.2f, expected %.2f (as shipped %.2f to %.2f)", side, side, light, ours[0], ours[1],
            expected, old[0], old[1]);
      if (side == 2 && light == 20.f) CHECK("L", old[1] > 0. && old[0] < 0.01 * old[1], "CONTROL as shipped that lamp comes and goes: %.2f to %.2f", old[0], old[1]);
    }
  }
}

void TestBorder(const Rig& rig) {
  struct Size {
    UINT width;
    UINT height;
  };
  const Texel light = {4.f, 4.f, 4.f, 1.f};
  const double expected = BrightPart(light)[0];
  const auto judge = [&](const char* name, const std::vector<Texel>& texels) {
    size_t wrong = 0;
    for (const auto& texel : texels) wrong += (std::abs(texel[0] - expected) <= 1e-4 * expected && texel[0] == texel[1] && texel[1] == texel[2] && texel[3] == 1.f) ? 0 : 1;
    CHECK("E", wrong == 0, "%s: %zu of %zu texels wrong, the last one %.5f %.5f %.5f, expected %.5f", name, wrong, texels.size(), texels.back()[0], texels.back()[1], texels.back()[2], expected);
  };
  for (const auto& [width, height] : {Size{1920, 1080}, Size{2560, 1440}, Size{3440, 1440}, Size{3840, 2160}, Size{5120, 1440}, Size{7680, 4320}}) {
    const auto scene = Upload({.width = width, .height = height, .texels = std::vector<Texel>(size_t{width} * height, light)});
    judge(std::format("{} x {}", width, height).c_str(), BrightPass(rig, {.scene = scene.Get()}));
  }
  Picture corner = {.width = 3840, .height = 2160, .texels = std::vector<Texel>(size_t{3840} * 2160, {500.f, 0.f, 0.f, 1.f})};
  for (UINT y = 0; y < 1253; ++y) std::fill_n(corner.texels.begin() + (static_cast<ptrdiff_t>(y) * 3840), 2227, light);
  const auto scene = Upload(corner);
  const std::array<float, 4> frames = {1.f, 1.f, 2227.f / 3840.f, 1253.f / 2160.f};
  judge("W2 58% render scale, red outside the drawn part", BrightPass(rig, {.scene = scene.Get(), .share = frames}));
  const auto whole = Upload({.width = 3840, .height = 2160, .texels = std::vector<Texel>(size_t{3840} * 2160, light)});
  judge("W2 58% render scale, the upscaler's whole picture", BrightPass(rig, {.scene = whole.Get(), .share = std::array{1.f, 1.f, 1.f, 1.f}}));
}

void TestPicture(const Rig& rig) {
  Picture picture = {.width = 3840, .height = 2160, .texels = std::vector<Texel>(size_t{3840} * 2160)};
  std::mt19937 random(11);
  std::normal_distribution<float> stops(-1.f, 3.f);
  for (auto& texel : picture.texels) {
    for (size_t channel = 0; channel < 3; ++channel) texel[channel] = std::exp2(stops(random)) - 0.05f;
  }
  std::vector<std::array<double, 3>> bright(picture.texels.size());
  std::ranges::transform(picture.texels, bright.begin(), BrightPart);
  const auto clean = Upload(picture);
  const auto texels = BrightPass(rig, {.scene = clean.Get()});
  double apart = 0.;
  for (UINT row = 0; row < SIDE; ++row) {
    const double top = row * 2160. / SIDE;
    const double bottom = top + (2160. / SIDE);
    for (UINT column = 0; column < SIDE; ++column) {
      std::array<double, 3> sum = {};
      for (UINT y = static_cast<UINT>(top); y < bottom; ++y) {
        const double covered = std::min<double>(y + 1., bottom) - std::max<double>(y, top);
        for (UINT x = column * 15; x < (column + 1) * 15; ++x) {
          for (size_t channel = 0; channel < 3; ++channel) sum[channel] += covered * bright[(size_t{y} * 3840) + x][channel];
        }
      }
      for (size_t channel = 0; channel < 3; ++channel) {
        const double expected = sum[channel] * SIDE * SIDE / (3840. * 2160.);
        const double difference = std::abs(texels[(size_t{row} * SIDE) + column][channel] - expected) / std::max(expected, 1e-3);
        apart = std::isfinite(difference) ? std::max(apart, difference) : std::numeric_limits<double>::infinity();
      }
    }
  }
  CHECK("P", apart <= 2e-3, "a random picture: the largest difference to the sums by hand is %.2e of the value", apart);

  std::uniform_int_distribution<size_t> places(0, picture.texels.size() - 1);
  for (int bad = 0; bad < 3000; ++bad) {
    constexpr float ENDLESS = std::numeric_limits<float>::infinity();
    constexpr float NO_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr std::array<Texel, 4> BAD = {{{ENDLESS, ENDLESS, ENDLESS, 1.f}, {ENDLESS, 1.f, 1.f, 1.f}, {NO_NUMBER, 1.f, 1.f, 1.f}, {-ENDLESS, 2.f, NO_NUMBER, 1.f}}};
    picture.texels[places(random)] = BAD[bad % 4];
  }
  const auto holed = BrightPass(rig, {.scene = Upload(picture).Get()});
  CHECK("P", std::ranges::all_of(holed, [](const Texel& texel) { return std::ranges::all_of(texel, [](float value) { return std::isfinite(value) && value >= 0.f; }); }),
        "3,000 pixels infinite or not a number: every texel finite and not below 0");

  for (const auto& [name, view] : {std::pair{"the random picture", clean}, std::pair{"with the 3,000 pixels", Upload(picture)}}) {
    ID3D11ShaderResourceView* scene = view.Get();
    const auto shipped = Shipped(rig, scene, false);
    CHECK("S", SameBits(BrightPass(rig, {.scene = scene, .sdr = true}), Shipped(rig, scene, true)), "%s, Rendering Mode SDR: the shipped shader's bits", name);
    bool back = false;
    const auto ours = BrightPass(rig, {.scene = scene}, &back);
    CHECK("W1", back, "%s: t0, t1, t2 and b12 after the draw are the game's", name);
    CHECK("S", !(Apart(ours, shipped) <= 1e-2), "%s: CONTROL with the scene the picture is another", name);
    const auto stranger = BrightPass(rig, {.scene = scene, .other_picture = true});
    CHECK("W3", Apart(stranger, shipped) <= 1e-5, "%s, another picture's bright pass: no scene, %.1e of the value from the shipped shader's (%s bits)", name, Apart(stranger, shipped),
          SameBits(stranger, shipped) ? "the same" : "other");
    const auto unseen = BrightPass(rig, {.scene = scene, .known = false});
    CHECK("S", Apart(unseen, shipped) <= 1e-5, "%s, a frame whose shrink was not seen, behind one whose was: %.1e of the value from the shipped shader's (%s bits)", name, Apart(unseen, shipped),
          SameBits(unseen, shipped) ? "the same" : "other");
  }
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 3);
  UINT flags = 0;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
  mock_device.native = device;
  commands.owner = &mock_device;
  commands.native = context;
  TestSwitch();
  const Rig rig = MakeRig(argv[1], argv[2]);
  TestLamps(rig);
  TestBorder(rig);
  TestPicture(rig);
  every_pixel::internal::state.scene = {};
  std::printf(failures == 0 ? "BLOOM EVERY PIXEL: ALL PASSED\n" : "BLOOM EVERY PIXEL: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
