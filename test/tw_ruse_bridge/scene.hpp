// What R.U.S.E.'s bridge tests share (tests.cpp, scale.cpp): the two devices, the trace camera's ground quad drawn by the
// census VS, the reads back and the small shaders.
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <embed/bridge_prepare.h>
#include <embed/bridge_quad.h>
#include <embed/bridge_writeback.h>
#include <embed/fg_hdr10.h>
#include <embed/swap_chain_proxy_pixel_shader_dx11.h>
#include <embed/swap_chain_proxy_vertex_shader_dx11.h>
// Before bridge.hpp (utils/gpu_fence.hpp's <ntstatus.h> makes the EXCEPTION_* codes NTSTATUS: its exception switch's
// cases narrow to DWORD), as addon.cpp has it (through twattila/frame_generation.hpp).
#include "src/games/twattila/device_loss.hpp"
#include "src/games/ruse/bridge.hpp"
#include "src/games/ruse/ray_tracing.hpp"
#include "src/games/ruse/shared.h"
#include "src/utils/vtable.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
#include "test/tw_ruse_bridge/trace_camera.h"

static std::vector<std::string> logged;
extern "C" __declspec(dllexport) const char* const NAME = "R.U.S.E. bridge test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  logged.emplace_back(message);
}

using Microsoft::WRL::ComPtr;
namespace bridge = ruse::bridge;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

using ruse_trace::RENDER_DT;
using ruse_trace::VIEW_PROJECTION;
// The back buffer's size, and the size the scene is drawn at: the same, or below it as under the game's Render size
// reduction (run.ps1 -RenderWidth: a build whose every test runs with the upscaler's input smaller than its output).
constexpr UINT DISPLAY_WIDTH = ruse_trace::WIDTH;
constexpr UINT DISPLAY_HEIGHT = ruse_trace::HEIGHT;
#ifdef RUSE_TEST_RENDER_WIDTH
constexpr UINT WIDTH = RUSE_TEST_RENDER_WIDTH;
constexpr UINT HEIGHT = WIDTH * 9 / 16;
#else
constexpr UINT WIDTH = DISPLAY_WIDTH;
constexpr UINT HEIGHT = DISPLAY_HEIGHT;
#endif
// The scene was laid out at 256 x 144 (R-631 moved it to the trace's 3840 x 2160): its screen positions and distances x
// SCENE_SCALE, its pixel counts x SCENE_AREA, the same scene in parts of the frame.
constexpr UINT SCENE_SCALE = WIDTH / 256;
constexpr size_t SCENE_AREA = size_t{SCENE_SCALE} * SCENE_SCALE;
static_assert(WIDTH == 256 * SCENE_SCALE && HEIGHT == 144 * SCENE_SCALE);
constexpr D3DFORMAT INTZ = static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z'));

using Matrix = std::array<double, 16>;  // row-major: clip_i = row_i . position
using Vector = std::array<double, 4>;

static Vector Transform(const Matrix& m, const Vector& v) {
  Vector result = {};
  for (int row = 0; row < 4; ++row) {
    for (int k = 0; k < 4; ++k) result[row] += m[(row * 4) + k] * v[k];
  }
  return result;
}

static Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) result[(row * 4) + column] += a[(row * 4) + k] * b[(k * 4) + column];
    }
  }
  return result;
}

static Matrix Inverse(Matrix m) {
  Matrix result = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(m[(row * 4) + column]) > std::abs(m[(pivot * 4) + column])) pivot = row;
    }
    for (int k = 0; k < 4; ++k) {
      std::swap(m[(column * 4) + k], m[(pivot * 4) + k]);
      std::swap(result[(column * 4) + k], result[(pivot * 4) + k]);
    }
    const double scale = 1.0 / m[(column * 4) + column];
    for (int k = 0; k < 4; ++k) {
      m[(column * 4) + k] *= scale;
      result[(column * 4) + k] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[(row * 4) + column];
      for (int k = 0; k < 4; ++k) {
        m[(row * 4) + k] -= factor * m[(column * 4) + k];
        result[(row * 4) + k] -= factor * result[(column * 4) + k];
      }
    }
  }
  return result;
}

