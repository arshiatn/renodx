// PsychoV35's toe against Vanilla below white, through the add-on's built tone mappers on the GPU
// (build\<game>.include\embed): Shogun 2's tonemap00 0xEF060C7C (UE4's FilmToneMap with the game's constants, its
// grading neutral, Gamma 2.0) and Rome Remastered's t00 0xB72063D6 (Feral's Hable on the luminance, the LUT's strength 0,
// the auto exposure's 1, no vignette, no dither). Recommended (PsychoV35 at its defaults, each game's Hue Clip: Shogun 2
// 70, Rome Remastered 80) and Shogun 2's "SDR-like" preset (Roll-off 2) against Rendering Mode
// SDR, both as a 2.2 display shows them, 1000 / 203 nits: grey where SDR is 0.05 - 1, 1 - 15 and 15 - 100 nits; colour (OkLab
// chroma at equal lightness) where SDR is 1 - 30 and 30 - 150 nits (tw_psychov35 part 8's bands); each grey ramp must
// rise and SDR reach 150 nits (the bindings reach the curves). Shogun 2's PsychoV35 sits behind each map's own film curve:
// its bars on all four curves of the game (below), PsychoV35's highlights within 15 % of Musa's own at 1000 / 203 and 20 % at
// 2500 / 275 among them; controls: Musa's own must fail the shadows, HDR (Extended) must be the game's grey. On the battle
// maps' curve also (test/tw_hdr_colour.hpp; each control is this shader with one text changed): a pale colour never more than
// 0.010 of OkLab chroma under its highest so far (control: the curve's own colour), the sky's hue where SDR's brightest channel
// is 0.8 or more at most 5 degrees off SDR's on average (control: the sky moved twice). Then the V35 FIT for
// Rome Remastered: PsychoV35's sliders minimax-fitted to the game's SDR below white, shared.h ROME_V35_* within 5 % and
// within 0.5 % of the fit's best; control: Musa's own sliders must fail the 5 %.
// At 4K (R-631): the chart tiled over 3840 x 2160 (test/tw_tiles.hpp), every draw's tiles bit-equal to its first, the fits
// and the bars on that first tile.
// First Shogun 2's tone mapper by itself (TestShogun2Output): HDR (Extended)'s roll-off starts at Paper White whatever the
// Peak, rises and stays within it; a little Gamut Compression changes little; SDR on an SDR display follows the
// game's Brightness.
// tests <build folder> [shoulder: that part alone] [an older 0xEF060C7C.cso: HDR (Extended)'s change from it, a report]
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <tuple>
#include <vector>

#include "../tw_changed_shader.hpp"
#include "../tw_device.hpp"
#include "../tw_hdr_colour.hpp"
#include "../tw_tiles.hpp"

namespace shogun2 {
#include "src/games/twshogun2completeedition/shared.h"
}  // namespace shogun2
namespace romer {
#include "src/games/twromeremastered/shared.h"
}  // namespace romer

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

// The chart, one tile of the screen.
constexpr UINT WIDTH = 64;   // grey, then 21 hues x 3 saturations
constexpr UINT HEIGHT = 96;  // a quarter stop a row
constexpr float NITS = 203.f;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

static ComPtr<ID3D11Buffer> Constants(const void* data, size_t bytes) {
  std::vector<uint8_t> registers(((bytes + 15) / 16) * 16);
  std::memcpy(registers.data(), data, bytes);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(registers.size()), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = registers.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

static ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, const std::vector<Float4>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = width * 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &initial, texture.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  return view;
}

// One 16-byte element (Shogun 2's Auto_exposure_output, Rome Remastered's t1_t).
static ComPtr<ID3D11ShaderResourceView> Structured(const Float4& element) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = element.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                     .Buffer = {.FirstElement = 0, .NumElements = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf());
  return view;
}

// Rome Remastered's colour LUT: one texel (its strength is 0).
static ComPtr<ID3D11ShaderResourceView> Lut() {
  const Float4 texel = {0.5f, 0.5f, 0.5f, 1.f};
  const D3D11_TEXTURE3D_DESC desc = {.Width = 1, .Height = 1, .Depth = 1, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texel.data(), .SysMemPitch = 16, .SysMemSlicePitch = 16};
  ComPtr<ID3D11Texture3D> texture;
  device->CreateTexture3D(&desc, &initial, texture.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  return view;
}

static ComPtr<ID3D11PixelShader> LoadPixelShader(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) {
    std::printf("missing %s (build the add-on first)\n", path.string().c_str());
    std::exit(2);
  }
  return shader;
}

static float Luminance(const Float3& c) { return 0.2126390059f * c[0] + 0.7151686788f * c[1] + 0.0721923154f * c[2]; }

static Float3 Hue(float degrees, float saturation) {
  Float3 rgb;
  for (int i = 0; i < 3; ++i) {
    const float k = std::fmod(degrees / 60.f + (i == 0 ? 5.f : (i == 1 ? 3.f : 1.f)), 6.f);
    rgb[i] = 1.f - std::max(0.f, std::min({k, 4.f - k, 1.f}));
  }
  for (float& channel : rgb) channel = 1.f - saturation * (1.f - channel);
  return rgb;
}

static std::vector<Float3> HueColumns() {
  std::vector<Float3> columns = {{1.f, 1.f, 1.f}};
  for (int h = 0; h < 21; ++h) {
    for (const float s : {0.4f, 0.8f, 0.95f}) columns.push_back(Hue(h * 360.f / 21.f, s));
  }
  return columns;
}

// Each column's colour at one luminance a row: white x 2^(first_stop + row / 4).
static std::vector<Float4> Scene(float first_stop, float white, const std::vector<Float3>& columns = HueColumns()) {
  std::vector<Float4> texels(WIDTH * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float brightness = white * std::exp2(first_stop + 0.25f * y);
    for (UINT x = 0; x < WIDTH; ++x) {
      const float scale = brightness / Luminance(columns[x]);
      texels[y * WIDTH + x] = {columns[x][0] * scale, columns[x][1] * scale, columns[x][2] * scale, 1.f};
    }
  }
  return texels;
}

