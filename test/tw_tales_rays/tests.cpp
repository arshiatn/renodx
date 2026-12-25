/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Tales of Arise's rays inside the game (talesofarise_dlss/rt_shadows.hpp) on the card: the real Capture, Trace and TraceLighting.
// Bars (written before any run) and their planted faults (test_fault, shaders.py):
//   R1  Reflections, one ray a pixel, roughness .5: a floor before a wall, last frame's picture one colour everywhere. Whatever a ray meets
//       has that colour, so the reflection's light is that colour in every pixel whose share is above .02, to 1 % (a half keeps 1/1024;
//       twelve frames' average stops within 6 half steps of its goal), however few of its rays meet the wall. At least 1,000 pixels
//       with a share between .05 and .95. After 200 frames, and in the first frame of a new average (the filter alone). On the three
//       routes: DXR 1.1, micromaps, micromaps and reordering. Faults: the old average (1), the old filter (2); the shares stay (within .002).
//   R2  Card memory full while an alpha-tested mesh is built: its BLAS (first), its micromap array (second) refused once. No buffer the frame's
//       list names is gone before the list is given to the card; the ones without a mesh go within 7 frames (2, then 1); the mesh is
//       in the scene the frame after. Faults: freed at once (3, 4): the list is then never given to the card.
//   R3  An opacity mask unseen for 3,600 frames stays, with its mesh; a frame later both are gone and the game's texture has no
//       reference of ours left; drawn again it comes back; drawn now and then it stays. Faults: never let go (5), gone after 300 frames (6).
//   R4  The frame trace beside a folder that can't be made (a file has its name): no exception, the shader's slots told. Fault: the old call (7).
// tales_rays.exe <the folder of D3D12Core.dll>
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "test/tw_device.hpp"

#include "history_fault.h"

#include "filter_fault.h"

using Microsoft::WRL::ComPtr;

inline int test_fault = 0;
inline const reshade::api::shader_desc* test_shader = nullptr;

// rt_shadows.hpp's D3D12 buffers of one frame: one refused; a new mesh's micromap array and its indices watched, how many are gone.
namespace test_buffers {

constexpr uint64_t INDEX_BYTES = 160;  // of the leaves' triangles: no other buffer has this size

enum class Kind { NONE,
                  BLAS,
                  MICROMAP_ARRAY };
inline Kind refuse = Kind::NONE;
inline bool watching = false;
inline uint32_t refused = 0;
inline uint32_t gone = 0;
inline uint32_t gone_at_submission = 0;

inline bool Refuse(D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
  if (refuse == Kind::NONE || state != D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE) return false;
  const bool array = (flags & D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE) != 0;
  if (array != (refuse == Kind::MICROMAP_ARRAY)) return false;
  refuse = Kind::NONE;
  ++refused;
  return true;
}

// Lives as long as the buffer it is given to.
struct Mark final : IUnknown {
  ULONG references = 1;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (id != __uuidof(IUnknown)) return E_NOINTERFACE;
    AddRef();
    *object = this;
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references;
    if (left == 0) {
      ++gone;
      delete this;
    }
    return left;
  }
};

inline void Watch(ID3D12Resource* buffer, uint64_t bytes, D3D12_RESOURCE_FLAGS flags) {
  if (!watching || (bytes != INDEX_BYTES && (flags & D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE) == 0)) return;
  constexpr GUID MARK = {0x5b0f3c5e, 0x7d1a, 0x4c55, {0x9a, 0x51, 0x2e, 0x6d, 0x11, 0x84, 0x0c, 0x73}};
  auto* mark = new Mark;
  if (FAILED(buffer->SetPrivateDataInterface(MARK, mark))) std::exit(2);
  mark->Release();
}

inline bool Submit() {
  if (watching) gone_at_submission = gone;
  return !watching || gone == 0;
}

}  // namespace test_buffers

#include "src/games/talesofarise_dlss/rt_shadows.hpp"

#include "src/games/talesofarise_dlss/frame_trace.hpp"

namespace rays = talesofarise::rt_shadows;

