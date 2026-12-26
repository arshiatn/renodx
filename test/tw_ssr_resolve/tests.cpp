// R-690's G3 (plan_1117\designs\d9_sssr_vs_ffx.md 5.2, 6): twattila's ssr_resolve.cs (the Reflection Denoiser and the
// Half / Quarter fill, from this tree) on 64 frames of a 4K water view made on the GPU (g3.cs main: the inputs the
// reflection draw hands it, and the exact frame: the reflection's mean over the game's jitter, no noise), each output
// judged against the exact frame (g3.cs metrics).
// tests.exe <repo root> [edge]   (edge: the bars EDGE alone)
// EDGE (R-2340a N8): at 50 % the denoiser's result does not hang on what the history's texture holds past the frame's part, with the
// last frame a third of a pixel to the right and below; at 100 % it is the sampler's own clamp, within one R16F step. Control: the
// line without the hold hangs on it at 50 %.
// Frames: still camera to 31 (a rider moving 0.25 m a frame all along), a 0.2 degree a frame pan from 32, a ship
// entering at 40 (10 m a frame, stops at 48: covers and uncovers the backdrop), a camera cut at 52 (100 m sideways).
// The game's noise sources: moving wave normals (a tilt bracket of 0.5 / 2 / 5 degrees a frame until GB-1 reads the
// game's), its ray jitter (ssr00:205-222, a fixed t_jitter until GB-1), Half / Quarter taking turns; "+ noise" arms add
// 10 % white noise on top.
// Arms: A Off (fill only), B today's On, Bc On with a history reset at the cut (S9's fix: does B trail after a cut?),
// C AMD's FidelityFX denoiser path (B2: the resolve's fill, then ssr_dnsr_reproject.cs and ssr_dnsr_temporal.cs over
// twattila/ffx_dnsr, AMD's SDK v1.1.4, MIT, (C) 2024 Advanced Micro Devices, Inc.; roughness 0 = AMD's mirror
// branch), An / Bn / Cn with white noise; at 100 % and 50 % (the view in the textures' top-left) x Every Pixel / Half /
// Quarter x the three wave brackets. In the controls' group also C2 (roughness 0.09 (1 - gloss)), C3 (water's plane
// normal for AMD's reprojection) and C's mutants: C-m1 (disocclusion threshold 0: never resets), C-m2 (no history
// clip), C-m3 (at most 1 sample). Arm C's history choices (hit / surface / rejected surface) per frame are counted.
// Controls: A/A (B twice, C three times, bit-equal), D (B with the history's weight 1: the rider's trailing must rise
// over B's), E (no motion, no noise, no jitter: A equal to the exact frame, B within 1e-3), noise / fill / denoiser /
// cut reset / arm C reached, C-m1's ship trailing and C-m2's rider trailing above C's, and the identity C-id
// (pre-registered 12-04, d9's as_1204 r3 note): AMD's passes a pass-through by callbacks only (sample count 1,
// average = the pixel's own radiance, history clip 1e6); its last frame equals A's to the bit (rgb) wherever A's rgb
// sum >= 1e-4 (AMD's RADIANCE_THRESHOLD writes 0 below it). C-m3's flicker above C's: a post-hoc mutant check,
// replacing "C-m3 within 1e-3 of A" after the 12-04 WARP smoke (at 1 sample AMD's temporal pass still blends
// 1 / (n + 1) of the 8 x 8 average in and clips, and that average carries 30 % of the reprojected history,
// reproject.h:678, so C-m3 is neither arm A nor history-free; its still RMSE against A's is printed).
// Numbers per case (g3_numbers.tsv; per frame g3_frames.tsv, beside the exe): water RMSE on the still frames
// (16-31), flicker (the change from the last frame, 16-31), RMSE during the pan (33-51), the rider's trailing (the
// pixels it left 1-16 frames ago, 16-31), fill RMSE at untraced pixels (16-31), the ship's pixels and those it left
// (41-51) and frames until they are back within 5 % of arm A after it stops (48), water RMSE after the cut (52-55) and
// frames until within 5 % of arm A. RENODX_TW_SSR_RESOLVE_SMOKE=1: one group, 20 frames (a WARP smoke of the code
// only).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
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
#include <numbers>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ssr_shared.hpp"

using Microsoft::WRL::ComPtr;
using tw_ssr_test::Must;
using tw_ssr_test::RelativeInclude;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int FRAMES = 64;
constexpr int SMOKE_FRAMES = 20;
constexpr int QUANTITIES = 11;  // g3.cs metrics
constexpr double ERROR_SCALE = 1048576.;
constexpr float TAN_HALF_Y = 0.41421356f;  // 45 degrees high (the game's fov: GB-1)
constexpr float NEAR_PLANE = 0.25f;
constexpr float FAR_PLANE = 2000.f;
constexpr double DEPTH_A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr double DEPTH_B = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr double CAMERA_HEIGHT = 10.;
constexpr double PITCH_DEGREES = 8.;
constexpr double PAN_DEGREES = 0.2;
constexpr int PAN_FRAME = 32;
constexpr int SHIP_FRAME = 40;
constexpr int SHIP_STOP = 48;
constexpr int CUT_FRAME = 52;
constexpr double CUT_METRES = 100.;
// The water's: its wave normals' tilt and gloss [OURS until GB-1 reads sea1's gbuffer_channel_1].
constexpr float WAVE_TILT = 2.f * std::numbers::pi_v<float> / 180.f;
constexpr float GLOSS = 0.8f;
constexpr float HISTORY_WEIGHT = 0.85f;  // ssr_hiz.hpp's
constexpr float NOISE = 0.1f;

int failures = 0;

void Check(bool condition, const std::string& what) {
  std::printf("   %s: %s\n", condition ? "ok" : "FAIL", what.c_str());
  failures += condition ? 0 : 1;
}

ComPtr<ID3D11ComputeShader> Compile(ID3D11Device* device, const std::filesystem::path& path, const char* entry,
                                    const D3D_SHADER_MACRO* macros = nullptr, const std::pair<std::string, std::string>& change = {}) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  std::ifstream file(path, std::ios::binary);
  std::string source(std::istreambuf_iterator<char>(file), {});
  if (!change.first.empty()) {
    const size_t at = source.find(change.first);
    if (at == std::string::npos || source.find(change.first, at + 1) != std::string::npos) {
      std::printf("FAIL: %s: the text to change is not there exactly once\n", path.filename().string().c_str());
      std::exit(1);
    }
    source.replace(at, change.first.size(), change.second);
  }
  RelativeInclude include(path.parent_path());
  const HRESULT result = D3DCompile(source.data(), source.size(), path.filename().string().c_str(), macros, &include,
                                    entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                                    errors.GetAddressOf());
  if (FAILED(result)) {
    std::printf("FAIL: compile %s: %s\n", path.filename().string().c_str(),
                (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    std::exit(1);
  }
  ComPtr<ID3D11ComputeShader> shader;
  Must(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()),
       "a compute shader");
  return shader;
}