// OkLab (Ottosson) from linear BT.709: {L, a, b}.
static Float3 OkLab(const Float3& c) {
  const float l = 0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2];
  const float m = 0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2];
  const float s = 0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2];
  const float l3 = std::cbrt(l), m3 = std::cbrt(m), s3 = std::cbrt(s);
  return {0.2104542553f * l3 + 0.7936177850f * m3 - 0.0040720468f * s3, 1.9779984951f * l3 - 2.4285922050f * m3 + 0.4505937099f * s3,
          0.0259040371f * l3 + 0.7827717662f * m3 - 0.8086757660f * s3};
}

struct Bindings {
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;     // from t0
  std::vector<std::pair<UINT, ComPtr<ID3D11Buffer>>> constants;  // slot, buffer
};

// The shader over the screen, its output's first tile (every tile checked equal to it) decoded at 2.2 (Paper White 1).
static std::vector<Float3> Draw(ID3D11PixelShader* shader, const Bindings& bindings) {
  static ComPtr<ID3D11VertexShader> vertex;
  static ComPtr<ID3D11SamplerState> point;
  static tw_test::ScreenTarget target;
  if (vertex == nullptr) {
    target = tw_test::MakeScreenTarget(device.Get());
    constexpr char SOURCE[] =
        "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {"
        "  uv = float2((id << 1) & 2, id & 2); position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> code;
    D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr);
    device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex.GetAddressOf());
    const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .MaxLOD = D3D11_FLOAT32_MAX};
    device->CreateSamplerState(&desc, point.GetAddressOf());
  }
  std::vector<ID3D11ShaderResourceView*> views;
  for (const auto& view : bindings.views) views.push_back(view.Get());
  const std::array<ID3D11SamplerState*, 16> samplers = {point.Get(), point.Get(), point.Get(), point.Get(), point.Get(), point.Get(),
                                                        point.Get(), point.Get(), point.Get(), point.Get(), point.Get(), point.Get(),
                                                        point.Get(), point.Get(), point.Get(), point.Get()};
  const D3D11_VIEWPORT viewport = {.Width = tw_test::SCREEN_WIDTH, .Height = tw_test::SCREEN_HEIGHT, .MaxDepth = 1.f};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  for (const auto& [slot, buffer] : bindings.constants) context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target.target.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  const tw_test::FirstTile tile = tw_test::ReadFirstTile(device.Get(), context.Get(), target, WIDTH, HEIGHT);
  CHECK(tile.check.mismatches == 0 && tile.check.shifted > 0, "the tile line above");
  std::vector<Float3> linear(WIDTH * HEIGHT);
  for (size_t i = 0; i < linear.size(); ++i) {
    for (int c = 0; c < 3; ++c) linear[i][c] = std::copysign(std::pow(std::abs(tile.texels[i][c]), 2.2f), tile.texels[i][c]);
  }
  return linear;
}

// PsychoV35's sliders at twattila::psycho35::Defaults; contrast and roll-off as the preset's.
template <typename Injection>
static Injection Psycho35(float hdr, float hue_clip, float contrast, float roll_off) {
  Injection si = {};
  si.peak_white_nits = 1000.f;
  si.diffuse_white_nits = NITS;
  si.graphics_white_nits = NITS;
  si.hdr = hdr;
  si.hue_clip = hue_clip;
  si.v35_exposure = si.v35_highlights = si.v35_shadows = 1.f;
  si.v35_contrast = contrast;
  si.v35_highlight_contrast = si.v35_shadow_contrast = 1.f;
  si.v35_saturation = si.v35_highlight_saturation = 1.f;
  si.v35_roll_off = roll_off;
  si.v35_gamut_compression = 1.f;
  return si;
}

// Shogun 2's scene and constants, without the add-on's (b13): the game's constants (data.pack *.lighting TONE_MAPPING:
// toe 0.5, black clip 0, white clip 0.04; `slope` and `shoulder` by map), Brightness 1 without auto exposure, Gamma 2.0
// (g_inv_gamma_output 0.5), the grading neutral; `brightness`: the menu's Brightness (g_brightness, 1 at 10).
static Bindings Shogun2Scene(float slope, float toe, float shoulder, float brightness = 1.f, const std::vector<Float3>& columns = HueColumns()) {
  std::array<float, 38 * 4> camera = {};
  camera[(37 * 4) + 0] = tw_test::SCREEN_WIDTH;
  camera[(37 * 4) + 1] = tw_test::SCREEN_HEIGHT;
  camera[(37 * 4) + 2] = 1.f / tw_test::SCREEN_WIDTH;
  camera[(37 * 4) + 3] = 1.f / tw_test::SCREEN_HEIGHT;
  const std::array<float, 4> colorimetry = {brightness, 0.f, 0.5f, 0.f};
  std::array<float, 6 * 4> tone_mapping = {};
  tone_mapping[0] = tone_mapping[1] = 1.f;  // brightness, its fade
  tone_mapping[(4 * 4) + 1] = slope;
  tone_mapping[(4 * 4) + 2] = toe;
  tone_mapping[(4 * 4) + 3] = shoulder;
  tone_mapping[(5 * 4) + 1] = 0.04f;  // white clip; black clip 0, g_use_auto_exposure 0
  std::array<float, 23 * 4> grading = {};
  for (UINT c = 2; c < 22; ++c) {
    // saturation, contrast, gamma, gain, offset: global, shadows, mids, highlights
    for (UINT i = 0; i < 4; ++i) grading[(c * 4) + i] = ((c - 2) % 5 == 4) ? 0.f : 1.f;
  }
  grading[(22 * 4) + 0] = 0.09f;  // cg_shadows_max
  grading[(22 * 4) + 1] = grading[(22 * 4) + 2] = 0.5f;  // cg_mids_max, cg_highlights_max
  grading[(22 * 4) + 3] = 6500.f;  // cg_color_temp
  return {.views = {Texture(tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT, tw_test::Tiled(Scene(-16.f, 1.f, columns), WIDTH, HEIGHT)),
                    Texture(tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT, std::vector<Float4>(size_t{tw_test::SCREEN_WIDTH} * tw_test::SCREEN_HEIGHT)),
                    Structured({1.f, 0.f, 0.f, 0.f})},
          .constants = {{0, Constants(camera.data(), sizeof(camera))},
                        {1, Constants(colorimetry.data(), sizeof(colorimetry))},
                        {2, Constants(tone_mapping.data(), sizeof(tone_mapping))},
                        {3, Constants(grading.data(), sizeof(grading))}}};
}

