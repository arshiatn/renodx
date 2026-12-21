// DLSS Sharpness: NVIDIA Image Scaling's NVSharpen on a linear frame (nis_sharpen.hpp, nis_sharpen.cs_5_0.hlsl; R-2382,
// C6-55) against NVIDIA's own shipped shader (sl.nis NIS_shaders.h NIS_Sharpen_V0_H1_cs, HDR linear), on WARP at 3840 x 2160.
// Bars (12-21 21:0x and 21:4x, before any run):
// N1 the frame's 1.0 at 80 nits, sharpness 0.25, 0.5, 1: every channel within one R16F step of NVIDIA's.
// N2 at 203 nits (white 2.5375): the same against NVIDIA's on the frame x 2.5375, its result / 2.5375.
// N3 sharpness 0: nothing runs, no memory held, the frame's bytes unchanged.
// N4 pixels that are not a number, infinite or negative: none comes out, and only their 5 x 5 neighbourhoods change.
// N5 a flat frame comes out as it was, within one step; the alpha as it was; the game's bindings back.
// CONTROL: NVIDIA's shader for SDR (H0) in place of H1: N1's compare must fail.
#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include "../no_dialogs.hpp"
#include "external/Streamline/source/plugins/sl.nis/NIS_shaders.h"
#include "src/games/twattila/nis_sharpen.hpp"

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::HALF;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
namespace nis = twattila::nis_sharpen;

namespace {

constexpr UINT W = 3840;
constexpr UINT H = 2160;
using Picture = std::vector<HALF>;  // RGBA
int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

ComPtr<ID3D11Texture2D> Upload(DXGI_FORMAT format, const void* data, UINT pitch, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, &texture);
  return texture;
}

template <typename Value>
std::vector<Value> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<Value> values(size_t{W} * H * 4);
  for (UINT y = 0; y < H; ++y) std::memcpy(values.data() + size_t{y} * W * 4, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, W * 4 * sizeof(Value));
  context->Unmap(staging.Get(), 0);
  return values;
}

// NVIDIA's shipped shader on `picture` x `white`, its result / `white`.
std::vector<float> Reference(const Picture& picture, float sharpness, float white, const unsigned char* code, unsigned size, NISHDRMode mode) {
  std::vector<float> scaled(picture.size());
  for (size_t index = 0; index < picture.size(); ++index) scaled[index] = XMConvertHalfToFloat(picture[index]) * ((index % 4 != 3) ? white : 1.f);
  const auto source = Upload(DXGI_FORMAT_R32G32B32A32_FLOAT, scaled.data(), W * 16, D3D11_BIND_SHADER_RESOURCE);
  const auto target = Upload(DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11SamplerState> sampler;
  NISConfig config = {};
  NVSharpenUpdateConfig(config, sharpness, 0, 0, W, H, W, H, 0, 0, mode);
  const D3D11_BUFFER_DESC buffer = {.ByteWidth = sizeof(config), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = &config};
  constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP};
  if (FAILED(device->CreateComputeShader(code, size, nullptr, &shader))) std::exit(2);
  device->CreateBuffer(&buffer, &initial, &constants);
  device->CreateSamplerState(&SAMPLER, &sampler);
  device->CreateShaderResourceView(source.Get(), nullptr, &srv);
  device->CreateUnorderedAccessView(target.Get(), nullptr, &uav);
  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, srv.GetAddressOf());
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  // The shipped shader's group covers 32 x 24 pixels (nisEntry.cpp).
  context->Dispatch((W + 31) / 32, (H + 23) / 24, 1);
  context->ClearState();
  std::vector<float> result = Read<float>(target.Get());
  for (size_t index = 0; index < result.size(); ++index) {
    if (index % 4 != 3) result[index] /= white;
  }
  return result;
}

