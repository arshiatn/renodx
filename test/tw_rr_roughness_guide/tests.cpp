// Ray Reconstruction's roughness guide of the traced mirrors (R-2382, C6-36; [NV: DLSS-RR Integration Guide 3.4.4, the
// surface's linear roughness]): the real aa_rr_guides.cs_5_0.hlsl on WARP over every gloss, against its form before
// (TW_RR_MIRRORS_AT_ZERO), and the helper's decode of both guides (rr_specular.hlsli ReflectRoughnessOf). Bars (12-21):
// G1 only opaque pixels with a G-buffer roughness < MIRROR_ROUGHNESS differ, in the roughness and specular albedo alone; the
//    normals, the diffuse albedo, water and the sky are byte-equal.
// G2 there the guide is the surface's linear roughness within 1.5 / 255: 0.08 / gloss, under Squared Lobe the roughness.
// G3 the helper reads the same surface from both guides: the same pixels mirrors, the same roughness and alpha elsewhere.
// CONTROL: sqrt(ReflectAlphaOf) written for the mirrors as it is: G3 must fail (a mirror read as a lobe).
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "../no_dialogs.hpp"
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 4096;
constexpr UINT ROWS = 4;  // the 8-bit glosses, a fine ramp, water, the sky
constexpr float MIRROR_ROUGHNESS = 0.05f;
int failures = 0;

void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3D11ComputeShader> Compile(const std::wstring& path, const char* define) {
  const std::array<D3D_SHADER_MACRO, 2> macros = {{{define, "1"}, {}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompileFromFile(path.c_str(), (define != nullptr) ? macros.data() : nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no shader");
    std::exit(1);
  }
  ComPtr<ID3D11ComputeShader> shader;
  device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  return shader;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Texture Make(DXGI_FORMAT format, const void* data, UINT pitch) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = ROWS, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .BindFlags = static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | ((data == nullptr) ? D3D11_BIND_UNORDERED_ACCESS : 0))};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, &made.texture);
  device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  if (data == nullptr) device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
  return made;
}

template <typename T>
std::vector<T> Read(const Texture& source) {
  D3D11_TEXTURE2D_DESC desc = {};
  source.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), source.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<T> values(size_t{WIDTH} * ROWS);
  for (UINT row = 0; row < ROWS; ++row) {
    std::copy_n(reinterpret_cast<const T*>(static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch), WIDTH, values.data() + size_t{row} * WIDTH);
  }
  context->Unmap(staging.Get(), 0);
  return values;
}

