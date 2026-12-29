// NVIDIA room: none: the pass reads a finished picture, no light; the measure is NVIDIA's own compiled shader.
// DLSS / XeSS Sharpness: NVIDIA Image Scaling's NVSharpen on hdr_to_screen's output (nis_sharpen.hpp, nis_sharpen.cs_5_0.hlsl; R-2382,
// C6-55) against NVIDIA's own shipped shaders (sl.nis NIS_shaders.h NIS_Sharpen_V0_H1_cs, HDR linear; _H0_, SDR) on what the
// display shows of that frame, on the GPU at 3840 x 2160. Bars (12-21 21:0x and 21:4x; the frame's encoding, N7 and N8 12-22 00:1x
// after the reviews: the sharpening ran before hdr_to_screen; each before its first run):
// N1 the frame's 1.0 (UI Brightness) at 80 nits, gamma 2.2, sharpness 0.25, 0.5, 1: every channel within one R16F step of NVIDIA's.
// N2 at 203 nits, gamma 2.2 and 2.0: the same.
// N3 sharpness 0: nothing runs, the frame's bytes unchanged; Release: no memory held.
// N4 pixels that are not a number, infinite or negative: none comes out, and only their 5 x 5 neighbourhoods change.
// N5 a flat frame comes out as it was, within one step; the alpha as it was; the game's bindings back.
// N6 an SDR picture against NVIDIA's SDR shader, within one step: Rendering Mode SDR on an SDR output (gamma 2.2 and 2.0) and at
//    203 nits beside a UI at 100 on an HDR output, an HDR mode on an SDR output.
// N7 the game's own chain, the real shaders: hdr_to_screen (0x2C8169CA), the sharpening, the swap chain shader, against
//    hdr_to_screen, the swap chain shader, NVIDIA's. HDR (PsychoV35, scRGB) within 4 R16F steps, SDR within 2, in 99.9 % of
//    the channels it changes. CONTROL: sharpened before hdr_to_screen (the first build's place): over 10 % past that.
// N8 a lost device: nothing of the pass held; another device's end leaves it.
// N9 a frame no shader can read (the 32-bit add-on's on an scRGB output): there sharpened as a readable one, byte for byte.
// N11 (12-29, R-3799) the shaders for other makers' cards (nis_sharpen_256, nis_sharpen_sdr_256) against NVIDIA's pair, HDR and SDR,
//    sharpness 0.25 and 1: the same bytes; their groups 256 x 1 x 1 threads, the others 128 x 1 x 1 [NV: NIS_Config.h:137-150].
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
#include "../tw_device.hpp"
#include "external/Streamline/source/plugins/sl.nis/NIS_shaders.h"
#include "test/tw_particle_history/mock_reshade.hpp"
#include "src/games/twattila/nis_sharpen.hpp"
#include <embed/shaders.h>

extern "C" __declspec(dllexport) const char* const NAME = "NIS sharpen test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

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

// NVIDIA's shipped shader for HDR linear (or SDR) on `picture` (RGBA).
std::vector<float> Nvidia(const std::vector<float>& picture, float sharpness, bool sdr) {
  const unsigned char* const code = sdr ? NIS_Sharpen_V0_H0_cs : NIS_Sharpen_V0_H1_cs;
  const unsigned size = sdr ? NIS_Sharpen_V0_H0_cs_len : NIS_Sharpen_V0_H1_cs_len;
  const NISHDRMode mode = sdr ? NISHDRMode::None : NISHDRMode::Linear;
  const auto source = Upload(DXGI_FORMAT_R32G32B32A32_FLOAT, picture.data(), W * 16, D3D11_BIND_SHADER_RESOURCE);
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
  return Read<float>(target.Get());
}

float Power(float value, float power) { return std::copysign(std::pow(std::abs(value), power), value); }