extern "C" __declspec(dllexport) const char* const NAME = "Tales rays test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
}

namespace {

#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP FAILED line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

constexpr UINT SIZE = 256;
constexpr float CAMERA_HEIGHT = 150.f;
constexpr float WALL_AT = 600.f;
constexpr float NEAR_PLANE = 10.f;
constexpr std::array<float, 3> LIGHT = {2.f, 1.f, 0.5f};
constexpr uint32_t OPAQUE_SHADER = 0xC81C5E1F;  // DEPTH_SHADERS: static meshes, the View at b0
constexpr uint32_t MASKED_VERTEX = 0x5EAF0001;  // no shader of the game's: found by its View's size
constexpr uint32_t MASKED_PIXEL = 0x07F803CB;   // MASKED_SHADERS: t0's alpha at TEXCOORD0, no factors
constexpr UINT LEAVES = 120;                    // vertices
static_assert(LEAVES / 3 * 4 == test_buffers::INDEX_BYTES);
constexpr size_t ALL_SLICES = rays::internal::ATLAS_SLICES;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), nullptr)));
  return code;
}

ComPtr<ID3D11Texture2D> Picture(DXGI_FORMAT format, UINT size, UINT bind_flags, const void* data, UINT pitch) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind_flags};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> made;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made.GetAddressOf())));
  return made;
}

ComPtr<ID3D11ShaderResourceView> One(const std::array<float, 4>& value) {
  const std::vector<std::array<float, 4>> texels(SIZE * SIZE, value);
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(Picture(DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE, D3D11_BIND_SHADER_RESOURCE, texels.data(), SIZE * 16).Get(), nullptr, view.GetAddressOf())));
  return view;
}

struct Scene {
  ComPtr<ID3D11Buffer> view;
  ComPtr<ID3D11Buffer> shadow;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11VertexShader> wall;
  ComPtr<ID3D11VertexShader> leaves;
  ComPtr<ID3D11PixelShader> leaves_pixel;
  std::vector<uint8_t> wall_code;
  std::vector<uint8_t> leaves_code;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> gbuffer;
  ComPtr<ID3D11Texture2D> color;
};

