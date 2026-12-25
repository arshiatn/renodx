// Two game shaders that cut bright light at 1, and our copies without the cut in the HDR modes, on the graphics card against the
// game's own bytes: Rome Remastered's upscaler (AMD CAS: 0x3C19543E with scaling, 0xF27A8C95 without) and Warhammer III's
// geomantic web on the campaign map (0xB84E91DC).
// The bars, set before any number. P is the display's peak in the frame, 1 = UI Brightness (cas.hlsli):
// UPSCALER 1. P = 1 (Rendering Mode SDR with Paper White = UI Brightness; Output SDR) on noise from 0 to 1: the game's picture to the bit.
//          2. P above 1. Rendering Mode SDR: noise from 0 to P in the frame's gamma, P x the game's shader on the picture / P within
//             1e-4 x P. HDR modes (AMD's rule: linear Rec.2020, the peak as 1): noise from .02 to .98 there, handed over as the frame
//             holds it; the game's shader on the noise itself is AMD's filter. Ours, back in linear Rec.2020 / peak: within 1e-4.
//          3. Flat patches of 600 nits and of (900, 300, 40) nits at a 1000 nit peak: within 1 % (the game's own: 203 at most).
//          4. A flat wide-gamut red (negative green and blue) keeps its three numbers within 1 %. What the display can not show counts
//             as what the proxy cuts it to: an edge from a color above the peak and outside Rec.2020 gives the picture of the cut
//             color's edge within 0.1 % of the peak. (Blue is the one below 0, not green: a flat patch whose green is 0 gets no
//             ring and one a rounding above 0 the full ring, and AMD's fast reciprocal is .4 % apart between the two.)
//          5. Known answers at 1000 nits, UI 203, worked out from ffx_cas.h apart from this code: within 1 nit, both shaders at a render
//             pixel's center, where the scaling one is the other.
//          (An edge between two reds that must not be sharpened guarded our old form in BT.709: AMD's rule does sharpen it.)
// WEB      1. Random materials, textures and cameras: ours cut to 0 .. 1 here is the game's to the bit, at least a tenth of the numbers
//             above 1 and a tenth between 0 and 1.
//          2. The orange, yellow and lime of the game's material files at full strength: each keeps its red to green ratio within
//             0.1 % (the game's own gives one yellow for all three).
// The programs run as written for the bits (refactoringAllowed cleared: the driver may join the operations of one and not of the
// other); as shipped, the rows to the bit hold within 1e-4.
// Planted faults (run.ps1, each a shader with a text or two changed) and the game's own bytes in ours' place must fail.
// Arguments: folder with the .cso files: <hash>_game, <hash>_ours, <hash>_fault*.
#include <d3d11.h>
#include <d3dcompiler.h>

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
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/dxbc.hpp"
#include "src/games/twromeremastered/shared.h"

using Microsoft::WRL::ComPtr;

#define REQUIRE(x)                                      \
  do {                                                  \
    if (!(x)) {                                         \
      std::printf("SETUP line %d: %s\n", __LINE__, #x); \
      std::exit(2);                                     \
    }                                                   \
  } while (false)

namespace {

constexpr UINT WIDTH = 240;
constexpr UINT HEIGHT = 135;
constexpr UINT INPUT_WIDTH = 160;  // 67% Resolution Scale
constexpr UINT INPUT_HEIGHT = 90;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11Texture2D> target;
ComPtr<ID3D11RenderTargetView> target_view;
ComPtr<ID3D11Texture2D> staging;

using Picture = std::vector<float>;  // RGBA
using Color = std::array<float, 3>;

struct Shader {
  ComPtr<ID3D11PixelShader> as_written;
  ComPtr<ID3D11PixelShader> as_shipped;
};

Shader Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<uint8_t> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!bytes.empty());
  twattila::dxbc::Program program = twattila::dxbc::Read(bytes);
  REQUIRE(program.tokens.size() >= 3 && (program.tokens[2] & 0x7FF) == twattila::dxbc::OP_DCL_GLOBAL_FLAGS);
  program.tokens[2] &= ~(uint32_t{1} << 11);
  const std::vector<uint8_t> written = twattila::dxbc::Write(bytes, program);
  Shader shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.as_shipped.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(written.data(), written.size(), nullptr, shader.as_written.GetAddressOf())));
  return shader;
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t bytes) {
  std::vector<uint8_t> padded((bytes + 15) / 16 * 16);
  std::memcpy(padded.data(), data, bytes);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, buffer.GetAddressOf())));
  return buffer;
}