// NVIDIA's result for a frame, in the frame's encoding: its picture on the display is (frame ^ `power`) x `white`, taken by the
// device's own power: the sharpener's edge tests are steps, and another rounding of it falls on their other side here and there.
std::vector<float> Reference(const Picture& picture, float sharpness, float white, float power, bool sdr) {
  constexpr std::string_view SHOW = R"(cbuffer b : register(b0) { float white; float power; }
Texture2D<float4> frame : register(t0); RWTexture2D<float4> shown : register(u0);
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
  float4 colour = frame.Load(int3(id.xy, 0));
  if (power != 1.f) colour.rgb = sign(colour.rgb) * pow(abs(colour.rgb), power);
  shown[id.xy] = float4(colour.rgb * white, colour.a);
})";
  const auto source = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, picture.data(), W * 8, D3D11_BIND_SHADER_RESOURCE);
  const auto target = Upload(DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  const std::array<float, 4> values = {white, power, 0.f, 0.f};
  constexpr D3D11_BUFFER_DESC BUFFER = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = values.data()};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  if (FAILED(D3DCompile(SHOW.data(), SHOW.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr))) std::exit(2);
  device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  device->CreateBuffer(&BUFFER, &initial, &constants);
  device->CreateShaderResourceView(source.Get(), nullptr, &srv);
  device->CreateUnorderedAccessView(target.Get(), nullptr, &uav);
  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetShaderResources(0, 1, srv.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch(W / 8, H / 8, 1);
  context->ClearState();
  const std::vector<float> shown = Read<float>(target.Get());
  std::vector<float> result = Nvidia(shown, sharpness, sdr);
  for (size_t index = 0; index < result.size(); ++index) {
    if (index % 4 != 3) result[index] = Power((sdr ? std::clamp(result[index], 0.f, 1.f) : result[index]) / white, 1.f / power);
  }
  return result;
}

// The add-on's constants of a Rendering Mode (0 SDR, 3 PsychoV35) and output (1 scRGB, 2 SDR).
ShaderInjectData Look(float hdr, float encoding, float paper_nits, float ui_nits, float gamma_correction) {
  ShaderInjectData look = {};
  look.hdr = hdr;
  look.swap_chain_encoding = encoding;
  look.peak_white_nits = 1000.f;
  look.diffuse_white_nits = paper_nits;
  look.graphics_white_nits = ui_nits;
  look.gamma_correction = gamma_correction;
  for (float* const neutral : {&look.v35_exposure, &look.v35_highlights, &look.v35_shadows, &look.v35_contrast, &look.v35_highlight_contrast, &look.v35_shadow_contrast,
                               &look.v35_saturation, &look.v35_highlight_saturation, &look.v35_roll_off, &look.v35_gamut_compression}) {
    *neutral = 1.f;
  }
  return look;
}

// One full-screen pass of the add-on's (`code`) reading `input` at t0, into a texture of `format`.
ComPtr<ID3D11Texture2D> Draw(std::span<const uint8_t> code, ID3D11Texture2D* input, const ShaderInjectData& look, DXGI_FORMAT format) {
  const auto target = Upload(format, nullptr, 0, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  ComPtr<ID3D11RenderTargetView> view;
  device->CreateRenderTargetView(target.Get(), nullptr, &view);
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC INPUT = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> srv;
  device->CreateShaderResourceView(input, &INPUT, &srv);
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  if (FAILED(device->CreateVertexShader(__swap_chain_proxy_vertex_shader_dx11.data(), __swap_chain_proxy_vertex_shader_dx11.size(), nullptr, &vertex))
      || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel))) {
    std::exit(2);
  }
  // hdr_to_screen's b0 (g_screen_size, an identity inverse view-projection), b1 (its SDR brightness, gamma), b2 (no fog of war),
  // b3 (an identity colour matrix).
  std::array<std::array<float, 4 * 36>, 4> registers = {};
  const auto set = [&registers](size_t buffer, size_t row, const std::array<float, 4>& values) { std::ranges::copy(values, registers[buffer].begin() + static_cast<ptrdiff_t>(row * 4)); };
  set(0, 27, {float(W), float(H), 1.f / float(W), 1.f / float(H)});
  set(0, 29, {float(W), float(H), 1.f / float(W), 1.f / float(H)});
  set(1, 0, {1.f, 2.f, 0.5f, 0.f});
  for (size_t row = 0; row < 4; ++row) {
    std::array<float, 4> identity = {};
    identity[row] = 1.f;
    set(0, 21 + row, identity);
    set(3, 2 + row, identity);
  }
  context->ClearState();
  const auto constants = [](const void* data, UINT bytes, UINT slot) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = (bytes + 15) / 16 * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    std::vector<uint8_t> padded(desc.ByteWidth);
    std::memcpy(padded.data(), data, bytes);
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &initial, &buffer);
    context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  };
  for (UINT slot = 0; slot < registers.size(); ++slot) constants(registers[slot].data(), sizeof(registers[slot]), slot);
  constants(&look, sizeof(look), 13);
  constexpr D3D11_SAMPLER_DESC POINT = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&POINT, &sampler);
  for (UINT slot = 0; slot < 3; ++slot) context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
  constexpr D3D11_VIEWPORT FULL = {.Width = W, .Height = H, .MaxDepth = 1.f};
  context->RSSetViewports(1, &FULL);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(pixel.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, srv.GetAddressOf());
  context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return target;
}

