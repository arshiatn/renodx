// The screen-space reflections' hits (twattila/ssr_march.hlsli over ffx_sssr/ffx_sssr.h, X26) on the GPU. A camera
// 1.5 m above a ground plane, a wall 40 m away and a box (g1_scene.hlsli kind 0), ray cast on the GPU into the depth
// (its min pyramid, t10, by the shipped ssr_hiz_copy / ssr_hiz_reduce) and the normals; every ground pixel's mirror ray
// marched at a step cap of 8 (and 64, the game's default, for the numbers only).
// tests.exe <repo root> [<base root>] [--g1 | --units | --whole]
// --whole (R-2815 S2): --g1's views and judge for AMD's whole march (ssr_amd.hpp) at nine thicknesses, T0 beside them: which one
//   that method takes (the least hole + streak, the smaller of two alike).
// - AMD's valid_hit (FFX_SSSR_CONTROL_CAP_ENDED_HITS, the CONTROL): true for every ray; some rays that ran out of steps
//   get a confidence > 0 (a mid-air point taken for a hit). The control must show them.
// - Today's: no ray that ran out of steps has a confidence > 0; every other ray's confidence the control's to the bit.
// - A ray marked as one that found its hit ends where the same march with 512 steps ends.
// <base root>: also the byte proofs of R-088 against another tree (the change's base):
// - R1: today's march (both caps) equal to the base tree's to the bit, at 4K and at 2563 x 1441 (odd sizes, and a
//   pyramid that needs D3D's max(..., 1)).
// - R3: twattila/ssr_resolve.cs equal to the base tree's to the bit on random 4K inputs (traced, not traced, not drawn;
//   the history in and off the screen), at the whole size and a DLSS-like view of 2563 x 1441, with the Reflection
//   Denoiser on, on with a reset, and off.
// --g1: R-690's G1 thickness sweep and G2 (plan_1117\designs\d9_sssr_vs_ffx.md 5.1 A2, 6): a Total War view (g1_scene)
//   from 10 / 30 / 100 m at 45 degrees, at 100 % and 50 % render scale, and the old scene; the shipped march per
//   candidate (g1_march.cs) judged against the exact reflections: hole / streak masses per distance band and class,
//   the row-parity split of the hole mass (A3). Numbers into g1_numbers.tsv (the working folder). Checks: T0 twice
//   bit-equal (A/A), CONTROL T4 (AMD's 0.015) more hole mass than T0, CONTROL T5 (1e6) more streak mass than T0,
//   512 reflecting pixels' references equal to a double-precision CPU trace. G2: SSR_NO_REFINEMENT vs T0, pixels apart
//   and the largest hit move (numbers only). RENODX_TW_SSSR_G1_SMOKE=1: one view and 5 candidates (a WARP smoke of
//   the code only, not a G1 run).
// --units: the campaign map's scale (campaign_b) and NVIDIA's constant thickness (R-2800) on the three Total War views at
//   100 %. The march in a world of 1 / 32 unit a metre, SI.units_per_metre the same: 0 pixels apart from the metre world.
//   At 0.04 (a map's, no exact float): at most 2 x the share of the reflecting pixels a world of 1.04 units a metre has,
//   + 0.1 %, of the pixels apart and of those to see. CONTROLS that must be seen: SI.units_per_metre 1 and 0 there. T8
//   (Deep G-Buffers' 0.5 m) and T9 (NVIDIA's sample: a fade over 2 % of the depth; g1_march.cs) beside T0, T4, T5: as good as T0
//   only with hole AND streak mass at most 1.05 x T0's in every view. For information, all against the hit's own texel: T9R
//   (T9's share alone at our refined hit), T0 D0 (today's thickness), T2 D0 and T7 D0 (2 % and Unity HDRP's 1 % of the distance, AMD's fall-off).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ssr_shared.hpp"

using Microsoft::WRL::ComPtr;
using tw_ssr_test::Must;
using tw_ssr_test::RelativeInclude;

namespace {

// The march's step caps are the game's (steps of its own depth pyramid's texels, at the game's 4K): kept; the scene is
// the same in screen fractions (the camera's 60 degrees high), so the counts' bars scale with the pixels (x 3840 x 2160
// over the 512 x 256 before).
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// R-088's second size (the base comparison only): odd sizes (2563 & 3: FidelityFX's unrounded halving differs from
// D3D's) and a pyramid that needs D3D's max(..., 1) (1441 >> 11 = 0), as a 1440-line or DLSS render-size depth does.
constexpr UINT ODD_WIDTH = 2563;
constexpr UINT ODD_HEIGHT = 1441;
constexpr double AREA_OVER_BEFORE = (WIDTH * HEIGHT) / (512. * 256.);  // 63.28
constexpr float TAN_HALF_Y = 0.57735027f;  // 60 degrees high (the old scene)
constexpr float TAN_HALF_Y_45 = 0.41421356f;  // 45 degrees high (G1's Total War view; the game's fov: GB-1)
constexpr float NEAR_PLANE = 0.25f;
constexpr float FAR_PLANE = 2000.f;
constexpr float DEPTH_A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float DEPTH_B = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
// G1's counters (g1_march.cs): [band][class][quantity].
constexpr int BANDS = 4;
constexpr int CLASSES = 6;
constexpr int QUANTITIES = 7;
constexpr int COUNTERS = BANDS * CLASSES * QUANTITIES;
constexpr std::array<const char*, BANDS> BAND_NAMES = {"0-30", "30-100", "100-300", "300+"};
constexpr std::array<const char*, CLASSES> CLASS_NAMES = {"ground", "building", "soldier", "pole", "ship", "sky"};

int failures = 0;

void Check(bool condition, const char* what) {
  std::printf("   %s: %s\n", condition ? "ok" : "FAIL", what);
  failures += condition ? 0 : 1;
}

struct Constants {
  float projection[4];
  UINT width;
  UINT height;
  UINT cap;
  UINT long_cap;
};

// g1_scene.hlsli's cbuffer g1.
struct SceneConstants {
  std::array<float, 4> projection;  // tan(half fov x), tan(half fov y), A, B
  std::array<float, 2> view_size;
  UINT kind;
  UINT cap;
  std::array<float, 4> camera;  // world position, pitch down (radians)
};

// A view of a scene: textures of `width` x `height`, the view in their top-left.
struct View {
  const char* name;
  UINT width;
  UINT height;
  SceneConstants constants;
};

View MakeView(const char* name, UINT width, UINT height, float scale, UINT kind, float tan_half_y, float camera_height,
              float pitch_degrees) {
  const std::array<float, 2> view_size = {std::floor(static_cast<float>(width) * scale),
                                          std::floor(static_cast<float>(height) * scale)};
  return {.name = name, .width = width, .height = height,
          .constants = {.projection = {tan_half_y * view_size[0] / view_size[1], tan_half_y, DEPTH_A, DEPTH_B},
                        .view_size = view_size, .kind = kind, .cap = 64,
                        .camera = {0.f, camera_height, 0.f, pitch_degrees * std::numbers::pi_v<float> / 180.f}}};
}

ComPtr<ID3D11ComputeShader> Compile(ID3D11Device* device, const std::filesystem::path& path, const char* entry,
                                    std::vector<D3D_SHADER_MACRO> macros) {
  macros.push_back({nullptr, nullptr});
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  std::ifstream file(path, std::ios::binary);
  const std::string source(std::istreambuf_iterator<char>(file), {});
  RelativeInclude include(path.parent_path());
  const HRESULT result = D3DCompile(source.data(), source.size(), path.filename().string().c_str(), macros.data(),
                                    &include, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                                    errors.GetAddressOf());
  if (FAILED(result)) {
    std::printf("FAIL: compile %s: %s\n", path.filename().string().c_str(),
                (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    return nullptr;
  }
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                         shader.GetAddressOf()))) {
    return nullptr;
  }
  return shader;
}