// Float constants as the shader sees them, and back as doubles for the CPU's side of a check.
static std::array<float, 16> ToFloat(const Matrix& m) {
  std::array<float, 16> result = {};
  std::ranges::transform(m, result.begin(), [](double value) { return static_cast<float>(value); });
  return result;
}

static Matrix ToDouble(const std::array<float, 16>& m) {
  Matrix result = {};
  std::ranges::copy(m, result.begin());
  return result;
}

static Vector Unproject(const Matrix& inverse, double x, double y, double z) {
  const Vector world = Transform(inverse, {x, y, z, 1});
  return {world[0] / world[3], world[1] / world[3], world[2] / world[3], 1};
}

// The ground quad (the census VS maps SHORT4 0..32767 into WorldBoundingBox c11-c12): a square on the plane z = height,
// 15,000 units in front of the near plane along the view's centre, its half size the view's half height there (seen
// at the camera's 13.6 degree pitch it covers about a sixth of the frame).
struct Ground {
  std::array<float, 4> box_min = {};
  std::array<float, 4> box_max = {};
  double height = 0;
};

static Ground MakeGround(const Matrix& inverse) {
  const Vector near_point = Unproject(inverse, 0, 0, 0);
  const Vector far_point = Unproject(inverse, 0, 0, 1);
  std::array<double, 3> direction = {far_point[0] - near_point[0], far_point[1] - near_point[1], far_point[2] - near_point[2]};
  const double length = std::sqrt((direction[0] * direction[0]) + (direction[1] * direction[1]) + (direction[2] * direction[2]));
  for (double& axis : direction) axis /= length;
  constexpr double DISTANCE = 15000;
  const double half = (DISTANCE + 5000) * 0.414;
  const std::array<double, 3> hit = {near_point[0] + (DISTANCE * direction[0]), near_point[1] + (DISTANCE * direction[1]),
                                     near_point[2] + (DISTANCE * direction[2])};
  return {
      .box_min = {static_cast<float>(hit[0] - half), static_cast<float>(hit[1] - half), static_cast<float>(hit[2]), 1.f},
      .box_max = {static_cast<float>(hit[0] + half), static_cast<float>(hit[1] + half), static_cast<float>(hit[2]), 1.f},
      .height = static_cast<float>(hit[2]),
  };
}

// Where a D3D9 pixel centre's ray (ndc = 2 x pixel / size - 1) meets the ground's plane, and how far inside the quad
// that is in parts of its size (negative: outside; near 0 the coverage is the rasterizer's call).
struct GroundHit {
  Vector point = {};
  double inside = -1;
};

static GroundHit HitGround(const Matrix& inverse, const Ground& ground, UINT x, UINT y, UINT width = WIDTH, UINT height = HEIGHT) {
  const double ndc_x = (2.0 * x / width) - 1.0;
  const double ndc_y = 1.0 - (2.0 * y / height);
  const Vector a = Unproject(inverse, ndc_x, ndc_y, 0);
  const Vector b = Unproject(inverse, ndc_x, ndc_y, 1);
  const double s = (ground.height - a[2]) / (b[2] - a[2]);
  if (s < 0 || s > 1) return {};
  const Vector point = {a[0] + (s * (b[0] - a[0])), a[1] + (s * (b[1] - a[1])), ground.height, 1};
  const double size_x = ground.box_max[0] - ground.box_min[0];
  const double size_y = ground.box_max[1] - ground.box_min[1];
  return {
      .point = point,
      .inside = std::min({(point[0] - ground.box_min[0]) / size_x, (ground.box_max[0] - point[0]) / size_x,
                          (point[1] - ground.box_min[1]) / size_y, (ground.box_max[1] - point[1]) / size_y}),
  };
}

struct Devices {
  HWND window = nullptr;
  ComPtr<IDirect3D9Ex> d3d9;
  ComPtr<IDirect3DDevice9Ex> host;
  ComPtr<ID3D11Device> proxy;
  ComPtr<ID3D11DeviceContext> context;
};