// The largest distance of a colour channel in R16F steps at the reference's size, and how many channels are past one.
struct Distance {
  double steps = 0.;
  size_t past = 0;
  size_t changed = 0;  // channels the sharpening changed
};
double Steps(float value, float reference) {
  const float magnitude = std::max(std::abs(reference), 6.103515625e-5f);
  return std::abs(double{value} - reference) / std::exp2(std::floor(std::log2(magnitude)) - 10.);
}
Distance Compare(const Picture& ours, const std::vector<float>& reference, const Picture& before) {
  Distance distance;
  for (size_t index = 0; index < ours.size(); ++index) {
    if (index % 4 == 3) continue;
    const double steps = Steps(XMConvertHalfToFloat(ours[index]), reference[index]);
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
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  constexpr std::array<const wchar_t*, 4> FILES = {L"nis_sharpen", L"nis_sharpen_sdr", L"nis_sharpen_256", L"nis_sharpen_sdr_256"};
  std::array<ComPtr<ID3DBlob>, FILES.size()> code;
  for (size_t index = 0; index < code.size(); ++index) {
    ComPtr<ID3DBlob> errors;
    const std::wstring file = std::wstring(argv[1]) + L"\\" + FILES[index] + L".cs_5_0.hlsl";
    if (FAILED(D3DCompileFromFile(file.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code[index],
                                  &errors))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader");
      return 1;
    }
  }
  const auto bytes = [&code](size_t index) { return std::span(static_cast<const uint8_t*>(code[index]->GetBufferPointer()), code[index]->GetBufferSize()); };
  const nis::Shaders shaders = {.linear = bytes(0), .encoded = bytes(1)};
  const nis::Shaders other_makers = {.linear = bytes(2), .encoded = bytes(3)};
  // Edges in every direction, gradients and noise over 0 to 12.5 with a few wide colours (one channel below 0); as a frame at
  // gamma 2.2.
  Picture light(size_t{W} * H * 4);
  uint32_t random = 0x9E3779B9u;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      random = random * 1664525u + 1013904223u;
      const float noise = static_cast<float>(random >> 8) / 16777216.f;
      const float level = std::pow(static_cast<float>(x) / W, 3.f) * 10.f;
      const float edge = (((x / 24) + (y / 24)) % 2 != 0 || (x + 2 * y) % 61 < 3) ? 1.f : 0.35f;
      const float value = level * edge * ((y < H / 2) ? 1.f : 0.7f + 0.5f * noise);
      HALF* pixel = &light[(size_t{y} * W + x) * 4];
      pixel[0] = XMConvertFloatToHalf(value);
      pixel[1] = XMConvertFloatToHalf(value * (0.8f + 0.2f * edge));
      pixel[2] = XMConvertFloatToHalf((x % 97 == 5) ? -0.05f * value : value * 0.6f);
      pixel[3] = XMConvertFloatToHalf(static_cast<float>(y % 5) * 0.25f);
    }
  }
  Picture picture = light;
  for (size_t index = 0; index < picture.size(); ++index) {
    if (index % 4 != 3) picture[index] = XMConvertFloatToHalf(Power(XMConvertHalfToFloat(light[index]), 1.f / 2.2f));
  }
  auto& pass = nis::internal::state.pass;
  const auto sharpened = [&](const Picture& input, float sharpness, const ShaderInjectData& look, bool* ran,
                             UINT bind_flags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, const nis::Shaders* pair = nullptr) {
    const auto frame = Upload(DXGI_FORMAT_R16G16B16A16_TYPELESS, input.data(), W * 8, bind_flags);
    constexpr D3D11_RENDER_TARGET_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    ComPtr<ID3D11RenderTargetView> target;
    device->CreateRenderTargetView(frame.Get(), &VIEW, &target);
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);  // as at hdr_to_screen's draw
    *ran = nis::Sharpen(context.Get(), frame.Get(), sharpness, look, (pair != nullptr ? *pair : shaders));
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
  struct Frame {
    float nits;
    float gamma;
  };
  for (const auto& [nits, gamma] : {Frame{80.f, 2.2f}, Frame{203.f, 2.2f}, Frame{203.f, 2.f}}) {
    const float white = nits / 80.f;
    for (const float sharpness : {0.25f, 0.5f, 1.f}) {
      const Picture ours = sharpened(picture, sharpness, Look(3.f, 1.f, 100.f, nits, (gamma == 2.2f) ? 1.f : 0.f), &ran);
      const Distance distance = Compare(ours, Reference(picture, sharpness, white, gamma, false), picture);
      char text[200] = {};
      std::snprintf(text, sizeof(text), "%s UI at %.0f nits, gamma %.1f, sharpness %.2f: at most %.3f steps from NVIDIA's, %zu channels past one, %zu changed",
                    (white == 1.f) ? "N1" : "N2", nits, gamma, sharpness, distance.steps, distance.past, distance.changed);
      Check(ran && distance.past == 0 && distance.changed > picture.size() / 10, text);
      bool alpha = true;
      for (size_t index = 3; index < ours.size(); index += 4) alpha = alpha && ours[index] == picture[index];
      if (!alpha) Check(false, "N5 the alpha as it was");
      if (white == 1.f && sharpness == 0.5f) {
        const Distance control = Compare(ours, Reference(picture, sharpness, white, gamma, true), picture);
        Check(control.past != 0, "CONTROL: NVIDIA's SDR shader is " + std::to_string(control.past) + " channels past one step");
      }
    }
  }
  // N6 an SDR picture's frame: its light 0 to 1 at `paper` / `ui`, at the frame's gamma.
  struct SdrCase {
    const char* name;
    ShaderInjectData look;
    float paper_white;
    float gamma;
  };
  for (const SdrCase& sdr : {SdrCase{"Rendering Mode SDR, SDR output", Look(0.f, 2.f, 203.f, 100.f, 1.f), 1.f, 2.2f},
                             SdrCase{"Rendering Mode SDR, SDR output, gamma 2.0", Look(0.f, 2.f, 203.f, 100.f, 0.f), 1.f, 2.f},
                             SdrCase{"Rendering Mode SDR, HDR output", Look(0.f, 1.f, 203.f, 100.f, 1.f), 2.03f, 2.2f},
                             SdrCase{"PsychoV35, SDR output", Look(3.f, 2.f, 203.f, 100.f, 1.f), 1.f, 2.2f}}) {
    Picture encoded = light;
    for (size_t index = 0; index < encoded.size(); ++index) {
      if (index % 4 != 3) {
        encoded[index] = XMConvertFloatToHalf(std::pow(std::clamp(XMConvertHalfToFloat(light[index]) / 12.5f, 0.f, 1.f) * sdr.paper_white, 1.f / sdr.gamma));
      }
    }
    for (const float sharpness : {0.25f, 0.5f, 1.f}) {
      const Distance distance = Compare(sharpened(encoded, sharpness, sdr.look, &ran),
                                        Reference(encoded, sharpness, std::pow(sdr.paper_white, -1.f / 2.2f), sdr.gamma / 2.2f, true), encoded);
      char text[240] = {};
      std::snprintf(text, sizeof(text), "N6 %s, sharpness %.2f: at most %.3f steps from NVIDIA's, %zu channels past one, %zu changed", sdr.name, sharpness,
                    distance.steps, distance.past, distance.changed);
      Check(ran && distance.past == 0 && distance.changed > encoded.size() / 20, text);
    }
  }
  // N11. The pass keeps its shader while the size and the encoding stand: let go before each pair.
  for (size_t index = 0; index < code.size(); ++index) {
    ComPtr<ID3D11ShaderReflection> reflection;
    std::array<UINT, 3> group = {};
    if (SUCCEEDED(D3DReflect(code[index]->GetBufferPointer(), code[index]->GetBufferSize(), IID_PPV_ARGS(&reflection)))) reflection->GetThreadGroupSize(&group[0], &group[1], &group[2]);
    const UINT asked = (index < 2 ? 128u : 256u);
    Check(group == std::array<UINT, 3>{asked, 1, 1}, "N11 group size: " + std::to_string(group[0]) + " x " + std::to_string(group[1]) + " x " + std::to_string(group[2]) + ", asked " + std::to_string(asked));
  }
  for (const auto& [name, look] : {std::pair{"HDR", Look(3.f, 1.f, 100.f, 203.f, 1.f)}, std::pair{"SDR", Look(0.f, 2.f, 203.f, 100.f, 1.f)}}) {
    for (const float sharpness : {0.25f, 1.f}) {
      bool ran_other = false;
      nis::Release();
      const Picture nvidia = sharpened(picture, sharpness, look, &ran);
      nis::Release();
      const Picture other = sharpened(picture, sharpness, look, &ran_other, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, &other_makers);
      size_t differ = 0;
      for (size_t index = 0; index < other.size(); ++index) differ += (other[index] != nvidia[index]) ? 1 : 0;
      Check(ran && ran_other && differ == 0 && nvidia != picture, std::string("N11 ") + name + ", sharpness " + std::to_string(sharpness) + ": 256 threads a group, " + std::to_string(differ) + " channels other than with 128");
    }
  }
  nis::Release();
  // N7. A tone mapper's light, 1.0 the paper white.
  Picture toned = light;
  for (size_t index = 0; index < toned.size(); ++index) {
    if (index % 4 != 3) toned[index] = XMConvertFloatToHalf(std::max(XMConvertHalfToFloat(light[index]), 0.f) / 5.f);
  }
  struct Chain {
    const char* name;
    ShaderInjectData look;
    bool sdr;
    double bar;
  };
  for (const Chain& chain : {Chain{"PsychoV35, scRGB", Look(3.f, 1.f, 203.f, 100.f, 1.f), false, 4.}, Chain{"PsychoV35, scRGB, gamma 2.0", Look(3.f, 1.f, 203.f, 203.f, 0.f), false, 4.},
                             Chain{"Rendering Mode SDR, SDR output", Look(0.f, 2.f, 203.f, 100.f, 1.f), true, 2.},
                             Chain{"Rendering Mode SDR, SDR output, gamma 2.0", Look(0.f, 2.f, 203.f, 100.f, 0.f), true, 2.}}) {
    const auto shown = [&chain](ID3D11Texture2D* frame) { return Read<float>(Draw(__swap_chain_proxy_pixel_shader_dx11, frame, chain.look, DXGI_FORMAT_R32G32B32A32_FLOAT).Get()); };
    const auto on_screen = [&chain](ID3D11Texture2D* tone_mapped) { return Draw(__0x2C8169CA, tone_mapped, chain.look, DXGI_FORMAT_R16G16B16A16_FLOAT); };
    constexpr float SHARPNESS = 0.5f;
    constexpr UINT TONE_MAPPED = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    const auto tone_mapped = Upload(DXGI_FORMAT_R16G16B16A16_FLOAT, toned.data(), W * 8, TONE_MAPPED);
    const auto frame = on_screen(tone_mapped.Get());
    const std::vector<float> before = shown(frame.Get());
    const std::vector<float> reference = Nvidia(before, SHARPNESS, chain.sdr);
    ran = nis::Sharpen(context.Get(), frame.Get(), SHARPNESS, chain.look, shaders);
    const std::vector<float> ours = shown(frame.Get());
    // N10: alpha 0 behind the output pass and the sharpening: the game's HUD draws add their opacity to it (frame_generation.hpp HudLayer).
    const Picture sharpened_frame = Read<uint16_t>(frame.Get());
    bool no_alpha = true;
    for (size_t index = 3; index < sharpened_frame.size(); index += 4) no_alpha = no_alpha && sharpened_frame[index] == 0;
    Check(ran && no_alpha, "N10 the frame's alpha stays 0 behind the sharpening");
    nis::Sharpen(context.Get(), tone_mapped.Get(), SHARPNESS, chain.look, shaders);
    const std::vector<float> old_place = shown(on_screen(tone_mapped.Get()).Get());
    // The display's own limits (the swap chain shader's clamps) are not the sharpening's.
    const float top = chain.sdr ? 1.f : 1000.f / 80.f * 0.98f;
    size_t changed = 0;
    size_t past = 0;
    size_t old_past = 0;
    float brightest = 0.f;
    for (size_t index = 0; index < reference.size(); ++index) {
      brightest = std::max(brightest, before[index]);
      if (index % 4 == 3 || reference[index] < 0.f || reference[index] > top || std::abs(reference[index] - before[index]) <= 0.01f * before[index]) continue;
      ++changed;
      past += (Steps(ours[index], reference[index]) > chain.bar) ? 1 : 0;
      old_past += (Steps(old_place[index], reference[index]) > chain.bar) ? 1 : 0;
    }
    char text[300] = {};
    std::snprintf(text, sizeof(text), "N7 %s: %zu channels changed by over 1 %% (the picture up to %.2f): past %.0f steps %.4f %%, sharpened before hdr_to_screen %.1f %%",
                  chain.name, changed, brightest, chain.bar, 100. * double(past) / double(std::max<size_t>(changed, 1)), 100. * double(old_past) / double(std::max<size_t>(changed, 1)));
    Check(ran && changed > reference.size() / 50 && past * 1000 <= changed && old_past * 10 > changed, text);
  }
  const ShaderInjectData hdr = Look(3.f, 1.f, 203.f, 203.f, 1.f);
  Check(sharpened(picture, 0.f, hdr, &ran) == picture && !ran, "N3 sharpness 0: nothing runs, the same bytes");
  // N9: a frame no shader can read, as the 32-bit add-on's on an scRGB output (its swap chain's back buffer).
  {
    const Picture readable = sharpened(picture, 1.f, hdr, &ran);
    const Picture unreadable = sharpened(picture, 1.f, hdr, &ran, D3D11_BIND_RENDER_TARGET);
#if defined(_WIN64)
    Check(!ran && unreadable == picture, "N9 64-bit, a frame no shader can read: left as it was (none there)");
#else
    Check(ran && unreadable == readable && readable != picture, "N9 32-bit, a frame no shader can read: sharpened, the bytes of a readable one");
#endif
  }
  // N8.
  mock::Device ours_lost;
  ours_lost.native = device;
  mock::Device another;
  D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &another.native, nullptr, nullptr);
  sharpened(picture, 1.f, hdr, &ran);
  nis::OnDestroyDevice(&another);
  const bool kept = another.native && pass.output != nullptr && pass.device == device;
  nis::OnDestroyDevice(&ours_lost);
  Check(ran && kept && !pass.device && !pass.shader && !pass.constants && !pass.output && !pass.output_uav, "N8 the lost device's pass let go, not at another's end");
  sharpened(picture, 1.f, hdr, &ran);
  nis::Release();
  Check(ran && !pass.device && !pass.output, "N3 Release: nothing held");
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
  const Picture clean = sharpened(picture, 1.f, hdr, &ran);
  const Picture mended = sharpened(broken, 1.f, hdr, &ran);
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
  const Picture still = sharpened(flat, 1.f, hdr, &ran);
  int largest = 0;
  for (size_t index = 0; index < flat.size(); ++index) largest = std::max(largest, std::abs(int{still[index]} - int{flat[index]}));
  Check(ran && largest <= 1, "N5 a flat frame: at most " + std::to_string(largest) + " steps from itself");
  std::printf("NIS SHARPEN: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return failures;
}