// The compute stage for one dispatch: `views` by slot (t0..t10), `uavs` by slot; everything unbound after, so no
// resource stays bound as both a view and a UAV.
void Run(ID3D11DeviceContext* context, ID3D11ComputeShader* shader, ID3D11Buffer* constants,
         const std::array<ID3D11ShaderResourceView*, 11>& views, const std::array<ID3D11UnorderedAccessView*, 3>& uavs,
         UINT groups_x, UINT groups_y) {
  constexpr std::array<ID3D11ShaderResourceView*, 11> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 3> NO_UAVS = {};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 1, &constants);
  context->CSSetShaderResources(0, 11, views.data());
  context->CSSetUnorderedAccessViews(0, 3, uavs.data(), nullptr);
  context->Dispatch(groups_x, groups_y, 1);
  context->CSSetShaderResources(0, 11, NO_VIEWS.data());
  context->CSSetUnorderedAccessViews(0, 3, NO_UAVS.data(), nullptr);
}

struct Surface {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Surface MakeSurface(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  Surface surface;
  Must(device->CreateTexture2D(&desc, nullptr, surface.texture.GetAddressOf()), "a test texture");
  Must(device->CreateShaderResourceView(surface.texture.Get(), nullptr, surface.view.GetAddressOf()), "its view");
  Must(device->CreateUnorderedAccessView(surface.texture.Get(), nullptr, surface.uav.GetAddressOf()), "its UAV");
  return surface;
}

struct Buffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// `count` float4s (structured), or `count` uints as a raw buffer.
Buffer MakeBuffer(ID3D11Device* device, UINT count, bool raw) {
  const D3D11_BUFFER_DESC desc = {
      .ByteWidth = count * (raw ? 4u : 16u), .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
      .MiscFlags =
          static_cast<UINT>(raw ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
      .StructureByteStride = raw ? 0u : 16u};
  Buffer buffer;
  Must(device->CreateBuffer(&desc, nullptr, buffer.buffer.GetAddressOf()), "a test buffer");
  if (raw) {
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {.Format = DXGI_FORMAT_R32_TYPELESS,
                                                  .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                  .Buffer = {.NumElements = count, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    Must(device->CreateUnorderedAccessView(buffer.buffer.Get(), &uav, buffer.uav.GetAddressOf()), "its UAV");
  } else {
    Must(device->CreateShaderResourceView(buffer.buffer.Get(), nullptr, buffer.view.GetAddressOf()), "its view");
    Must(device->CreateUnorderedAccessView(buffer.buffer.Get(), nullptr, buffer.uav.GetAddressOf()), "its UAV");
  }
  return buffer;
}

// A buffer's or a texture's bytes (a texture's rows packed: `row_bytes` each).
template <typename T>
std::vector<T> Read(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Resource* resource, size_t count,
                    UINT row_bytes = 0) {
  ComPtr<ID3D11Resource> staging;
  if (ComPtr<ID3D11Buffer> buffer; SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(buffer.GetAddressOf())))) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    Must(device->CreateBuffer(&desc, nullptr, reinterpret_cast<ID3D11Buffer**>(staging.GetAddressOf())), "staging");
  } else {
    ComPtr<ID3D11Texture2D> texture;
    Must(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())), "a texture");
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    Must(device->CreateTexture2D(&desc, nullptr, reinterpret_cast<ID3D11Texture2D**>(staging.GetAddressOf())),
         "staging");
  }
  context->CopyResource(staging.Get(), resource);
  std::vector<T> values(count);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a readback");
  if (row_bytes == 0) {
    std::memcpy(values.data(), mapped.pData, count * sizeof(T));
  } else {
    const size_t rows = (count * sizeof(T)) / row_bytes;
    for (size_t row = 0; row < rows; ++row) {
      std::memcpy(reinterpret_cast<char*>(values.data()) + (row * row_bytes),
                  static_cast<const char*>(mapped.pData) + (row * mapped.RowPitch), row_bytes);
    }
  }
  context->Unmap(staging.Get(), 0);
  return values;
}

struct SceneShaders {
  ComPtr<ID3D11ComputeShader> scene;
  ComPtr<ID3D11ComputeShader> copy;
  ComPtr<ID3D11ComputeShader> reduce;
};

// A view's scene on the GPU (g1_scene.cs main) and its depth pyramid by the shipped ssr_hiz_copy / ssr_hiz_reduce, as
// ssr_hiz.hpp builds it (every level, D3D's mip sizes).
struct Scene {
  ComPtr<ID3D11Buffer> constants;
  Surface depth;
  Surface normal;
  Surface id;
  ComPtr<ID3D11ShaderResourceView> pyramid;
};

Scene MakeScene(ID3D11Device* device, ID3D11DeviceContext* context, const SceneShaders& shaders, const View& view) {
  Scene scene;
  const D3D11_BUFFER_DESC constants_desc = {
      .ByteWidth = sizeof(SceneConstants), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = &view.constants};
  Must(device->CreateBuffer(&constants_desc, &constants_data, scene.constants.GetAddressOf()), "the scene constants");
  scene.depth = MakeSurface(device, view.width, view.height, DXGI_FORMAT_R32_FLOAT);
  scene.normal = MakeSurface(device, view.width, view.height, DXGI_FORMAT_R32G32B32A32_FLOAT);
  scene.id = MakeSurface(device, view.width, view.height, DXGI_FORMAT_R32_UINT);
  Run(context, shaders.scene.Get(), scene.constants.Get(), {},
      {scene.depth.uav.Get(), scene.normal.uav.Get(), scene.id.uav.Get()}, (view.width + 7) / 8,
      (view.height + 7) / 8);
  const UINT levels = static_cast<UINT>(std::bit_width(std::max(view.width, view.height)));
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = view.width, .Height = view.height, .MipLevels = levels, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> pyramid;
  Must(device->CreateTexture2D(&desc, nullptr, pyramid.GetAddressOf()), "the pyramid");
  Must(device->CreateShaderResourceView(pyramid.Get(), nullptr, scene.pyramid.GetAddressOf()), "its view");
  ComPtr<ID3D11ShaderResourceView> previous;
  for (UINT level = 0; level < levels; ++level) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_FLOAT,
                                                       .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                       .Texture2D = {.MostDetailedMip = level, .MipLevels = 1}};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_FLOAT,
                                                       .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D,
                                                       .Texture2D = {.MipSlice = level}};
    ComPtr<ID3D11UnorderedAccessView> uav;
    Must(device->CreateUnorderedAccessView(pyramid.Get(), &uav_desc, uav.GetAddressOf()), "a level's UAV");
    Run(context, (level == 0) ? shaders.copy.Get() : shaders.reduce.Get(), scene.constants.Get(),
        {(level == 0) ? scene.depth.view.Get() : previous.Get()}, {uav.Get()},
        (std::max(view.width >> level, 1u) + 7) / 8, (std::max(view.height >> level, 1u) + 7) / 8);
    Must(device->CreateShaderResourceView(pyramid.Get(), &view_desc, previous.ReleaseAndGetAddressOf()),
         "a level's view");
  }
  return scene;
}