static std::vector<Float3> RunShogun2(ID3D11PixelShader* shader, const Bindings& scene, const shogun2::ShaderInjectData& si) {
  Bindings bindings = scene;
  bindings.constants.emplace_back(13, Constants(&si, sizeof(si)));
  return Draw(shader, bindings);
}

// Rome Remastered: the scene stored gamma-encoded (t00 decodes it at 2.2), the auto exposure's exposure 1 without its
// shadow boost (t1 {1, 0, 0, 0}), Hable's white `white`, Gamma 2.2 (in-game 50 %), the LUT's strength 0, the vignette's
// edge past the screen, the dither's noise 0.5 (none: its own 64 x 64 texture).
static Bindings RomeScene(float white) {
  auto scene = Scene(-20.f, white);
  for (auto& texel : scene) {
    for (int i = 0; i < 3; ++i) texel[i] = std::pow(texel[i], 1.f / 2.2f);
  }
  std::array<float, 5 * 4> cb0 = {};
  const std::array<uint32_t, 2> size = {tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT};
  std::memcpy(cb0.data(), size.data(), sizeof(size));
  cb0[3] = 1.f;  // brightness / fade
  cb0[4] = 2.2f;  // gamma
  cb0[5] = white;
  cb0[6] = 1.f;  // exposure
  cb0[8] = 1.f;
  cb0[9] = cb0[10] = 1e6f;  // the vignette's edge
  cb0[11] = cb0[12] = cb0[13] = 1.f;
  return {.views = {Texture(tw_test::SCREEN_WIDTH, tw_test::SCREEN_HEIGHT, tw_test::Tiled(scene, WIDTH, HEIGHT)), Structured({1.f, 0.f, 0.f, 0.f}),
                    Lut(), Texture(64, 64, std::vector<Float4>(64 * 64, {0.5f, 0.5f, 0.5f, 0.5f}))},
          .constants = {{0, Constants(cb0.data(), sizeof(cb0))}}};
}

static std::vector<Float3> RunRome(ID3D11PixelShader* shader, const Bindings& scene, const romer::ShaderInjectData& si) {
  Bindings bindings = scene;
  bindings.constants.emplace_back(13, Constants(&si, sizeof(si)));
  return Draw(shader, bindings);
}

struct Range {
  float low = 1e9f, high = 0.f;
};

// PsychoV35 over SDR: grey where SDR is 0.05 - 1, 1 - 15 and 15 - 100 nits; colour (OkLab chroma at equal lightness,
// the geometric mean over the 63 colours and each colour's own) where SDR is 1 - 30 and 30 - 150 nits.
struct Comparison {
  std::array<Range, 3> grey;
  std::array<float, 2> chroma = {};
  std::array<Range, 2> per_colour;
};

static Comparison Compare(const std::vector<Float3>& sdr, const std::vector<Float3>& v35) {
  Comparison comparison;
  auto& grey = comparison.grey;
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float sdr_nits = Luminance(sdr[y * WIDTH]) * NITS;
    const float ratio = Luminance(v35[y * WIDTH]) / std::max(Luminance(sdr[y * WIDTH]), 1e-9f);
    const int band = (sdr_nits >= 0.05f && sdr_nits <= 1.f) ? 0 : ((sdr_nits > 1.f && sdr_nits <= 15.f) ? 1 : ((sdr_nits > 15.f && sdr_nits <= 100.f) ? 2 : -1));
    if (band < 0) continue;
    grey[band].low = std::min(grey[band].low, ratio);
    grey[band].high = std::max(grey[band].high, ratio);
  }
  // Chroma at equal lightness: PsychoV35's chroma interpolated where its lightness is SDR's.
  std::array<double, 2> log_sums = {};
  std::array<int, 2> counts = {};
  auto& per_colour = comparison.per_colour;
  for (UINT column = 1; column < WIDTH; ++column) {
    std::array<double, 2> column_sums = {};
    std::array<int, 2> column_counts = {};
    for (UINT y = 0; y < HEIGHT; ++y) {
      const Float3& game_colour = sdr[y * WIDTH + column];
      const float sdr_nits = Luminance(game_colour) * NITS;
      const int band = (sdr_nits >= 1.f && sdr_nits <= 30.f) ? 0 : ((sdr_nits > 30.f && sdr_nits <= 150.f) ? 1 : -1);
      if (band < 0) continue;
      const Float3 game_lab = OkLab(game_colour);
      const float game_chroma = std::hypot(game_lab[1], game_lab[2]);
      if (game_chroma < 0.01f) continue;
      for (UINT j = 0; j + 1 < HEIGHT; ++j) {
        const Float3 below = OkLab(v35[j * WIDTH + column]);
        const Float3 above = OkLab(v35[(j + 1) * WIDTH + column]);
        if (game_lab[0] < below[0] || game_lab[0] > above[0]) continue;
        const float t = (above[0] > below[0]) ? (game_lab[0] - below[0]) / (above[0] - below[0]) : 0.f;
        const float chroma = std::lerp(std::hypot(below[1], below[2]), std::hypot(above[1], above[2]), t);
        column_sums[band] += std::log(chroma / game_chroma);
        ++column_counts[band];
        break;
      }
    }
    for (int band = 0; band < 2; ++band) {
      if (column_counts[band] == 0) continue;
      const float column_ratio = static_cast<float>(std::exp(column_sums[band] / column_counts[band]));
      per_colour[band].low = std::min(per_colour[band].low, column_ratio);
      per_colour[band].high = std::max(per_colour[band].high, column_ratio);
      log_sums[band] += column_sums[band];
      counts[band] += column_counts[band];
    }
  }
  for (int band = 0; band < 2; ++band) {
    comparison.chroma[band] = static_cast<float>(std::exp(log_sums[band] / std::max(counts[band], 1)));
  }
  return comparison;
}