// The camera 1.5 m over a floor (z 0), looking along y at a wall 6 m away.
Scene MakeScene() {
  Scene scene;
  std::vector<std::array<float, 4>> view(163);
  view[0] = {1.f, 0.f, 0.f, 0.f};  // TranslatedWorldToClip
  view[1] = {0.f, 0.f, 0.f, 1.f};
  view[2] = {0.f, 1.f, 0.f, 0.f};
  view[3] = {0.f, 0.f, NEAR_PLANE, 0.f};
  for (size_t row = 0; row < 4; ++row) view[36 + row][row] = 1.f;  // the draws' own positions are translated world already
  view[44] = {1.f, 0.f, 0.f, 0.f};                                 // ScreenToWorld
  view[45] = {0.f, 0.f, 1.f, 0.f};
  view[46] = {0.f, 1.f, 0.f, 0.f};
  view[47] = {0.f, 0.f, CAMERA_HEIGHT, 0.f};
  view[57] = {0.f, 0.f, 1.f / NEAR_PLANE, 0.f};
  view[58] = {0.5f, -0.5f, 0.5f, 0.5f};
  view[62] = {0.f, 0.f, -CAMERA_HEIGHT, 0.f};
  view[122] = {SIZE, SIZE, 1.f / SIZE, 1.f / SIZE};
  view[123] = view[122];
  const auto constants = [](const std::vector<std::array<float, 4>>& rows) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size() * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = rows.data()};
    ComPtr<ID3D11Buffer> made;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, made.GetAddressOf())));
    return made;
  };
  scene.view = constants(view);
  scene.shadow = constants(std::vector<std::array<float, 4>>(32));  // no sun

  // The wall's depth reaches past its triangles on every side: whatever a ray meets, last frame saw.
  std::vector<float> depth(SIZE * SIZE);
  std::vector<std::array<float, 4>> normals(SIZE * SIZE);
  for (UINT y = 0; y < SIZE; ++y) {
    for (UINT x = 0; x < SIZE; ++x) {
      const float across = ((x + 0.5f) / SIZE * 2.f) - 1.f;
      const float up = 1.f - ((y + 0.5f) / SIZE * 2.f);
      const float height = CAMERA_HEIGHT + (WALL_AT * up);
      const float floor_at = (up < 0.f) ? CAMERA_HEIGHT / -up : 1.0e6f;
      const bool wall = std::abs(WALL_AT * across) <= 230.f && height >= 0.f && height <= CAMERA_HEIGHT;
      const float at = wall ? WALL_AT : floor_at;
      depth[(y * SIZE) + x] = (at < 5000.f) ? NEAR_PLANE / at : 0.f;
      normals[(y * SIZE) + x] = wall ? std::array{0.5f, 0.f, 0.5f, 0.f} : std::array{0.5f, 0.5f, 1.f, 1.f};
    }
  }
  scene.depth = Picture(DXGI_FORMAT_R32_TYPELESS, SIZE, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, nullptr, 0);
  context->CopyResource(scene.depth.Get(), Picture(DXGI_FORMAT_R32_TYPELESS, SIZE, D3D11_BIND_SHADER_RESOURCE, depth.data(), SIZE * 4).Get());
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC read_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(scene.depth.Get(), &target_desc, scene.depth_target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(scene.depth.Get(), &read_desc, scene.depth_view.GetAddressOf())));
  const auto normal_texture = Picture(DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE, D3D11_BIND_SHADER_RESOURCE, normals.data(), SIZE * 16);
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(normal_texture.Get(), nullptr, scene.gbuffer[0].GetAddressOf())));
  scene.gbuffer[1] = One({0.f, 0.5f, 0.5f, 0.f});
  scene.gbuffer[2] = One({0.5f, 0.5f, 0.5f, 0.f});
  const std::vector<std::array<float, 4>> lit(SIZE * SIZE, {LIGHT[0], LIGHT[1], LIGHT[2], 1.f});
  scene.color = Picture(DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE, D3D11_BIND_SHADER_RESOURCE, lit.data(), SIZE * 16);

  const auto wall = Compile(
      "float4 main(uint id : SV_VertexID) : SV_Position {\n"
      "  const float2 corner = float2(id == 1 || id == 2 || id == 4, id == 2 || id == 4 || id == 5);\n"
      "  return float4(corner.x * 400.f - 200.f, 600.f, corner.y * 110.f + 10.f - 150.f, 1.f);\n"
      "}\n",
      "vs_5_0");
  const auto leaves = Compile(
      "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {\n"
      "  uv = float2(id % 3 == 1, id % 3 == 2);\n"
      "  position = float4((id / 3) * 10.f + uv.x * 9.f - 200.f, 600.f, uv.y * 9.f - 100.f, 1.f);\n"
      "}\n",
      "vs_5_0");
  const auto leaves_pixel = Compile("void main() {}\n", "ps_5_0");
  const auto bytes = [](const ComPtr<ID3DBlob>& code) {
    const auto* first = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(first, first + code->GetBufferSize());
  };
  scene.wall_code = bytes(wall);
  scene.leaves_code = bytes(leaves);
  REQUIRE(SUCCEEDED(device->CreateVertexShader(scene.wall_code.data(), scene.wall_code.size(), nullptr, scene.wall.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(scene.leaves_code.data(), scene.leaves_code.size(), nullptr, scene.leaves.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(leaves_pixel->GetBufferPointer(), leaves_pixel->GetBufferSize(), nullptr, scene.leaves_pixel.GetAddressOf())));
  return scene;
}

// A quarter of the mask's texels are solid, in blocks: micro-triangles of all three kinds.
ComPtr<ID3D11ShaderResourceView> Mask() {
  constexpr UINT MASK_SIZE = 64;
  std::vector<uint32_t> texels(MASK_SIZE * MASK_SIZE);
  for (UINT at = 0; at < texels.size(); ++at) texels[at] = (((at / 8) & 1) != 0 && ((at / MASK_SIZE / 8) & 1) != 0) ? 0xFFFFFFFFu : 0x00FFFFFFu;
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(Picture(DXGI_FORMAT_R8G8B8A8_UNORM, MASK_SIZE, D3D11_BIND_SHADER_RESOURCE, texels.data(), MASK_SIZE * 4).Get(), nullptr, view.GetAddressOf())));
  return view;
}