// g1_scene.hlsli in double precision (the same scenes, the same tests), for the 512-pixel cross-check.
using Double3 = std::array<double, 3>;

struct DoubleHit {
  double t;
  UINT id;
};

void HitBoxDouble(const Double3& origin, const Double3& direction, const Double3& low, const Double3& high, UINT id,
                  DoubleHit* nearest) {
  double enter = -1e300;
  double leave = 1e300;
  for (int axis = 0; axis < 3; ++axis) {
    const double t0 = (low[axis] - origin[axis]) / direction[axis];
    const double t1 = (high[axis] - origin[axis]) / direction[axis];
    enter = std::max(enter, std::min(t0, t1));
    leave = std::min(leave, std::max(t0, t1));
  }
  if (enter > leave || enter <= 1e-3 || enter >= nearest->t) return;
  *nearest = {enter, id};
}

DoubleHit TraceDouble(UINT kind, const Double3& o, const Double3& d) {
  DoubleHit nearest = {1e30, 0};
  if (kind == 0) {
    if (d[1] < 0.) nearest = {(-1.5 - o[1]) / d[1], 1};
    HitBoxDouble(o, d, {-30., -1.5, 40.}, {30., 6., 40.5}, 3, &nearest);
    HitBoxDouble(o, d, {2., -1.5, 12.}, {5., 0.5, 15.}, 6, &nearest);
    return nearest;
  }
  if (d[1] < 0.) {
    const double t = -o[1] / d[1];
    const double z = o[2] + (t * d[2]);
    if (t > 1e-3 && z <= 300.) nearest = {t, (z < 150.) ? 1u : 2u};
  }
  const double slope = std::tan(5. * std::numbers::pi / 180.);
  const double t = ((slope * (o[2] - 300.)) - o[1]) / (d[1] - (slope * d[2]));
  const double z = o[2] + (t * d[2]);
  if (t > 1e-3 && t < nearest.t && z >= 300. && z <= 1000.) nearest = {t, 2};
  HitBoxDouble(o, d, {-30., -1., 195.}, {-20., 8., 205.}, 3, &nearest);
  HitBoxDouble(o, d, {20., -1., 195.}, {30., 8., 205.}, 3, &nearest);
  HitBoxDouble(o, d, {-5., 7.749, 395.}, {5., 16.749, 405.}, 3, &nearest);
  for (const double row : {60., 120., 250.}) {
    for (int column = 0; column < 16; ++column) {
      const double x = -9. + (1.2 * column);
      HitBoxDouble(o, d, {x - 0.3, 0., row - 0.25}, {x + 0.3, 1.8, row + 0.25}, 4, &nearest);
    }
  }
  HitBoxDouble(o, d, {2.9, 0., 49.9}, {3.1, 6., 50.1}, 5, &nearest);
  HitBoxDouble(o, d, {-6.1, 0., 99.9}, {-5.9, 6., 100.1}, 5, &nearest);
  HitBoxDouble(o, d, {7.9, 0., 199.9}, {8.1, 6., 200.1}, 5, &nearest);
  HitBoxDouble(o, d, {-25., 0., 77.5}, {-5., 6., 82.5}, 6, &nearest);
  return nearest;
}

// A reflecting pixel's mirror hit in double precision: its id (0 sky; ~0u when the pixel does not reflect) and its
// distance from the camera.
std::pair<UINT, double> MirrorDouble(const SceneConstants& constants, UINT x, UINT y) {
  const double s = std::sin(static_cast<double>(constants.camera[3]));
  const double c = std::cos(static_cast<double>(constants.camera[3]));
  const double view_x = ((((x + 0.5) / constants.view_size[0]) * 2.) - 1.) * constants.projection[0];
  const double view_y = (1. - (((y + 0.5) / constants.view_size[1]) * 2.)) * constants.projection[1];
  const Double3 direction = {view_x, (view_y * c) - s, (view_y * s) + c};
  const Double3 camera = {constants.camera[0], constants.camera[1], constants.camera[2]};
  const DoubleHit primary = TraceDouble(constants.kind, camera, direction);
  if (primary.id != 1) return {~0u, 0.};
  const double length = std::sqrt((direction[0] * direction[0]) + (direction[1] * direction[1])
                                  + (direction[2] * direction[2]));
  const Double3 surface = {camera[0] + (direction[0] * primary.t), camera[1] + (direction[1] * primary.t),
                           camera[2] + (direction[2] * primary.t)};
  const Double3 mirror = {direction[0] / length, -direction[1] / length, direction[2] / length};
  const DoubleHit hit = TraceDouble(constants.kind, surface, mirror);
  if (hit.id == 0) return {0, 0.};
  const Double3 point = {surface[0] + (mirror[0] * hit.t) - camera[0], surface[1] + (mirror[1] * hit.t) - camera[1],
                         surface[2] + (mirror[2] * hit.t) - camera[2]};
  return {hit.id, std::sqrt((point[0] * point[0]) + (point[1] * point[1]) + (point[2] * point[2]))};
}