ComPtr<ID3D11ShaderResourceView> Texture(const Picture& texels, UINT width, UINT height) {
  REQUIRE(texels.size() == static_cast<size_t>(width) * height * 4);
  const D3D11_TEXTURE2D_DESC desc = {.Width = width,
                                     .Height = height,
                                     .MipLevels = 1,
                                     .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(width * 4 * sizeof(float))};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
  return view;
}

ComPtr<ID3D11VertexShader> Vertex(const char* source) {
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3D11VertexShader> shader;
  REQUIRE(SUCCEEDED(D3DCompile(source, std::strlen(source), "vertex", nullptr, nullptr, "main", "vs_5_0", 0, 0, blob.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, shader.GetAddressOf())));
  return shader;
}

void Begin(ID3D11VertexShader* vertex, ID3D11PixelShader* pixel) {
  context->ClearState();
  const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex, nullptr, 0);
  context->PSSetShader(pixel, nullptr, 0);
}

Picture DrawAndRead() {
  context->Draw(3, 0);
  context->CopyResource(staging.Get(), target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  Picture picture(static_cast<size_t>(WIDTH) * HEIGHT * 4);
  for (UINT row = 0; row < HEIGHT; ++row) {
    std::memcpy(&picture[static_cast<size_t>(row) * WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch),
                WIDTH * 4 * sizeof(float));
  }
  context->Unmap(staging.Get(), 0);
  return picture;
}

float LargestDifference(const Picture& a, const Picture& b) {
  float largest = 0.f;
  for (size_t index = 0; index < a.size(); ++index) {
    const float difference = std::abs(a[index] - b[index]);
    // Not `max`: a NaN on one side alone is a difference too.
    if (!(difference <= largest)) largest = std::isnan(difference) ? INFINITY : difference;
  }
  return largest;
}

int Row(bool is_printed, bool is_right, const std::string& text) {
  if (is_printed) std::printf("%s: %s\n", text.c_str(), is_right ? "ok" : "FAIL");
  return is_right ? 0 : 1;
}

template <typename... Args>
std::string Text(const char* format, Args... args) {
  std::array<char, 400> buffer = {};
  std::snprintf(buffer.data(), buffer.size(), format, args...);
  return buffer.data();
}

// Rome Remastered's upscaler //////////////////////////////////////////////////////////////////////////////////////////////////

struct Display {
  const char* name;
  float hdr;
  float encoding;
  float peak;
  float paper_white;
  float ui_white;
  float gamma_correction;

  [[nodiscard]] float Gamma() const { return (gamma_correction != 0.f ? 2.2f : 2.f); }
  [[nodiscard]] float Encode(float nits) const { return std::copysign(std::pow(std::abs(nits) / ui_white, 1.f / Gamma()), nits); }
  [[nodiscard]] float Nits(float encoded) const { return std::copysign(std::pow(std::abs(encoded), Gamma()) * ui_white, encoded); }
};

// BT.2087, linear light.
constexpr std::array<Color, 3> BT709_TO_BT2020 = {{{0.627403914f, 0.329283038f, 0.043313048f}, {0.069097289f, 0.919540395f, 0.011362316f}, {0.016391439f, 0.088013308f, 0.895595253f}}};
constexpr std::array<Color, 3> BT2020_TO_BT709 = {{{1.66049095f, -0.58764112f, -0.07284983f}, {-0.12455047f, 1.1328999f, -0.00834943f}, {-0.01815076f, -0.1005789f, 1.11872966f}}};

Color Multiply(const std::array<Color, 3>& matrix, const Color& color) {
  Color result = {};
  for (size_t row = 0; row < 3; ++row) result[row] = (matrix[row][0] * color[0]) + (matrix[row][1] * color[1]) + (matrix[row][2] * color[2]);
  return result;
}

constexpr std::array<Display, 3> PEAK_IS_ONE = {{
    {"Rendering Mode SDR", 0.f, 0.f, 1000.f, 203.f, 203.f, 1.f},
    {"Output SDR, PsychoV35", 4.f, 2.f, 1000.f, 203.f, 120.f, 1.f},
    {"Output SDR, Rendering Mode SDR", 0.f, 2.f, 1000.f, 300.f, 100.f, 0.f},
}};
constexpr std::array<Display, 3> HDR_MODES = {{
    {"PsychoV35, 1000 nits", 4.f, 0.f, 1000.f, 203.f, 203.f, 1.f},
    {"Extended, 800 nits, UI 120", 1.f, 1.f, 800.f, 203.f, 120.f, 1.f},
    {"PsychoV35, 1000 nits, gamma 2.0", 4.f, 0.f, 1000.f, 203.f, 203.f, 0.f},
}};
constexpr Display SDR_ABOVE_ONE = {"Rendering Mode SDR, Paper White 300, UI 100", 0.f, 0.f, 1000.f, 300.f, 100.f, 1.f};

Picture Upscale(ID3D11PixelShader* pixel, ID3D11VertexShader* vertex, bool is_scaled, const Picture& input, const Display& display) {
  const UINT width = (is_scaled ? INPUT_WIDTH : WIDTH);
  const UINT height = (is_scaled ? INPUT_HEIGHT : HEIGHT);
  const auto view = Texture(input, width, height);
  // CasSetup() of ffx_cas.h, the game's Sharpen Amount 0.75.
  const float scale_x = static_cast<float>(width) / WIDTH;
  const float scale_y = static_cast<float>(height) / HEIGHT;
  const std::array<float, 12> constants = {1.f / WIDTH, 1.f / HEIGHT, 0.75f, 0.f, scale_x, scale_y, (0.5f * scale_x) - 0.5f, (0.5f * scale_y) - 0.5f,
                                           -1.f / std::lerp(8.f, 5.f, 0.75f), 0.f, 0.f, 0.f};
  const auto constant_buffer = Constants(constants.data(), sizeof(constants));
  const ShaderInjectData injection = {
      .peak_white_nits = display.peak,
      .diffuse_white_nits = display.paper_white,
      .graphics_white_nits = display.ui_white,
      .gamma_correction = display.gamma_correction,
      .swap_chain_encoding = display.encoding,
      .hdr = display.hdr,
  };
  const auto injection_buffer = Constants(&injection, sizeof(injection));
  Begin(vertex, pixel);
  context->PSSetConstantBuffers(0, 1, constant_buffer.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, injection_buffer.GetAddressOf());
  context->PSSetShaderResources(0, 1, view.GetAddressOf());
  return DrawAndRead();
}

// The left half `left`, the right half `right`.
Picture Halves(bool is_scaled, const Color& left, const Color& right) {
  const UINT width = (is_scaled ? INPUT_WIDTH : WIDTH);
  const UINT height = (is_scaled ? INPUT_HEIGHT : HEIGHT);
  Picture picture;
  for (UINT texel = 0; texel < width * height; ++texel) {
    const Color& color = (texel % width < width / 2 ? left : right);
    picture.insert(picture.end(), {color[0], color[1], color[2], 1.f});
  }
  return picture;
}

int JudgeUpscaler(const Shader& game, const Shader& ours, bool is_scaled, bool is_printed) {
  static const auto vertex = Vertex("float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }");
  const size_t texels = (is_scaled ? size_t{INPUT_WIDTH} * INPUT_HEIGHT : size_t{WIDTH} * HEIGHT);
  std::mt19937 random(3087);
  std::uniform_real_distribution<float> share(0.f, 1.f);
  // Blocks of flat colour beside noise: both a high and a low contrast around the pixels.
  Picture noise(texels * 4);
  for (size_t texel = 0; texel < texels; ++texel) {
    const float contrast = (texel / 40 % 2 == 0 ? 1.f : 0.1f);
    for (size_t channel = 0; channel < 4; ++channel) noise[(texel * 4) + channel] = 0.5f + ((share(random) - 0.5f) * contrast);
  }
  int failed = 0;
  for (const Display& display : PEAK_IS_ONE) {
    const Picture expected = Upscale(game.as_written.Get(), vertex.Get(), is_scaled, noise, display);
    const Picture written = Upscale(ours.as_written.Get(), vertex.Get(), is_scaled, noise, display);
    const float shipped = LargestDifference(Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, noise, display),
                                            Upscale(game.as_shipped.Get(), vertex.Get(), is_scaled, noise, display));
    const bool is_equal = std::memcmp(expected.data(), written.data(), expected.size() * sizeof(float)) == 0;
    failed += Row(is_printed, is_equal && shipped <= 1e-4f,
                  Text("  1 %s: %s, as shipped %.2g apart", display.name, is_equal ? "the game's to the bit" : "NOT the game's bits", shipped));
  }
  {
    const float peak = std::pow(SDR_ABOVE_ONE.paper_white / SDR_ABOVE_ONE.ui_white, 1.f / SDR_ABOVE_ONE.Gamma());
    Picture bright = noise;
    for (float& value : bright) value *= peak;
    Picture expected = Upscale(game.as_shipped.Get(), vertex.Get(), is_scaled, noise, SDR_ABOVE_ONE);
    const Picture found = Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, bright, SDR_ABOVE_ONE);
    for (size_t index = 0; index < expected.size(); ++index) {
      if (index % 4 != 3) expected[index] *= peak;
    }
    const float difference = LargestDifference(expected, found);
    failed += Row(is_printed, difference <= 1e-4f * peak, Text("  2 %s, peak %.3f in the frame: %.2g from the game's filter on the picture / peak", SDR_ABOVE_ONE.name, peak, difference));
  }
  for (float& value : noise) value = 0.02f + (0.96f * value);
  for (const Display& display : HDR_MODES) {
    Picture frame = noise;
    size_t negative = 0;
    for (size_t texel = 0; texel < frame.size(); texel += 4) {
      const Color nits = Multiply(BT2020_TO_BT709, {noise[texel] * display.peak, noise[texel + 1] * display.peak, noise[texel + 2] * display.peak});
      for (size_t channel = 0; channel < 3; ++channel) frame[texel + channel] = display.Encode(nits[channel]);
      negative += (std::ranges::min(nits) < 0.f ? 1 : 0);
    }
    Picture found = Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, frame, display);
    for (size_t texel = 0; texel < found.size(); texel += 4) {
      const Color light = Multiply(BT709_TO_BT2020, {display.Nits(found[texel]), display.Nits(found[texel + 1]), display.Nits(found[texel + 2])});
      for (size_t channel = 0; channel < 3; ++channel) found[texel + channel] = light[channel] / display.peak;
    }
    const float difference = LargestDifference(Upscale(game.as_shipped.Get(), vertex.Get(), is_scaled, noise, display), found);
    failed += Row(is_printed, difference <= 1e-4f && negative * 10 >= texels,
                  Text("  2 %s: %.2g of the peak from AMD's filter in linear Rec.2020, %.0f %% of the texels outside BT.709", display.name, difference,
                       100.0 * static_cast<double>(negative) / static_cast<double>(texels)));
  }
  const Display& display = HDR_MODES[0];
  const auto encode = [&](const Color& nits) { return Color{display.Encode(nits[0]), display.Encode(nits[1]), display.Encode(nits[2])}; };
  const size_t middle = ((size_t{HEIGHT / 2} * WIDTH) + (WIDTH / 4)) * 4;
  for (const Color& nits : {Color{600.f, 600.f, 600.f}, Color{900.f, 300.f, 40.f}, Color{200.f, -8.f, -2.f}}) {
    const Picture found = Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, Halves(is_scaled, encode(nits), encode(nits)), display);
    const Picture today = Upscale(game.as_shipped.Get(), vertex.Get(), is_scaled, Halves(is_scaled, encode(nits), encode(nits)), display);
    bool is_right = true;
    std::array<float, 6> shown = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      shown[channel] = display.Nits(found[middle + channel]);
      shown[channel + 3] = display.Nits(today[middle + channel]);
      is_right &= std::abs(shown[channel] - nits[channel]) <= 0.01f * std::abs(nits[channel]);
    }
    failed += Row(is_printed, is_right, Text("  %d flat (%g, %g, %g) nits: ours (%.1f, %.1f, %.1f), the game's (%.1f, %.1f, %.1f)", nits[1] < 0.f ? 4 : 3, nits[0], nits[1], nits[2],
                                             shown[0], shown[1], shown[2], shown[3], shown[4], shown[5]));
  }
  const Color beyond = Multiply(BT2020_TO_BT709, {3000.f, 500.f, -100.f});
  const Color shown = Multiply(BT2020_TO_BT709, {1000.f, 500.f, 0.f});
  const Color sky = {100.f, 100.f, 100.f};
  const Picture beyond_edge = Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, Halves(is_scaled, encode(beyond), encode(sky)), display);
  const Picture shown_edge = Upscale(ours.as_shipped.Get(), vertex.Get(), is_scaled, Halves(is_scaled, encode(shown), encode(sky)), display);
  float apart = 0.f;
  for (size_t index = 0; index < shown_edge.size(); ++index) {
    if (index % 4 != 3) apart = std::max(apart, std::abs(display.Nits(beyond_edge[index]) - display.Nits(shown_edge[index])));
  }
  failed += Row(is_printed, apart <= 0.001f * display.peak, Text("  4 an edge from beyond the display's peak and colors: %.2g nits from the edge of what it shows", apart));

  struct Answer {
    const char* name;
    bool is_dot;  // one pixel of `bright` on `dark`, else a straight edge
    Color bright;
    Color dark;
    Color bright_side;
    Color dark_side;
  };
  static const std::array<Answer, 5> ANSWERS = {{
      {"white 203 beside 60", false, {203.f, 203.f, 203.f}, {60.f, 60.f, 60.f}, {224.16f, 224.16f, 224.16f}, {38.68f, 38.68f, 38.68f}},
      {"white 203, one pixel on 60", true, {203.f, 203.f, 203.f}, {60.f, 60.f, 60.f}, {288.01f, 288.01f, 288.01f}, {38.68f, 38.68f, 38.68f}},
      {"gray 100 beside 40", false, {100.f, 100.f, 100.f}, {40.f, 40.f, 40.f}, {112.17f, 112.17f, 112.17f}, {27.8f, 27.8f, 27.8f}},
      {"cloud 600 beside sky 100", false, {600.f, 600.f, 600.f}, {100.f, 100.f, 100.f}, {648.82f, 648.82f, 648.82f}, {49.93f, 49.93f, 49.93f}},
      {"fire (700, 200, 20), one pixel on smoke 20", true, {700.f, 200.f, 20.f}, {20.f, 20.f, 20.f}, {864.32f, 243.48f, 19.98f}, {-5.51f, 7.89f, 19.81f}},
  }};
  for (const Answer& answer : ANSWERS) {
    // The size of the target for both: every pixel lies on a render pixel's center.
    const size_t pixel = (size_t{HEIGHT / 2} * WIDTH) + (WIDTH / 2) - 1;
    const Color bright = encode(answer.bright);
    Picture input = Halves(false, (answer.is_dot ? encode(answer.dark) : bright), encode(answer.dark));
    std::ranges::copy(bright, &input[pixel * 4]);
    const Picture found = Upscale(ours.as_shipped.Get(), vertex.Get(), false, input, display);
    float off = 0.f;
    Color nits = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      nits[channel] = display.Nits(found[(pixel * 4) + channel]);
      off = std::max({off, std::abs(nits[channel] - answer.bright_side[channel]), std::abs(display.Nits(found[((pixel + 1) * 4) + channel]) - answer.dark_side[channel])});
    }
    failed += Row(is_printed, off <= 1.f, Text("  5 %s: ours (%.1f, %.1f, %.1f), AMD's (%.1f, %.1f, %.1f), both sides within %.2g nits", answer.name, nits[0], nits[1], nits[2],
                                               answer.bright_side[0], answer.bright_side[1], answer.bright_side[2], off));
  }
  return failed;
}

