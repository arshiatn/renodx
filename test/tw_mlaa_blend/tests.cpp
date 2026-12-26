// The last pass of the games' own MLAA (twattila/mlaa_blend_ps.hlsli) on the GPU against the game's own bytes.
// tests.exe {game <label> <game .cso> <ours .cso> <counter .cso> | fault <label> <game .cso> <planted .cso>}...
// One full-screen draw at 3840 x 2160: t0 = an RGBA16F picture, t1 and t2 = R8_UINT line counts of every value. The bars
// (written before the first run):
// 1. colours 0 to 1 (blocks in steps of 1/8, and noise in steps of 1/1024): ours = the game's within 1e-5, colour and alpha.
// 2. the blocks x 4 (every edge test decides alike): 4 x the picture of the blocks, within 1e-3 relative.
//    CONTROL: the game's own bytes miss this on the edges.
// 3. the blocks x -1: minus the picture of the blocks, within 1e-5.
// The counter (run.ps1: ours, the changed line adding 100) says how many pixels went through a changed line: at least a tenth.
// fault: a planted fault must miss at least one of the three bars.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <DirectXPackedVector.h>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr size_t PIXELS = static_cast<size_t>(WIDTH) * HEIGHT;
constexpr float SENTINEL = -77.f;

static std::vector<uint8_t> ReadFile(const char* path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static uint32_t Random(uint32_t* state) {
  *state = *state * 1664525u + 1013904223u;
  return *state >> 8;
}

// blocks: 3 x 3 pixels of one colour in steps of 1/8 (lines of several lengths, crossed or not), else every pixel its own.
static std::vector<float> Picture(bool blocks) {
  std::vector<float> picture(PIXELS * 4);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      uint32_t state = blocks ? ((y / 3) * 7919u + (x / 3) * 104729u) : (y * WIDTH + x);
      Random(&state);
      for (int channel = 0; channel < 4; ++channel) {
        const uint32_t value = Random(&state);
        picture[(static_cast<size_t>(y) * WIDTH + x) * 4 + channel] = blocks ? ((value % 9u) / 8.f) : ((value % 1025u) / 1024.f);
      }
    }
  }
  return picture;
}

static ComPtr<ID3D11ShaderResourceView> Input(DXGI_FORMAT format, const void* texels, UINT texel_bytes) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH,
      .Height = HEIGHT,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_IMMUTABLE,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
  };
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = WIDTH * texel_bytes};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture))) {
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  }
  return view;
}

static ComPtr<ID3D11ShaderResourceView> PictureInput(const std::vector<float>& picture, float scale) {
  std::vector<uint16_t> halves(picture.size());
  std::ranges::transform(picture, halves.begin(), [&](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value * scale); });
  return Input(DXGI_FORMAT_R16G16B16A16_FLOAT, halves.data(), 8);
}

static ComPtr<ID3D11ShaderResourceView> CountInput(uint32_t seed) {
  std::vector<uint8_t> counts(PIXELS);
  std::ranges::generate(counts, [&] { return static_cast<uint8_t>(Random(&seed)); });
  return Input(DXGI_FORMAT_R8_UINT, counts.data(), 1);
}

// Empty when anything of it failed.
static std::vector<float> Draw(const std::vector<uint8_t>& code, ID3D11ShaderResourceView* const (&inputs)[3]) {
  static ComPtr<ID3D11VertexShader> vertex_shader;
  if (vertex_shader == nullptr) {
    const char* source =
        "float4 main(uint id : SV_VertexID) : SV_Position {"
        "  float2 uv = float2((id << 1) & 2, id & 2);"
        "  return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> blob;
    if (FAILED(D3DCompile(source, std::strlen(source), "vs", nullptr, nullptr, "main", "vs_4_0", 0, 0, &blob, nullptr))) return {};
    device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader);
  }
  D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH,
      .Height = HEIGHT,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET,
  };
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11Texture2D> output;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> output_view;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))
      || FAILED(device->CreateTexture2D(&desc, nullptr, &output))
      || FAILED(device->CreateRenderTargetView(output.Get(), nullptr, &output_view))) {
    return {};
  }
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return {};

  const float clear[4] = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  context->ClearRenderTargetView(output_view.Get(), clear);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 3, inputs);
  context->OMSetRenderTargets(1, output_view.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->CopyResource(staging.Get(), output.Get());

  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<float> picture(PIXELS * 4);
  for (UINT y = 0; y < HEIGHT; ++y) {
    std::memcpy(&picture[static_cast<size_t>(y) * WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), WIDTH * 16);
  }
  context->Unmap(staging.Get(), 0);
  return picture;
}