// R-088 R3: ssr_resolve.cs from `root` and from `base_root` on the same random 4K inputs, byte for byte.
void ResolveProof(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& root,
                  const std::filesystem::path& base_root) {
  std::printf("resolve (R-088 R3) vs the base tree\n   tree %s\n   base %s\n", root.string().c_str(),
              base_root.string().c_str());
  const auto source = [](const std::filesystem::path& tree) {
    std::ifstream file(tree / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
  };
  Check(!std::filesystem::equivalent(root, base_root), "R3: the base is another tree");
  Check(!source(root).empty() && !source(base_root).empty(), "R3: both trees have ssr_resolve.cs");
  if (source(root) == source(base_root)) {
    std::printf("   not judged: ssr_resolve.cs is the base's own text\n");
    return;
  }
  const auto shader = Compile(device, root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", "main", {});
  const auto base_shader = Compile(device, base_root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", "main", {});
  if (shader == nullptr || base_shader == nullptr) {
    Check(false, "the resolve compiles in both trees");
    return;
  }
  std::mt19937 random(1204);
  const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.f; };
  // Colours: random halfs from 2^-10 to 4 (the game's light buffer format).
  const auto half = [&] { return static_cast<uint16_t>(((5u + (random() % 13u)) << 10) | (random() & 0x3FFu)); };
  std::vector<uint16_t> reflection(static_cast<size_t>(WIDTH) * HEIGHT * 4);
  std::vector<uint16_t> history(reflection.size());
  for (auto& value : reflection) value = half();
  for (auto& value : history) value = half();
  // Depth: a floor's distances (2 m at the bottom to 400 m at the top) in 13 x 11 blocks a random 0-30% apart, 1%
  // grain.
  constexpr UINT BLOCKS_X = (WIDTH / 13) + 1;
  std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT);
  std::vector<float> block_scale(BLOCKS_X * ((HEIGHT / 11) + 1));
  for (auto& value : block_scale) value = 1.f + (0.3f * unit());
  // Hits: 1 / 8 not drawn (y -2), 2 / 8 not traced (-1), 1 / 8 a miss (0), the rest a confidence; x the reflected
  // length, 0-0.5 (the history's point in and off the screen with the test's matrices).
  std::vector<std::array<float, 2>> hits(depth.size());
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const float distance = 2.f * std::pow(200.f, 1.f - (static_cast<float>(y) / HEIGHT))
                             * block_scale[((y / 11) * BLOCKS_X) + (x / 13)] * (1.f + (0.01f * unit()));
      depth[(y * WIDTH) + x] = DEPTH_A + (DEPTH_B / distance);
      const UINT kind = random() % 8u;
      hits[(y * WIDTH) + x] = {
          0.5f * unit(), (kind == 0) ? -2.f : (kind < 3) ? -1.f : (kind == 3) ? 0.f : std::max(unit(), 1e-3f)};
    }
  }
  // camera_VS_PS: camera_position (c0) behind the screen, projection (c5) only its _m22 / _m32 (column major: c7.z /
  // w), inv_view_projection (c21) the identity. previous_camera: previous_view_projection (c9) the identity moved by a
  // hundredth of the screen.
  std::array<float, 25 * 4> camera = {};
  camera[2] = -1.f;
  camera[(7 * 4) + 2] = DEPTH_A;
  camera[(7 * 4) + 3] = DEPTH_B;
  for (int column = 0; column < 4; ++column) camera[((21 + column) * 4) + column] = 1.f;
  std::array<float, 13 * 4> previous = {};
  for (int column = 0; column < 4; ++column) previous[((9 + column) * 4) + column] = 1.f;
  previous[(9 * 4) + 3] = 0.01f;
  previous[(10 * 4) + 3] = -0.007f;

  const auto texture = [&](DXGI_FORMAT format, const void* data, UINT pitch, ComPtr<ID3D11ShaderResourceView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
    ComPtr<ID3D11Texture2D> created;
    return SUCCEEDED(device->CreateTexture2D(&desc, &initial, created.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(created.Get(), nullptr, view->GetAddressOf()));
  };
  const auto buffer = [&](const void* data, UINT bytes, ComPtr<ID3D11Buffer>* created) {
    const D3D11_BUFFER_DESC desc = {
        .ByteWidth = bytes, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    return SUCCEEDED(device->CreateBuffer(&desc, &initial, created->ReleaseAndGetAddressOf()));
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  std::array<ComPtr<ID3D11Buffer>, 3> constants;
  const D3D11_TEXTURE2D_DESC result_desc = {
      .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  D3D11_TEXTURE2D_DESC staging_desc = result_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> result;
  ComPtr<ID3D11UnorderedAccessView> result_view;
  ComPtr<ID3D11Texture2D> staging;
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  if (!texture(DXGI_FORMAT_R16G16B16A16_FLOAT, reflection.data(), WIDTH * 8, &views[0])
      || !texture(DXGI_FORMAT_R32G32_FLOAT, hits.data(), WIDTH * 8, &views[1])
      || !texture(DXGI_FORMAT_R32_FLOAT, depth.data(), WIDTH * 4, &views[2])
      || !texture(DXGI_FORMAT_R16G16B16A16_FLOAT, history.data(), WIDTH * 8, &views[3])
      || !buffer(camera.data(), sizeof(camera), &constants[0])
      || !buffer(previous.data(), sizeof(previous), &constants[1])
      || FAILED(device->CreateTexture2D(&result_desc, nullptr, result.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(result.Get(), nullptr, result_view.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))
      || FAILED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()))) {
    Check(false, "the resolve's resources");
    return;
  }

  struct Case {
    const char* name;
    UINT width;
    UINT height;
    float denoise;
    float reset;
  };
  std::vector<std::array<float, 4>> first;
  for (const Case& test : {Case{"4K, denoiser on", WIDTH, HEIGHT, 1.f, 0.f},
                           Case{"2563 x 1441 view, denoiser on", ODD_WIDTH, ODD_HEIGHT, 1.f, 0.f},
                           Case{"4K, denoiser on, reset", WIDTH, HEIGHT, 1.f, 1.f},
                           Case{"4K, denoiser off", WIDTH, HEIGHT, 0.f, 0.f}}) {
    const std::array<float, 12> settings = {
        static_cast<float>(test.width), static_cast<float>(test.height), 1.f / test.width, 1.f / test.height,
        test.denoise, test.reset, 0.9f, 0.f, 1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f};
    if (!buffer(settings.data(), sizeof(settings), &constants[2])) {
      Check(false, "the resolve's settings");
      return;
    }
    const auto run = [&](ID3D11ComputeShader* resolve) {
      constexpr std::array<float, 4> CLEAR = {0.123f, -4.f, 7.f, 1.f};
      context->ClearUnorderedAccessViewFloat(result_view.Get(), CLEAR.data());
      context->CSSetShader(resolve, nullptr, 0);
      const std::array<ID3D11ShaderResourceView*, 4> raw_views = {
          views[0].Get(), views[1].Get(), views[2].Get(), views[3].Get()};
      const std::array<ID3D11Buffer*, 3> raw_constants = {constants[0].Get(), constants[1].Get(), constants[2].Get()};
      context->CSSetShaderResources(0, 4, raw_views.data());
      context->CSSetConstantBuffers(0, 3, raw_constants.data());
      context->CSSetSamplers(0, 1, sampler.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, result_view.GetAddressOf(), nullptr);
      context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
      context->CopyResource(staging.Get(), result.Get());
      std::vector<std::array<float, 4>> pixels(static_cast<size_t>(WIDTH) * HEIGHT);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        for (UINT y = 0; y < HEIGHT; ++y) {
          std::memcpy(&pixels[static_cast<size_t>(y) * WIDTH],
                      static_cast<const char*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), WIDTH * 16);
        }
        context->Unmap(staging.Get(), 0);
      }
      return pixels;
    };
    const auto today = run(shader.Get());
    const auto base = run(base_shader.Get());
    size_t apart = 0;
    size_t written = 0;
    // The pixels apart by their hit (not drawn, not traced, traced or a miss) and the largest differences.
    std::array<size_t, 3> apart_kinds = {};
    double largest = 0.;
    double largest_relative = 0.;
    for (size_t pixel = 0; pixel < today.size(); ++pixel) {
      written += (today[pixel][1] != -4.f) ? 1 : 0;
      if (std::memcmp(&today[pixel], &base[pixel], 16) == 0) continue;
      ++apart;
      ++apart_kinds[(hits[pixel][1] < -1.5f) ? 0 : (hits[pixel][1] < -0.5f) ? 1 : 2];
      for (int channel = 0; channel < 3; ++channel) {
        const double difference = std::abs(static_cast<double>(today[pixel][channel]) - base[pixel][channel]);
        largest = std::max(largest, difference);
        largest_relative = std::max(largest_relative, difference / std::max(std::abs(base[pixel][channel]), 1e-6f));
      }
    }
    std::printf("   %s: %zu pixels written (the view's %u), %zu apart from the base's (not drawn %zu, not traced %zu,"
                " traced %zu; largest %.3g, relative %.3g)\n",
                test.name, written, test.width * test.height, apart, apart_kinds[0], apart_kinds[1], apart_kinds[2],
                largest, largest_relative);
    Check(written == static_cast<size_t>(test.width) * test.height && apart == 0,
          (std::string("R3: the resolve writes the view and equals the base tree's to the bit, ") + test.name).c_str());
    // CONTROL: the history reaches pixels (the 4K denoised result apart from the reset's and the denoiser-off one's).
    if (first.empty()) {
      first = today;
    } else if (test.width == WIDTH) {
      size_t blended = 0;
      for (size_t pixel = 0; pixel < today.size(); ++pixel) {
        blended += (std::memcmp(&today[pixel], &first[pixel], 16) != 0) ? 1 : 0;
      }
      std::printf("   %s: %zu pixels apart from the first case's\n", test.name, blended);
      Check(blended > 0,
            (std::string("CONTROL: the history blended into the first case's pixels, not into ") + test.name).c_str());
    }
  }
}