// Warhammer III's geomantic web ///////////////////////////////////////////////////////////////////////////////////////////////

constexpr char WEB_VERTEX[] = R"(
cbuffer corners : register(b0) { float4 values[3][12]; }
struct Output {
  float4 v0 : SV_Position0; float3 v1 : TEXCOORD0; float4 v2 : TEXCOORD1; float4 v3 : TEXCOORD2; float4 v4 : TEXCOORD3; float4 v5 : TEXCOORD4;
  float3 v6 : TEXCOORD5; nointerpolation float4 v7 : TEXCOORD6; nointerpolation float4 v8 : TEXCOORD7; float4 v9 : TEXCOORD8;
  nointerpolation uint2 v10 : TEXCOORD9; nointerpolation float w10 : TEXCOORD10; nointerpolation uint x10 : NORMAL1; float3 v11 : TEXCOORD11;
  float4 v12 : COLOR1; centroid float4 v13 : COLOR2; nointerpolation float4 v14 : NORMAL0;
};
Output main(uint id : SV_VertexID) {
  Output o = (Output)0;
  o.v0 = float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1);
  o.v2 = values[id][0]; o.v3 = values[id][1]; o.v4 = values[id][2]; o.v7 = values[id][3]; o.v8 = values[id][4];
  o.v10 = uint2(values[id][5].xy); o.v13 = values[id][6]; o.v14 = values[id][7];
  return o;
}
)";