// `display`: PsychoV35's Peak / Paper White (both ramps relative to Paper White; the bands are SDR x 203 nits).
static void Report(const char* name, const std::vector<Float3>& sdr, const std::vector<Float3>& v35, const char* display = "1000 / 203") {
  bool sdr_rises = true, v35_rises = true;
  for (UINT y = 1; y < HEIGHT; ++y) {
    sdr_rises = sdr_rises && Luminance(sdr[y * WIDTH]) >= Luminance(sdr[(y - 1) * WIDTH]) - 1e-7f;
    v35_rises = v35_rises && Luminance(v35[y * WIDTH]) >= Luminance(v35[(y - 1) * WIDTH]) - 1e-7f;
  }
  const float sdr_top = Luminance(sdr[(HEIGHT - 1) * WIDTH]) * NITS;
  CHECK(sdr_rises && v35_rises, "%s: the grey ramp falls somewhere (SDR %d, PsychoV35 %d)", name, sdr_rises, v35_rises);
  CHECK(sdr_top > 150.f, "%s: SDR's top %g nits (the ramp misses the bands)", name, sdr_top);
  const Comparison c = Compare(sdr, v35);
  std::printf("%s: PsychoV35 over Rendering Mode SDR below white, %s nits\n"
              "   grey where SDR is 0.05 - 1 nits x%.3f..x%.3f, 1 - 15 nits x%.3f..x%.3f, 15 - 100 nits x%.3f..x%.3f\n"
              "   colour at equal lightness, SDR 1 - 30 nits x%.3f (per colour x%.2f..x%.2f), 30 - 150 nits x%.3f (x%.2f..x%.2f)\n",
              name, display, c.grey[0].low, c.grey[0].high, c.grey[1].low, c.grey[1].high, c.grey[2].low, c.grey[2].high, c.chroma[0],
              c.per_colour[0].low, c.per_colour[0].high, c.chroma[1], c.per_colour[1].low, c.per_colour[1].high);
}

static Float3 ToBt2020(const Float3& c) {
  return {0.6274038959f * c[0] + 0.3292830384f * c[1] + 0.0433130657f * c[2], 0.0690972894f * c[0] + 0.9195403951f * c[1] + 0.0113623156f * c[2],
          0.0163914389f * c[0] + 0.0880133079f * c[1] + 0.8955952532f * c[2]};
}

static float Highest(const Float3& c) { return std::max({c[0], c[1], c[2]}); }

// HDR (Extended)'s last steps on a colour `open` (BT.709, Paper White 1) that its Peak left alone, as the display's BT.2020
// channels: back to AP1 (ApplyGameGamma undone, the game's 6500 K to 6000 K white balance), each channel over Paper White rolled
// off to the Peak (Neutwo), then out again with ApplyGameGamma and LimitToPeak.
static Float3 RolledOff(const Float3& open, float limit) {
  Float3 linear;
  for (size_t c = 0; c < 3; ++c) linear[c] = (open[c] < 1.f) ? std::pow(std::max(open[c], 0.f), 1.f / 1.1f) : 1.f + ((open[c] - 1.f) / 1.1f);
  Float3 ap1 = {0.62268276f * linear[0] + 0.35433284f * linear[1] + 0.04692333f * linear[2],
                0.06996274f * linear[0] + 0.90784416f * linear[1] + 0.01392962f * linear[2],
                0.01922536f * linear[0] + 0.10362526f * linear[1] + 0.80671783f * linear[2]};
  const float shoulder = (limit - 1.f) / 1.1f;
  for (float& channel : ap1) {
    const float over_white = std::max(channel - 1.f, 0.f);
    channel = std::min(channel, 1.f) + (shoulder * over_white / std::hypot(over_white, shoulder));
  }
  Float3 out = {1.68124571f * ap1[0] - 0.64630409f * ap1[1] - 0.08663113f * ap1[2],
                -0.12920458f * ap1[0] + 1.15335473f * ap1[1] - 0.01239973f * ap1[2],
                -0.02347003f * ap1[0] - 0.13274933f * ap1[1] + 1.24324814f * ap1[2]};
  for (float& channel : out) channel = (channel < 1.f) ? std::pow(std::max(channel, 0.f), 1.1f) : 1.f + (1.1f * (channel - 1.f));
  Float3 shown = ToBt2020(out);
  const float y = std::min(0.2627002120f * shown[0] + 0.6779980715f * shown[1] + 0.0593017165f * shown[2], limit);
  if (const float highest = Highest(shown); highest > limit) {
    for (float& channel : shown) channel = y + ((channel - y) * std::clamp((limit - y) / (highest - y), 0.f, 1.f));
  }
  return shown;
}