// One candidate of G1: its name and its macros (g1_march.cs).
struct Candidate {
  std::string name;
  std::vector<D3D_SHADER_MACRO> macros;
};

// What G1 runs: every candidate; a world of other units; AMD's whole march.
enum class Sweep { FORMS, UNITS, WHOLE };

std::vector<Candidate> Candidates(bool smoke, Sweep sweep) {
  if (sweep == Sweep::WHOLE) {
    std::vector<Candidate> candidates = {{.name = "T0 D1"}};
    for (const char* metres : {"0.015f", "0.25f", "0.5f", "1.f", "2.f", "4.f", "8.f", "16.f", "32.f"}) candidates.push_back({.name = std::string("W") + metres, .macros = {{"G1_WHOLE", metres}}});
    // AMD's own second caller lets it grow with the ray: 0.2 + 0.01 x its length [SDK 1.1.4 samples/hybridreflections: Intersect.hlsl:359-363,
    // hybridreflectionsrendermodule.h:189, :208; its 10 x roughness is 0 for these mirrors]; and the same over our 2 metres.
    candidates.push_back({.name = "W0.2+1%", .macros = {{"G1_WHOLE", "0.2f"}, {"G1_GROWS", "0.01f"}}});
    candidates.push_back({.name = "W2+1%", .macros = {{"G1_WHOLE", "2.f"}, {"G1_GROWS", "0.01f"}}});
    return candidates;
  }
  const bool units = sweep == Sweep::UNITS;
  // T0 today; T1 AMD / McGuire & Mara's constant form at our floor; T2 / T3 / T7 depth-relative (HDRP's form; 0.5 % =
  // UE5 Lumen's reflection cvar, 1 % = HDRP's default); T6 McGuire & Mara's interval form, ours: soft, factor 2, floor
  // 0.25 m; T8 NVIDIA Research's constant (Mara et al. 2016, Deep G-Buffers, 3.6: 0.5 m); T9 the rule of NVIDIA's sample (RTXPT SSRPasses.hlsl); controls T4 (AMD's 0.015 m: holes) and T5 (1e6: streaks); NR = T0 without the halvings (G2).
  // The forms themselves: g1_march.cs (G1_FORM).
  const std::vector<std::pair<const char*, const char*>> forms = {
      {"T0", nullptr}, {"T1", "1"}, {"T2", "2"}, {"T3", "3"}, {"T6", "6"}, {"T7", "7"}, {"T8", "8"}, {"T9", "9"}, {"T9R", "10"}};
  std::vector<Candidate> candidates;
  for (const bool mip0 : {false, true}) {
    for (const auto& [name, form] : forms) {
      Candidate candidate = {.name = std::string(name) + (mip0 ? " D0" : " D1")};
      const bool units_arm = mip0 ? (candidate.name == "T0 D0" || candidate.name == "T2 D0" || candidate.name == "T7 D0") : (candidate.name.starts_with("T8") || candidate.name.starts_with("T9"));
      if ((smoke || units) && candidate.name != "T0 D1" && !(units && units_arm)) continue;
      if (form != nullptr) candidate.macros.push_back({"G1_FORM", form});
      if (mip0) candidate.macros.push_back({"FFX_SSSR_VALIDATE_AT_MIP0", "1"});
      candidates.push_back(candidate);
    }
  }
  candidates.push_back({.name = "T4 D1", .macros = {{"G1_FORM", "4"}}});
  candidates.push_back({.name = "T5 D1", .macros = {{"G1_FORM", "5"}}});
  if (!units) candidates.push_back({.name = "NR D1", .macros = {{"SSR_NO_REFINEMENT", "1"}}});
  return candidates;
}

// The sums of one quantity over bands and classes (`band` < 0: every band).
double Sum(const std::vector<UINT>& counters, int quantity, int band = -1) {
  double sum = 0.;
  for (int b = 0; b < BANDS; ++b) {
    if (band >= 0 && b != band) continue;
    for (int k = 0; k < CLASSES; ++k) sum += counters[(((b * CLASSES) + k) * QUANTITIES) + quantity];
  }
  return sum;
}