// AUTO_PARAMETERS of the game's shader by float index (byte offset / 4).
enum Parameter : size_t {
  GLOBAL_MASK_ON = 0,
  MASK_A_PAN = 1,
  MASK_A_TILING = 3,
  MASK_B_PAN = 5,
  MASK_B_TILING = 7,
  OVERLAY_PAN = 9,
  OVERLAY_STRENGTH = 11,
  OVERLAY_TILE = 12,
  PULSE_SPEED = 14,
  COLOR_END = 15,
  COLOR_MAIN = 18,
  COLOR_START = 21,
  COLOR_STRENGTH = 24,
  DEPTH_FADE_SWITCH = 25,
  NORMAL_FADE_IN_OUT = 26,
  NORMAL_FADE_POWER = 27,
  PIXEL_DEPTH_FADE = 28,
  PIXEL_FADE_BY_VERTEX_ALPHA = 29,
  TOTAL_ALPHA_STRENGTH = 30,
  VFX_MESH_ALPHA = 39,
  PARAMETERS = 40,
};
constexpr UINT MATERIALS = 4;

struct WebScene {
  std::array<float, 264> camera = {};
  std::array<float, 24> rigid = {};
  std::vector<float> materials = std::vector<float>(static_cast<size_t>(MATERIALS) * PARAMETERS);
  std::array<std::array<std::array<float, 4>, 12>, 3> corners = {};
  std::array<Picture, 5> textures;  // the G-buffer's depth at the target's size, then the masks A to C and the overlay, 32 x 32
};