// The values further than `bar` from scale x `base`; relative: as a share of that value (of at least 1/8, a step of the blocks).
// A NaN and a missing picture count.
static size_t Off(const std::vector<float>& picture, const std::vector<float>& base, float scale, double bar, bool relative, double* largest) {
  *largest = 0.0;
  if (picture.size() != PIXELS * 4 || base.size() != PIXELS * 4) return PIXELS * 4;
  size_t off = 0;
  for (size_t i = 0; i < picture.size(); ++i) {
    const double expected = static_cast<double>(base[i]) * scale;
    double error = std::abs(picture[i] - expected);
    if (relative) {
      error /= (std::max)(std::abs(expected), 0.125);
    }
    off += (error <= bar) ? 0 : 1;
    *largest = (std::max)(*largest, error);
  }
  return off;
}

int main(int argc, char** argv) {
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr,
                               &context))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  const std::vector<float> blocks = Picture(true);
  const ComPtr<ID3D11ShaderResourceView> plain = PictureInput(blocks, 1.f);
  const ComPtr<ID3D11ShaderResourceView> bright = PictureInput(blocks, 4.f);
  const ComPtr<ID3D11ShaderResourceView> negative = PictureInput(blocks, -1.f);
  const ComPtr<ID3D11ShaderResourceView> noise = PictureInput(Picture(false), 1.f);
  const ComPtr<ID3D11ShaderResourceView> above = CountInput(0x2545F491u);
  const ComPtr<ID3D11ShaderResourceView> right = CountInput(0x9E3779B9u);
  if (plain == nullptr || bright == nullptr || negative == nullptr || noise == nullptr || above == nullptr || right == nullptr) {
    std::printf("FAIL: no input pictures\n");
    return 1;
  }
  const auto draw = [&](const std::vector<uint8_t>& code, const ComPtr<ID3D11ShaderResourceView>& picture) {
    return Draw(code, {picture.Get(), above.Get(), right.Get()});
  };

  int failures = 0;
  int rows = 0;
  for (int i = 1; i < argc;) {
    const bool planted = std::strcmp(argv[i], "fault") == 0;
    if ((!planted && std::strcmp(argv[i], "game") != 0) || i + (planted ? 3 : 4) >= argc) {
      std::printf("usage: tests.exe {game <label> <game> <ours> <counter> | fault <label> <game> <planted>}...\n");
      return 2;
    }
    const std::string label = argv[i + 1];
    const std::vector<uint8_t> game = ReadFile(argv[i + 2]);
    const std::vector<uint8_t> ours = ReadFile(argv[i + 3]);
    const std::vector<float> game_plain = draw(game, plain);
    const std::vector<float> ours_plain = draw(ours, plain);
    if (game_plain.empty() || ours_plain.empty()) {
      std::printf("FAIL %s: a shader did not run\n", label.c_str());
      ++failures;
      i += planted ? 4 : 5;
      continue;
    }

    double largest[4] = {};
    const size_t off_plain = Off(ours_plain, game_plain, 1.f, 1e-5, false, &largest[0]);
    const size_t off_noise = Off(draw(ours, noise), draw(game, noise), 1.f, 1e-5, false, &largest[1]);
    const size_t off_bright = Off(draw(ours, bright), ours_plain, 4.f, 1e-3, true, &largest[2]);
    const size_t off_negative = Off(draw(ours, negative), ours_plain, -1.f, 1e-5, false, &largest[3]);
    const bool bars = off_plain == 0 && off_noise == 0 && off_bright == 0 && off_negative == 0;
    bool passed = !bars;
    if (!planted) {
      const std::vector<float> counted = draw(ReadFile(argv[i + 4]), plain);
      size_t changed = 0;
      for (size_t at = 0; at < counted.size(); at += 4) changed += (counted[at] > 50.f) ? 1 : 0;
      double control_largest = 0.0;
      const size_t control = Off(draw(game, bright), game_plain, 4.f, 1e-3, true, &control_largest);
      passed = bars && changed >= PIXELS / 10 && control > PIXELS / 10;
      std::printf("  %s: %.1f %% of the pixels through a changed line; CONTROL the game's own bytes x 4: %zu values off (largest %g)\n", label.c_str(),
                  100.0 * static_cast<double>(changed) / static_cast<double>(PIXELS), control, control_largest);
    }
    std::printf("%s %s%s: values off: 0 to 1 %zu (%g) and %zu (%g), x 4 %zu (%g), x -1 %zu (%g)\n", passed ? "PASS" : "FAIL",
                planted ? "planted, must be caught: " : "", label.c_str(), off_plain, largest[0], off_noise, largest[1], off_bright, largest[2],
                off_negative, largest[3]);
    failures += passed ? 0 : 1;
    ++rows;
    i += planted ? 4 : 5;
  }
  std::printf("tw_mlaa_blend: %d rows, %d failures: %s\n", rows, failures, (failures == 0 && rows > 0) ? "PASS" : "FAIL");
  return (failures == 0 && rows > 0) ? 0 : 1;
}