struct Guides {
  std::vector<uint32_t> diffuse;
  std::vector<uint32_t> specular;
  std::vector<uint64_t> normals;
  std::vector<uint8_t> roughness;
  std::vector<std::array<float, 2>> decoded;  // the helper's roughness and alpha
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 3) return 2;
  const std::wstring sources = std::wstring(argv[1]) + L"\\";
  const std::wstring tests = std::wstring(argv[2]) + L"\\";
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  std::vector<std::array<float, 4>> normal(size_t{WIDTH} * ROWS, {0.6f, 0.9f, 0.7f, 0.f});
  std::vector<std::array<float, 4>> colour(normal.size(), {0.5f, 0.6f, 0.7f, 0.3f});
  std::vector<std::array<float, 4>> material(normal.size(), {1.f, 0.9f, 0.8f, 0.f});
  for (UINT x = 0; x < WIDTH; ++x) {
    const float coarse = static_cast<float>(x & 255u) / 255.f;
    normal[x][3] = coarse;
    normal[WIDTH + x][3] = static_cast<float>(x) / static_cast<float>(WIDTH - 1);
    normal[size_t{2} * WIDTH + x][3] = coarse;
    material[size_t{2} * WIDTH + x][3] = 4.f / 255.f;
    normal[size_t{3} * WIDTH + x] = {0.f, 0.f, 0.f, coarse};
  }
  const Texture inputs[] = {Make(DXGI_FORMAT_R32G32B32A32_FLOAT, normal.data(), WIDTH * 16), Make(DXGI_FORMAT_R32G32B32A32_FLOAT, colour.data(), WIDTH * 16),
                            Make(DXGI_FORMAT_R32G32B32A32_FLOAT, material.data(), WIDTH * 16)};
  const auto written = Compile(sources + L"aa_rr_guides.cs_5_0.hlsl", nullptr);
  const auto before = Compile(sources + L"aa_rr_guides.cs_5_0.hlsl", "TW_RR_MIRRORS_AT_ZERO");
  const auto decode = Compile(tests + L"decode.hlsl", nullptr);
  const auto plain = Compile(tests + L"decode.hlsl", "CONTROL_PLAIN");
  struct Camera {  // GuidesCamera
    float inverse_view_projection[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float position[3] = {0.f, 5.f, -5.f};
    float pad = 0.f;
    float inverse_render_size[2] = {1.f / WIDTH, 1.f / ROWS};
    float water_roughness = 0.f;
    uint32_t squared_lobe = 0;
    uint32_t water_guide = 0;
    float water_fade_motion = 0.f;
    uint32_t water_census = 0;
    uint32_t pad1 = 0;
  };
  for (const uint32_t squared : {0u, 1u}) {
    const Camera camera = {.squared_lobe = squared};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(Camera), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = &camera};
    ComPtr<ID3D11Buffer> constants;
    device->CreateBuffer(&desc, &initial, &constants);
    const auto run = [&](ID3D11ComputeShader* shader, std::array<ID3D11ShaderResourceView*, 3> srvs, std::array<ID3D11UnorderedAccessView*, 4> uavs) {
      context->ClearState();
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->CSSetShaderResources(0, 3, srvs.data());
      context->CSSetUnorderedAccessViews(0, 4, uavs.data(), nullptr);
      context->CSSetShader(shader, nullptr, 0);
      context->Dispatch((WIDTH + 7) / 8, (ROWS + 7) / 8, 1);
    };
    const auto guides = [&](ID3D11ComputeShader* shader) {
      const Texture outputs[] = {Make(DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0), Make(DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0),
                                 Make(DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 0), Make(DXGI_FORMAT_R8_UNORM, nullptr, 0)};
      const Texture decoded = Make(DXGI_FORMAT_R32G32_FLOAT, nullptr, 0);
      run(shader, {inputs[0].srv.Get(), inputs[1].srv.Get(), inputs[2].srv.Get()},
          {outputs[0].uav.Get(), outputs[1].uav.Get(), outputs[2].uav.Get(), outputs[3].uav.Get()});
      run(decode.Get(), {outputs[3].srv.Get()}, {decoded.uav.Get()});
      return Guides{Read<uint32_t>(outputs[0]), Read<uint32_t>(outputs[1]), Read<uint64_t>(outputs[2]), Read<uint8_t>(outputs[3]),
                    Read<std::array<float, 2>>(decoded)};
    };
    const Guides now = guides(written.Get());
    const Guides then = guides(before.Get());
    size_t mirrors = 0;
    size_t elsewhere = 0;
    size_t misread = 0;
    float largest = 0.f;
    int least = 255;
    int most = 0;
    for (size_t index = 0; index < now.roughness.size(); ++index) {
      const float roughness = std::clamp(1.f - normal[index][3], 0.f, 1.f);
      const bool mirror = index < size_t{2} * WIDTH && roughness < MIRROR_ROUGHNESS;
      if (now.diffuse[index] != then.diffuse[index] || now.normals[index] != then.normals[index]
          || (!mirror && (now.roughness[index] != then.roughness[index] || now.specular[index] != then.specular[index]))) {
        ++elsewhere;
      }
      if (now.decoded[index] != then.decoded[index]
          && !(now.decoded[index][0] < MIRROR_ROUGHNESS && then.decoded[index][0] < MIRROR_ROUGHNESS && now.decoded[index][1] == then.decoded[index][1])) {
        ++misread;
      }
      if (!mirror) continue;
      ++mirrors;
      largest = std::max(largest, std::abs(now.roughness[index] / 255.f - ((squared != 0) ? roughness : 0.08f / normal[index][3])));
      least = std::min<int>(least, now.roughness[index]);
      most = std::max<int>(most, now.roughness[index]);
    }
    const std::string lobe = (squared != 0) ? "Squared Lobe" : "the default lobe";
    std::printf("  %s: %zu mirror pixels, their guide %d to %d / 255 (0 before), at most %.2f / 255 from the linear roughness\n", lobe.c_str(), mirrors,
                least, most, largest * 255.f);
    Check(mirrors != 0 && elsewhere == 0, "G1 " + lobe + ": every other pixel byte-equal (" + std::to_string(elsewhere) + " not)");
    Check(largest * 255.f <= 1.5f, "G2 " + lobe + ": the mirrors' guide is their linear roughness");
    Check(misread == 0, "G3 " + lobe + ": the helper reads the same surfaces (" + std::to_string(misread) + " not)");
    // CONTROL: the mirrors' sqrt(ReflectAlphaOf) as it is, through the same 8 bits and decode.
    const Texture guide = Make(DXGI_FORMAT_R8_UNORM, nullptr, 0);
    const Texture decoded = Make(DXGI_FORMAT_R32G32_FLOAT, nullptr, 0);
    run(plain.Get(), {inputs[0].srv.Get()}, {nullptr, guide.uav.Get()});
    run(decode.Get(), {guide.srv.Get()}, {decoded.uav.Get()});
    const auto values = Read<std::array<float, 2>>(decoded);
    size_t lost = 0;
    for (size_t index = 0; index < size_t{2} * WIDTH; ++index) {
      if (1.f - normal[index][3] < MIRROR_ROUGHNESS && !(values[index][0] < MIRROR_ROUGHNESS)) ++lost;
    }
    Check(lost != 0, "CONTROL " + lobe + ": without the reserved value " + std::to_string(lost) + " mirrors are read as lobes");
  }
  std::printf("RR ROUGHNESS GUIDE: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return failures;
}
