// R-690's G3 (plan_1117\designs\d9_sssr_vs_ffx.md 5.2, 6): twattila's ssr_resolve.cs (the Reflection Denoiser and the
// Half / Quarter fill, from this tree) on 64 frames of a 4K water view made on the GPU (g3.cs main: the inputs the
// reflection draw hands it, and the exact frame: the reflection's mean over the game's jitter, no noise), each output
// judged against the exact frame (g3.cs metrics).
// tests.exe <repo root>
// Frames: still camera to 31 (a rider moving 0.25 m a frame all along), a 0.2 degree a frame pan from 32, a ship
// entering at 40 (10 m a frame, stops at 48: covers and uncovers the backdrop), a camera cut at 52 (100 m sideways).
// The game's noise sources: moving wave normals (a tilt bracket of 0.5 / 2 / 5 degrees a frame until GB-1 reads the
// game's), its ray jitter (ssr00:205-222, a fixed t_jitter until GB-1), Half / Quarter taking turns; "+ noise" arms add
// 10 % white noise on top.
// Arms: A Off (fill only), B today's On, Bc On with a history reset at the cut (S9's fix: does B trail after a cut?),
// An / Bn with white noise; at 100 % and 50 % (the view in the textures' top-left) x Every Pixel / Half / Quarter x the
// three wave brackets. Arm C (AMD's ffx-dnsr path, S5) is not here yet.
// Controls: A/A (B twice, bit-equal), D (B with the history's weight 1: the rider's trailing must rise over B's), E (no
// motion, no noise, no jitter: A equal to the exact frame, B within 1e-3), noise / fill / denoiser / cut reset reached.
// Numbers per case (g3_numbers.tsv; per frame g3_frames.tsv, beside the exe): water RMSE on the still frames
// (16-31), flicker (the change from the last frame, 16-31), RMSE during the pan (33-51), the rider's trailing (the
// pixels it left 1-16 frames ago, 16-31), fill RMSE at untraced pixels (16-31), the ship's pixels and those it left
// (41-51) and frames until they are back within 5 % of arm A after it stops (48), water RMSE after the cut (52-55) and
// frames until within 5 % of arm A. RENODX_TW_SSR_RESOLVE_SMOKE=1: one group, 20 frames (a WARP smoke of the code
// only).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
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

using Microsoft::WRL::ComPtr;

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

// Exits the test when a resource cannot be made (nothing after it could run).
void Must(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::exit(1);
}

ComPtr<ID3D11ComputeShader> Compile(ID3D11Device* device, const std::filesystem::path& path, const char* entry) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result =
      D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, "cs_5_0",
                         D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf());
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

Surface MakeSurface(ID3D11Device* device, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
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
         const std::array<ID3D11ShaderResourceView*, 4>& views, const std::array<ID3D11UnorderedAccessView*, 5>& uavs) {
  constexpr std::array<ID3D11ShaderResourceView*, 4> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 5> NO_UAVS = {};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 3, constants.data());
  context->CSSetShaderResources(0, 4, views.data());
  context->CSSetUnorderedAccessViews(0, 5, uavs.data(), nullptr);
  context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  context->CSSetShaderResources(0, 4, NO_VIEWS.data());
  context->CSSetUnorderedAccessViews(0, 5, NO_UAVS.data(), nullptr);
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

void PutMatrix(CameraRegisters* registers, int base, const Matrix& m) {
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      (*registers)[((base + column) * 4) + row] = static_cast<float>(m[row][column]);
    }
  }
}

struct Arm {
  const char* name;
  float denoise;
  float history_weight;
  bool cut_reset;
  float noise;
};

constexpr Arm ARM_A = {"A", 0.f, HISTORY_WEIGHT, false, 0.f};
constexpr Arm ARM_B = {"B", 1.f, HISTORY_WEIGHT, false, 0.f};
constexpr Arm ARM_BC = {"Bc", 1.f, HISTORY_WEIGHT, true, 0.f};
constexpr Arm ARM_AN = {"An", 0.f, HISTORY_WEIGHT, false, NOISE};
constexpr Arm ARM_BN = {"Bn", 1.f, HISTORY_WEIGHT, false, NOISE};
constexpr Arm ARM_D = {"D", 1.f, 1.f, false, 0.f};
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
  ComPtr<ID3D11Buffer> scene_constants;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> previous_camera;
  ComPtr<ID3D11Buffer> settings;
};

// Per frame and quantity (g3.cs metrics) the 64-bit sums; `last` (if given): the last frame's result, packed rows.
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
  CameraRegisters previous = {};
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
    PutMatrix(&camera, 5, projection);
    PutMatrix(&camera, 9, view_projection);
    PutMatrix(&camera, 21, Inverse(view_projection));
    if (f == 0) previous = camera;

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

    const Surface& result = gpu->results[f & 1];
    const Surface& history = gpu->results[(f & 1) ^ 1];
    Run(gpu->context, gpu->frame.Get(), {gpu->scene_constants.Get()}, {},
        {gpu->reflection.uav.Get(), gpu->hit.uav.Get(), gpu->depth.uav.Get(), gpu->truth.uav.Get(),
         gpu->info.uav.Get()});
    Run(gpu->context, gpu->resolve.Get(), {gpu->camera.Get(), gpu->previous_camera.Get(), gpu->settings.Get()},
        {gpu->reflection.view.Get(), gpu->hit.view.Get(), gpu->depth.view.Get(), history.view.Get()},
        {result.uav.Get()});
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
  return sums;
}