struct Surface {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// The screen's size over `divisor` (AMD's 8 x 8 averages: 8).
Surface MakeSurface(ID3D11Device* device, DXGI_FORMAT format, UINT divisor = 1) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH / divisor, .Height = HEIGHT / divisor, .MipLevels = 1, .ArraySize = 1, .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  Surface surface;
  Must(device->CreateTexture2D(&desc, nullptr, surface.texture.GetAddressOf()), "a test texture");
  Must(device->CreateShaderResourceView(surface.texture.Get(), nullptr, surface.view.GetAddressOf()), "its view");
  Must(device->CreateUnorderedAccessView(surface.texture.Get(), nullptr, surface.uav.GetAddressOf()), "its UAV");
  return surface;
}

ComPtr<ID3D11Buffer> MakeConstants(ID3D11Device* device, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()), "a constant buffer");
  return buffer;
}

// A resource's bytes through a staging copy (a texture's rows packed).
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
    Must(device->CreateTexture2D(&desc, nullptr, reinterpret_cast<ID3D11Texture2D**>(staging.GetAddressOf())),
         "staging");
  }
  context->CopyResource(staging.Get(), resource);
  std::vector<T> values(count);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a readback");
  const size_t rows = (row_bytes == 0) ? 1 : (count * sizeof(T)) / row_bytes;
  const size_t bytes = (row_bytes == 0) ? count * sizeof(T) : row_bytes;
  for (size_t row = 0; row < rows; ++row) {
    std::memcpy(reinterpret_cast<char*>(values.data()) + (row * bytes),
                static_cast<const char*>(mapped.pData) + (row * mapped.RowPitch), bytes);
  }
  context->Unmap(staging.Get(), 0);
  return values;
}

// One dispatch over the whole textures; everything unbound after, so no resource stays bound as both a view and a UAV.
void Run(ID3D11DeviceContext* context, ID3D11ComputeShader* shader, const std::array<ID3D11Buffer*, 3>& constants,
         const std::array<ID3D11ShaderResourceView*, 9>& views, const std::array<ID3D11UnorderedAccessView*, 6>& uavs) {
  constexpr std::array<ID3D11ShaderResourceView*, 9> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 6> NO_UAVS = {};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 3, constants.data());
  context->CSSetShaderResources(0, 9, views.data());
  context->CSSetUnorderedAccessViews(0, 6, uavs.data(), nullptr);
  context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  context->CSSetShaderResources(0, 9, NO_VIEWS.data());
  context->CSSetUnorderedAccessViews(0, 6, NO_UAVS.data(), nullptr);
}

using Matrix = std::array<std::array<double, 4>, 4>;
using Vector3 = std::array<double, 3>;

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) product[row][column] += a[row][k] * b[k][column];
    }
  }
  return product;
}

// Gauss-Jordan with partial pivoting.
Matrix Inverse(Matrix m) {
  Matrix inverse = {};
  for (int index = 0; index < 4; ++index) inverse[index][index] = 1.;
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(m[row][column]) > std::abs(m[pivot][column])) pivot = row;
    }
    std::swap(m[column], m[pivot]);
    std::swap(inverse[column], inverse[pivot]);
    const double scale = 1. / m[column][column];
    for (int k = 0; k < 4; ++k) {
      m[column][k] *= scale;
      inverse[column][k] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[row][column];
      for (int k = 0; k < 4; ++k) {
        m[row][k] -= factor * m[column][k];
        inverse[row][k] -= factor * inverse[column][k];
      }
    }
  }
  return inverse;
}

double Dot(const Vector3& a, const Vector3& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// g3.cs's cbuffer g3.
struct SceneConstants {
  std::array<float, 4> camera;
  std::array<float, 4> right;
  std::array<float, 4> up;
  std::array<float, 4> forward;
  std::array<float, 4> view;
  std::array<float, 4> objects;
  std::array<float, 4> depth;
};

// ssr_resolve.cs's ssr_resolve (ssr_hiz.hpp's ResolveSettings).
struct ResolveSettings {
  std::array<float, 2> size;
  std::array<float, 2> inverse_size;
  float denoise;
  float reset;
  float history_weight;
  float padding;
  std::array<float, 2> texture_inverse_size;
  std::array<float, 2> padding2;
};

// The camera_VS_PS registers ssr_resolve.cs reads (c0 position, c5 projection, c9 view-projection: the previous
// camera's copy, c21 its inverse), column major (fxc's default: register base + column holds that column).
using CameraRegisters = std::array<float, 25 * 4>;

void PutMatrix(float* registers, int base, const Matrix& m) {
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      registers[((base + column) * 4) + row] = static_cast<float>(m[row][column]);
    }
  }
}

// ssr_dnsr_reproject.cs / ssr_dnsr_temporal.cs's cbuffer dnsr (dnsr_shim.hlsli).
struct DnsrConstants {
  // Inverse projection, inverse view, the previous view-projection, the inverse view-projection.
  std::array<float, 64> matrices;
  std::array<float, 2> render_size;
  std::array<float, 2> texture_inverse_size;
  float history_clip;
  float gloss_roughness;
  float plane_normal;
  float max_samples;
  float gloss;
  float frame;
  float first;
  float identity;
};

constexpr float STABILITY = 0.7f;  // [OFFICIAL: SDK v1.1.4 samples/sssr/sssrrendermodule.h:77] history clip weight

struct Arm {
  const char* name;
  float denoise;
  float history_weight;
  bool cut_reset;
  float noise;
  bool amd = false;  // arm C: AMD's passes after the resolve's fill
  float history_clip = STABILITY;
  float gloss_roughness = 0.f;
  float plane_normal = 0.f;
  float max_samples = 1e9f;
  int mutant = 0;  // ssr_dnsr_reproject.cs DNSR_MUTANT
  float identity = 0.f;  // 1: control C-id (AMD's passes a pass-through by callbacks)
};