// The largest distance of a colour channel in R16F steps at the reference's size, and how many channels are past one.
struct Distance {
  double steps = 0.;
  size_t past = 0;
  size_t changed = 0;  // channels the sharpening changed
};
Distance Compare(const Picture& ours, const std::vector<float>& reference, const Picture& before) {
  Distance distance;
  for (size_t index = 0; index < ours.size(); ++index) {
    if (index % 4 == 3) continue;
    const float value = XMConvertHalfToFloat(ours[index]);
    const float magnitude = std::max(std::abs(reference[index]), 6.103515625e-5f);
    const double steps = std::abs(double{value} - reference[index]) / std::exp2(std::floor(std::log2(magnitude)) - 10.);
    distance.steps = std::max(distance.steps, steps);
    distance.past += (steps > 1.) ? 1 : 0;
    distance.changed += (ours[index] != before[index]) ? 1 : 0;
  }
  return distance;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 2) return 2;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  std::array<ComPtr<ID3DBlob>, 2> code;
  for (size_t index = 0; index < code.size(); ++index) {
    ComPtr<ID3DBlob> errors;
    const std::wstring file = std::wstring(argv[1]) + (index == 0 ? L"\\nis_sharpen.cs_5_0.hlsl" : L"\\nis_sharpen_sdr.cs_5_0.hlsl");
    if (FAILED(D3DCompileFromFile(file.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code[index],
                                  &errors))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader");
      return 1;
    }
  }
  const auto bytes = [&code](size_t index) { return std::span(static_cast<const uint8_t*>(code[index]->GetBufferPointer()), code[index]->GetBufferSize()); };
  const nis::Shaders shaders = {.linear = bytes(0), .encoded = bytes(1)};
  // Edges in every direction, gradients and noise over 0 to 12.5 with a few wide colours (one channel below 0).
  Picture picture(size_t{W} * H * 4);
  uint32_t random = 0x9E3779B9u;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      random = random * 1664525u + 1013904223u;
      const float noise = static_cast<float>(random >> 8) / 16777216.f;
      const float level = std::pow(static_cast<float>(x) / W, 3.f) * 10.f;
      const float edge = (((x / 24) + (y / 24)) % 2 != 0 || (x + 2 * y) % 61 < 3) ? 1.f : 0.35f;
      const float value = level * edge * ((y < H / 2) ? 1.f : 0.7f + 0.5f * noise);
      HALF* pixel = &picture[(size_t{y} * W + x) * 4];
      pixel[0] = XMConvertFloatToHalf(value);
      pixel[1] = XMConvertFloatToHalf(value * (0.8f + 0.2f * edge));
      pixel[2] = XMConvertFloatToHalf((x % 97 == 5) ? -0.05f * value : value * 0.6f);
      pixel[3] = XMConvertFloatToHalf(static_cast<float>(y % 5) * 0.25f);
    }
  }
  nis::Pass pass;
  const auto sharpened = [&](const Picture& input, float sharpness, float white, bool* ran) {
    const auto frame = Upload(DXGI_FORMAT_R16G16B16A16_TYPELESS, input.data(), W * 8, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    constexpr D3D11_RENDER_TARGET_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    ComPtr<ID3D11RenderTargetView> target;
    device->CreateRenderTargetView(frame.Get(), &VIEW, &target);
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);  // as at the tone mapper's draw
    *ran = nis::Sharpen(context.Get(), frame.Get(), sharpness, white, shaders, &pass);
    ComPtr<ID3D11RenderTargetView> bound;
    ComPtr<ID3D11ComputeShader> compute;
    ComPtr<ID3D11UnorderedAccessView> uav;
    context->OMGetRenderTargets(1, &bound, nullptr);
    context->CSGetShader(&compute, nullptr, nullptr);
    context->CSGetUnorderedAccessViews(0, 1, &uav);
    if (bound != target || compute || uav) Check(false, "N5 the game's bindings back");
    return Read<HALF>(frame.Get());
  };
  bool ran = false;
  for (const float white : {1.f, 203.f / 80.f}) {
    for (const float sharpness : {0.25f, 0.5f, 1.f}) {
      const Picture ours = sharpened(picture, sharpness, white, &ran);
      const Distance distance = Compare(ours, Reference(picture, sharpness, white, NIS_Sharpen_V0_H1_cs, NIS_Sharpen_V0_H1_cs_len, NISHDRMode::Linear), picture);
      char text[200] = {};
      std::snprintf(text, sizeof(text), "%s white %.4f, sharpness %.2f: at most %.3f steps from NVIDIA's, %zu channels past one, %zu changed",
                    (white == 1.f) ? "N1" : "N2", white, sharpness, distance.steps, distance.past, distance.changed);
      Check(ran && distance.past == 0 && distance.changed > picture.size() / 10, text);
      bool alpha = true;
      for (size_t index = 3; index < ours.size(); index += 4) alpha = alpha && ours[index] == picture[index];
      if (!alpha) Check(false, "N5 the alpha as it was");
      if (white == 1.f && sharpness == 0.5f) {
        const Distance control = Compare(ours, Reference(picture, sharpness, white, NIS_Sharpen_V0_H0_cs, NIS_Sharpen_V0_H0_cs_len, NISHDRMode::None), picture);
        Check(control.past != 0, "CONTROL: NVIDIA's SDR shader is " + std::to_string(control.past) + " channels past one step");
      }
    }
  }
  // N6 an SDR frame (white 0: its encoded colour, 0 to 1) against NVIDIA's SDR shader.
  Picture encoded = picture;
  for (size_t index = 0; index < encoded.size(); ++index) {
    if (index % 4 != 3) encoded[index] = XMConvertFloatToHalf(std::clamp(XMConvertHalfToFloat(encoded[index]) / 12.5f, 0.f, 1.f));
  }
  for (const float sharpness : {0.25f, 0.5f, 1.f}) {
    const Distance distance = Compare(sharpened(encoded, sharpness, 0.f, &ran),
                                      Reference(encoded, sharpness, 1.f, NIS_Sharpen_V0_H0_cs, NIS_Sharpen_V0_H0_cs_len, NISHDRMode::None), encoded);
    char text[200] = {};
    std::snprintf(text, sizeof(text), "N6 SDR, sharpness %.2f: at most %.3f steps from NVIDIA's, %zu channels past one, %zu changed", sharpness, distance.steps,
                  distance.past, distance.changed);
    Check(ran && distance.past == 0 && distance.changed > encoded.size() / 20, text);
  }
  Check(pass.output != nullptr && sharpened(picture, 0.f, 1.f, &ran) == picture && !ran && pass.output == nullptr && pass.shader == nullptr,
        "N3 sharpness 0: nothing runs, nothing held, the same bytes");
  Picture broken = picture;
  std::vector<size_t> places;
  const float infinite = std::numeric_limits<float>::infinity();
  for (const float value : {std::numeric_limits<float>::quiet_NaN(), infinite, -infinite, -3.f, 65504.f}) {
    for (UINT place = 0; place < 40; ++place) {
      random = random * 1664525u + 1013904223u;
      const size_t pixel = (size_t{100 + (random >> 8) % (H - 200)} * W) + 100 + (random >> 4) % (W - 200);
      places.push_back(pixel);
      for (size_t channel = 0; channel < 3; ++channel) broken[pixel * 4 + channel] = XMConvertFloatToHalf(value);
    }
  }
  const Picture clean = sharpened(picture, 1.f, 203.f / 80.f, &ran);
  const Picture mended = sharpened(broken, 1.f, 203.f / 80.f, &ran);
  std::vector<bool> near_one(size_t{W} * H);
  for (const size_t place : places) {
    for (int y = -2; y <= 2; ++y) {
      for (int x = -2; x <= 2; ++x) near_one[place + static_cast<ptrdiff_t>(y) * W + x] = true;
    }
  }
  size_t not_finite = 0;
  size_t spread = 0;
  for (size_t index = 0; index < mended.size(); ++index) {
    if (index % 4 == 3) continue;
    not_finite += ((mended[index] & 0x7C00u) == 0x7C00u) ? 1 : 0;
    spread += (!near_one[index / 4] && mended[index] != clean[index]) ? 1 : 0;
  }
  Check(not_finite == 0 && spread == 0, "N4 " + std::to_string(places.size()) + " broken pixels: " + std::to_string(not_finite) + " channels out not finite, "
                                            + std::to_string(spread) + " changed past their neighbourhoods");
  Picture flat(picture.size());
  for (size_t index = 0; index < flat.size(); ++index) flat[index] = XMConvertFloatToHalf((index % 4 == 0) ? 1.7f : ((index % 4 == 1) ? 0.9f : 0.31f));
  const Picture still = sharpened(flat, 1.f, 203.f / 80.f, &ran);
  int largest = 0;
  for (size_t index = 0; index < flat.size(); ++index) largest = std::max(largest, std::abs(int{still[index]} - int{flat[index]}));
  Check(ran && largest <= 1, "N5 a flat frame: at most " + std::to_string(largest) + " steps from itself");
  std::printf("NIS SHARPEN: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return failures;
}