// `behavior`: the device's flags; the game's own are D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE |
// D3DCREATE_FPU_PRESERVE (0x52), which answers no Get call for most states.
static Devices MakeDevices(DWORD behavior = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE) {
  Devices devices;
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"ruse_bridge_test"};
  RegisterClassW(&window_class);
  // The devices' bootstrap: no test reads the window or the D3D9 back buffer (the bridge's targets are frame-sized);
  // the back buffer frame-sized as the game's, test 8 sizes the window to the frame for frame generation.
  devices.window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                                   window_class.hInstance, nullptr);
  REQUIRE(devices.window != nullptr);
  REQUIRE(SUCCEEDED(Direct3DCreate9Ex(D3D_SDK_VERSION, devices.d3d9.GetAddressOf())));
  D3DPRESENT_PARAMETERS parameters = {.BackBufferWidth = DISPLAY_WIDTH, .BackBufferHeight = DISPLAY_HEIGHT,
                                      .BackBufferFormat = D3DFMT_A8R8G8B8, .BackBufferCount = 1,
                                      .SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = devices.window,
                                      .Windowed = TRUE};
  REQUIRE(SUCCEEDED(devices.d3d9->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, devices.window,
                                                 behavior,
                                                 &parameters, nullptr, devices.host.GetAddressOf())));
  // Shared handles open only on the adapter that made them.
  LUID luid = {};
  REQUIRE(SUCCEEDED(devices.d3d9->GetAdapterLUID(D3DADAPTER_DEFAULT, &luid)));
  ComPtr<IDXGIFactory1> factory;
  REQUIRE(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))));
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT index = 0; factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++index) {
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (desc.AdapterLuid.LowPart == luid.LowPart && desc.AdapterLuid.HighPart == luid.HighPart) break;
  }
  REQUIRE(adapter != nullptr);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                                      devices.proxy.GetAddressOf(), nullptr, devices.context.GetAddressOf())));
  return devices;
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* profile) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), "test", nullptr, nullptr, "main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed");
    std::exit(1);
  }
  return code;
}

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A D3D9 render target's pixels (GetRenderTargetData into system memory), 4 bytes or `pixel_bytes` each.
static std::vector<uint8_t> ReadHost(IDirect3DDevice9Ex* host, IDirect3DSurface9* surface, UINT pixel_bytes) {
  D3DSURFACE_DESC desc = {};
  surface->GetDesc(&desc);
  ComPtr<IDirect3DSurface9> copy;
  REQUIRE(SUCCEEDED(host->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, copy.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(host->GetRenderTargetData(surface, copy.Get())));
  D3DLOCKED_RECT locked = {};
  REQUIRE(SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY)));
  std::vector<uint8_t> pixels(static_cast<size_t>(desc.Width) * desc.Height * pixel_bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(pixels.data() + (static_cast<size_t>(y) * desc.Width * pixel_bytes), static_cast<const uint8_t*>(locked.pBits) + (y * locked.Pitch),
                static_cast<size_t>(desc.Width) * pixel_bytes);
  }
  copy->UnlockRect();
  return pixels;
}

// A D3D11 texture's pixels through a staging copy, `pixel_bytes` each.
static std::vector<uint8_t> ReadProxy(const Devices& devices, ID3D11Texture2D* texture, UINT pixel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  devices.context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(devices.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<uint8_t> pixels(static_cast<size_t>(desc.Width) * desc.Height * pixel_bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(pixels.data() + (static_cast<size_t>(y) * desc.Width * pixel_bytes), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch),
                static_cast<size_t>(desc.Width) * pixel_bytes);
  }
  devices.context->Unmap(staging.Get(), 0);
  return pixels;
}

static float Half(const std::vector<uint8_t>& pixels, size_t index) {
  uint16_t value = 0;
  std::memcpy(&value, pixels.data() + (index * 2), 2);
  return DirectX::PackedVector::XMConvertHalfToFloat(value);
}

static float Float(const std::vector<uint8_t>& pixels, size_t index) {
  float value = 0;
  std::memcpy(&value, pixels.data() + (index * 4), 4);
  return value;
}

// 10-bit codes of a packed pixel in the order red, green, blue (A2R10G10B10: red in bits 20-29; A2B10G10R10: in 0-9).
static std::array<uint32_t, 3> Codes(uint32_t pixel, D3DFORMAT format) {
  const std::array<uint32_t, 3> fields = {(pixel >> 20) & 1023u, (pixel >> 10) & 1023u, pixel & 1023u};
  if (format == D3DFMT_A2R10G10B10) return fields;
  return {fields[2], fields[1], fields[0]};
}