// One frame up to the sun shadow mask: the wall's or the leaves' draw (`mask`), the trace.
void DrawAndTrace(const Scene& scene, bool wall, ID3D11ShaderResourceView* mask) {
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetConstantBuffers(0, 1, scene.view.GetAddressOf());
  context->OMSetRenderTargets(0, nullptr, scene.depth_target.Get());
  if (wall) {
    context->VSSetShader(scene.wall.Get(), nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    rays::Capture(context.Get(), OPAQUE_SHADER, 0, std::array<uint32_t, 5>{6, 1, 0, 0, 0}, 6, [&] { return std::optional(scene.wall_code); }, [&] { context->Draw(6, 0); });
  }
  if (mask != nullptr) {
    context->VSSetShader(scene.leaves.Get(), nullptr, 0);
    context->PSSetShader(scene.leaves_pixel.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, &mask);
    rays::Capture(context.Get(), MASKED_VERTEX, MASKED_PIXEL, std::array<uint32_t, 5>{LEAVES, 1, 0, 0, 0}, LEAVES, [&] { return std::optional(scene.leaves_code); }, [&] { context->Draw(LEAVES, 0); });
    ID3D11ShaderResourceView* none = nullptr;
    context->PSSetShaderResources(0, 1, &none);
  }
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->CSSetShaderResources(0, 1, scene.depth_view.GetAddressOf());
  std::array<ID3D11Buffer*, 2> buffers = {scene.shadow.Get(), scene.view.Get()};
  context->CSSetConstantBuffers(0, 2, buffers.data());
  if (!rays::Trace(context.Get())) {
    std::printf("SETUP FAILED: no trace in frame %llu: %s\n", rays::internal::state.frame, rays::internal::state.status.c_str());
    std::exit(2);
  }
  ID3D11ShaderResourceView* none = nullptr;
  context->CSSetShaderResources(0, 1, &none);
  rays::Unbind(context.Get());
}

std::vector<std::array<float, 4>> Read(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> source;
  view->GetResource(source.GetAddressOf());
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> copy;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf())));
  context->CopyResource(copy.Get(), source.Get());
  REQUIRE(SUCCEEDED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<std::array<float, 4>> texels(SIZE * SIZE);
  for (UINT y = 0; y < SIZE; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
    for (UINT value = 0; value < SIZE * 4; ++value) {
      const uint32_t half = row[value];
      const float magnitude = ((half >> 10) & 31u) == 0 ? std::ldexp(static_cast<float>(half & 1023u), -24)
                                                         : std::ldexp(static_cast<float>((half & 1023u) | 1024u), static_cast<int>((half >> 10) & 31u) - 25);
      texels[(size_t{y} * SIZE) + (value / 4)][value % 4] = ((half & 0x8000u) != 0) ? -magnitude : magnitude;
    }
  }
  context->Unmap(copy.Get(), 0);
  return texels;
}

struct Reflected {
  uint32_t judged = 0;   // pixels with a share above .02
  uint32_t partial = 0;  // of .05 to .95
  float worst = 0.f;     // of the judged: how far their light is from the wall's
  double light = 0.;     // what the lighting pass adds, of what it should
  std::vector<float> shares;

  [[nodiscard]] bool Right() const { return partial >= 1000 && worst <= 0.01f; }
};