// The root mean square over frames [first, last] of the error sums `error` over the pixel counts `pixels`, adding
// `error2` / `pixels2` when given (>= 0). NaN: no pixels.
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

// Frames from `event` until the arm's RMSE (water, or the ship's pixels and those it left) is within 5 % of arm A's;
// `limit` + 1: not within the frames left.
int Recovery(const std::vector<uint64_t>& arm, const std::vector<uint64_t>& a, int event, int limit, bool ship) {
  for (int f = event; f <= event + limit; ++f) {
    const double rms = ship ? Rms(arm, f, f, 7, 8, 9, 10) : Rms(arm, f, f, 0, 1);
    const double reference = ship ? Rms(a, f, f, 7, 8, 9, 10) : Rms(a, f, f, 0, 1);
    if (!(rms > reference * 1.05)) return f - event;
  }
  return limit + 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repo root>\n");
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
  const std::filesystem::path g3 = root / "test\\tw_ssr_resolve\\g3.cs_5_0.hlsl";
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
    const D3D11_SAMPLER_DESC sampler_desc = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    Must(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "the linear clamp sampler");
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  }

  std::printf("G3 (R-690): ssr_resolve.cs on %d frames at %u x %u%s\n", frames, WIDTH, HEIGHT,
              smoke ? " (SMOKE: one group, not a G3 run)" : "");
  const std::filesystem::path folder = std::filesystem::current_path();
  std::ofstream numbers(folder / "g3_numbers.tsv");
  std::ofstream per_frame(folder / "g3_frames.tsv");
  numbers << "case\tstill_rmse\tflicker\tpan_rmse\trider_trail_rmse\trider_trail_energy\tfill_rmse\tship_rmse"
             "\tship_recovery\tcut_rmse\tcut_recovery\n";
  per_frame << "case\tframe\twater_rmse\trider_left_rmse\tship_rmse\tflicker\n";
  const int still_last = std::min(31, frames - 1);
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
    std::printf("   %-26s still %.5f flicker %.5f trail %.5f (%.1f a frame) fill %.5f", name.c_str(), still, flicker,
                trail, trail_energy, fill);
    numbers << name << '\t' << still << '\t' << flicker << '\t';
    if (frames == FRAMES) {
      const double pan = Rms(sums, 33, 51, 0, 1);
      const double ship = Rms(sums, 41, 51, 7, 8, 9, 10);
      const double cut = Rms(sums, CUT_FRAME, CUT_FRAME + 3, 0, 1);
      const int ship_recovery = (a != nullptr) ? Recovery(sums, *a, SHIP_STOP, CUT_FRAME - 1 - SHIP_STOP, true) : -1;
      const int cut_recovery = (a != nullptr) ? Recovery(sums, *a, CUT_FRAME, FRAMES - 1 - CUT_FRAME, false) : -1;
      std::printf(" pan %.5f ship %.5f (back in %d) cut %.5f (back in %d)", pan, ship, ship_recovery, cut,
                  cut_recovery);
      numbers << pan << '\t' << trail << '\t' << trail_energy << '\t' << fill << '\t' << ship << '\t' << ship_recovery
              << '\t' << cut << '\t' << cut_recovery << '\n';
    } else {
      numbers << "\t" << trail << '\t' << trail_energy << '\t' << fill << "\t\t\t\t\n";
    }
    std::printf("\n");
    for (int f = 0; f < frames; ++f) {
      per_frame << name << '\t' << f << '\t' << Rms(sums, f, f, 0, 1) << '\t' << Rms(sums, f, f, 3, 4) << '\t'
                << Rms(sums, f, f, 7, 8, 9, 10) << '\t' << ((f > 0) ? Rms(sums, f, f, 0, 2) : std::nan("")) << '\n';
    }
  };
  const auto differs = [&](const std::vector<uint64_t>& x, const std::vector<uint64_t>& y, int first) {
    return !std::equal(x.begin() + (first * QUANTITIES), x.begin() + (frames * QUANTITIES),
                       y.begin() + (first * QUANTITIES));
  };

  // The groups: scale x Reflection Rays x the waves' bracket; arms A, B, Bc, An, Bn in each.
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
  std::vector<uint16_t> reference_last;
  Case reference = {};
  for (const auto& [scale, rays] : scale_rays) {
    for (const float wave : waves) {
      const bool controls = scale == 1.f && rays == (smoke ? 1 : 0) && wave == 2.f;
      const Case a_case = {scale, rays, wave, ARM_A};
      const auto a = RunCase(&gpu, a_case, frames, nullptr);
      report(a_case, a, nullptr);
      if (rays == 0) {
        Check(std::isnan(Rms(a, 0, frames - 1, 5, 6)),
              Name(a_case) + ": Every Pixel leaves no pixel untraced");
      } else {
        Check(a[(16 * QUANTITIES) + 5] > 0 && Rms(a, 16, still_last, 5, 6) > 0.,
              Name(a_case) + ": the fill is reached (untraced water pixels, an error there)");
      }
      std::vector<uint64_t> group_b;  // B runs before Bc
      for (const Arm& arm : smoke ? std::vector<Arm>{ARM_B, ARM_BC} : std::vector<Arm>{ARM_B, ARM_BC, ARM_AN, ARM_BN}) {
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
