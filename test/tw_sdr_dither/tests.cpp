/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SDR Dithering (twattila/output_dither.hlsli DitheredStore8Bit) in Pharaoh's swap chain proxy shader, on the graphics card at 4K.
// N: on SDR output the 8-bit codes of the display, from our 10-bit chain, are those of NVIDIA's own shader and store, on every pixel of
//    ramps over the whole range, with Gamma Correction on and off, whether the display rounds or cuts. Only where the value stands within
//    0.1 of a code of the middle of two may they differ (Direct3D's tolerance for a store into UNORM).
// M: the 8-bit display's mean over 256 x 256 pixels is the signal to 0.05 of a code, also beside black and white.
// E: black stays black and white stays white, on every pixel.
// H: HDR10 and scRGB: the bits of the shader before this change, with the row on and off. SDR with the row off, and with it on where the
//    display does not take 8 bits: the same.
// C: what the row costs at 4K, from the card's own clock: at most 0.02 ms (the bar for "on by default").
// Must fail: each planted fault, in the formula and in the wiring.
// tests.exe <repository> <the shader before the change>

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
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../tw_device.hpp"

#include "src/games/twpharaohdynasties/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

using Texel = std::array<float, 4>;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT INJECTION_SLOT = 13;
constexpr double COST_BAR_MS = 0.02;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Bar(bool good, const std::string& text) {
  std::printf("%s %s\n", (good ? "PASS" : "FAIL"), text.c_str());
  failures += (good ? 0 : 1);
}

// A text of a shader or of a file it includes, planted in place of another.
struct Fault {
  std::string from;
  std::string to;
  int found = 0;
};

std::string ReadPlanted(const std::filesystem::path& path, Fault* fault) {
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), {});
  std::erase(text, '\r');
  if (fault != nullptr) {
    for (size_t at = text.find(fault->from); at != std::string::npos; at = text.find(fault->from, at + fault->to.size())) {
      text.replace(at, fault->from.size(), fault->to);
      ++fault->found;
    }
  }
  return text;
}

// Each include from beside the file that names it (D3DCompile's own handler: from beside the first file alone).
class Includes : public ID3DInclude {
 public:
  Includes(const std::filesystem::path& folder, Fault* fault) : folder_(folder), fault_(fault) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto folder = folders_.find(parent);
    const std::filesystem::path path = ((folder == folders_.end()) ? folder_ : folder->second) / name;
    if (!std::filesystem::exists(path)) return E_FAIL;
    texts_.push_back(std::make_unique<std::string>(ReadPlanted(path, fault_)));
    *data = texts_.back()->data();
    *bytes = static_cast<UINT>(texts_.back()->size());
    folders_[*data] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

 private:
  std::filesystem::path folder_;
  Fault* fault_;
  std::map<const void*, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

ComPtr<ID3D11PixelShader> Compile(const std::string& text, const std::filesystem::path& folder, Fault* fault = nullptr) {
  Includes includes(folder, fault);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(D3DCompile(text.data(), text.size(), nullptr, nullptr, &includes, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))
      || FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) {
    Bar(false, std::string("a shader does not compile: ") + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
  }
  return shader;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* content = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = ((bind == 0) ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT), .BindFlags = bind,
                                     .CPUAccessFlags = ((bind == 0) ? UINT{D3D11_CPU_ACCESS_READ} : 0u)};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = content, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, ((content == nullptr) ? nullptr : &data), &texture))) {
    std::printf("FAIL no room for a texture of %u x %u\n", width, height);
    std::exit(3);
  }
  return texture;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Texture2D* texture) {
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture, nullptr, &view);
  return view;
}

struct Picture {
  UINT width;
  UINT height;
  ComPtr<ID3D11ShaderResourceView> view;
};

Picture MakePicture(UINT width, UINT height, const std::vector<Texel>& texels) {
  return {.width = width, .height = height,
          .view = View(Texture(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), width * sizeof(Texel)).Get())};
}

Picture OneColor(UINT width, UINT height, const Texel& color) {
  return MakePicture(width, height, std::vector<Texel>(size_t{width} * height, color));
}

// The shader over the whole of a target of the picture's size.
void Bind(ID3D11PixelShader* shader, const Picture& picture, const ShaderInjectData& injection, ID3D11Texture2D* target) {
  std::vector<uint8_t> bytes((sizeof(injection) + 15) / 16 * 16);
  std::memcpy(bytes.data(), &injection, sizeof(injection));
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA content = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &content, &buffer);
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateRenderTargetView(target, nullptr, &target_view);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(picture.width), .Height = static_cast<float>(picture.height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, 1, picture.view.GetAddressOf());
  context->PSSetConstantBuffers(INJECTION_SLOT, 1, buffer.GetAddressOf());
}