Picture DrawWeb(ID3D11PixelShader* pixel, const WebScene& scene) {
  static const auto vertex = Vertex(WEB_VERTEX);
  std::array<ComPtr<ID3D11ShaderResourceView>, 6> views;
  for (size_t slot = 0; slot < scene.textures.size(); ++slot) {
    views[slot] = (slot == 0 ? Texture(scene.textures[slot], WIDTH, HEIGHT) : Texture(scene.textures[slot], 32, 32));
  }
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(scene.materials.size() * sizeof(float)),
                                  .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                  .StructureByteStride = PARAMETERS * sizeof(float)};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = scene.materials.data()};
  ComPtr<ID3D11Buffer> materials;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, materials.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(materials.Get(), nullptr, views[5].GetAddressOf())));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .MaxAnisotropy = 1,
                                           .ComparisonFunc = D3D11_COMPARISON_NEVER,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  const auto corners = Constants(scene.corners.data(), sizeof(scene.corners));
  const std::array<ComPtr<ID3D11Buffer>, 2> buffers = {Constants(scene.camera.data(), sizeof(scene.camera)), Constants(scene.rigid.data(), sizeof(scene.rigid))};
  Begin(vertex.Get(), pixel);
  context->VSSetConstantBuffers(0, 1, corners.GetAddressOf());
  for (UINT slot = 0; slot < buffers.size(); ++slot) context->PSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
  for (UINT slot = 0; slot < views.size(); ++slot) context->PSSetShaderResources(slot, 1, views[slot].GetAddressOf());
  context->PSSetSamplers(0, 1, sampler.GetAddressOf());
  return DrawAndRead();
}