Reflected Judge(const std::vector<std::array<float, 4>>& reflection) {
  Reflected result;
  double added = 0.;
  double wanted = 0.;
  for (const auto& texel : reflection) {
    const float share = texel[3];
    result.shares.push_back(share);
    added += double{share} * texel[1];
    wanted += double{share} * LIGHT[1];
    if (!(share > 0.02f)) continue;
    ++result.judged;
    result.partial += (share > 0.05f && share < 0.95f) ? 1 : 0;
    for (size_t channel = 0; channel < 3; ++channel) result.worst = std::max(result.worst, std::abs((texel[channel] / LIGHT[channel]) - 1.f));
  }
  result.light = (wanted > 0.) ? added / wanted : 0.;
  return result;
}

bool SameShares(const Reflected& a, const Reflected& b) {
  return std::ranges::equal(a.shares, b.shares, [](float one, float other) { return std::abs(one - other) <= 0.002f; });
}

enum class Route { DXR11,
                   MICROMAPS,
                   REORDERED };

// After 200 frames, and the first frame of a new average.
std::array<Reflected, 2> Reflect(const Scene& scene, Route route, int fault) {
  test_fault = fault;
  SetEnvironmentVariableW(L"RENODX_TW_NO_DXR12", (route == Route::DXR11) ? L"1" : nullptr);
  rays::enabled = false;
  rays::reflections = true;
  rays::path_reorder = route == Route::REORDERED;
  // The rays' random numbers follow the frame's number, which Release keeps: every run starts at the same one, so a fault's shares are
  // the plain run's. Not 0: "the frame after none" (UINT64_MAX) is 0.
  rays::internal::state.frame = 1;
  std::array<Reflected, 2> results;
  for (UINT frame = 0; frame <= 202; ++frame) {
    DrawAndTrace(scene, true, nullptr);
    if (frame != 201) {
      const auto light = rays::TraceLighting(context.Get(), {scene.gbuffer[0].Get(), scene.gbuffer[1].Get(), scene.gbuffer[2].Get()});
      REQUIRE(light.reflection);
      if (frame >= 200) results[(frame == 200) ? 0 : 1] = Judge(Read(light.reflection.Get()));
    }
    rays::CaptureSceneColor(context.Get(), scene.color.Get());
    rays::OnPresent(context.Get());
  }
  REQUIRE(rays::internal::state.gpu.dxr12 == (route != Route::DXR11));
  REQUIRE(rays::internal::state.gpu.meshes.size() == 1);
  rays::Release();
  rays::reflections = false;
  return results;
}

struct Refused {
  uint32_t at_submission = 0;
  uint32_t later = 0;
  size_t meshes = 0;
  bool micromaps = false;
};

Refused RefuseOne(const Scene& scene, test_buffers::Kind kind, int fault) {
  test_fault = fault;
  rays::enabled = true;
  rays::sun_softness = 0.f;
  const auto mask = Mask();
  auto& gpu = rays::internal::state.gpu;
  // The wall is in the scene and compacted before: the refused buffer is the leaves'.
  for (int frame = 0; frame < 8; ++frame) {
    DrawAndTrace(scene, true, nullptr);
    rays::OnPresent(context.Get());
  }
  REQUIRE(gpu.meshes.size() == 1);
  test_buffers::refused = 0;
  test_buffers::gone = 0;
  test_buffers::refuse = kind;
  test_buffers::watching = true;
  DrawAndTrace(scene, true, mask.Get());
  test_buffers::watching = false;
  REQUIRE(gpu.dxr12 && test_buffers::refused == 1);
  Refused result = {.at_submission = test_buffers::gone_at_submission};
  if (result.at_submission == 0) {
    for (int frame = 0; frame < 7; ++frame) {
      rays::OnPresent(context.Get());
      DrawAndTrace(scene, true, mask.Get());
      if (frame == 0) result.meshes = gpu.meshes.size();
    }
    result.later = test_buffers::gone;
    result.micromaps = std::ranges::any_of(gpu.meshes, [](const auto& mesh) { return static_cast<bool>(mesh.second.micromaps); });
  }
  rays::Release();
  rays::enabled = false;
  return result;
}

struct Slices {
  size_t meshes = 0;
  size_t slices = 0;
  size_t free = 0;
  ULONG references = 0;  // of the game's texture

  bool operator==(const Slices&) const = default;
};