constexpr Arm ARM_A = {"A", 0.f, HISTORY_WEIGHT, false, 0.f};
constexpr Arm ARM_B = {"B", 1.f, HISTORY_WEIGHT, false, 0.f};
constexpr Arm ARM_BC = {"Bc", 1.f, HISTORY_WEIGHT, true, 0.f};
constexpr Arm ARM_AN = {"An", 0.f, HISTORY_WEIGHT, false, NOISE};
constexpr Arm ARM_BN = {"Bn", 1.f, HISTORY_WEIGHT, false, NOISE};
constexpr Arm ARM_D = {"D", 1.f, 1.f, false, 0.f};
constexpr Arm ARM_C = {"C", 0.f, HISTORY_WEIGHT, false, 0.f, true};
constexpr Arm ARM_CN = {"Cn", 0.f, HISTORY_WEIGHT, false, NOISE, true};
constexpr Arm ARM_C2 = {"C2", 0.f, HISTORY_WEIGHT, false, 0.f, true, STABILITY, 1.f};
constexpr Arm ARM_C3 = {"C3", 0.f, HISTORY_WEIGHT, false, 0.f, true, STABILITY, 0.f, 1.f};
constexpr Arm ARM_CM1 = {"Cm1", 0.f, HISTORY_WEIGHT, false, 0.f, true, STABILITY, 0.f, 0.f, 1e9f, 1};
constexpr Arm ARM_CM2 = {"Cm2", 0.f, HISTORY_WEIGHT, false, 0.f, true, 1e6f};
constexpr Arm ARM_CM3 = {"Cm3", 0.f, HISTORY_WEIGHT, false, 0.f, true, STABILITY, 0.f, 0.f, 1.f};
constexpr Arm ARM_CID = {"Cid", 0.f, HISTORY_WEIGHT, false, 0.f, true, 1e6f, 0.f, 0.f, 1e9f, 0, 1.f};
constexpr std::array<const char*, 3> RAY_NAMES = {"Every", "Half", "Quarter"};

struct Case {
  float scale;
  int rays;
  float wave_degrees;  // a frame; < 0: E (nothing moves, no noise, no jitter)
  Arm arm;
};

std::string Name(const Case& c) {
  char text[96];
  std::snprintf(text, sizeof(text), "%d%% %s %s %s", static_cast<int>(c.scale * 100.f), RAY_NAMES[c.rays],
                (c.wave_degrees < 0.f) ? "still" : (std::to_string(c.wave_degrees).substr(0, 3) + "deg").c_str(),
                c.arm.name);
  return text;
}

struct Gpu {
  ID3D11Device* device;
  ID3D11DeviceContext* context;
  ComPtr<ID3D11ComputeShader> frame;
  ComPtr<ID3D11ComputeShader> metrics;
  ComPtr<ID3D11ComputeShader> resolve;
  Surface reflection;
  Surface hit;
  Surface depth;
  Surface truth;
  Surface info;
  Surface age;
  std::array<Surface, 2> results;
  ComPtr<ID3D11Buffer> counters;
  ComPtr<ID3D11UnorderedAccessView> counters_uav;
  // Arm C: the shaders (DNSR_MUTANT 0 / 1), the fill, the normals, AMD's per-pixel state and its last frame's.
  ComPtr<ID3D11ComputeShader> reproject;
  ComPtr<ID3D11ComputeShader> reproject_m1;
  ComPtr<ID3D11ComputeShader> temporal;
  Surface filled;
  Surface normal;
  Surface normal_history;
  Surface depth_history;
  Surface reprojected;
  Surface variance;
  Surface samples;
  Surface samples_history;
  Surface average;
  Surface temporal_variance;
  Surface variance_history;
  ComPtr<ID3D11Buffer> history_log;
  ComPtr<ID3D11UnorderedAccessView> history_log_uav;
  ComPtr<ID3D11Buffer> dnsr_constants;
  ComPtr<ID3D11Buffer> scene_constants;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> previous_camera;
  ComPtr<ID3D11Buffer> settings;
};