WebScene RandomWeb(uint32_t seed) {
  std::mt19937 random(seed);
  const auto between = [&](float lowest, float highest) { return std::uniform_real_distribution<float>(lowest, highest)(random); };
  WebScene scene;
  for (size_t index = 0; index < 3; ++index) scene.camera[index] = between(-20.f, 20.f);  // camera_position
  for (size_t index = 30 * 4; index < 34 * 4; ++index) scene.camera[index] = between(-3.f, 3.f);  // inv_view_projection
  scene.camera[(33 * 4) + 3] = 8.f;
  scene.camera[35 * 4] = between(0.f, 100.f);  // time_in_sec
  const std::array<float, 4> size = {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT};
  std::ranges::copy(size, &scene.camera[37 * 4]);
  scene.camera[38 * 4] = between(0.f, 0.5f);  // g_vpos_texel_offset
  std::ranges::copy(size, &scene.camera[39 * 4]);
  scene.camera[40 * 4] = between(0.f, 5.f);
  scene.camera[(40 * 4) + 1] = between(0.f, 5.f);
  const uint32_t material_offset = 2;
  std::memcpy(&scene.rigid[(5 * 4) + 1], &material_offset, sizeof(material_offset));
  for (float& value : scene.materials) value = between(0.1f, 2.f);
  for (size_t material = 0; material < MATERIALS; ++material) {
    float* parameters = &scene.materials[material * PARAMETERS];
    for (const size_t index : {GLOBAL_MASK_ON, DEPTH_FADE_SWITCH, NORMAL_FADE_IN_OUT, VFX_MESH_ALPHA}) parameters[index] = between(0.f, 1.f);
    parameters[PIXEL_DEPTH_FADE] = between(0.5f, 8.f);
    // As bright as the game's material files: colours up to 3, both strengths 2. Some below 0, for the lower cut.
    for (size_t index = COLOR_END; index < COLOR_STRENGTH; ++index) parameters[index] = between(-1.f, 3.f);
    parameters[COLOR_STRENGTH] = 2.f;
    parameters[TOTAL_ALPHA_STRENGTH] = 2.f;
  }
  for (auto& corner : scene.corners) {
    for (size_t row = 0; row < 7; ++row) {
      for (float& value : corner[row]) value = between(-1.f, 1.f);
    }
    corner[3][3] = between(0.f, 1000.f);
    corner[5] = {1.f, 0.f, 0.f, 0.f};
    corner[6] = {between(0.f, 1.f), between(0.f, 1.f), 0.f, between(0.2f, 1.f)};
    for (float& value : corner[7]) value = between(0.2f, 1.5f);
  }
  for (Picture& texture : scene.textures) {
    texture.resize((&texture == scene.textures.data() ? size_t{WIDTH} * HEIGHT : size_t{32} * 32) * 4);
    for (float& value : texture) value = between(0.f, 1.f);
  }
  return scene;
}