ComPtr<ID3D11Texture2D> Draw(ID3D11PixelShader* shader, const Picture& picture, const ShaderInjectData& injection, DXGI_FORMAT format) {
  const ComPtr<ID3D11Texture2D> target = Texture(picture.width, picture.height, format, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  Bind(shader, picture, injection, target.Get());
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return target;
}

template <typename Value>
std::vector<Value> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const ComPtr<ID3D11Texture2D> copy = Texture(desc.Width, desc.Height, desc.Format, 0);
  context->CopyResource(copy.Get(), texture);
  std::vector<Value> values(size_t{desc.Width} * desc.Height);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("FAIL a picture was not read back\n");
    std::exit(3);
  }
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(values.data() + (size_t{row} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width * sizeof(Value));
  }
  context->Unmap(copy.Get(), 0);
  return values;
}

// 0 HDR10, 1 scRGB, 2 SDR.
ShaderInjectData Settings(float encoding, bool row, bool display_8_bit, bool gamma_correction = true) {
  ShaderInjectData injection = {};
  injection.peak_white_nits = 1000.f;
  injection.diffuse_white_nits = 203.f;
  injection.graphics_white_nits = 203.f;
  injection.gamma_correction = (gamma_correction ? 1.f : 0.f);
  injection.hdr = 4.f;
  injection.swap_chain_encoding = encoding;
  injection.sdr_dither = (row ? 1.f : 0.f);
  injection.sdr_display_8_bit = (display_8_bit ? 1.f : 0.f);
  return injection;
}

// The 8-bit code a display shows of the 10-bit chain's channel.
uint32_t Rounded(uint32_t texel, size_t channel) { return static_cast<uint32_t>(((((texel >> (channel * 10)) & 1023u) / 1023.0) * 255.0) + 0.5); }
uint32_t Cut(uint32_t texel, size_t channel) { return ((texel >> (channel * 10)) & 1023u) >> 2; }

// NVIDIA's lines, nvpro_core2 nvshaders/tonemap_functions.h.slang:430-461 (ae972e7), and the store behind them (tonemapper.slang: into an
// 8-bit image) as the target. Copyright (c) 2022-2026 NVIDIA CORPORATION. SPDX-License-Identifier: Apache-2.0. Changed: HLSL's names.
constexpr char NVIDIA[] = R"(
  Texture2D t0 : register(t0);
  float4 main(float4 position : SV_POSITION) : SV_TARGET {
    const float2 pixel = float2(uint2(position.xy));
    float3 c = t0.Load(int3(position.xy, 0)).rgb;
    const float levelsMinus1 = 255.F;
    float noise = frac(dot(pixel, float2(0.245122331F, 0.430159704F)));
    noise = .5F - 2.F * abs(noise - .5F);
    const float trinoise = sign(noise) * (1.F - sqrt(1.F - 2.F * abs(noise)));
    const bool3 lowEnd = (float3(.5F, .5F, .5F) / levelsMinus1) > c;
    const bool3 highEnd = c > (float3(1.F, 1.F, 1.F) - .5F / levelsMinus1);
    const bool3 useUniform = lowEnd || highEnd;
    c += lerp(float3(trinoise, trinoise, trinoise), float3(noise, noise, noise), float3(useUniform)) / levelsMinus1;
    return float4(c, 1.F);
  })";

struct Shaders {
  ComPtr<ID3D11PixelShader> before;
  ComPtr<ID3D11PixelShader> now;
  ComPtr<ID3D11PixelShader> nvidia;
};