// Drawn; 3,600 frames unseen; 3,601; drawn again; drawn after 3,000 and 6,000 more.
std::array<Slices, 5> KeepMasks(const Scene& scene, int fault) {
  test_fault = fault;
  rays::enabled = true;
  rays::sun_softness = 0.f;
  const auto mask = Mask();
  ComPtr<ID3D11Resource> texture;
  mask->GetResource(texture.GetAddressOf());
  texture->AddRef();
  const ULONG before = texture->Release();
  auto& state = rays::internal::state;
  const auto now = [&] {
    texture->AddRef();
    const ULONG references = texture->Release();
    return Slices{.meshes = state.gpu.meshes.size(), .slices = state.gpu.atlas_slices.size(), .free = state.gpu.free_slices.size(), .references = references - before};
  };
  const auto frame = [&](bool drawn) {
    DrawAndTrace(scene, false, drawn ? mask.Get() : nullptr);
    const Slices result = now();
    rays::OnPresent(context.Get());
    return result;
  };
  std::array<Slices, 5> results;
  for (int start = 0; start < 6; ++start) results[0] = frame(true);
  // OnPresent counted one on: 3,600 after the last draw.
  state.frame += rays::internal::RELEASE_FRAMES - 1;
  results[1] = frame(false);
  results[2] = frame(false);
  results[3] = frame(true);
  for (int later = 0; later < 2; ++later) {
    state.frame += 3000;
    results[4] = frame(true);
  }
  rays::Release();
  rays::enabled = false;
  return results;
}

struct Traced {
  bool threw = false;
  std::string declared;
  uintmax_t kept = 0;  // the shader file's bytes in a folder that can be made
};

Traced TraceFolder(int fault) {
  test_fault = fault;
  namespace trace = talesofarise::frame_trace::internal;
  const auto slots = Compile("Texture2D<float4> a : register(t3);\nfloat4 main(uint id : SV_VertexID) : SV_Position { return a.Load(int3(id, 0, 0)); }\n", "vs_5_0");
  const reshade::api::shader_desc desc = {.code = slots->GetBufferPointer(), .code_size = slots->GetBufferSize()};
  test_shader = &desc;
  Traced result;
  const uint32_t hash = 0x10u + (static_cast<uint32_t>(fault) * 2u);
  const auto refused = trace::ExecutableFolder() / "refused_frame_trace_shaders";
  const auto kept = trace::ExecutableFolder() / "kept_frame_trace_shaders";
  std::filesystem::remove_all(refused);
  std::filesystem::remove_all(kept);
  std::ofstream(refused) << "a file";
  trace::state.game = "refused";
  try {
    result.declared = trace::Declared(nullptr, reshade::api::pipeline_stage::vertex_shader, hash);
  } catch (const std::filesystem::filesystem_error&) {
    result.threw = true;
  }
  trace::state.game = "kept";
  trace::Declared(nullptr, reshade::api::pipeline_stage::vertex_shader, hash + 1u);
  std::error_code error;
  const uintmax_t bytes = std::filesystem::file_size(kept / std::format("0x{:08X}.cso", hash + 1u), error);
  result.kept = (error || bytes != desc.code_size) ? 0 : bytes;
  std::filesystem::remove_all(refused);
  std::filesystem::remove_all(kept);
  test_shader = nullptr;
  return result;
}

int failures = 0;

void Row(const char* name, bool pass, const std::string& told) {
  std::printf("%s %s. %s\n", name, pass ? "PASS" : "FAIL", told.c_str());
  failures += pass ? 0 : 1;
}