static void TestShogun2Output(ID3D11PixelShader* tonemap00, ID3D11PixelShader* older) {
  using ShogunData = shogun2::ShaderInjectData;
  const Bindings battle = Shogun2Scene(0.88f, 0.5f, 0.135f);
  const auto extended = [](float peak) {
    auto si = Psycho35<ShogunData>(1.f, 0.7f, 1.f, 1.f);
    si.ext_exposure = si.ext_highlights = si.ext_shadows = si.ext_contrast = 1.f;
    si.ext_saturation = si.ext_highlight_saturation = 1.f;
    si.peak_white_nits = peak;
    return si;
  };
  // Far from its Peak the roll-off is the curve itself: the reference below Paper White.
  const auto open = RunShogun2(tonemap00, battle, extended(1e6f));
  for (const float peak : {400.f, 1000.f, 2500.f}) {
    const float limit = peak / NITS;
    const auto ramp = RunShogun2(tonemap00, battle, extended(peak));
    size_t below = 0, moved = 0, falls = 0, over = 0, rolled = 0, rolled_wrong = 0;
    float rolled_off = 0.f;
    for (size_t i = 0; i < ramp.size(); ++i) {
      over += (Highest(ToBt2020(ramp[i])) > limit * 1.001f) ? 1 : 0;  // the display's channels, LimitToPeak's
      if (i >= WIDTH) falls += (Luminance(ramp[i]) < Luminance(ramp[i - WIDTH]) * 0.9999f) ? 1 : 0;
      // Grey over Paper White: the roll-off's own sum.
      if (i % WIDTH == 0 && Highest(open[i]) > 1.01f) {
        const Float3 expected = RolledOff(open[i], limit);
        const Float3 shown = ToBt2020(ramp[i]);
        float off = 0.f;
        for (size_t c = 0; c < 3; ++c) off = std::max(off, std::abs((shown[c] / expected[c]) - 1.f));
        ++rolled;
        rolled_wrong += (off > 0.005f) ? 1 : 0;
        rolled_off = std::max(rolled_off, off);
      }
      // Grey: every channel below Paper White.
      if (i % WIDTH != 0 || Highest(open[i]) >= 0.99f) continue;
      ++below;
      moved += (std::abs(Highest(ramp[i]) - Highest(open[i])) > 1e-3f * Highest(open[i]) + 1e-6f) ? 1 : 0;
    }
    CHECK(below > 40 && moved == 0, "HDR (Extended), Peak %.0f: %zu of %zu greys below Paper White moved by the Peak", peak, moved, below);
    CHECK(falls == 0 && over == 0, "HDR (Extended), Peak %.0f: %zu fall with more light, %zu over the Peak", peak, falls, over);
    CHECK(rolled > 20 && rolled_wrong == 0, "HDR (Extended), Peak %.0f: %zu of %zu greys over Paper White off the roll-off, up to %.2f %%", peak,
          rolled_wrong, rolled, rolled_off * 100.f);
    const float top = Luminance(ramp[(HEIGHT - 1) * WIDTH]);
    CHECK(top > 0.9f * limit, "HDR (Extended), Peak %.0f: the brightest grey only %.0f nits", peak, top * NITS);
    std::printf("Shogun 2 HDR (Extended), Peak %.0f: %zu greys below Paper White the same at any Peak, the brightest %.0f nits, "
                "%zu above it within %.3f %% of the roll-off\n", peak, below, top * NITS, rolled, rolled_off * 100.f);
    if (older == nullptr) continue;
    const auto old_ramp = RunShogun2(older, battle, extended(peak));
    std::array<Range, 3> change;  // the grey's, where the older one shows up to 0.5, 0.5 - 1 and over 1 x Paper White
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float old_y = Luminance(old_ramp[y * WIDTH]);
      if (old_y * NITS < 0.05f) continue;
      auto& band = change[(old_y <= 0.5f) ? 0 : ((old_y <= 1.f) ? 1 : 2)];
      band.low = std::min(band.low, Luminance(ramp[y * WIDTH]) / old_y);
      band.high = std::max(band.high, Luminance(ramp[y * WIDTH]) / old_y);
    }
    std::printf("   over the older shader: x%.3f..x%.3f up to half Paper White, x%.3f..x%.3f up to it, x%.3f..x%.3f over it\n", change[0].low,
                change[0].high, change[1].low, change[1].high, change[2].low, change[2].high);
  }
  // Gamut Compression, PsychoV31's and V35's (each uses the slider inside and once more at the end): 0.05 moves a colour at most
  // 15 % of the way from 0 to 1 (0.05 twice: 10 %), in BT.2020. CONTROL: the older shader fails the same bar.
  for (const float mode : {2.f, 3.f}) {
    const auto jumps = [&](ID3D11PixelShader* shader) {
      const auto run = [&](float amount) {
        auto si = Psycho35<ShogunData>(mode, 0.f, 1.f, 1.f);
        si.exposure = si.highlights = si.shadows = si.contrast = si.highlight_contrast = si.shadow_contrast = 1.f;
        si.cone_response_exponent = si.highlight_saturation = si.roll_off = 1.f;
        si.saturation = si.v35_saturation = 1.4f;
        si.gamut_compression_mode = 1.f;
        si.gamut_compression = si.v35_gamut_compression = amount;
        si.peak_white_nits = 1e6f;
        return RunShogun2(shader, battle, si);
      };
      const auto none = run(0.f);
      const auto little = run(0.05f);
      const auto full = run(1.f);
      std::array<size_t, 2> count = {};  // colours the slider moves, those of them that jump
      for (size_t i = 0; i < none.size(); ++i) {
        const Float3 from = ToBt2020(none[i]);
        const Float3 first = ToBt2020(little[i]);
        const Float3 to = ToBt2020(full[i]);
        float step = 0.f;
        float span = 0.f;
        for (size_t c = 0; c < 3; ++c) {
          step = std::max(step, std::abs(first[c] - from[c]));
          span = std::max(span, std::abs(to[c] - from[c]));
        }
        if (span < 0.02f * std::max(Highest(to), 1e-4f)) continue;
        ++count[0];
        count[1] += (step > 0.15f * span) ? 1 : 0;
      }
      return count;
    };
    const auto [moved, jumped] = jumps(tonemap00);
    std::printf("Shogun 2 mode %.0f, Gamut Compression 0.05: %zu of %zu colours past 15 %% of the way to 1\n", mode, jumped, moved);
    CHECK(moved > 50 && jumped * 50 <= moved, "mode %.0f: %zu of %zu colours jump at Gamut Compression 0.05", mode, jumped, moved);
    if (older == nullptr) continue;
    const auto [old_moved, old_jumped] = jumps(older);
    std::printf("   the older shader: %zu of %zu\n", old_jumped, old_moved);
    CHECK(old_jumped * 50 > old_moved, "CONTROL mode %.0f: the older shader passes the same 2 %% bar (%zu of %zu)", mode, old_jumped, old_moved);
  }
  // SDR on an SDR display (swap_chain_encoding 2): the menu's Brightness; on an HDR display it stays at 10's.
  const Bindings dim = Shogun2Scene(0.88f, 0.5f, 0.135f, 0.5f);
  const auto sdr = [&](const Bindings& scene, float encoding) {
    auto si = Psycho35<ShogunData>(0.f, 0.7f, 1.f, 1.f);
    si.swap_chain_encoding = encoding;
    return RunShogun2(tonemap00, scene, si);
  };
  const auto full_brightness = sdr(battle, 2.f);
  const auto half_brightness = sdr(dim, 2.f);
  const auto hdr_full = sdr(battle, 0.f);
  const auto hdr_half = sdr(dim, 0.f);
  size_t wrong = 0, hdr_moved = 0;
  // Gamma 2.0 shown at 2.2: half the light is 0.5^1.1.
  const float expected = std::pow(0.5f, 1.1f);
  for (size_t i = 0; i < full_brightness.size(); ++i) {
    for (size_t c = 0; c < 3; ++c) {
      wrong += (std::abs(half_brightness[i][c] - (full_brightness[i][c] * expected)) > 1e-3f) ? 1 : 0;
      hdr_moved += (hdr_half[i][c] != hdr_full[i][c]) ? 1 : 0;
    }
  }
  CHECK(wrong == 0, "SDR display: Brightness 5 is not half of 10's for %zu values", wrong);
  CHECK(hdr_moved == 0, "HDR display, mode SDR: the menu's Brightness moves %zu values", hdr_moved);
  std::printf("Shogun 2 SDR: Brightness followed on an SDR display, not on an HDR one\n");
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("tests <build folder>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return 2;
  }
  const std::filesystem::path build = argv[1];
  const auto tonemap00 = LoadPixelShader(build / "twshogun2completeedition.include/embed/0xEF060C7C.cso");
  TestShogun2Output(tonemap00.Get(), (argc > 3) ? LoadPixelShader(argv[3]).Get() : nullptr);
  if (argc > 2) {
    std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
  }
  const auto t00 = LoadPixelShader(build / "twromeremastered.include/embed/0xB72063D6.cso");
  using ShogunData = shogun2::ShaderInjectData;
  using RomeData = romer::ShaderInjectData;
  // Every battle map's curve (slope 0.88, shoulder 0.13 / 0.14) and Fall of the Samurai's flattest (bos_japan winter:
  // data_fots.pack winter.lighting TONE_MAPPING, its only tuple).
  const Bindings battle = Shogun2Scene(0.88f, 0.5f, 0.135f);
  const Bindings winter = Shogun2Scene(0.519126f, 0.52459f, 0.229508f);
  for (const auto& [label, scene] : std::array<std::pair<const char*, const Bindings*>, 2>{
           {{"slope 0.88, shoulder 0.135", &battle}, {"bos_japan winter, slope 0.519, toe 0.525, shoulder 0.230", &winter}}}) {
    const auto sdr = RunShogun2(tonemap00.Get(), *scene, Psycho35<ShogunData>(0.f, 0.7f, 1.f, 1.f));
    Report(std::format("Shogun 2 PsychoV35's defaults, {}", label).c_str(), sdr,
           RunShogun2(tonemap00.Get(), *scene, Psycho35<ShogunData>(3.f, 0.7f, 1.f, 1.f)));
    Report(std::format("Shogun 2 SDR-like (Roll-off 2), {}", label).c_str(), sdr,
           RunShogun2(tonemap00.Get(), *scene, Psycho35<ShogunData>(3.f, 0.7f, 1.f, 2.f)));
  }

  // V35 FIT (handle-sdr-tonemap-lut: the defaults match the vanilla look; the recipe every game copies:
  // tools\tw\testbin\scratch\g04_\v35_pilot.md). PsychoV35's Contrast, Shadows, Saturation and Highlight Contrast fitted
  // to the game's SDR below white, a minimax: the worst of grey |V35 / SDR - 1| where SDR is 0.05 - 1 and 1 - 15 nits and
  // |chroma - 1| (OkLab at equal lightness, the geometric mean) where SDR is 1 - 30 nits. A candidate counts only if it
  // keeps PsychoV35's highlights: grey within `highlight_tolerance` of Musa's own where Musa's own is 100 nits up to 95 %
  // of Peak at 1000 / 203 nits (10 % in Divinity 2; Shogun 2's film curve is steeper above mid grey too: 15 %, the 10 /
  // 20 % fits reported). Coarse to fine: every 0.1 over the ranges, then 0.05 and 0.01 steps around the best. The
  // game's shipped Hue Clip default, 1000 / 203 nits.
  // A knob whose low == high stays there.
  struct Slider {
    const char* name;
    float low, high;
  };
  using Sliders = std::array<Slider, 5>;
  using Values = std::array<float, 5>;
  // Rome Remastered: its residual a flat ratio below 15 nits (Musa's own x0.89..x0.92), so Exposure is the fifth knob
  // (ATN 2026-11-22), the other four near Musa's.
  constexpr Sliders ROME_SLIDERS = {{{"Contrast", 0.8f, 1.2f},
                                     {"Shadows", 0.7f, 1.5f},
                                     {"Saturation", 0.9f, 1.1f},
                                     {"Highlight Contrast", 0.9f, 1.1f},
                                     {"Exposure", 0.9f, 1.3f}}};
  const auto with = [](auto si, const Values& values) {
    si.v35_contrast = values[0];
    si.v35_shadows = values[1];
    si.v35_saturation = values[2];
    si.v35_highlight_contrast = values[3];
    si.v35_exposure = values[4];
    return si;
  };
  const auto grey_error = [](const Comparison& c) {
    return std::max({std::abs(c.grey[0].low - 1.f), std::abs(c.grey[0].high - 1.f), std::abs(c.grey[1].low - 1.f),
                     std::abs(c.grey[1].high - 1.f)});
  };
  const auto below_white = [&](const Comparison& c) { return std::max(grey_error(c), std::abs(c.chroma[0] - 1.f)); };
  const auto highlights = [](const std::vector<Float3>& fitted, const std::vector<Float3>& own, float paper_white, float peak) {
    float worst = 0.f;
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float own_nits = Luminance(own[y * WIDTH]) * paper_white;
      if (own_nits < 100.f || own_nits > 0.95f * peak) continue;
      worst = std::max(worst, std::abs((Luminance(fitted[y * WIDTH]) / Luminance(own[y * WIDTH])) - 1.f));
    }
    return worst;
  };
  // The displays the highlights are measured on: Peak / Paper White (UI at Paper White). The fit keeps them on the
  // first; Shogun 2's bars hold on both.
  constexpr std::array<std::pair<float, float>, 2> DISPLAYS = {{{1000.f, 203.f}, {2500.f, 275.f}}};
  const auto on_display = [](auto si, const std::pair<float, float>& display) {
    si.peak_white_nits = display.first;
    si.diffuse_white_nits = si.graphics_white_nits = display.second;
    return si;
  };
  struct Fit {
    Values values = {1.f, 1.f, 1.f, 1.f, 1.f};
    float score = 1e9f;
    float highlights = 0.f;
    int candidates = 0;
  };
  // `draw`: the game's shader with the add-on's data; `own`: PsychoV35 at Musa's own sliders; `centre`: pass 1's.
  const auto fit = [&](const auto& draw, const auto& own, const std::vector<Float3>& sdr, float highlight_tolerance,
                       const Sliders& sliders, const Values& centre_first) {
    const auto own_ramp = draw(on_display(own, DISPLAYS[0]));
    Fit best;
    bool first_pass = true;
    const auto start = std::chrono::steady_clock::now();
    for (const auto& [step, reach] : {std::pair{0.1f, 6}, std::pair{0.05f, 2}, std::pair{0.01f, 3}}) {
      const Values centre = (first_pass ? centre_first : best.values);
      first_pass = false;
      std::array<std::vector<float>, 5> grid;
      for (size_t d = 0; d < sliders.size(); ++d) {
        for (int k = -reach; k <= reach; ++k) {
          const float value = std::round((centre[d] + (static_cast<float>(k) * step)) * 100.f) / 100.f;
          if (value >= sliders[d].low - 1e-4f && value <= sliders[d].high + 1e-4f) {
            grid[d].push_back(value);
          }
        }
        if (grid[d].empty()) grid[d].push_back(sliders[d].low);
      }
      for (const float contrast : grid[0]) {
        for (const float shadows : grid[1]) {
          for (const float saturation : grid[2]) {
            for (const float highlight_contrast : grid[3]) {
              for (const float exposure : grid[4]) {
                const Values values = {contrast, shadows, saturation, highlight_contrast, exposure};
                const auto ramp = draw(on_display(with(own, values), DISPLAYS[0]));
                ++best.candidates;
                const float score = below_white(Compare(sdr, ramp));
                if (score >= best.score) continue;
                const float moved = highlights(ramp, own_ramp, DISPLAYS[0].second, DISPLAYS[0].first);
                if (moved > highlight_tolerance) continue;
                best.values = values;
                best.score = score;
                best.highlights = moved;
              }
            }
          }
        }
      }
    }
    std::string ranges;
    std::string values;
    for (size_t d = 0; d < sliders.size(); ++d) {
      if (sliders[d].low == sliders[d].high) continue;
      ranges += std::format("{}{} {:.1f} - {:.1f}", ranges.empty() ? "" : ", ", sliders[d].name, sliders[d].low, sliders[d].high);
      values += std::format("{}{:.2f}", values.empty() ? "" : " / ", best.values[d]);
    }
    std::printf("   minimax fit, highlights within %.0f %% (%s): %s, worst %.1f %% below white, highlights %.1f %% (%d candidates, "
                "%.0f s)\n",
                100.f * highlight_tolerance, ranges.c_str(), values.c_str(), 100.f * best.score, 100.f * best.highlights,
                best.candidates, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return best;
  };
  {
    const auto draw = [&](const ShogunData& si) { return RunShogun2(tonemap00.Get(), battle, si); };
    const auto sdr = draw(Psycho35<ShogunData>(0.f, 0.7f, 1.f, 1.f));
    const auto own = Psycho35<ShogunData>(3.f, 0.7f, 1.f, 1.f);
    // The measure's own check: HDR (Extended) is the game's curve below mid grey (every grey band here), so a wrong
    // decode or white would show.
    auto extended = Psycho35<ShogunData>(1.f, 0.7f, 1.f, 1.f);
    extended.ext_exposure = extended.ext_highlights = extended.ext_shadows = extended.ext_contrast = 1.f;
    extended.ext_saturation = extended.ext_highlight_saturation = 1.f;
    const Comparison extended_comparison = Compare(sdr, draw(extended));
    const float extended_grey = grey_error(extended_comparison);
    std::printf("   control, HDR (Extended): grey %.2f %% off, chroma x%.3f (must be the game's grey)\n", 100.f * extended_grey,
                extended_comparison.chroma[0]);
    CHECK(extended_grey < 0.005f, "HDR (Extended) is %.2f %% off the game's grey below mid grey", 100.f * extended_grey);
    // PsychoV35 at its defaults on every curve the game has (data.pack's battle maps; data_fots.pack bos_japan *.lighting's
    // three). Bars, set before the card's run: grey where SDR shows 0.05 - 15 nits within 1 % of SDR's, 15 - 100 nits not
    // under 0.99 of it (Warhammer III's, tw_psychov35 8b), colour where SDR shows 1 - 30 nits within 5 % (the V35 fit's).
    // The V35 fit's bars for the highlights: grey within 15 % of Musa's own at 1000 / 203 nits and within 20 % at 2500 / 275,
    // from 100 nits to 95 % of Peak. Musa's own: PsychoV35 on the scene's light alone (`musa`, this shader without the game's
    // curve). CONTROLS that must miss the first bar: Contrast 1.2 and Musa's own.
    constexpr std::array<float, DISPLAYS.size()> HIGHLIGHT_TOLERANCE = {0.15f, 0.2f};
    const std::filesystem::path shaders = build.parent_path() / "src/games/twshogun2completeedition/shaders";
    const auto changed = [&shaders](const std::string& from, const std::string& to) {
      const auto code = tw_test::CompileChanged(shaders / "tonemap00_0xEF060C7C.ps_5_0.hlsl", shaders / "tonemap.hlsli", from, to);
      ComPtr<ID3D11PixelShader> shader;
      device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf());
      return shader;
    };
    const auto musa = changed("(curve_input < 0.18f) ? game : max(above, game_above)", "above");
    const float fall = tw_test::PaleColourFall(sdr, draw(own), WIDTH, OkLab);
    const float curve_fall =
        tw_test::PaleColourFall(sdr, RunShogun2(changed("saturate(handoff_y / 0.36f)", "0.f").Get(), battle, own), WIDTH, OkLab);
    std::printf("   pale colours: chroma %.4f at most under its highest so far; control, the curve's own colour: %.4f\n", fall, curve_fall);
    CHECK(fall <= 0.01f, "a pale colour turns grey and back: chroma falls by %.4f", fall);
    CHECK(curve_fall > 0.01f, "control: the curve's own colour passes (%.4f)", curve_fall);
    auto sky_columns = HueColumns();
    std::copy(tw_test::SKY_COLOURS.begin(), tw_test::SKY_COLOURS.end(), sky_columns.begin());
    const Bindings sky = Shogun2Scene(0.88f, 0.5f, 0.135f, 1.f, sky_columns);
    const auto sky_sdr = RunShogun2(tonemap00.Get(), sky, Psycho35<ShogunData>(0.f, 0.7f, 1.f, 1.f));
    const float sky_error = tw_test::SkyHueError(sky_sdr, RunShogun2(tonemap00.Get(), sky, own), WIDTH, 0, OkLab);
    const float sky_twice = tw_test::SkyHueError(
        sky_sdr, RunShogun2(changed("#define TW_HUE_SKY_SCALE 1.f", "#define TW_HUE_SKY_SCALE 2.f").Get(), sky, own), WIDTH, 0, OkLab);
    std::printf("   the sky's hue %.1f degrees off SDR's; control, moved twice: %.1f\n", sky_error, sky_twice);
    CHECK(sky_error <= 5.f, "the sky's hue %.1f degrees off SDR's", sky_error);
    CHECK(sky_twice > 5.f, "control: the sky moved twice passes (%.1f degrees)", sky_twice);
    for (const auto& [label, slope, toe, shoulder] : std::array<std::tuple<const char*, float, float, float>, 4>{
             {{"battle maps", 0.88f, 0.5f, 0.135f}, {"bos_japan winter", 0.519126f, 0.52459f, 0.229508f},
              {"bos_japan B", 0.628415f, 0.442623f, 0.284153f}, {"bos_japan C", 0.68306f, 0.393443f, 0.398907f}}}) {
      const Bindings map = Shogun2Scene(slope, toe, shoulder);
      const auto map_sdr = RunShogun2(tonemap00.Get(), map, Psycho35<ShogunData>(0.f, 0.7f, 1.f, 1.f));
      const auto map_v35 = RunShogun2(tonemap00.Get(), map, own);
      Report(std::format("Shogun 2 V35 defaults, {} (slope {:.3f})", label, slope).c_str(), map_sdr, map_v35);
      const Comparison c = Compare(map_sdr, map_v35);
      CHECK(grey_error(c) <= 0.01f, "%s: PsychoV35's shadows %.2f %% off the game's", label, 100.f * grey_error(c));
      CHECK(c.grey[2].low >= 0.99f, "%s: PsychoV35 x%.3f of the game's between 15 and 100 nits", label, c.grey[2].low);
      CHECK(std::abs(c.chroma[0] - 1.f) <= 0.05f, "%s: PsychoV35's colour x%.3f the game's", label, c.chroma[0]);
      const float control = grey_error(Compare(map_sdr, RunShogun2(tonemap00.Get(), map, Psycho35<ShogunData>(3.f, 0.7f, 1.2f, 1.f))));
      CHECK(control > 0.01f, "control: %s with Contrast 1.2 passes (%.2f %%)", label, 100.f * control);
      const float musa_grey = grey_error(Compare(map_sdr, RunShogun2(musa.Get(), map, own)));
      std::printf("   control, Musa's own: grey %.1f %% off below 15 nits\n", 100.f * musa_grey);
      CHECK(musa_grey > 0.01f, "control: %s, Musa's own passes (%.2f %%)", label, 100.f * musa_grey);
      for (size_t i = 0; i < DISPLAYS.size(); ++i) {
        const auto& [peak, paper_white] = DISPLAYS[i];
        const float worst = highlights(RunShogun2(tonemap00.Get(), map, on_display(own, DISPLAYS[i])),
                                       RunShogun2(musa.Get(), map, on_display(own, DISPLAYS[i])), paper_white, peak);
        std::printf("   highlights, Peak %.0f / Paper White %.0f: grey within %.2f %% of Musa's own (100 nits - 95 %% of Peak)\n", peak,
                    paper_white, 100.f * worst);
        CHECK(worst <= HIGHLIGHT_TOLERANCE[i], "%s: PsychoV35's highlights moved by %.2f %% at %.0f / %.0f", label, 100.f * worst, peak,
              paper_white);
      }
    }
  }
  // Rome Remastered: the same fit with Exposure (Hable's white 11.2, Uncharted 2's; it follows the auto exposure in game).
  {
    const Bindings hable = RomeScene(11.2f);
    const auto draw = [&](const RomeData& si) { return RunRome(t00.Get(), hable, si); };
    const auto sdr = draw(Psycho35<RomeData>(0.f, 0.8f, 1.f, 1.f));
    const auto own = Psycho35<RomeData>(4.f, 0.8f, 1.f, 1.f);
    std::printf("Rome Remastered V35 fit, Hable white 11.2:\n");
    const Fit best = fit(draw, own, sdr, 0.1f, ROME_SLIDERS, {1.f, 1.1f, 1.f, 1.f, 1.1f});
    const auto shipped = with(own, {ROME_V35_CONTRAST, ROME_V35_SHADOWS, ROME_V35_SATURATION, ROME_V35_HIGHLIGHT_CONTRAST,
                                    ROME_V35_EXPOSURE});
    const float shipped_score = below_white(Compare(sdr, draw(shipped)));
    const float own_score = below_white(Compare(sdr, draw(own)));
    std::printf("   shared.h ROME_V35_*: worst %.1f %%; Musa's own (control, must fail 5 %%): %.1f %%\n", 100.f * shipped_score,
                100.f * own_score);
    CHECK(shipped_score < 0.05f, "Rome Remastered's V35 defaults miss the game by %.1f %%", 100.f * shipped_score);
    CHECK(shipped_score <= best.score + 0.005f, "Rome Remastered's V35 defaults (%.1f %%) are not the fit's best (%.1f %%)",
          100.f * shipped_score, 100.f * best.score);
    CHECK(own_score > 0.05f, "control: Musa's own sliders pass in Rome Remastered (%.1f %%)", 100.f * own_score);
    for (const float white : {11.2f, 4.f}) {
      const Bindings scene = RomeScene(white);
      Report(std::format("Rome Remastered V35 defaults (after the fit), Hable white {}", white).c_str(),
             RunRome(t00.Get(), scene, Psycho35<RomeData>(0.f, 0.8f, 1.f, 1.f)), RunRome(t00.Get(), scene, shipped));
    }
  }
  // Before the fit (Musa's own sliders), Hable's white: Uncharted 2's 11.2 and a closer one.
  for (const float white : {11.2f, 4.f}) {
    const Bindings scene = RomeScene(white);
    Report(std::format("Rome Remastered Musa's own sliders, Hable white {}", white).c_str(),
           RunRome(t00.Get(), scene, Psycho35<RomeData>(0.f, 0.8f, 1.f, 1.f)), RunRome(t00.Get(), scene, Psycho35<RomeData>(4.f, 0.8f, 1.f, 1.f)));
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