// N. The pixels outside the store's tolerance that differ from NVIDIA's, over both gammas and both displays.
size_t Differences(const Shaders& shaders, ID3D11PixelShader* shader, const Picture& ramps, bool print) {
  size_t wrong = 0;
  for (const bool gamma_correction : {true, false}) {
    // What the shader before the change sends to the display: NVIDIA's input.
    const ComPtr<ID3D11Texture2D> signal = Draw(shaders.before.Get(), ramps, Settings(2.f, false, false, gamma_correction), DXGI_FORMAT_R32G32B32A32_FLOAT);
    const Picture encoded = {.width = ramps.width, .height = ramps.height, .view = View(signal.Get())};
    const std::vector<uint32_t> stored = Read<uint32_t>(Draw(shaders.nvidia.Get(), encoded, {}, DXGI_FORMAT_R8G8B8A8_UNORM).Get());
    const std::vector<Texel> exact = Read<Texel>(Draw(shaders.nvidia.Get(), encoded, {}, DXGI_FORMAT_R32G32B32A32_FLOAT).Get());
    const std::vector<uint32_t> chain = Read<uint32_t>(Draw(shader, ramps, Settings(2.f, true, true, gamma_correction), DXGI_FORMAT_R10G10B10A2_UNORM).Get());
    size_t other = 0;
    size_t near_middle = 0;
    for (size_t pixel = 0; pixel < chain.size(); ++pixel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const uint32_t reference = (stored[pixel] >> (channel * 8)) & 255u;
        if (Rounded(chain[pixel], channel) == reference && Cut(chain[pixel], channel) == reference) continue;
        const double code = exact[pixel][channel] * 255.0;
        const bool tolerated = std::abs(code - std::floor(code) - 0.5) <= 0.1 && Rounded(chain[pixel], channel) == Cut(chain[pixel], channel)
                               && std::abs(static_cast<double>(Rounded(chain[pixel], channel)) - code) <= 0.6;
        near_middle += (tolerated ? 1 : 0);
        other += (tolerated ? 0 : 1);
      }
    }
    if (print) std::printf("  Gamma Correction %d: %zu of %zu values are not NVIDIA's, %zu more on the middle of two codes\n", int{gamma_correction}, other, chain.size() * 3, near_middle);
    wrong += other;
  }
  return wrong;
}

// M. The largest distance of a colour's mean from the signal, in codes, on a display that rounds and on one that cuts.
double WorstMean(ID3D11PixelShader* shader, bool row) {
  std::mt19937 random(8);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  double worst = 0.0;
  for (int index = 0; index < 64; ++index) {
    Texel color = {unit(random), unit(random), unit(random), 1.f};
    if (index < 8) {  // within one code of black and of white
      color = {(index + 0.5f) / 8.f / 255.f, 1.f - ((index + 0.5f) / 8.f / 255.f), color[2], 1.f};
    }
    const std::vector<uint32_t> chain = Read<uint32_t>(Draw(shader, OneColor(256, 256, color), Settings(2.f, row, true), DXGI_FORMAT_R10G10B10A2_UNORM).Get());
    for (size_t channel = 0; channel < 3; ++channel) {
      double rounded = 0.0;
      double cut = 0.0;
      for (const uint32_t texel : chain) {
        rounded += Rounded(texel, channel);
        cut += Cut(texel, channel);
      }
      for (const double sum : {rounded, cut}) worst = std::max(worst, std::abs((sum / static_cast<double>(chain.size())) - (color[channel] * 255.0)));
    }
  }
  return worst;
}

// H. Every bit of the picture: `shader` against the shader before the change.
bool SameBits(const Shaders& shaders, ID3D11PixelShader* shader, const Picture& picture, float encoding, bool row, bool display_8_bit) {
  for (const bool gamma_correction : {true, false}) {
    const auto draw = [&](ID3D11PixelShader* drawn) {
      return Read<std::array<uint32_t, 4>>(Draw(drawn, picture, Settings(encoding, row, display_8_bit, gamma_correction), DXGI_FORMAT_R32G32B32A32_FLOAT).Get());
    };
    if (draw(shaders.before.Get()) != draw(shader)) return false;
  }
  return true;
}