void Fault(const char* name, bool caught, const std::string& told) {
  std::printf("%s fault %s. %s\n", name, caught ? "caught" : "NOT CAUGHT", told.c_str());
  failures += caught ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 2);
  rays::agility_folder = argv[1];
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  const Scene scene = MakeScene();

  const auto reflected = [](const Reflected& result) {
    return std::format("{} pixels ({} partly met), the light at most {:.2f} % off, {:.1f} % of it in all", result.judged, result.partial, result.worst * 100.f, result.light * 100.);
  };
  std::array<Reflected, 2> plain;
  for (const auto& [route, name] : {std::pair{Route::DXR11, "DXR 1.1"}, std::pair{Route::MICROMAPS, "micromaps"}, std::pair{Route::REORDERED, "reordered"}}) {
    const auto results = Reflect(scene, route, 0);
    Row("R1", results[0].Right() && results[1].Right(), std::format("{}: after 200 frames {}; a first frame {}", name, reflected(results[0]), reflected(results[1])));
    if (route == Route::DXR11) plain = results;
  }
  const auto average = Reflect(scene, Route::DXR11, 1);
  Fault("R1", !average[0].Right() && SameShares(average[0], plain[0]), std::format("the old average: {}; the shares {}", reflected(average[0]), SameShares(average[0], plain[0]) ? "equal" : "DIFFERENT"));
  const auto filter = Reflect(scene, Route::DXR11, 2);
  Fault("R1", !filter[1].Right() && SameShares(filter[1], plain[1]), std::format("the old filter: a first frame {}; the shares {}", reflected(filter[1]), SameShares(filter[1], plain[1]) ? "equal" : "DIFFERENT"));
  SetEnvironmentVariableW(L"RENODX_TW_NO_DXR12", nullptr);

  const auto refused = [](const Refused& result) {
    return std::format("{} buffers gone before the list, {} after it, {} meshes the frame after, micromaps {}", result.at_submission, result.later, result.meshes, result.micromaps);
  };
  // Without its array the mesh goes in at once, for good without micromaps.
  for (const auto& [kind, name, gone, fault] : {std::tuple{test_buffers::Kind::BLAS, "no BLAS", 2u, 3}, std::tuple{test_buffers::Kind::MICROMAP_ARRAY, "no micromap array", 1u, 4}}) {
    const Refused real = RefuseOne(scene, kind, 0);
    Row("R2", real.at_submission == 0 && real.later == gone && real.meshes == 2 && real.micromaps == (kind == test_buffers::Kind::BLAS), std::format("{}: {}", name, refused(real)));
    const Refused wrong = RefuseOne(scene, kind, fault);
    Fault("R2", wrong.at_submission == gone, std::format("{}, freed at once: {} buffers gone before the list (not given to the card)", name, wrong.at_submission));
  }

  constexpr std::array<Slices, 5> KEPT = {{{1, 1, ALL_SLICES - 1, 1}, {1, 1, ALL_SLICES - 1, 1}, {0, 0, ALL_SLICES, 0}, {1, 1, ALL_SLICES - 1, 1}, {1, 1, ALL_SLICES - 1, 1}}};
  const auto kept = [](const std::array<Slices, 5>& results) {
    std::string told;
    for (const auto& [index, name] : {std::pair{0, "drawn"}, std::pair{1, "3600 frames unseen"}, std::pair{2, "3601"}, std::pair{3, "drawn again"}, std::pair{4, "now and then"}}) {
      told += std::format("{}{}: {} mesh, {} mask, {} reference", told.empty() ? "" : "; ", name, results[index].meshes, results[index].slices, results[index].references);
    }
    return told;
  };
  const auto real = KeepMasks(scene, 0);
  Row("R3", real == KEPT, kept(real));
  for (const auto& [fault, name] : {std::pair{5, "never let go"}, std::pair{6, "gone after 300 frames"}}) {
    const auto wrong = KeepMasks(scene, fault);
    Fault("R3", wrong != KEPT, std::format("{}: {}", name, kept(wrong)));
  }

  const auto traced = [](const Traced& result) {
    return std::format("exception {}, slots \"{}\", {} bytes kept where they can be", result.threw, result.declared, result.kept);
  };
  const Traced folder = TraceFolder(0);
  Row("R4", !folder.threw && folder.declared == " decl t3" && folder.kept != 0, traced(folder));
  const Traced old = TraceFolder(7);
  Fault("R4", old.threw && old.kept != 0, std::format("the old call: {}", traced(old)));
  std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