// R-690's G1 / G2 (see the file's head).
void G1(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& root,
        const SceneShaders& scene_shaders, Sweep sweep) {
  const bool units = sweep == Sweep::UNITS;
  char smoke_value[2] = {};
  const bool smoke = GetEnvironmentVariableA("RENODX_TW_SSSR_G1_SMOKE", smoke_value, sizeof(smoke_value)) == 1
                     && smoke_value[0] == '1';
  std::printf("G1 / G2 (R-690)%s\n", smoke ? ": SMOKE (one view, 5 candidates; not a G1 run)" : "");
  const std::filesystem::path scene_path = root / "test\\tw_sssr_hits\\g1_scene.cs_5_0.hlsl";
  const std::filesystem::path march_path = root / "test\\tw_sssr_hits\\g1_march.cs_5_0.hlsl";
  const auto reference = Compile(device, scene_path, "reference", {});
  const auto compare = Compile(device, march_path, "compare", {});
  std::vector<Candidate> candidates = Candidates(smoke, sweep);
  const size_t judged = candidates.size();
  // --units' rows, after the candidates (which are judged against the reference).
  enum UnitsRow : size_t { EXACT, NEAR_ONE, MAP, FIELD_ONE, FIELD_ZERO, SHIPPED_END, UNITS_ROWS };
  if (units) {
    candidates.insert(candidates.end(), {
        {.name = "1/32 unit a metre", .macros = {{"G1_UNITS", "0.03125f"}}},
        {.name = "1.04 units a metre", .macros = {{"G1_UNITS", "1.04f"}}},
        {.name = "0.04 units a metre", .macros = {{"G1_UNITS", "0.04f"}}},
        {.name = "1/32, CONTROL the field 1", .macros = {{"G1_UNITS", "0.03125f"}, {"G1_FIELD", "1.f"}}},
        {.name = "1/32, CONTROL the field 0", .macros = {{"G1_UNITS", "0.03125f"}, {"G1_FIELD", "0.f"}}},
        {.name = "0.04, the ray's end at 10000 units", .macros = {{"G1_UNITS", "0.04f"}, {"G1_RAY_END", "10000.f"}}}});
  }
  std::vector<ComPtr<ID3D11ComputeShader>> marches;
  for (const Candidate& candidate : candidates) {
    marches.push_back(Compile(device, march_path, "main", candidate.macros));
    if (marches.back() == nullptr) {
      Check(false, ("G1: the march compiles, " + candidate.name).c_str());
      return;
    }
  }
  if (reference == nullptr || compare == nullptr) {
    Check(false, "G1: the reference and compare shaders compile");
    return;
  }
  std::vector<View> views;
  if (smoke) {
    views.push_back(MakeView("tw h30 100%", WIDTH, HEIGHT, 1.f, 1, TAN_HALF_Y_45, 30.f, 18.f));
  } else {
    for (const float scale : {1.f, 0.5f}) {
      const bool full = scale == 1.f;
      if (units && !full) continue;
      views.push_back(
          MakeView(full ? "tw h10 100%" : "tw h10 50%", WIDTH, HEIGHT, scale, 1, TAN_HALF_Y_45, 10.f, 12.f));
      views.push_back(
          MakeView(full ? "tw h30 100%" : "tw h30 50%", WIDTH, HEIGHT, scale, 1, TAN_HALF_Y_45, 30.f, 18.f));
      views.push_back(
          MakeView(full ? "tw h100 100%" : "tw h100 50%", WIDTH, HEIGHT, scale, 1, TAN_HALF_Y_45, 100.f, 35.f));
    }
    if (!units) views.push_back(MakeView("old 100%", WIDTH, HEIGHT, 1.f, 0, TAN_HALF_Y, 0.f, 0.f));
  }
  std::ofstream table(units ? "units_numbers.tsv" : ((sweep == Sweep::WHOLE) ? "whole_numbers.tsv" : "g1_numbers.tsv"));
  table << "view\tcandidate\tband\tclass\tpixels\tvisible\tcorrect\tfound\thole\thole_even_rows\tstreak\n";
  const Buffer counters = MakeBuffer(device, COUNTERS, true);
  const Buffer compared = MakeBuffer(device, 4, true);
  const Buffer out_a = MakeBuffer(device, WIDTH * HEIGHT, false);
  const Buffer out_b = MakeBuffer(device, WIDTH * HEIGHT, false);
  std::map<std::string, std::array<double, 2>> tw_totals;  // candidate: hole, streak over the Total War views
  bool cross_checked = false;
  std::map<std::string, bool> as_good;  // NVIDIA's forms against T0, every view
  for (const View& view : views) {
    const Scene scene = MakeScene(device, context, scene_shaders, view);
    const Surface truth = MakeSurface(device, view.width, view.height, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const Surface truth_id = MakeSurface(device, view.width, view.height, DXGI_FORMAT_R32_UINT);
    const UINT groups_x = (static_cast<UINT>(view.constants.view_size[0]) + 7) / 8;
    const UINT groups_y = (static_cast<UINT>(view.constants.view_size[1]) + 7) / 8;
    Run(context, reference.Get(), scene.constants.Get(), {scene.id.view.Get()}, {truth.uav.Get(), truth_id.uav.Get()},
        groups_x, groups_y);
    const auto march = [&](size_t index, const Buffer& out) {
      constexpr std::array<UINT, 4> ZERO = {};
      context->ClearUnorderedAccessViewUint(counters.uav.Get(), ZERO.data());
      Run(context, marches[index].Get(), scene.constants.Get(),
          {scene.normal.view.Get(), scene.id.view.Get(), truth.view.Get(), truth_id.view.Get(), nullptr, nullptr,
           nullptr, nullptr, nullptr, nullptr, scene.pyramid.Get()},
          {out.uav.Get(), counters.uav.Get()}, groups_x, groups_y);
      return Read<UINT>(device, context, counters.buffer.Get(), COUNTERS);
    };
    const auto apart = [&]() {
      constexpr std::array<UINT, 4> ZERO = {};
      context->ClearUnorderedAccessViewUint(compared.uav.Get(), ZERO.data());
      const UINT pixels = static_cast<UINT>(view.constants.view_size[0] * view.constants.view_size[1]);
      Run(context, compare.Get(), scene.constants.Get(), {out_a.view.Get(), out_b.view.Get()},
          {nullptr, compared.uav.Get()}, (pixels + 63) / 64, 1);
      return Read<UINT>(device, context, compared.buffer.Get(), 4);
    };
    std::printf("%s (%gx%g view)\n", view.name, view.constants.view_size[0], view.constants.view_size[1]);
    std::vector<UINT> t0;
    for (size_t index = 0; index < judged; ++index) {
      const Candidate& candidate = candidates[index];
      const auto numbers = march(index, (index == 0) ? out_a : out_b);
      if (index == 0) t0 = numbers;
      for (int band = 0; band < BANDS; ++band) {
        for (int k = 0; k < CLASSES; ++k) {
          table << view.name << '\t' << candidate.name << '\t' << BAND_NAMES[band] << '\t' << CLASS_NAMES[k];
          for (int quantity = 0; quantity < QUANTITIES; ++quantity) {
            const UINT value = numbers[(((band * CLASSES) + k) * QUANTITIES) + quantity];
            table << '\t' << ((quantity >= 3) ? value / 256. : static_cast<double>(value));
          }
          table << '\n';
        }
      }
      const double hole = Sum(numbers, 4) / 256.;
      const double hole_even = Sum(numbers, 5) / 256.;
      const double streak = Sum(numbers, 6) / 256.;
      std::printf(
          "   %-6s px %.0f visible %.0f correct %.0f found %.0f hole %.0f (even rows %.0f, odd %.0f) streak %.0f;"
                  " bands hole/streak:", candidate.name.c_str(), Sum(numbers, 0), Sum(numbers, 1), Sum(numbers, 2),
                  Sum(numbers, 3) / 256., hole, hole_even, hole - hole_even, streak);
      for (int band = 0; band < BANDS; ++band) {
        std::printf(" %s %.0f/%.0f", BAND_NAMES[band], Sum(numbers, 4, band) / 256., Sum(numbers, 6, band) / 256.);
      }
      std::printf("\n");
      if (view.constants.kind == 1) {
        tw_totals[candidate.name][0] += hole;
        tw_totals[candidate.name][1] += streak;
      }
      if (units && (candidate.name.ends_with(" D0") || candidate.name.starts_with("T8") || candidate.name.starts_with("T9"))) {
        const double hole_share = hole / (Sum(t0, 4) / 256.);
        const double streak_share = streak / (Sum(t0, 6) / 256.);
        as_good.try_emplace(candidate.name, true).first->second &= hole_share <= 1.05 && streak_share <= 1.05;
        std::printf("   %s / T0: hole %.3f, streak %.3f\n", candidate.name.c_str(), hole_share, streak_share);
      }
      if (candidate.name == "NR D1") {
        const auto moved = apart();
        float largest = 0.f;
        std::memcpy(&largest, &moved[2], sizeof(largest));
        std::printf(
            "   G2: no halvings vs T0: %u pixels apart (%u with another confidence), largest hit move %.3f texels\n",
                    moved[0], moved[1], largest);
        table << view.name << "\tG2\tpixels_apart " << moved[0] << "\tconfidence_apart " << moved[1]
              << "\tlargest_move_texels " << largest << '\n';
      }
    }
    // A/A: T0 again into out_b.
    const auto again = march(0, out_b);
    const auto same = apart();
    Check(same[0] == 0 && again == t0, (std::string("T0 twice bit-equal (A/A), ") + view.name).c_str());
    Check(Sum(t0, 1) > 0., (std::string("the view has visible reflections, ") + view.name).c_str());

    if (units) {
      const double reflecting = Sum(t0, 0);
      std::array<std::vector<UINT>, UNITS_ROWS> rows;
      for (size_t row = 0; row < rows.size(); ++row) {
        march(judged + row, out_b);
        rows[row] = apart();
        std::printf("   %s: %u of %.0f pixels apart from the metre world's (%.4f %%), %u to see (%.4f %%), largest hit move %.3f texels\n",
                    candidates[judged + row].name.c_str(), rows[row][0], reflecting, 100. * rows[row][0] / reflecting, rows[row][3],
                    100. * rows[row][3] / reflecting, std::bit_cast<float>(rows[row][2]));
      }
      Check(rows[EXACT][0] == 0, (std::string("1/32 unit a metre: the metre world's march to the bit, ") + view.name).c_str());
      for (const size_t measure : {size_t{0}, size_t{3}}) {
        Check(rows[MAP][measure] / reflecting <= (2. * rows[NEAR_ONE][measure] / reflecting) + 0.001,
              (std::string("0.04 units a metre: at most 2 x 1.04's share + 0.1 %, ") + ((measure == 0) ? "pixels apart, " : "pixels to see, ") + view.name).c_str());
      }
      Check(rows[FIELD_ONE][3] > 0, (std::string("CONTROL: a map's march with the field 1 is seen, ") + view.name).c_str());
      Check(rows[FIELD_ZERO][3] > 0, (std::string("CONTROL: a map's march with the field 0 is seen, ") + view.name).c_str());
    }

    // The 512-pixel double-precision cross-check of the references, once (the 30 m view at 100 %).
    if (!cross_checked && view.constants.kind == 1 && view.constants.camera[1] == 30.f
        && view.constants.view_size[0] == static_cast<float>(WIDTH)) {
      cross_checked = true;
      const auto ids = Read<UINT>(device, context, truth_id.texture.Get(), static_cast<size_t>(WIDTH) * HEIGHT,
                                  WIDTH * 4);
      const auto hits = Read<std::array<float, 4>>(device, context, truth.texture.Get(),
                                                   static_cast<size_t>(WIDTH) * HEIGHT, WIDTH * 16);
      std::vector<size_t> reflecting;
      for (size_t pixel = 0; pixel < ids.size(); ++pixel) {
        if ((ids[pixel] & 0x200u) != 0u) reflecting.push_back(pixel);
      }
      int ids_apart = 0;
      int distances_apart = 0;
      const size_t samples = std::min<size_t>(512, reflecting.size());
      for (size_t sample = 0; sample < samples; ++sample) {
        const size_t pixel = reflecting[(sample * reflecting.size()) / samples];
        const auto [id, distance] = MirrorDouble(view.constants, static_cast<UINT>(pixel % WIDTH),
                                                 static_cast<UINT>(pixel / WIDTH));
        if (id != (ids[pixel] & 0xFFu)) {
          ++ids_apart;
        } else if (id != 0 && std::abs(distance - hits[pixel][2]) > (1e-4 * distance) + 1e-3) {
          ++distances_apart;
        }
      }
      std::printf(
          "   cross-check: %zu of %zu reflecting pixels in double precision: %d ids apart, %d distances apart\n",
                  samples, reflecting.size(), ids_apart, distances_apart);
      Check(samples == 512 && ids_apart <= 2 && distances_apart == 0,
            "the GPU references equal a double-precision trace (512 pixels; <= 2 ids apart at grazing box edges)");
    }
  }
  if (!smoke) {
    std::printf("Total War views, hole / streak mass:");
    for (const auto& [name, totals] : tw_totals) std::printf(" %s %.0f/%.0f", name.c_str(), totals[0], totals[1]);
    std::printf("\n");
    if (sweep == Sweep::WHOLE) {
      const auto least = std::ranges::min_element(candidates, {}, [&](const Candidate& candidate) {
        return candidate.name.starts_with("W") ? tw_totals[candidate.name][0] + tw_totals[candidate.name][1] : 1e30;
      });
      std::printf("VERDICT whole march: %s, hole + streak %.0f\n", least->name.c_str(), tw_totals[least->name][0] + tw_totals[least->name][1]);
      return;
    }
    Check(tw_totals["T4 D1"][0] > tw_totals["T0 D1"][0], "CONTROL: T4 (AMD's 0.015) more hole mass than T0");
    Check(tw_totals["T5 D1"][1] > tw_totals["T0 D1"][1], "CONTROL: T5 (1e6) more streak mass than T0");
    for (const auto& [name, good] : as_good) std::printf("VERDICT %s (R-2800): %s\n", name.c_str(), good ? "AS GOOD AS T0" : "NOT AS GOOD AS T0");
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repo root> [<base root>] [--g1 | --units | --whole]\n");
    return 2;
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1,
                               D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  const std::filesystem::path root = argv[1];
  std::filesystem::path base_root;
  std::optional<Sweep> sweep;
  for (int index = 2; index < argc; ++index) {
    if (std::string(argv[index]) == "--g1") {
      sweep = Sweep::FORMS;
    } else if (std::string(argv[index]) == "--units") {
      sweep = Sweep::UNITS;
    } else if (std::string(argv[index]) == "--whole") {
      sweep = Sweep::WHOLE;
    } else {
      base_root = argv[index];
    }
  }
  const std::filesystem::path path = root / "test\\tw_sssr_hits\\sssr_hits.cs_5_0.hlsl";
  const auto today = Compile(device.Get(), path, "main", {});
  const auto control = Compile(device.Get(), path, "main", {{"FFX_SSSR_CONTROL_CAP_ENDED_HITS", "1"}});
  const SceneShaders scene_shaders = {
      .scene = Compile(device.Get(), root / "test\\tw_sssr_hits\\g1_scene.cs_5_0.hlsl", "main", {}),
      .copy = Compile(device.Get(), root / "src\\games\\twattila\\ssr_hiz_copy.cs_5_0.hlsl", "main", {}),
      .reduce = Compile(device.Get(), root / "src\\games\\twattila\\ssr_hiz_reduce.cs_5_0.hlsl", "main", {})};
  if (today == nullptr || control == nullptr || scene_shaders.scene == nullptr || scene_shaders.copy == nullptr
      || scene_shaders.reduce == nullptr) {
    return 1;
  }
  ComPtr<ID3D11ComputeShader> base_today;
  if (!base_root.empty()) {
    base_today = Compile(device.Get(), base_root / "test\\tw_sssr_hits\\sssr_hits.cs_5_0.hlsl", "main", {});
    if (base_today == nullptr) return 1;
  }
  // The old checks' march (sssr_hits.cs) over a scene: u0 per pixel.
  const auto march_over = [&](const View& view) {
    const Scene scene = MakeScene(device.Get(), context.Get(), scene_shaders, view);
    const D3D11_BUFFER_DESC constants_desc = {
        .ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> constants;
    Must(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()), "the constants");
    const Buffer out = MakeBuffer(device.Get(), view.width * view.height, false);
    return [=, &device, &context](ID3D11ComputeShader* shader, UINT cap) {
      const Constants values = {
          .projection = {view.constants.projection[0], view.constants.projection[1], DEPTH_A, DEPTH_B},
          .width = view.width, .height = view.height, .cap = cap, .long_cap = 512};
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      Run(context.Get(), shader, constants.Get(),
          {scene.normal.view.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
           scene.pyramid.Get()},
          {out.uav.Get()}, (view.width + 7) / 8, (view.height + 7) / 8);
      return Read<std::array<float, 4>>(device.Get(), context.Get(), out.buffer.Get(),
                                        static_cast<size_t>(view.width) * view.height);
    };
  };

  {
    const auto run = march_over(MakeView("old 4K", WIDTH, HEIGHT, 1.f, 0, TAN_HALF_Y, 0.f, 0.f));
    for (const UINT cap : {8u, 64u}) {
      std::printf("step cap %u\n", cap);
      const auto fixed = run(today.Get(), cap);
      const auto amd = run(control.Get(), cap);
      int traced = 0;
      int ran_out = 0;
      int ran_out_moved = 0;
      int amd_valid = 0;
      int amd_taken = 0;
      int fixed_taken = 0;
      int hits_moved = 0;
      int others_apart = 0;
      int endless_taken = 0;
      for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
        if (fixed[pixel][0] < 0.f) continue;
        ++traced;
        amd_valid += (amd[pixel][3] != 0.f) ? 1 : 0;
        endless_taken += (fixed[pixel][3] >= 2.f) ? 1 : 0;
        if (fixed[pixel][0] != 0.f) {
          ++ran_out;
          ran_out_moved += (fixed[pixel][2] == 0.f) ? 1 : 0;
          amd_taken += (amd[pixel][1] > 0.f) ? 1 : 0;
          fixed_taken += (fixed[pixel][1] > 0.f) ? 1 : 0;
        } else {
          hits_moved += (fixed[pixel][2] == 0.f) ? 1 : 0;
          others_apart += (std::memcmp(&fixed[pixel][1], &amd[pixel][1], sizeof(float)) != 0) ? 1 : 0;
        }
      }
      std::printf(
          "   %d rays traced; %d (%.1f%%) ran out of steps (%d of them end elsewhere at 512 steps); AMD's valid_hit "
          "true for %d\n",
          traced, ran_out, 100.0 * ran_out / std::max(traced, 1), ran_out_moved, amd_valid);
      std::printf(
          "   rays that ran out of steps with confidence > 0: CONTROL (AMD's) %d (%.2f%% of the rays), today's %d\n",
          amd_taken, 100.0 * amd_taken / std::max(traced, 1), fixed_taken);
      std::printf("   the other rays: %d end elsewhere at 512 steps, %d confidences apart from the control's\n",
                  hits_moved, others_apart);
      if (base_today != nullptr) {
        const auto base = run(base_today.Get(), cap);
        size_t apart = 0;
        for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
          apart += (std::memcmp(&fixed[pixel], &base[pixel], 16) != 0) ? 1 : 0;
        }
        std::printf("   R1: %zu pixels apart from the base tree's\n", apart);
        Check(apart == 0, "R1: the march equal to the base tree's to the bit");
      }
      Check(endless_taken == 0, "no hit at infinite depth has any confidence");
      if (cap != 8u) continue;
      Check(traced > 10000 * AREA_OVER_BEFORE, "the ground's rays traced");
      Check(amd_valid == traced, "AMD's valid_hit true for every ray (its check is dead)");
      Check(ran_out > 100 * AREA_OVER_BEFORE, "rays that ran out of steps at cap 8");
      Check(amd_taken > 0, "CONTROL: AMD's takes some of them (must, else the scene shows nothing)");
      Check(fixed_taken == 0, "today's takes none of them");
      Check(hits_moved == 0, "a ray that found its hit ends where the 512-step march ends");
      Check(others_apart == 0, "every other ray's confidence the control's to the bit");
    }
  }
  if (!base_root.empty()) {
    // R1 at an odd size whose pyramid needs max(..., 1) (R-088 key SHOULD 1).
    const auto run = march_over(MakeView("old odd", ODD_WIDTH, ODD_HEIGHT, 1.f, 0, TAN_HALF_Y, 0.f, 0.f));
    for (const UINT cap : {8u, 64u}) {
      const auto fixed = run(today.Get(), cap);
      const auto base = run(base_today.Get(), cap);
      size_t apart = 0;
      for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
        apart += (std::memcmp(&fixed[pixel], &base[pixel], 16) != 0) ? 1 : 0;
      }
      std::printf("%u x %u, step cap %u: R1: %zu pixels apart from the base tree's\n", ODD_WIDTH, ODD_HEIGHT, cap,
                  apart);
      Check(apart == 0, "R1: the march equal to the base tree's to the bit (odd size, max(..., 1) reached)");
    }
    ResolveProof(device.Get(), context.Get(), root, base_root);
  }
  if (sweep) G1(device.Get(), context.Get(), root, scene_shaders, *sweep);
  std::printf("%s\n", (failures == 0) ? "ALL OK" : "FAILED");
  return (failures == 0) ? 0 : 1;
}
