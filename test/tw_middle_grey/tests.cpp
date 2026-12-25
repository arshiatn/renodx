/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The scene's middle grey from the tone mapper's points (middle_grey.hpp) on the graphics card: which frame's points it
// gives, the formats they come in, when it says 0. run.ps1 also builds copies of the header with one fault each: those must
// fail.
#include <d3d11.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <string>
#include <vector>

#include <middle_grey.hpp>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

int failures = 0;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3D11Resource> Texture(DXGI_FORMAT format, const void* texel) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texel, .SysMemPitch = 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &data, &texture);
  return texture;
}
ComPtr<ID3D11Resource> Points(float black, float white) {
  const std::array<float, 2> texel = {black, white};
  return Texture(DXGI_FORMAT_R32G32_FLOAT, texel.data());
}
ComPtr<ID3D11Resource> Constants(float black, float white) {
  const std::array<float, 64> values = {black, white, 77.f, 78.f};
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &data, &buffer);
  return buffer;
}

// A frame each: the grey after every one, the card done with it before the next.
void Case(const std::string& what, const std::vector<ComPtr<ID3D11Resource>>& frames, const std::vector<float>& want) {
  twattila::middle_grey::Readback readback;
  std::string got;
  bool right = frames.size() == want.size();
  for (size_t frame = 0; frame < frames.size(); ++frame) {
    const float grey = readback.Update(context.Get(), frames[frame].Get());
    right = right && std::abs(grey - want[frame]) <= 1e-6f * std::abs(want[frame]);
    got += std::format(" {:.6g}", grey);
    ComPtr<ID3D11Query> done;
    const D3D11_QUERY_DESC query = {.Query = D3D11_QUERY_EVENT};
    device->CreateQuery(&query, &done);
    context->End(done.Get());
    context->Flush();
    for (int wait = 0; wait < 2000 && context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE; ++wait) Sleep(1);
  }
  if (!right) ++failures;
  std::printf("%s  %s:%s\n", right ? "ok  " : "FAIL", what.c_str(), got.c_str());
}

}  // namespace

int main() {
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("FAIL  no device\n");
    return 2;
  }
  Case("each frame the points of three frames before", {Points(0.f, 1.f), Points(0.5f, 2.5f), Points(0.f, 10.f), Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f)}, {0.f, 0.f, 0.f, 0.18f, 0.36f, 1.8f});
  const auto four = [](const ComPtr<ID3D11Resource>& points) { return std::vector<ComPtr<ID3D11Resource>>(4, points); };
  const std::array<float, 4> whole = {0.25f, 4.25f, 9.f, 9.f};
  const std::array<uint16_t, 4> half = {0x3400, 0x4440, 0x4900, 0x4900};  // the same numbers
  Case("four 32-bit channels", four(Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, whole.data())), {0.f, 0.f, 0.f, 0.72f});
  Case("four 16-bit channels", four(Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, half.data())), {0.f, 0.f, 0.f, 0.72f});
  Case("two 16-bit channels", four(Texture(DXGI_FORMAT_R16G16_FLOAT, half.data())), {0.f, 0.f, 0.f, 0.72f});
  Case("the constant tone mapper's buffer", four(Constants(0.25f, 4.25f)), {0.f, 0.f, 0.f, 0.72f});
  Case("a format without points: 0", four(Texture(DXGI_FORMAT_R8G8B8A8_UNORM, half.data())), {0.f, 0.f, 0.f, 0.f});
  Case("no light: white below black, equal, not a number, endless", {Points(2.f, 1.f), Points(1.f, 1.f), Points(0.f, NAN), Points(0.f, INFINITY), Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f)},
       {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.18f});
  Case("a known grey, then no light: 0", {Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), Points(2.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f)}, {0.f, 0.f, 0.f, 0.18f, 0.18f, 0.18f, 0.f});
  Case("points known, then none, then again", {Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), nullptr, Points(0.f, 2.f), Points(0.f, 2.f), Points(0.f, 2.f), Points(0.f, 2.f)},
       {0.f, 0.f, 0.f, 0.18f, 0.f, 0.f, 0.f, 0.f, 0.36f});
  Case("the texture's tone mapper, then the constant one", {Points(0.f, 1.f), Points(0.f, 1.f), Points(0.f, 1.f), Constants(0.f, 2.f), Constants(0.f, 2.f), Constants(0.f, 2.f), Constants(0.f, 2.f)},
       {0.f, 0.f, 0.f, 0.18f, 0.18f, 0.18f, 0.36f});
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