// Per frame and quantity (g3.cs metrics) the 64-bit sums, then per frame arm C's history choices (hit, surface,
// rejected surface); `last` (if given): the last frame's result, packed rows.
std::vector<uint64_t> RunCase(Gpu* gpu, const Case& c, int frames, std::vector<uint16_t>* last) {
  const bool still = c.wave_degrees < 0.f;
  const std::array<float, 2> view = {std::floor(WIDTH * c.scale), std::floor(HEIGHT * c.scale)};
  const double tan_half_x = TAN_HALF_Y * view[0] / view[1];
  const double pitch = PITCH_DEGREES * std::numbers::pi / 180.;
  const Matrix projection = {{{1. / tan_half_x, 0., 0., 0.},
                              {0., 1. / TAN_HALF_Y, 0., 0.},
                              {0., 0., DEPTH_A, 1.},
                              {0., 0., DEPTH_B, 0.}}};
  constexpr std::array<UINT, 4> ZEROS = {};
  constexpr std::array<UINT, 4> AGES = {0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu};
  gpu->context->ClearUnorderedAccessViewUint(gpu->counters_uav.Get(), ZEROS.data());
  gpu->context->ClearUnorderedAccessViewUint(gpu->age.uav.Get(), AGES.data());
  gpu->context->ClearUnorderedAccessViewUint(gpu->history_log_uav.Get(), ZEROS.data());
  // Every run starts from the same state (A/A): the results (the radiance history) and arm C's textures.
  constexpr std::array<float, 4> NOTHING = {};
  for (const Surface* surface :
       {&gpu->results[0], &gpu->results[1], &gpu->filled, &gpu->normal_history, &gpu->depth_history, &gpu->reprojected,
        &gpu->variance, &gpu->samples, &gpu->samples_history, &gpu->average, &gpu->temporal_variance,
        &gpu->variance_history}) {
    gpu->context->ClearUnorderedAccessViewFloat(surface->uav.Get(), NOTHING.data());
  }
  CameraRegisters previous = {};
  Matrix previous_view_projection = {};
  for (int f = 0; f < frames; ++f) {
    const double yaw = still ? 0. : std::max(f - PAN_FRAME, 0) * PAN_DEGREES * std::numbers::pi / 180.;
    const Vector3 position = {(!still && f >= CUT_FRAME) ? CUT_METRES : 0., CAMERA_HEIGHT, 0.};
    const Vector3 forward = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const Vector3 right = {std::cos(yaw), 0., -std::sin(yaw)};
    const Vector3 up = {(forward[1] * right[2]) - (forward[2] * right[1]),
                        (forward[2] * right[0]) - (forward[0] * right[2]),
                        (forward[0] * right[1]) - (forward[1] * right[0])};
    const Matrix view_matrix = {{{right[0], up[0], forward[0], 0.},
                                 {right[1], up[1], forward[1], 0.},
                                 {right[2], up[2], forward[2], 0.},
                                 {-Dot(position, right), -Dot(position, up), -Dot(position, forward), 1.}}};
    const Matrix view_projection = Multiply(view_matrix, projection);
    CameraRegisters camera = {};
    camera[0] = static_cast<float>(position[0]);
    camera[1] = static_cast<float>(position[1]);
    camera[2] = static_cast<float>(position[2]);
    PutMatrix(camera.data(), 5, projection);
    PutMatrix(camera.data(), 9, view_projection);
    const Matrix inverse_view_projection = Inverse(view_projection);
    PutMatrix(camera.data(), 21, inverse_view_projection);
    if (f == 0) {
      previous = camera;
      previous_view_projection = view_projection;
    }

    const auto f_float = static_cast<float>(f);
    const float tilt = still ? 0.f : WAVE_TILT;
    const SceneConstants scene = {
        .camera = {static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2]),
                   TAN_HALF_Y},
        .right = {static_cast<float>(right[0]), static_cast<float>(right[1]), static_cast<float>(right[2]),
                  static_cast<float>(tan_half_x)},
        .up = {static_cast<float>(up[0]), static_cast<float>(up[1]), static_cast<float>(up[2]), f_float},
        // The phase's step: the tilt's change a frame over the tilt.
        .forward = {static_cast<float>(forward[0]), static_cast<float>(forward[1]), static_cast<float>(forward[2]),
                    still ? 0.f : f_float * (c.wave_degrees * std::numbers::pi_v<float> / 180.f) / WAVE_TILT},
        .view = {view[0], view[1], static_cast<float>(c.rays), still ? 0.f : c.arm.noise},
        .objects = {still ? -16.f : -20.f + (0.25f * f_float),
                    (still || f < SHIP_FRAME)
                        ? -1e9f
                        : -160.f + (10.f * static_cast<float>(std::min(f, SHIP_STOP) - SHIP_FRAME)),
                    still ? 1.f : GLOSS, tilt},
        .depth = {static_cast<float>(DEPTH_A), static_cast<float>(DEPTH_B), (f == 0) ? 1.f : 0.f, 0.f}};
    const ResolveSettings settings = {
        .size = view,
        .inverse_size = {1.f / view[0], 1.f / view[1]},
        .denoise = c.arm.denoise,
        .reset = (f == 0 || (c.arm.cut_reset && f == CUT_FRAME)) ? 1.f : 0.f,
        .history_weight = c.arm.history_weight,
        .texture_inverse_size = {1.f / WIDTH, 1.f / HEIGHT}};
    gpu->context->UpdateSubresource(gpu->scene_constants.Get(), 0, nullptr, &scene, 0, 0);
    gpu->context->UpdateSubresource(gpu->camera.Get(), 0, nullptr, camera.data(), 0, 0);
    gpu->context->UpdateSubresource(gpu->previous_camera.Get(), 0, nullptr, previous.data(), 0, 0);
    gpu->context->UpdateSubresource(gpu->settings.Get(), 0, nullptr, &settings, 0, 0);
    previous = camera;
    if (c.arm.amd) {
      DnsrConstants dnsr = {.render_size = view,
                            .texture_inverse_size = {1.f / WIDTH, 1.f / HEIGHT},
                            .history_clip = c.arm.history_clip,
                            .gloss_roughness = c.arm.gloss_roughness,
                            .plane_normal = c.arm.plane_normal,
                            .max_samples = c.arm.max_samples,
                            .gloss = still ? 1.f : GLOSS,
                            .frame = f_float,
                            .first = (f == 0) ? 1.f : 0.f,
                            .identity = c.arm.identity};
      PutMatrix(dnsr.matrices.data(), 0, Inverse(projection));
      PutMatrix(dnsr.matrices.data(), 4, Inverse(view_matrix));
      PutMatrix(dnsr.matrices.data(), 8, previous_view_projection);
      PutMatrix(dnsr.matrices.data(), 12, inverse_view_projection);
      gpu->context->UpdateSubresource(gpu->dnsr_constants.Get(), 0, nullptr, &dnsr, 0, 0);
    }
    previous_view_projection = view_projection;

    const Surface& result = gpu->results[f & 1];
    const Surface& history = gpu->results[(f & 1) ^ 1];
    Run(gpu->context, gpu->frame.Get(), {gpu->scene_constants.Get()}, {},
        {gpu->reflection.uav.Get(), gpu->hit.uav.Get(), gpu->depth.uav.Get(), gpu->truth.uav.Get(),
         gpu->info.uav.Get(), gpu->normal.uav.Get()});
    Run(gpu->context, gpu->resolve.Get(), {gpu->camera.Get(), gpu->previous_camera.Get(), gpu->settings.Get()},
        {gpu->reflection.view.Get(), gpu->hit.view.Get(), gpu->depth.view.Get(), history.view.Get()},
        {(c.arm.amd ? gpu->filled : result).uav.Get()});
    if (c.arm.amd) {
      Run(gpu->context, (c.arm.mutant == 1) ? gpu->reproject_m1.Get() : gpu->reproject.Get(),
          {gpu->dnsr_constants.Get()},
          {gpu->filled.view.Get(), gpu->hit.view.Get(), gpu->depth.view.Get(), gpu->normal.view.Get(),
           history.view.Get(), gpu->depth_history.view.Get(), gpu->normal_history.view.Get(),
           gpu->variance_history.view.Get(), gpu->samples_history.view.Get()},
          {gpu->reprojected.uav.Get(), gpu->variance.uav.Get(), gpu->samples.uav.Get(), gpu->average.uav.Get(),
           gpu->history_log_uav.Get()});
      Run(gpu->context, gpu->temporal.Get(), {gpu->dnsr_constants.Get()},
          {gpu->filled.view.Get(), gpu->hit.view.Get(), nullptr, gpu->reprojected.view.Get(), gpu->variance.view.Get(),
           gpu->samples.view.Get(), gpu->average.view.Get()},
          {result.uav.Get(), gpu->temporal_variance.uav.Get()});
      gpu->context->CopyResource(gpu->depth_history.texture.Get(), gpu->depth.texture.Get());
      gpu->context->CopyResource(gpu->normal_history.texture.Get(), gpu->normal.texture.Get());
      gpu->context->CopyResource(gpu->variance_history.texture.Get(), gpu->temporal_variance.texture.Get());
      gpu->context->CopyResource(gpu->samples_history.texture.Get(), gpu->samples.texture.Get());
    }
    Run(gpu->context, gpu->metrics.Get(), {gpu->scene_constants.Get()},
        {result.view.Get(), gpu->truth.view.Get(), gpu->info.view.Get(), history.view.Get()},
        {gpu->age.uav.Get(), gpu->counters_uav.Get()});
  }
  if (last != nullptr) {
    *last = Read<uint16_t>(gpu->device, gpu->context, gpu->results[(frames - 1) & 1].texture.Get(),
                           static_cast<size_t>(WIDTH) * HEIGHT * 4, WIDTH * 8);
  }
  const auto words = Read<uint32_t>(gpu->device, gpu->context, gpu->counters.Get(), FRAMES * QUANTITIES * 2);
  std::vector<uint64_t> sums(FRAMES * QUANTITIES);
  for (size_t index = 0; index < sums.size(); ++index) {
    sums[index] = words[index * 2] | (static_cast<uint64_t>(words[(index * 2) + 1]) << 32);
  }
  const auto choices = Read<uint32_t>(gpu->device, gpu->context, gpu->history_log.Get(), FRAMES * 3);
  sums.insert(sums.end(), choices.begin(), choices.end());
  return sums;
}

