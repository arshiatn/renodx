// Divinity: Original Sin EE: the parts of the HDR tests that run the add-on's own C++ or the graphics card.
//   patch <the game's compiled shaders> <folder>: every effect and light shader of vfx_rows.hpp through vfx_patch::Patch, written to
//     <folder>\<hash>.cso (vfx.py reads them)
//   textures <list>: lines "<start level> <dds file>"; vfx_draws::IsFireTexture on the texture as the game makes it from that
//     level, then with one byte changed (must not be found)
//   card <compiled 0x30A1D40D> <cases> <results>: 64 x 64 draws; a case is b0 (28 floats), b10 (32), 4,096 colours of 4
// Exit code 0 when all went well.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <include/reshade.hpp>

#include "../tw_device.hpp"
#include "src/games/divinityoriginalsinenhanced/vfx_draws.hpp"

using Microsoft::WRL::ComPtr;

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static void WriteFile(const std::filesystem::path& path, std::span<const uint8_t> bytes) {
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

static int PatchAll(const std::filesystem::path& census, const std::filesystem::path& folder) {
  using namespace divinity::vfx_rows;
  int patched = 0;
  int failed = 0;
  for (const std::span<const uint32_t> shaders : {std::span<const uint32_t>(FIRE_SHADERS), std::span<const uint32_t>(GLOW_SHADERS),
                                                  std::span<const uint32_t>(SPELLS_SHADERS), std::span<const uint32_t>(SMOKE_SHADERS),
                                                  std::span<const uint32_t>(BLOOD_SHADERS), std::span<const uint32_t>(SKY_SHADERS),
                                                  std::span<const uint32_t>(MARKERS_SHADERS), std::span<const uint32_t>(PLAYER_LIGHT_SHADERS),
                                                  std::span<const uint32_t>(LOCAL_LIGHT_SHADERS)}) {
    for (const uint32_t hash : shaders) {
      const auto code = ReadFile(census / std::format("0x{:08X}.ps_5_0.cso", hash));
      const auto result = divinity::vfx_patch::Patch(code, hash);
      if (result.empty()) {
        std::printf("REFUSED %08X (%zu bytes)\n", hash, code.size());
        ++failed;
        continue;
      }
      WriteFile(folder / std::format("{:08X}.cso", hash), result);
      ++patched;
    }
  }
  std::printf("%d shaders patched, %d not\n", patched, failed);
  return failed == 0 ? 0 : 1;
}

static int FindTextures(const std::filesystem::path& list) {
  std::ifstream lines(list);
  int found = 0;
  int failed = 0;
  uint32_t level = 0;
  for (std::string path; (lines >> level) && std::getline(lines >> std::ws, path);) {
    auto file = ReadFile(path);
    uint32_t height = 0;
    uint32_t width = 0;
    std::memcpy(&height, file.data() + 12, 4);
    std::memcpy(&width, file.data() + 16, 4);
    const bool alpha = std::memcmp(file.data() + 84, "DXT5", 4) == 0;
    const uint32_t block = (alpha ? 16 : 8);
    const auto pitch = [&](uint32_t at) { return std::max((width >> at) + 3, 4u) / 4 * block; };
    size_t start = 128;
    for (uint32_t above = 0; above < level; ++above) start += size_t{pitch(above)} * (std::max((height >> above) + 3, 4u) / 4);
    const reshade::api::resource_desc desc(width >> level, height >> level, 1, 1, (alpha ? reshade::api::format::bc3_unorm : reshade::api::format::bc1_unorm),
                                           1, reshade::api::memory_heap::gpu_only, reshade::api::resource_usage::shader_resource);
    const reshade::api::subresource_data data = {.data = file.data() + start, .row_pitch = pitch(level)};
    const bool whole = divinity::vfx_draws::IsFireTexture(desc, &data);
    file[start + 100] ^= 1;
    const bool changed = divinity::vfx_draws::IsFireTexture(desc, &data);
    if (whole && !changed) {
      ++found;
    } else {
      std::printf("%s level %u: %s, one byte changed: %s\n", path.c_str(), level, (whole ? "found" : "NOT FOUND"), (changed ? "STILL FOUND" : "not found"));
      ++failed;
    }
  }
  std::printf("%d fire textures found, none with a changed byte; %d wrong\n", found, failed);
  return (failed == 0 && found != 0) ? 0 : 1;
}

static int DrawCases(const std::filesystem::path& shader_path, const std::filesystem::path& cases_path, const std::filesystem::path& results_path) {
  constexpr UINT SIZE = 64;
  constexpr size_t GRADE_BYTES = 28 * 4;
  constexpr size_t INJECTION_BYTES = 32 * 4;
  constexpr size_t PICTURE_BYTES = size_t{SIZE} * SIZE * 16;
  constexpr std::string_view VERTEX_SHADER =
      "float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3.f : -1.f, id == 1 ? 3.f : -1.f, 0.f, 1.f); }";  // clockwise: a front face
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 1;
  }
  const auto code = ReadFile(shader_path);
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  if (FAILED(D3DCompile(VERTEX_SHADER.data(), VERTEX_SHADER.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, nullptr))
      || FAILED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader))
      || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) {
    std::printf("no shaders\n");
    return 1;
  }
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = SIZE,
                                            .Height = SIZE,
                                            .MipLevels = 1,
                                            .ArraySize = 1,
                                            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                            .SampleDesc = {.Count = 1},
                                            .BindFlags = D3D11_BIND_RENDER_TARGET};
  auto read_desc = target_desc;
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  auto scene_desc = target_desc;
  scene_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> read;
  ComPtr<ID3D11RenderTargetView> target_view;
  if (FAILED(device->CreateTexture2D(&target_desc, nullptr, &target)) || FAILED(device->CreateTexture2D(&read_desc, nullptr, &read))
      || FAILED(device->CreateRenderTargetView(target.Get(), nullptr, &target_view))) {
    std::printf("no targets\n");
    return 1;
  }
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);

  const auto cases = ReadFile(cases_path);
  std::vector<uint8_t> results;
  for (size_t at = 0; at + GRADE_BYTES + INJECTION_BYTES + PICTURE_BYTES <= cases.size(); at += GRADE_BYTES + INJECTION_BYTES + PICTURE_BYTES) {
    const auto buffer = [&](size_t start, size_t bytes) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = cases.data() + start};
      ComPtr<ID3D11Buffer> created;
      device->CreateBuffer(&desc, &data, &created);
      return created;
    };
    const auto grade = buffer(at, GRADE_BYTES);
    const auto injection = buffer(at + GRADE_BYTES, INJECTION_BYTES);
    const D3D11_SUBRESOURCE_DATA picture = {.pSysMem = cases.data() + at + GRADE_BYTES + INJECTION_BYTES, .SysMemPitch = SIZE * 16};
    ComPtr<ID3D11Texture2D> scene;
    ComPtr<ID3D11ShaderResourceView> scene_view;
    device->CreateTexture2D(&scene_desc, &picture, &scene);
    device->CreateShaderResourceView(scene.Get(), nullptr, &scene_view);
    context->PSSetConstantBuffers(0, 1, grade.GetAddressOf());
    context->PSSetConstantBuffers(10, 1, injection.GetAddressOf());
    context->PSSetShaderResources(0, 1, scene_view.GetAddressOf());
    context->Draw(3, 0);
    context->CopyResource(read.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::printf("no picture back\n");
      return 1;
    }
    for (UINT row = 0; row < SIZE; ++row) {
      const auto* bytes = static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch;
      results.insert(results.end(), bytes, bytes + SIZE * 16);
    }
    context->Unmap(read.Get(), 0);
  }
  WriteFile(results_path, results);
  std::printf("%zu pictures drawn\n", results.size() / PICTURE_BYTES);
  return results.empty() ? 1 : 0;
}

int main(int argc, char** argv) {
  const std::string_view part = (argc > 1 ? argv[1] : "");
  if (part == "patch" && argc == 4) return PatchAll(argv[2], argv[3]);
  if (part == "textures" && argc == 3) return FindTextures(argv[2]);
  if (part == "card" && argc == 5) return DrawCases(argv[2], argv[3], argv[4]);
  std::printf("usage: patch <shaders> <folder> | textures <list> | card <shader> <cases> <results>\n");
  return 1;
}