static uint32_t Pack(const std::array<uint32_t, 3>& codes, D3DFORMAT format) {
  if (format == D3DFMT_A2R10G10B10) return (3u << 30) | (codes[0] << 20) | (codes[1] << 10) | codes[2];
  return (3u << 30) | (codes[2] << 20) | (codes[1] << 10) | codes[0];
}

static ComPtr<IDirect3DTexture9> MakeTarget(IDirect3DDevice9Ex* host, D3DFORMAT format, UINT usage = D3DUSAGE_RENDERTARGET,
                                            UINT width = WIDTH, UINT height = HEIGHT) {
  ComPtr<IDirect3DTexture9> texture;
  if (FAILED(host->CreateTexture(width, height, 1, usage, format, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr))) return nullptr;
  return texture;
}

static ComPtr<IDirect3DSurface9> Level(IDirect3DTexture9* texture) {
  ComPtr<IDirect3DSurface9> surface;
  REQUIRE(SUCCEEDED(texture->GetSurfaceLevel(0, surface.GetAddressOf())));
  return surface;
}

// The scene's size changed, as addon.cpp's ChangeRenderSize (the patched shaders' texel size is the add-on's).
static void ChangeRenderSize(IDirect3DDevice9* host, UINT width, UINT height) {
  if (width == bridge::state.width && height == bridge::state.height) return;
  ruse::ray_tracing::ReleaseHost(host);
  bridge::SetRenderSize(host, width, height);
}

// A command list with the game's bound shaders (renodx::utils::state GetCurrentShaderHash).
struct GameList : mock::CommandList {
  renodx::utils::state::internal::CommandListState<reshade::api::device_api::d3d9> bound;
  renodx::utils::pipeline::PipelineInfo vertex_shader;
  renodx::utils::pipeline::PipelineInfo pixel_shader;
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    *data = std::memcmp(guid, &__uuidof(renodx::utils::state::internal::CommandListStateHandle), sizeof(GUID)) == 0 ? reinterpret_cast<uint64_t>(&bound.handle) : 0u;
  }
  void Bind(uint32_t vertex_hash, uint32_t pixel_hash = 0) {
    using reshade::api::pipeline_stage;
    for (const auto& [stage, info, hash] : {std::tuple{pipeline_stage::vertex_shader, &vertex_shader, vertex_hash},
                                            std::tuple{pipeline_stage::pixel_shader, &pixel_shader, pixel_hash}}) {
      info->shader_details.clear();
      info->shader_details.push_back({.shader_hash = hash, .stage = stage});
      bound.snapshot.bound_pipeline_infos[renodx::utils::pipeline::GetShaderStageIndex(stage)] = info;
    }
  }
};

// 4-byte pixels into a render-target texture through a system-memory copy.
static void Fill(IDirect3DDevice9Ex* host, IDirect3DTexture9* texture, D3DFORMAT format, const std::vector<uint32_t>& pixels) {
  ComPtr<IDirect3DTexture9> upload;
  REQUIRE(SUCCEEDED(host->CreateTexture(WIDTH, HEIGHT, 1, 0, format, D3DPOOL_SYSTEMMEM, upload.GetAddressOf(), nullptr)));
  D3DLOCKED_RECT locked = {};
  REQUIRE(SUCCEEDED(upload->LockRect(0, &locked, nullptr, 0)));
  for (UINT y = 0; y < HEIGHT; ++y) {
    std::memcpy(static_cast<uint8_t*>(locked.pBits) + (y * locked.Pitch), pixels.data() + (static_cast<size_t>(y) * WIDTH), WIDTH * 4);
  }
  upload->UnlockRect(0);
  REQUIRE(SUCCEEDED(host->UpdateTexture(upload.Get(), texture)));
}

// The box's corners as the game's SHORT4 (32767: its far side): the ground's, and a wall's on the box's near x, standing.
constexpr std::array<int16_t, 16> GROUND_QUAD = {0, 0, 0, 1, 32767, 0, 0, 1, 0, 32767, 0, 1, 32767, 32767, 0, 1};
constexpr std::array<int16_t, 16> WALL_QUAD = {0, 0, 0, 1, 0, 32767, 0, 1, 0, 0, 32767, 1, 0, 32767, 32767, 1};