// EDGE: the history read within the frame's part of its texture.
void HistoryEdge(Gpu* gpu, const std::filesystem::path& resolve) {
  using DirectX::PackedVector::XMConvertFloatToHalf;
  constexpr size_t VALUES = static_cast<size_t>(WIDTH) * HEIGHT * 4;
  const ComPtr<ID3D11ComputeShader> without_hold =
      Compile(gpu->device, resolve, "main", nullptr, {"clamp(history_uv * g_size, 0.5f, g_size - 0.5f)", "(history_uv * g_size)"});
  const auto upload = [&](const Surface& surface, const auto& values, UINT row_bytes) {
    gpu->context->UpdateSubresource(surface.texture.Get(), 0, nullptr, values.data(), row_bytes, 0);
  };
  uint32_t state = 1;
  const auto random = [&state] {
    state = (state * 1664525u) + 1013904223u;
    return static_cast<float>(state >> 8) / 16777216.f;
  };
  std::vector<uint16_t> texels(VALUES);
  for (uint16_t& value : texels) value = XMConvertFloatToHalf(random());
  upload(gpu->reflection, texels, WIDTH * 8);
  // Every pixel traced, its hit on the surface itself: the history lies where the pixel was.
  std::vector<uint16_t> hits(VALUES / 2);
  for (size_t at = 1; at < hits.size(); at += 2) hits[at] = XMConvertFloatToHalf(1.f);
  upload(gpu->hit, hits, WIDTH * 4);
  upload(gpu->depth, std::vector<float>(VALUES / 4, 0.5f), WIDTH * 4);
  for (uint16_t& value : texels) value = XMConvertFloatToHalf(random());

  constexpr Matrix IDENTITY = {{{1., 0., 0., 0.}, {0., 1., 0., 0.}, {0., 0., 1., 0.}, {0., 0., 0., 1.}}};
  for (const float scale : {0.5f, 1.f}) {
    const std::array<float, 2> view = {WIDTH * scale, HEIGHT * scale};
    // The world is the clip space; the last frame's a third of a pixel to the right and below.
    CameraRegisters camera = {};
    PutMatrix(camera.data(), 5, {{{1., 0., 0., 0.}, {0., 1., 0., 0.}, {0., 0., 0., 1.}, {0., 0., 1., 0.}}});
    PutMatrix(camera.data(), 21, IDENTITY);
    Matrix moved = IDENTITY;
    moved[3][0] = 2. / 3. / view[0];
    moved[3][1] = -2. / 3. / view[1];
    CameraRegisters previous = {};
    PutMatrix(previous.data(), 9, moved);
    const ResolveSettings settings = {.size = view, .inverse_size = {1.f / view[0], 1.f / view[1]}, .denoise = 1.f, .history_weight = HISTORY_WEIGHT,
                                      .texture_inverse_size = {1.f / WIDTH, 1.f / HEIGHT}};
    gpu->context->UpdateSubresource(gpu->camera.Get(), 0, nullptr, camera.data(), 0, 0);
    gpu->context->UpdateSubresource(gpu->previous_camera.Get(), 0, nullptr, previous.data(), 0, 0);
    gpu->context->UpdateSubresource(gpu->settings.Get(), 0, nullptr, &settings, 0, 0);
    // The frame's part of the result with `outside` in the history past that part.
    const auto run = [&](ID3D11ComputeShader* shader, float outside) {
      std::vector<uint16_t> history = texels;
      for (size_t at = 0; at < VALUES; ++at) {
        if (static_cast<float>((at / 4) % WIDTH) >= view[0] || static_cast<float>(at / 4 / WIDTH) >= view[1]) history[at] = XMConvertFloatToHalf(outside);
      }
      upload(gpu->results[0], history, WIDTH * 8);
      Run(gpu->context, shader, {gpu->camera.Get(), gpu->previous_camera.Get(), gpu->settings.Get()},
          {gpu->reflection.view.Get(), gpu->hit.view.Get(), gpu->depth.view.Get(), gpu->results[0].view.Get()}, {gpu->results[1].uav.Get()});
      return Read<uint16_t>(gpu->device, gpu->context, gpu->results[1].texture.Get(), VALUES, WIDTH * 8);
    };
    // Pixels of the frame's part more than `steps` R16F steps apart (no value is negative), and those of them off its last row and column.
    const auto apart = [&](const std::vector<uint16_t>& a, const std::vector<uint16_t>& b, int steps) {
      std::array<size_t, 2> pixels = {};
      for (size_t y = 0; y < static_cast<size_t>(view[1]); ++y) {
        for (size_t x = 0; x < static_cast<size_t>(view[0]); ++x) {
          const size_t at = ((y * WIDTH) + x) * 4;
          bool other = false;
          for (size_t k = 0; k < 3; ++k) other |= std::abs(int{a[at + k]} - int{b[at + k]}) > steps;
          if (!other) continue;
          ++pixels[0];
          if (x + 1 < static_cast<size_t>(view[0]) && y + 1 < static_cast<size_t>(view[1])) ++pixels[1];
        }
      }
      return pixels;
    };
    const std::vector<uint16_t> held = run(gpu->resolve.Get(), 0.f);
    const std::vector<uint16_t> loose = run(without_hold.Get(), 0.f);
    // The history is read at all: the result is not this frame's reflection alone.
    const size_t blended = apart(held, Read<uint16_t>(gpu->device, gpu->context, gpu->reflection.texture.Get(), VALUES, WIDTH * 8), 1)[0];
    Check(blended > static_cast<size_t>(view[0] * view[1] / 2.f), "EDGE: the history is blended in (" + std::to_string(blended) + " pixels)");
    if (scale == 1.f) {
      const size_t other = apart(held, loose, 1)[0];
      Check(other == 0, "EDGE 100 %: as the sampler's own clamp (" + std::to_string(other) + " pixels apart)");
      continue;
    }
    const size_t held_apart = apart(held, run(gpu->resolve.Get(), 1000.f), 0)[0];
    Check(held_apart == 0, "EDGE 50 %: nothing from past the frame's part (" + std::to_string(held_apart) + " pixels)");
    const auto loose_apart = apart(loose, run(without_hold.Get(), 1000.f), 0);
    Check(loose_apart[0] > 0 && loose_apart[1] == 0,
          "CONTROL EDGE: without the hold the last row and column hang on it (" + std::to_string(loose_apart[0]) + " pixels, "
              + std::to_string(loose_apart[1]) + " elsewhere)");
  }
}