int JudgeWeb(const Shader& game, const Shader& ours, bool is_printed) {
  constexpr uint32_t SCENES = 24;
  int unequal = 0;
  float written = 0.f;
  float shipped = 0.f;
  size_t above = 0;
  size_t between = 0;
  size_t numbers = 0;
  for (uint32_t seed = 0; seed < SCENES; ++seed) {
    const WebScene scene = RandomWeb(3088 + seed);
    const auto cut = [&](ID3D11PixelShader* pixel, bool is_counted) {
      Picture picture = DrawWeb(pixel, scene);
      for (size_t index = 0; index < picture.size(); ++index) {
        if (is_counted && index % 4 != 3) {
          ++numbers;
          above += (picture[index] > 1.f ? 1 : 0);
          between += (picture[index] > 0.f && picture[index] < 1.f ? 1 : 0);
        }
        picture[index] = std::clamp(picture[index], 0.f, 1.f);
      }
      return picture;
    };
    const Picture expected = DrawWeb(game.as_written.Get(), scene);
    const float difference = LargestDifference(cut(ours.as_written.Get(), true), expected);
    unequal += (difference == 0.f ? 0 : 1);
    written = std::max(written, difference);
    shipped = std::max(shipped, LargestDifference(cut(ours.as_shipped.Get(), false), DrawWeb(game.as_shipped.Get(), scene)));
  }
  int failed = Row(is_printed, unequal == 0 && shipped <= 1e-4f && above * 10 >= numbers && between * 10 >= numbers,
                   Text("  1 %d of %u scenes not the game's to the bit after the cut (%.2g apart), as shipped %.2g apart; %.0f %% of the numbers above 1, %.0f %% between 0 and 1", unequal, SCENES,
                        written, shipped, 100.0 * static_cast<double>(above) / static_cast<double>(numbers), 100.0 * static_cast<double>(between) / static_cast<double>(numbers)));
  struct Line {
    const char* name;
    Color color;
  };
  for (const Line& line : {Line{"orange", {2.5f, 0.5f, 0.f}}, Line{"yellow", {2.f, 1.4f, 0.f}}, Line{"lime", {0.8f, 2.f, 0.f}}}) {
    WebScene scene = RandomWeb(3088);
    for (size_t material = 0; material < MATERIALS; ++material) {
      float* parameters = &scene.materials[material * PARAMETERS];
      for (const size_t index : {GLOBAL_MASK_ON, DEPTH_FADE_SWITCH, NORMAL_FADE_IN_OUT, NORMAL_FADE_POWER, OVERLAY_STRENGTH, VFX_MESH_ALPHA, PIXEL_FADE_BY_VERTEX_ALPHA}) parameters[index] = 0.f;
      parameters[COLOR_STRENGTH] = 2.f;
      parameters[TOTAL_ALPHA_STRENGTH] = 2.f;
      for (const size_t color : {COLOR_START, COLOR_MAIN, COLOR_END}) std::ranges::copy(line.color, &parameters[color]);
    }
    for (auto& corner : scene.corners) corner[7] = {1.f, 1.f, 1.f, 1.f};
    for (size_t slot = 1; slot < scene.textures.size(); ++slot) std::ranges::fill(scene.textures[slot], (slot == 4 ? 0.f : 1.f));
    const Picture found = DrawWeb(ours.as_shipped.Get(), scene);
    const Picture today = DrawWeb(game.as_shipped.Get(), scene);
    const size_t middle = ((size_t{HEIGHT / 2} * WIDTH) + (WIDTH / 2)) * 4;
    const float ratio = line.color[0] / line.color[1];
    failed += Row(is_printed, found[middle + 1] > 1.f && std::abs((found[middle] / found[middle + 1]) - ratio) <= 0.001f * ratio && found[middle + 2] == 0.f,
                  Text("  2 %s: ours (%.2f, %.2f, %.2f), the game's (%.2f, %.2f, %.2f)", line.name, found[middle], found[middle + 1], found[middle + 2], today[middle],
                       today[middle + 1], today[middle + 2]));
  }
  return failed;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::printf("usage: highlight_cuts.exe <folder with the shaders>\n");
    return 2;
  }
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH,
                                      .Height = HEIGHT,
                                      .MipLevels = 1,
                                      .ArraySize = 1,
                                      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                      .SampleDesc = {.Count = 1},
                                      .BindFlags = D3D11_BIND_RENDER_TARGET};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf())));
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, staging.GetAddressOf())));

  const std::filesystem::path folder = argv[1];
  int failures = 0;
  for (const std::string hash : {"3C19543E", "F27A8C95", "B84E91DC"}) {
    const Shader game = Load(folder / (hash + "_game.cso"));
    const auto judge = [&](const Shader& shader, bool is_printed) {
      if (hash == "B84E91DC") return JudgeWeb(game, shader, is_printed);
      return JudgeUpscaler(game, shader, hash == "3C19543E", is_printed);
    };
    std::printf("%s\n", hash.c_str());
    failures += judge(Load(folder / (hash + "_ours.cso")), true);
    int faults = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      const std::string name = entry.path().stem().string();
      if (entry.path().extension() != ".cso" || !name.starts_with(hash) || name.ends_with("_ours")) continue;
      const int seen = judge(Load(entry.path()), false);
      std::printf("  planted %s: %d rows fail: %s\n", name.c_str(), seen, seen != 0 ? "seen" : "NOT SEEN, FAIL");
      failures += (seen != 0 ? 0 : 1);
      ++faults;
    }
    REQUIRE(faults >= 4);
  }
  REQUIRE(SUCCEEDED(device->GetDeviceRemovedReason()));
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