// C. Milliseconds of a 4K draw into the 10-bit chain: before the change, the row off, the row on. DRAWS draws a sample, the three in
// turn; the medians over the samples.
std::array<double, 3> Costs(const Shaders& shaders, const Picture& picture) {
  constexpr int SAMPLES = 200;
  constexpr int DRAWS = 8;
  const ComPtr<ID3D11Texture2D> target = Texture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET);
  std::array<std::vector<double>, 3> times;
  const auto query = [](D3D11_QUERY kind) {
    const D3D11_QUERY_DESC desc = {.Query = kind};
    ComPtr<ID3D11Query> made;
    device->CreateQuery(&desc, &made);
    return made;
  };
  const auto disjoint = query(D3D11_QUERY_TIMESTAMP_DISJOINT);
  std::array<ComPtr<ID3D11Query>, 6> stamps;
  for (auto& stamp : stamps) stamp = query(D3D11_QUERY_TIMESTAMP);
  const auto wait = [](ID3D11Query* asked, void* data, UINT bytes) {
    while (context->GetData(asked, data, bytes, 0) == S_FALSE) {
    }
  };
  for (int sample = -50; sample < SAMPLES; ++sample) {  // the first 50 only wake the card
    context->Begin(disjoint.Get());
    for (int turn = 0; turn < 3; ++turn) {
      const int arm = (turn + sample + 51) % 3;
      Bind(((arm == 0) ? shaders.before : shaders.now).Get(), picture, Settings(2.f, arm == 2, true), target.Get());
      context->End(stamps[arm * 2].Get());
      for (int draw = 0; draw < DRAWS; ++draw) context->Draw(3, 0);
      context->End(stamps[(arm * 2) + 1].Get());
    }
    context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    wait(disjoint.Get(), &clock, sizeof(clock));
    std::array<uint64_t, 6> ticks = {};
    for (size_t index = 0; index < stamps.size(); ++index) wait(stamps[index].Get(), &ticks[index], sizeof(uint64_t));
    if (sample < 0 || clock.Disjoint != FALSE) continue;
    for (size_t arm = 0; arm < times.size(); ++arm) {
      times[arm].push_back(static_cast<double>(ticks[(arm * 2) + 1] - ticks[arm * 2]) * 1000.0 / static_cast<double>(clock.Frequency) / DRAWS);
    }
  }
  std::array<double, 3> medians = {};
  for (size_t arm = 0; arm < times.size(); ++arm) {
    if (times[arm].size() < SAMPLES / 2) return {0.0, 0.0, 1e9};
    std::ranges::nth_element(times[arm], times[arm].begin() + static_cast<ptrdiff_t>(times[arm].size() / 2));
    medians[arm] = times[arm][times[arm].size() / 2];
  }
  return medians;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <the shader before the change>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    return 2;
  }
  constexpr char FULL_SCREEN[] = R"(
    void main(uint id : SV_VertexID, out float4 position : SV_Position, out float2 texcoord : TEXCOORD0) {
      texcoord = float2((id << 1) & 2, id & 2);
      position = float4(texcoord * float2(2, -2) + float2(-1, 1), 0, 1);
    })";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11VertexShader> full_screen;
  D3DCompile(FULL_SCREEN, sizeof(FULL_SCREEN) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &full_screen);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  // No sampler bound: Direct3D's default one, linear and clamped.

  const std::filesystem::path folder = std::filesystem::path(argv[1]) / "src/games/twpharaohdynasties";
  const std::filesystem::path path = folder / "swap_chain_proxy_pixel_shader.ps_5_x.hlsl";
  const Shaders shaders = {.before = Compile(ReadPlanted(argv[2], nullptr), folder), .now = Compile(ReadPlanted(path, nullptr), folder), .nvidia = Compile(NVIDIA, folder)};
  if (shaders.before == nullptr || shaders.now == nullptr || shaders.nvidia == nullptr) return 1;

  // Red along x and green along y over the whole range; blue over two codes in the middle: a smooth sky.
  std::vector<Texel> texels(size_t{WIDTH} * HEIGHT);
  std::vector<Texel> wide_texels(size_t{WIDTH} * HEIGHT);  // colours outside BT.709 and above white too: the HDR frame is signed there
  for (size_t index = 0; index < texels.size(); ++index) {
    const float x = static_cast<float>(index % WIDTH) / (WIDTH - 1);
    const float y = static_cast<float>(index / WIDTH) / (HEIGHT - 1);
    texels[index] = {x, y, (120.f + x + y) / 255.f, 1.f};
    wide_texels[index] = {(x * 2.2f) - 0.2f, (y * 2.2f) - 0.2f, ((x + y) * 1.1f) - 0.2f, 1.f};
  }
  const Picture ramps = MakePicture(WIDTH, HEIGHT, texels);
  const Picture wide = MakePicture(WIDTH, HEIGHT, wide_texels);

  Bar(Differences(shaders, shaders.now.Get(), ramps, true) == 0, "N the display's 8-bit codes are those of NVIDIA's shader and store");
  const double mean = WorstMean(shaders.now.Get(), true);
  const double mean_off = WorstMean(shaders.now.Get(), false);
  std::printf("  the 8-bit display's mean from the signal, worst colour, in codes: %.4f on, %.4f off\n", mean, mean_off);
  Bar(mean <= 0.05, "M the 8-bit display's mean is the signal");
  Bar(mean_off > 0.05, "M must fail: the row off");
  for (const uint32_t end : {0u, 255u}) {
    const float value = static_cast<float>(end) / 255.f;
    const std::vector<uint32_t> chain = Read<uint32_t>(Draw(shaders.now.Get(), OneColor(WIDTH, HEIGHT, {value, value, value, 1.f}), Settings(2.f, true, true), DXGI_FORMAT_R10G10B10A2_UNORM).Get());
    const auto other = std::ranges::count_if(chain, [end](uint32_t texel) { return Rounded(texel, 0) != end || Rounded(texel, 1) != end || Rounded(texel, 2) != end; });
    std::printf("  %s: %lld pixels moved\n", ((end == 0) ? "black" : "white"), static_cast<long long>(other));
    Bar(other == 0, ((end == 0) ? "E black stays black" : "E white stays white"));
  }
  for (const bool row : {false, true}) {
    Bar(SameBits(shaders, shaders.now.Get(), wide, 0.f, row, true), std::string("H HDR10: the bits from before, the row ") + (row ? "on" : "off"));
    Bar(SameBits(shaders, shaders.now.Get(), wide, 1.f, row, true), std::string("H scRGB: the bits from before, the row ") + (row ? "on" : "off"));
  }
  Bar(SameBits(shaders, shaders.now.Get(), ramps, 2.f, false, true), "H SDR, the row off: the bits from before");
  Bar(SameBits(shaders, shaders.now.Get(), ramps, 2.f, true, false), "H SDR on a display of other bits: the bits from before");
  Bar(!SameBits(shaders, shaders.now.Get(), ramps, 2.f, true, true), "H must fail: SDR on 8 bits with the row on");

  enum class Seen { NVIDIA_CODES, MEAN, OTHER_OUTPUTS };
  struct Planted {
    const char* name;
    Fault fault;
    Seen seen;
  };
  for (Planted planted : {
           Planted{"the ends without their own noise", {"(beside_an_end ? noise : triangular)", "triangular"}, Seen::NVIDIA_CODES},
           Planted{"flat noise in place of the triangle", {"(beside_an_end ? noise : triangular)", "noise"}, Seen::NVIDIA_CODES},
           Planted{"another size's pixel", {"DitheredStore8Bit(uint2(position), signal)", "DitheredStore8Bit(uint2(position * 0.5f), signal)"}, Seen::NVIDIA_CODES},
           Planted{"dithered before the display's curve", {"SdrOutput(renodx::color::gamma::EncodeSafe(saturate(x)), vpos.xy)", "float4(renodx::color::gamma::EncodeSafe(SdrOutput(saturate(x), vpos.xy).rgb), 1.f)"}, Seen::NVIDIA_CODES},
           Planted{"the store's rounding left out", {"floor((saturate(signal) * 255.f) + half_code) / 255.f", "saturate(signal)"}, Seen::MEAN},
           Planted{"the dither in HDR10", {"x = renodx::color::pq::EncodeSafe(x);", "x = SdrOutput(renodx::color::pq::EncodeSafe(x), vpos.xy).rgb;"}, Seen::OTHER_OUTPUTS},
       }) {
    const std::string text = ReadPlanted(path, &planted.fault);
    const ComPtr<ID3D11PixelShader> shader = Compile(text, folder, &planted.fault);
    if (shader == nullptr || planted.fault.found != 1) {
      Bar(false, std::string("the place of a planted fault changed: ") + planted.name);
      continue;
    }
    bool caught = false;
    switch (planted.seen) {
      case Seen::NVIDIA_CODES:  caught = Differences(shaders, shader.Get(), ramps, false) != 0; break;
      case Seen::MEAN:          caught = WorstMean(shader.Get(), true) > 0.05; break;
      case Seen::OTHER_OUTPUTS: caught = !SameBits(shaders, shader.Get(), wide, 0.f, true, true); break;
    }
    Bar(caught, std::string("must fail: ") + planted.name);
  }

  // The frame as the game's chain holds it: 16-bit float.
  const Picture frame = {.width = WIDTH, .height = HEIGHT, .view = View(Draw(shaders.before.Get(), ramps, Settings(2.f, false, false), DXGI_FORMAT_R16G16B16A16_FLOAT).Get())};
  std::array<double, 3> added = {};
  for (double& round : added) {
    const auto [before, off, on] = Costs(shaders, frame);
    round = on - before;
    std::printf("REPORT cost at 4K, medians in ms: before %.4f, row off %.4f, row on %.4f; the row adds %.4f\n", before, off, on, round);
  }
  std::ranges::sort(added);
  Bar(added[1] <= COST_BAR_MS, "C the row adds at most 0.02 ms at 4K (middle of three rounds)");
  std::printf("SDR DITHER: %s, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), failures);
  return failures;
}