// The root mean square over frames [first, last] of the error sums `error` over the pixel counts `pixels`, adding
// `error2` / `pixels2` when given (>= 0). NaN: no pixels (fails every check's comparison, printed n/a).
double Rms(const std::vector<uint64_t>& sums, int first, int last, int pixels, int error, int pixels2 = -1,
           int error2 = -1) {
  double total = 0.;
  double count = 0.;
  for (int f = first; f <= last; ++f) {
    count += static_cast<double>(sums[(f * QUANTITIES) + pixels]);
    total += static_cast<double>(sums[(f * QUANTITIES) + error]);
    if (pixels2 >= 0) {
      count += static_cast<double>(sums[(f * QUANTITIES) + pixels2]);
      total += static_cast<double>(sums[(f * QUANTITIES) + error2]);
    }
  }
  return (count > 0.) ? std::sqrt(total / ERROR_SCALE / count) : std::nan("");
}

// A number for the console and the .tsv files: n/a for NaN (no pixels).
std::string Shown(double value, const char* format = "%.5f") {
  if (std::isnan(value)) return "n/a";
  std::array<char, 32> text = {};
  std::snprintf(text.data(), text.size(), format, value);
  return text.data();
}

// Frames from `event` until the arm's RMSE (water, or the ship's pixels and those it left) is within 5 % of arm A's;
// `limit` + 1: not within the frames left.
int Recovery(const std::vector<uint64_t>& arm, const std::vector<uint64_t>& a, int event, int limit, bool ship) {
  for (int f = event; f <= event + limit; ++f) {
    const double rms = ship ? Rms(arm, f, f, 7, 8, 9, 10) : Rms(arm, f, f, 0, 1);
    const double reference = ship ? Rms(a, f, f, 7, 8, 9, 10) : Rms(a, f, f, 0, 1);
    if (rms <= reference * 1.05) return f - event;
  }
  return limit + 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repo root> [edge]\n");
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
  std::array<char, 8> smoke_value = {};
  const bool smoke = GetEnvironmentVariableA("RENODX_TW_SSR_RESOLVE_SMOKE", smoke_value.data(), 8) == 1
                     && smoke_value[0] == '1';
  const int frames = smoke ? SMOKE_FRAMES : FRAMES;
  const std::filesystem::path dnsr = root / "test\\tw_ssr_resolve";
  const std::filesystem::path g3 = dnsr / "g3.cs_5_0.hlsl";
  constexpr std::array<D3D_SHADER_MACRO, 2> MUTANT_1 = {{{"DNSR_MUTANT", "1"}, {nullptr, nullptr}}};
  Gpu gpu = {.device = device.Get(),
             .context = context.Get(),
             .frame = Compile(device.Get(), g3, "main"),
             .metrics = Compile(device.Get(), g3, "metrics"),
             .resolve = Compile(device.Get(), root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", "main"),
             // The reflection target's format is not read yet (GB-1): 8 B a pixel here.
             .reflection = MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT),
             .hit = MakeSurface(device.Get(), DXGI_FORMAT_R16G16_FLOAT),
             .depth = MakeSurface(device.Get(), DXGI_FORMAT_R32_FLOAT),
             .truth = MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT),
             .info = MakeSurface(device.Get(), DXGI_FORMAT_R32_UINT),
             .age = MakeSurface(device.Get(), DXGI_FORMAT_R32_UINT),
             .results = {MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT),
                         MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT)},
             .reproject = Compile(device.Get(), dnsr / "ssr_dnsr_reproject.cs_5_0.hlsl", "main"),
             .reproject_m1 = Compile(device.Get(), dnsr / "ssr_dnsr_reproject.cs_5_0.hlsl", "main", MUTANT_1.data()),
             .temporal = Compile(device.Get(), dnsr / "ssr_dnsr_temporal.cs_5_0.hlsl", "main"),
             // The design's formats (d9 5.2 B2), the radiance in the reflection target's.
             .filled = MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT),
             .normal = MakeSurface(device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM),
             .normal_history = MakeSurface(device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM),
             .depth_history = MakeSurface(device.Get(), DXGI_FORMAT_R32_FLOAT),
             .reprojected = MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT),
             .variance = MakeSurface(device.Get(), DXGI_FORMAT_R16_FLOAT),
             .samples = MakeSurface(device.Get(), DXGI_FORMAT_R16_FLOAT),
             .samples_history = MakeSurface(device.Get(), DXGI_FORMAT_R16_FLOAT),
             .average = MakeSurface(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 8),
             .temporal_variance = MakeSurface(device.Get(), DXGI_FORMAT_R16_FLOAT),
             .variance_history = MakeSurface(device.Get(), DXGI_FORMAT_R16_FLOAT),
             .dnsr_constants = MakeConstants(device.Get(), sizeof(DnsrConstants)),
             .scene_constants = MakeConstants(device.Get(), sizeof(SceneConstants)),
             .camera = MakeConstants(device.Get(), sizeof(CameraRegisters)),
             .previous_camera = MakeConstants(device.Get(), sizeof(CameraRegisters)),
             .settings = MakeConstants(device.Get(), sizeof(ResolveSettings))};
  {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = FRAMES * QUANTITIES * 8, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    Must(device->CreateBuffer(&desc, nullptr, gpu.counters.GetAddressOf()), "the counters");
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {
        .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.NumElements = FRAMES * QUANTITIES * 2, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    Must(device->CreateUnorderedAccessView(gpu.counters.Get(), &uav, gpu.counters_uav.GetAddressOf()), "their UAV");
    const D3D11_BUFFER_DESC log_desc = {.ByteWidth = FRAMES * 3 * 4, .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    Must(device->CreateBuffer(&log_desc, nullptr, gpu.history_log.GetAddressOf()), "arm C's history log");
    const D3D11_UNORDERED_ACCESS_VIEW_DESC log_uav = {
        .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.NumElements = FRAMES * 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    Must(device->CreateUnorderedAccessView(gpu.history_log.Get(), &log_uav, gpu.history_log_uav.GetAddressOf()),
         "its UAV");
    const D3D11_SAMPLER_DESC sampler_desc = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    Must(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "the linear clamp sampler");
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  }

  HistoryEdge(&gpu, root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl");
  if (argc > 2) {
    std::printf("%s\n", (failures == 0) ? "ALL OK" : "FAILED");
    return (failures == 0) ? 0 : 1;
  }

  std::printf("G3 (R-690): ssr_resolve.cs on %d frames at %u x %u%s\n", frames, WIDTH, HEIGHT,
              smoke ? " (SMOKE: one group, not a G3 run)" : "");
  const std::filesystem::path folder = std::filesystem::current_path();
  std::ofstream numbers(folder / "g3_numbers.tsv");
  std::ofstream per_frame(folder / "g3_frames.tsv");
  numbers << "case\tstill_rmse\tflicker\tpan_rmse\trider_trail_rmse\trider_trail_energy\tfill_rmse\tship_rmse"
             "\tship_recovery\tcut_rmse\tcut_recovery\n";
  per_frame << "case\tframe\twater_rmse\trider_left_rmse\tship_rmse\tflicker\n";
  std::ofstream choices(folder / "g3_history.tsv");
  choices << "case\tframe\thit\tsurface\trejected_surface\n";
  const int still_last = std::min(31, frames - 1);
  constexpr const char* TSV = "%.9g";
  const auto report = [&](const Case& c, const std::vector<uint64_t>& sums, const std::vector<uint64_t>* a) {
    const std::string name = Name(c);
    const double still = Rms(sums, 16, still_last, 0, 1);
    const double flicker = Rms(sums, 16, still_last, 0, 2);
    const double trail = Rms(sums, 16, still_last, 3, 4);
    double trail_energy = 0.;
    for (int f = 16; f <= still_last; ++f) {
      trail_energy += static_cast<double>(sums[(f * QUANTITIES) + 4]) / ERROR_SCALE;
    }
    trail_energy /= (still_last - 15);
    const double fill = Rms(sums, 16, still_last, 5, 6);
    std::printf("   %-26s still %s flicker %s trail %s (%.1f a frame) fill %s", name.c_str(), Shown(still).c_str(),
                Shown(flicker).c_str(), Shown(trail).c_str(), trail_energy, Shown(fill).c_str());
    numbers << name << '\t' << Shown(still, TSV) << '\t' << Shown(flicker, TSV) << '\t';
    if (frames == FRAMES) {
      const double pan = Rms(sums, 33, 51, 0, 1);
      const double ship = Rms(sums, 41, 51, 7, 8, 9, 10);
      const double cut = Rms(sums, CUT_FRAME, CUT_FRAME + 3, 0, 1);
      const int ship_recovery = (a != nullptr) ? Recovery(sums, *a, SHIP_STOP, CUT_FRAME - 1 - SHIP_STOP, true) : -1;
      const int cut_recovery = (a != nullptr) ? Recovery(sums, *a, CUT_FRAME, FRAMES - 1 - CUT_FRAME, false) : -1;
      std::printf(" pan %s ship %s (back in %d) cut %s (back in %d)", Shown(pan).c_str(), Shown(ship).c_str(),
                  ship_recovery, Shown(cut).c_str(), cut_recovery);
      numbers << Shown(pan, TSV) << '\t' << Shown(trail, TSV) << '\t' << trail_energy << '\t' << Shown(fill, TSV)
              << '\t' << Shown(ship, TSV) << '\t' << ship_recovery << '\t' << Shown(cut, TSV) << '\t' << cut_recovery
              << '\n';
    } else {
      numbers << "\t" << Shown(trail, TSV) << '\t' << trail_energy << '\t' << Shown(fill, TSV) << "\t\t\t\t\n";
    }
    if (c.arm.amd) {
      // Arm C's history choices on the water: shares on the still frames and during the pan.
      for (const auto& [first, last] : {std::pair{16, still_last}, std::pair{33, std::min(51, frames - 1)}}) {
        if (last < first) continue;
        std::array<double, 3> kinds = {};
        for (int f = first; f <= last; ++f) {
          for (int k = 0; k < 3; ++k) {
            kinds[k] += static_cast<double>(sums[(FRAMES * QUANTITIES) + (f * 3) + k]);
          }
        }
        const double total = std::max(kinds[0] + kinds[1] + kinds[2], 1.);
        std::printf(" history %d-%d hit %.3f surface %.3f rejected %.3f", first, last, kinds[0] / total,
                    kinds[1] / total, kinds[2] / total);
      }
      for (int f = 0; f < frames; ++f) {
        choices << name << '\t' << f;
        for (int k = 0; k < 3; ++k) {
          choices << '\t' << sums[(FRAMES * QUANTITIES) + (f * 3) + k];
        }
        choices << '\n';
      }
    }
    std::printf("\n");
    for (int f = 0; f < frames; ++f) {
      per_frame << name << '\t' << f << '\t' << Shown(Rms(sums, f, f, 0, 1), TSV) << '\t'
                << Shown(Rms(sums, f, f, 3, 4), TSV) << '\t' << Shown(Rms(sums, f, f, 7, 8, 9, 10), TSV) << '\t'
                << ((f > 0) ? Shown(Rms(sums, f, f, 0, 2), TSV) : "n/a") << '\n';
    }
  };
  const auto differs = [&](const std::vector<uint64_t>& x, const std::vector<uint64_t>& y, int first) {
    return !std::equal(x.begin() + (first * QUANTITIES), x.begin() + (frames * QUANTITIES),
                       y.begin() + (first * QUANTITIES));
  };

  // The groups: scale x Reflection Rays x the waves' bracket; arms A, B, Bc, C, An, Bn, Cn in each.
  std::vector<std::pair<float, int>> scale_rays;
  for (const float scale : {1.f, 0.5f}) {
    for (int rays = 0; rays < 3; ++rays) {
      if (!smoke || (scale == 1.f && rays == 1)) scale_rays.emplace_back(scale, rays);
    }
  }
  const std::vector<float> waves = smoke ? std::vector<float>{2.f} : std::vector<float>{0.5f, 2.f, 5.f};
  std::vector<uint64_t> reference_b;  // 100 %, Every Pixel (smoke: Half), 2 degrees: the controls' group
  std::vector<uint64_t> reference_a;
  std::vector<uint64_t> reference_an;
  std::vector<uint64_t> reference_c;
  std::vector<uint16_t> reference_last;
  Case reference = {};
  for (const auto& [scale, rays] : scale_rays) {
    for (const float wave : waves) {
      const bool controls = scale == 1.f && rays == (smoke ? 1 : 0) && wave == 2.f;
      const Case a_case = {scale, rays, wave, ARM_A};
      const auto a = RunCase(&gpu, a_case, frames, nullptr);
      report(a_case, a, nullptr);
      if (rays == 0) {
        bool untraced = false;
        for (int f = 0; f < frames; ++f) {
          untraced = untraced || a[(f * QUANTITIES) + 5] != 0;
        }
        Check(!untraced, Name(a_case) + ": Every Pixel leaves no pixel untraced");
      } else {
        Check(a[(16 * QUANTITIES) + 5] > 0 && Rms(a, 16, still_last, 5, 6) > 0.,
              Name(a_case) + ": the fill is reached (untraced water pixels, an error there)");
      }
      std::vector<uint64_t> group_b;  // B runs before Bc
      const std::vector<Arm> arms = smoke ? std::vector<Arm>{ARM_B, ARM_BC, ARM_C}
                                          : std::vector<Arm>{ARM_B, ARM_BC, ARM_C, ARM_AN, ARM_BN, ARM_CN};
      for (const Arm& arm : arms) {
        const Case c = {scale, rays, wave, arm};
        const auto sums = RunCase(&gpu, c, frames, (controls && arm.name == ARM_B.name) ? &reference_last : nullptr);
        report(c, sums, &a);
        if (arm.name == ARM_B.name) {
          group_b = sums;
          Check(differs(sums, a, 1), Name(c) + ": CONTROL: the denoiser is reached (B's numbers differ from A's)");
          if (controls) {
            reference_b = sums;
            reference = c;
          }
        }
        if (arm.name == ARM_BC.name && frames == FRAMES) {
          Check(differs(sums, group_b, CUT_FRAME), Name(c) + ": CONTROL: the reset at the cut is reached");
        }
        if (arm.name == ARM_C.name) {
          Check(differs(sums, a, 1) && differs(sums, group_b, 1),
                Name(c) + ": CONTROL: AMD's path is reached (C's numbers differ from A's and B's)");
          if (controls) reference_c = sums;
        }
        if (arm.name == ARM_AN.name && controls) reference_an = sums;
      }
      if (controls) reference_a = a;
    }
  }

  std::printf("controls (%s)\n", Name(reference).c_str());
  {
    std::vector<uint16_t> last;
    const auto again = RunCase(&gpu, reference, frames, &last);
    Check(again == reference_b && last == reference_last, "A/A: B twice bit-equal (every number, the last frame)");
    const Case c = {reference.scale, reference.rays, reference.wave_degrees, ARM_C};
    for (const char* run : {"2", "3"}) {
      Check(RunCase(&gpu, c, frames, nullptr) == reference_c,
            std::string("A/A: C run ") + run + " of 3 bit-equal to the first (every number)");
    }
  }
  {
    // C-id (pre-registered 12-04): AMD's passes a pass-through by callbacks only; its last frame must equal arm A's
    // to the bit (rgb) wherever A's rgb sum >= 1e-4 (AMD's RADIANCE_THRESHOLD early-out writes 0 below it).
    std::vector<uint16_t> a_last;
    std::vector<uint16_t> id_last;
    RunCase(&gpu, {reference.scale, reference.rays, reference.wave_degrees, ARM_A}, frames, &a_last);
    const Case id = {reference.scale, reference.rays, reference.wave_degrees, ARM_CID};
    report(id, RunCase(&gpu, id, frames, &id_last), &reference_a);
    const auto value = [](uint16_t half) { return DirectX::PackedVector::XMConvertHalfToFloat(half); };
    size_t compared = 0;
    size_t below = 0;
    size_t apart = 0;
    float largest = 0.f;
    const auto width = static_cast<size_t>(WIDTH * reference.scale);
    const auto height = static_cast<size_t>(HEIGHT * reference.scale);
    for (size_t y = 0; y < height; ++y) {
      for (size_t x = 0; x < width; ++x) {
        const size_t at = ((y * WIDTH) + x) * 4;
        if (value(a_last[at]) + value(a_last[at + 1]) + value(a_last[at + 2]) < 1e-4f) {
          ++below;
          continue;
        }
        ++compared;
        if (!std::equal(a_last.begin() + at, a_last.begin() + at + 3, id_last.begin() + at)) {
          ++apart;
          for (size_t k = 0; k < 3; ++k) {
            largest = std::max(largest, std::abs(value(a_last[at + k]) - value(id_last[at + k])));
          }
        }
      }
    }
    std::printf("   C-id: %zu pixels compared, %zu below AMD's threshold, %zu apart (largest %.6g)\n", compared, below,
                apart, largest);
    Check(compared > 0 && apart == 0, "IDENTITY C-id: the last frame equals arm A's to the bit (rgb sum >= 1e-4)");
  }
  // Arm C's options and mutants (C-m1 needs the ship: full runs only).
  const std::vector<Arm> c_arms = smoke ? std::vector<Arm>{ARM_CM2, ARM_CM3}
                                        : std::vector<Arm>{ARM_C2, ARM_C3, ARM_CM1, ARM_CM2, ARM_CM3};
  for (const Arm& arm : c_arms) {
    const Case c = {reference.scale, reference.rays, reference.wave_degrees, arm};
    const auto sums = RunCase(&gpu, c, frames, nullptr);
    report(c, sums, &reference_a);
    if (arm.name == ARM_CM1.name) {
      Check(Rms(sums, 41, 51, 7, 8, 9, 10) > Rms(reference_c, 41, 51, 7, 8, 9, 10),
            "MUTANT C-m1 (never resets): the ship's trailing above C's");
    } else if (arm.name == ARM_CM2.name) {
      Check(Rms(sums, 16, still_last, 3, 4) > Rms(reference_c, 16, still_last, 3, 4),
            "MUTANT C-m2 (no history clip): the rider's trailing above C's");
    } else if (arm.name == ARM_CM3.name) {
      const double still = Rms(sums, 16, still_last, 0, 1);
      const double a_still = Rms(reference_a, 16, still_last, 0, 1);
      std::printf("   C-m3 still RMSE %.5f, A's %.5f, C's %.5f\n", still, a_still,
                  Rms(reference_c, 16, still_last, 0, 1));
      Check(Rms(sums, 16, still_last, 0, 2) > Rms(reference_c, 16, still_last, 0, 2),
            "MUTANT C-m3 (1 sample): the flicker above C's (post-hoc, replaced after the 12-04 WARP smoke)");
    }
  }
  {
    const Case d = {reference.scale, reference.rays, reference.wave_degrees, ARM_D};
    const auto sums = RunCase(&gpu, d, frames, nullptr);
    report(d, sums, &reference_a);
    Check(Rms(sums, 16, still_last, 3, 4) > Rms(reference_b, 16, still_last, 3, 4),
          "CONTROL D (the history's weight 1): the rider's trailing above B's");
  }
  for (const Arm& arm : {ARM_A, ARM_B}) {
    // E: Every Pixel (the fill would differ from the exact frame), nothing moves, no noise, no jitter.
    const Case e = {1.f, 0, -1.f, arm};
    const auto sums = RunCase(&gpu, e, frames, nullptr);
    report(e, sums, nullptr);
    const double still = Rms(sums, 16, still_last, 0, 1);
    Check((arm.denoise == 0.f) ? still == 0. : still <= 1e-3,
          Name(e) + ((arm.denoise == 0.f) ? ": equal to the exact frame" : ": within 1e-3 of the exact frame"));
  }
  if (!reference_an.empty()) {
    Check(Rms(reference_an, 16, still_last, 0, 1) > Rms(reference_a, 16, still_last, 0, 1),
          "CONTROL: the white noise is reached (An's still RMSE above A's)");
  }
  std::printf("%s\n", (failures == 0) ? "ALL OK" : "FAILED");
  return (failures == 0) ? 0 : 1;
}