// The game's ground draw: the census VS with `vertex_camera` in c0-c3 (or what OnDraw left there when null), c8-c10 rows
// 0, 1 and 3 of `unjittered` (the jitter test's PS reads texcoord1 - texcoord2 over texcoord2.z = clip.w), the box in
// c11-c12; depth tested and written when a depth is bound.
struct GroundDraw {
  ComPtr<IDirect3DVertexShader9> shader;
  ComPtr<IDirect3DVertexDeclaration9> layout;
};

static void DrawGround(IDirect3DDevice9Ex* host, const GroundDraw& draw, IDirect3DPixelShader9* pixel_shader, const Ground& ground,
                       const std::array<float, 16>* vertex_camera, const std::array<float, 16>& unjittered,
                       const std::array<int16_t, 16>& corners = GROUND_QUAD) {
  host->SetVertexShader(draw.shader.Get());
  host->SetPixelShader(pixel_shader);
  host->SetVertexDeclaration(draw.layout.Get());
  if (vertex_camera != nullptr) host->SetVertexShaderConstantF(0, vertex_camera->data(), 4);
  constexpr std::array<float, 16> SUN_VIEW = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  host->SetVertexShaderConstantF(4, SUN_VIEW.data(), 4);
  host->SetVertexShaderConstantF(8, unjittered.data(), 1);
  host->SetVertexShaderConstantF(9, unjittered.data() + 4, 1);
  host->SetVertexShaderConstantF(10, unjittered.data() + 12, 1);
  host->SetVertexShaderConstantF(11, ground.box_min.data(), 1);
  host->SetVertexShaderConstantF(12, ground.box_max.data(), 1);
  host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
  host->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
  // D3D9 draws only inside a scene (D3DERR_INVALIDCALL outside): in the game the bridge's passes are in the game's.
  host->BeginScene();
  host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners.data(), 4 * sizeof(int16_t));
  host->EndScene();
}

constexpr char JITTER_PS[] = R"(
float4 main(float3 current : TEXCOORD1, float3 previous : TEXCOORD2) : COLOR0 {
  return float4((current.xy - previous.xy) / previous.z, previous.z, 1);
})";

// 6c's boxes: world positions through c0-c3 (rows acting on column vectors).
constexpr char BENDBOX_VS[] = R"(
float4 rows[4] : register(c0);
float4 main(float3 position : POSITION) : POSITION {
  const float4 world = float4(position, 1);
  return float4(dot(rows[0], world), dot(rows[1], world), dot(rows[2], world), dot(rows[3], world));
})";

// 6d's light-space ramp: clip xy as the light's projected position (z 0.5: the receivers), no motion.
constexpr char LIGHT_RAMP_VS[] = R"(
struct Out {
  float4 position : POSITION;
  float4 light : TEXCOORD0;
  float3 current : TEXCOORD1;
  float3 previous : TEXCOORD2;
};
Out main(float3 position : POSITION) {
  Out o;
  o.position = float4(position.xy, 0.5, 1);
  o.light = float4(position.xy, 0.5, 1);
  o.current = float3(0, 0, 1);
  o.previous = float3(0, 0, 1);
  return o;
})";

constexpr char FLAT_PS[] = R"(
float4 colour : register(c0);
float4 main() : COLOR0 { return colour; })";

constexpr char GUIDE_PS[] = R"(
float4 outputs[4] : register(c0);
struct Output {
  float4 colour : COLOR0;
  float4 albedo : COLOR1;
  float4 normal : COLOR2;
  float4 water : COLOR3;
};
Output main() {
  Output output;
  output.colour = outputs[0];
  output.albedo = outputs[1];
  output.normal = outputs[2];
  output.water = outputs[3];
  return output;
})";

// SetSamplerState as the add-on hooks it (addon.cpp SetNativeSamplerState).
using SetSamplerStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
static SetSamplerStateFn original_set_sampler_state = nullptr;
static HRESULT STDMETHODCALLTYPE SetNativeSamplerState(IDirect3DDevice9* native, DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) {
  if (type == D3DSAMP_MIPMAPLODBIAS) {
    value = ruse::bridge::SamplerBias(sampler, value);
  }
  return original_set_sampler_state(native, sampler, type, value);
}
