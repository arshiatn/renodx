// GT-VBAO on flat ground (A15): a ground GT-VBAO compute shader (argv[1]; by default R.U.S.E.'s ground_vbao.cs_5_0.hlsl
// over twattila/bitmask.hlsli, fxc /O3) on the GPU over a synthetic ground seen from tw_ruse_bridge's trace camera (P00 /
// P11 / A / B from its VIEW_PROJECTION, 16:9, here at 3840 x 2160; the ground's centre 20,000 units away, radius 2,000
// and thickness 500 as ray_tracing.hpp, noise frame 0 as its test 6 without the helper). Per camera pitch (5 to 90
// degrees): a flat plane alone (R32F depth, then quantized to 24 bits as the INTZ that test draws into), then test 6's
// scene (a plateau 1,000 units over the middle, half its size) with test 6's "open" (more than 24 pixels of its 256 x 144
// from the plateau on screen: 360 here) and a 3D open (no plateau point within the radius, so no sample of it can count).
// Prints mean / lowest / share under 0.95 of the shaded ground; flat ground should read 1. Control: the plateau must
// darken the ground beside it (within 3 pixels of 256 x 144: 45 here) (else the dispatch did nothing and flat ground
// would read 1 for the wrong reason); thickness 0 (no sample covers a sector) printed beside. The shader's kernel is in
// world units (its radius on screen and its steps' share of it scale with the size; the 1-pixel least step and the
// rounded texel stay pixels), so the test's screen rings and the control's count scale with the size.
// 2026-11-16 at 256 x 144, ground_vbao as shipped: flat 0.9638 at 13.6 degrees (25% of pixels under 0.95, lowest 0.80), 0.9965 at 90;
// 24-bit depth the same. The 1-pixel step's rounded texel (int2(sample_pixel)) leaves the slice's line by up to ~26
// degrees on screen; on ground seen at a grazing angle that ground direction reads far above the slice's horizon (its
// front 0.3-0.9 across the hemisphere instead of 1) and, with the thickness, covers sectors: 87% of the first covering
// samples are step 0 on the normal's side. Depth at the exact place on the line (bilinear where the four texels lie on
// one plane) reads 1.0000 at 5-20 and 90 degrees, 0.999 at 30-75, plateau side 0.8431 (0.8365 before).
// argv[2] (run.ps1 -ExactDepth): options.y, the shipped shader's Exact Depth Samples row (2026-11-17): 0 as above; 1 the
// numbers of the exact place (flat 13.6: 1.0000, lowest 0.9922, none under 0.95).
// Rough Diffuse (R-851 S3, twattila/bitmask.hlsli BitmaskLobeOf; bars d_vmf_s2s6_1207.md 5.3 S3-FLAT, pinned there before
// any data):
// gtvbao_flat --lobe <repository>: S3-FLAT on a probe of bitmask.hlsli (the weight is the same code in every family:
// they call BitmaskLobeOf / BitmaskLobeCount, BITMASK_VARIANT 0-2 share its sectors, 3 has no row), on a surface seen at
// 45 / 60 / 75 degrees, 8192 slices drawn as the families draw them, synthetic sector masks: open (none covered) 1
// exactly; full (all covered) <= 0.015; the camera-side half covered (each sector by its middle's direction against
// the view vector projected on the surface) 0.433 and the far half 0.567 at r 0.15, 0.381 / 0.619 at r 0.40 (view 60),
// within 0.01. r 0: every weighted count equals countbits on every slice (the row off's arithmetic). CONTROL: the
// per-slice saturate of the full case must fail the full bar at both r (0.03 / 0.06 left, vmf_diffuse.md 5.2).
// Printed beside: the per-sample form (one weight a covered run, at its middle angle), the per-sector form (32
// weights a slice) and the hemisphere integral of the same VmfLobeFast (no slices, no sectors).
// gtvbao_flat --lobe-shader <ground GT-VBAO .hlsl>: R.U.S.E.'s pass at 4K with BITMASK_DIFFUSE_ROUGHNESS defined as r,
// against the pass as built (its own define from options.z, 0 here: the row off; "undefined" below), on flat ground at 13.6 / 45 / 90 degrees and the plateau at 13.6: r 0 every output bit the
// undefined one's; r 0.15 / 0.40 every pixel at exactly 1 undefined stays exactly 1 (open ground). CONTROL: r 1e-3
// changes an output on the plateau scene (the weight reaches the pass), r 0.40 moves the plateau side's mean.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ruse_bridge/trace_camera.h"

using Microsoft::WRL::ComPtr;

namespace {

// The game's camera (its exact floats), read in doubles below.
using ruse_trace::HEIGHT;
using ruse_trace::VIEW_PROJECTION;
using ruse_trace::WIDTH;
// The test's screen distances, set on tw_ruse_bridge's 256 x 144 camera, in pixels of this size (the same lens).
constexpr int SCALE = HEIGHT / 144;
constexpr int OPEN_PIXELS = 24 * SCALE;
constexpr int BESIDE_PIXELS = 3 * SCALE;
constexpr double DISTANCE = 20000;
constexpr float RADIUS = 2000.f;
constexpr float THICKNESS = 500.f;

double RowLength(int row) {
  const float* v = VIEW_PROJECTION.data() + (row * 4);
  return std::sqrt((double{v[0]} * v[0]) + (double{v[1]} * v[1]) + (double{v[2]} * v[2]));
}

struct Scene {
  double pitch_degrees = 13.6;
  bool quantize = false;
  double plateau = 0;  // its height over the ground (0: none; negative: a pit)
};

struct Result {
  size_t shaded = 0;
  double mean = 0;
  double lowest = 1;
  double under = 0;  // share under 0.95
  size_t open_screen = 0;
  double open_screen_mean = 0;
  double open_screen_lowest = 1;
  size_t open3d = 0;
  double open3d_mean = 0;
  double open3d_lowest = 1;
  size_t beside = 0;
  double beside_mean = 0;
};

// Includes relative to the including file, as fxc (D3DCompileFromFile's standard handler takes the first file's folder
// for every level: bitmask.hlsli's vmf_diffuse.hlsli is not found from ruse/), or an absolute name as it is.
class Includes final : public ID3DInclude {
 public:
  explicit Includes(std::string folder) : root_(std::move(folder)) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    std::string folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::string path = (std::strchr(name, ':') != nullptr) ? std::string(name) : (folder + "\\" + name);
    std::ifstream file(path, std::ios::binary);
    auto text = std::make_unique<std::vector<char>>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (text->empty()) return E_FAIL;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_.emplace_back(std::move(text), path.substr(0, path.find_last_of("\\/")));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) noexcept override { return S_OK; }

 private:
  std::string root_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::string>> opened_;
};

// The probe for --lobe: one slice a thread, its sums in RESULTS floats (in tests.cpp's main: their meaning).
constexpr char LOBE_PROBE[] = R"(
#define BITMASK_DIFFUSE_ROUGHNESS 0.f
#include "REPOSITORY/src/games/twattila/bitmask.hlsli"
cbuffer probe : register(b0) {
  float4 setup;  // the view's angle from the normal (radians), r, slices
};
RWStructuredBuffer<float> results : register(u0);
static const uint RESULTS = 16u;
static float3 normal;
static const float3 view = float3(0.f, 0.f, -1.f);

float PlaceOfShare(float share, BitmaskSlice slice, float pole) {
  float low = 0.f;
  float high = 1.f;
  for (uint i = 0u; i < 40u; ++i) {
    const float middle = 0.5f * (low + high);
    if (BitmaskCosineShare(middle, slice.normal_angle, slice.cos_normal, middle > pole) < share) {
      low = middle;
    } else {
      high = middle;
    }
  }
  return 0.5f * (low + high);
}

float3 DirectionAt(float x, BitmaskSlice slice) {
  const float angle = (x - 0.5f) * BITMASK_PI + slice.normal_angle;
  return view * cos(angle) + slice.direction * sin(angle);
}

float LobeAt(float x, BitmaskSlice slice, float r) {
  const float3 direction = DirectionAt(x, slice);
  return VmfLobeFast(dot(normal, direction), dot(normal, view), dot(direction, view), r);
}

// One weight per run of covered sectors on one side of the pole, at the run's middle angle (the per-sample form).
float RunsCount(uint sectors, BitmaskSlice slice, float jitter, float pole, uint negative, float r) {
  float count = 0.f;
  uint k = 0u;
  while (k < 32u) {
    if (((sectors >> k) & 1u) == 0u) {
      ++k;
      continue;
    }
    const uint side = (negative >> k) & 1u;
    uint end = k;
    while (end + 1u < 32u && ((sectors >> (end + 1u)) & 1u) != 0u && ((negative >> (end + 1u)) & 1u) == side) ++end;
    const float from = PlaceOfShare(saturate((k - jitter) / 32.f), slice, pole);
    const float to = PlaceOfShare(saturate((end + 1u - jitter) / 32.f), slice, pole);
    count += (end + 1u - k) * LobeAt(0.5f * (from + to), slice, r);
    k = end + 1u;
  }
  return count;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint count = (uint)setup.z;
  if (id.x >= count) return;
  const float r = setup.y;
  normal = float3(0.f, sin(setup.x), -cos(setup.x));
  const BitmaskSlice slice = BitmaskSliceAt((id.x + 0.5f) / count, normal, view, float3(0.f, 0.f, 10.f));
  const float jitter = frac(0.5f + 0.618034f * id.x);
  const float pole = saturate((-slice.normal_angle + 0.5f * BITMASK_PI) / BITMASK_PI);
  const float3 toward_camera = normalize(view - normal * dot(normal, view));
  uint camera = 0u;
  uint negative = 0u;
  float sector_full = 0.f;
  float sector_camera = 0.f;
  for (uint k = 0u; k < 32u; ++k) {
    const float x = PlaceOfShare(clamp((k + 0.5f - jitter) / 32.f, 1e-5f, 1.f - 1e-5f), slice, pole);
    const float weight = LobeAt(x, slice, r);
    sector_full += weight;
    if (x < pole) negative |= 1u << k;
    if (dot(DirectionAt(x, slice), toward_camera) > 0.f) {
      camera |= 1u << k;
      sector_camera += weight;
    }
  }
  const BitmaskLobe lobe = BitmaskLobeOf(slice, jitter, normal, view, r);
  const BitmaskLobe lambert = BitmaskLobeOf(slice, jitter, normal, view, 0.f);
  bool exact = BitmaskLobeCount(0u, lambert) == 0.f;
  uint pattern = id.x * 2654435761u + 0x9E3779B9u;
  for (uint i = 0u; i < 8u; ++i) {
    pattern = pattern * 1664525u + 1013904223u;
    exact = exact && BitmaskLobeCount(pattern, lambert) == (float)countbits(pattern);
  }
  exact = exact && BitmaskLobeCount(0xFFFFFFFFu, lambert) == 32.f;
  // The hemisphere integral of the same lobe x cos / pi over ring `id` (512 azimuths).
  const float ring = 0.5f * BITMASK_PI / count;
  const float theta = (id.x + 0.5f) * ring;
  const float3 tangent = toward_camera;
  const float3 bitangent = cross(normal, tangent);
  float hemisphere_full = 0.f;
  float hemisphere_camera = 0.f;
  for (uint a = 0u; a < 512u; ++a) {
    const float phi = (a + 0.5f) * (2.f * BITMASK_PI / 512.f);
    const float3 direction = normal * cos(theta) + sin(theta) * (tangent * cos(phi) + bitangent * sin(phi));
    const float lobe_cos = VmfLobeFast(cos(theta), dot(normal, view), dot(direction, view), r) * cos(theta) * sin(theta) * ring
                           * (2.f * BITMASK_PI / 512.f) / BITMASK_PI;
    hemisphere_full += lobe_cos;
    if (cos(phi) > 0.f) hemisphere_camera += lobe_cos;
  }
  const uint at = id.x * RESULTS;
  results[at + 0u] = BitmaskLobeCount(0xFFFFFFFFu, lobe) / 32.f;
  results[at + 1u] = BitmaskLobeCount(camera, lobe) / 32.f;
  results[at + 2u] = BitmaskLobeCount(~camera, lobe) / 32.f;
  results[at + 3u] = RunsCount(0xFFFFFFFFu, slice, jitter, pole, negative, r) / 32.f;
  results[at + 4u] = RunsCount(camera, slice, jitter, pole, negative, r) / 32.f;
  results[at + 5u] = RunsCount(~camera, slice, jitter, pole, negative, r) / 32.f;
  results[at + 6u] = sector_full / 32.f;
  results[at + 7u] = sector_camera / 32.f;
  results[at + 8u] = (sector_full - sector_camera) / 32.f;
  results[at + 9u] = saturate(1.f - BitmaskLobeCount(0xFFFFFFFFu, lobe) / 32.f);
  results[at + 10u] = exact ? 1.f : 0.f;
  results[at + 11u] = hemisphere_full;
  results[at + 12u] = hemisphere_camera;
  results[at + 13u] = BitmaskLobeCount(0u, lobe) / 32.f;
  results[at + 14u] = countbits(camera) / 32.f;
  results[at + 15u] = 0.f;
}
)";

// --lobe: S3-FLAT on the probe (the bars in the file comment).
int LobeProbe(ID3D11Device* device, ID3D11DeviceContext* context, const std::string& repository) {
  std::string source = LOBE_PROBE;
  std::string root = repository;
  std::replace(root.begin(), root.end(), '\\', '/');
  source.replace(source.find("REPOSITORY"), std::strlen("REPOSITORY"), root);
  // Written beside the test.
  if (!(std::ofstream("lobe_probe.cs_5_0.hlsl", std::ios::binary) << source)) return 10;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  Includes includes(".");
  if (FAILED(D3DCompileFromFile(L"lobe_probe.cs_5_0.hlsl", nullptr, &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                code.GetAddressOf(), errors.GetAddressOf()))) {
    std::fprintf(stderr, "probe compile failed: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return 3;
  }
  ComPtr<ID3D11ComputeShader> probe;
  if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, probe.GetAddressOf()))) return 5;
  constexpr UINT SLICES = 8192;
  constexpr UINT RESULTS = 16;
  D3D11_BUFFER_DESC desc = {.ByteWidth = SLICES * RESULTS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
  ComPtr<ID3D11Buffer> results;
  ComPtr<ID3D11UnorderedAccessView> results_view;
  if (FAILED(device->CreateBuffer(&desc, nullptr, results.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(results.Get(), nullptr, results_view.GetAddressOf()))) return 6;
  desc = {.ByteWidth = SLICES * RESULTS * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ, .StructureByteStride = 4};
  ComPtr<ID3D11Buffer> staging;
  if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return 7;
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  if (FAILED(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()))) return 8;

  struct Bar {
    double r;
    double camera;  // the camera-side half covered
    double behind;
  };
  int failures = 0;
  std::printf("lobe probe, %u slices: V = 1 - the weighted covered share (B: shipped, 8 bins; A: one weight a run; S: 32 weights; H: hemisphere integral)\n",
              SLICES);
  std::printf("%-4s %-5s | %-26s | %-26s | %-26s | %-17s | %-6s %-8s %s\n", "view", "r", "B full / camera / behind", "A full / camera / behind",
              "S full / camera / behind", "H full / camera", "cosine", "control", "r 0 exact");
  for (const Bar bar : {Bar{0.15, 0.433, 0.567}, Bar{0.40, 0.381, 0.619}}) {
    for (const double view_degrees : {45., 60., 75.}) {
      const std::array<float, 4> setup = {static_cast<float>(view_degrees * 3.14159265358979323846 / 180.), static_cast<float>(bar.r), SLICES, 0.f};
      context->UpdateSubresource(constants.Get(), 0, nullptr, setup.data(), 0, 0);
      context->CSSetShader(probe.Get(), nullptr, 0);
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, results_view.GetAddressOf(), nullptr);
      context->Dispatch(SLICES / 64, 1, 1);
      ID3D11UnorderedAccessView* no_uav = nullptr;
      context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
      context->CopyResource(staging.Get(), results.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return 9;
      const auto* values = static_cast<const float*>(mapped.pData);
      std::array<double, RESULTS> mean = {};
      size_t inexact = 0;
      for (UINT slice = 0; slice < SLICES; ++slice) {
        for (UINT i = 0; i < RESULTS; ++i) mean[i] += values[(slice * RESULTS) + i];
        inexact += (values[(slice * RESULTS) + 10] != 1.f) ? 1 : 0;
      }
      context->Unmap(staging.Get(), 0);
      for (UINT i = 0; i < RESULTS; ++i) mean[i] /= SLICES;
      // Rings 0..SLICES-1 sum the hemisphere integral (not a mean).
      const double hemisphere_full = mean[11] * SLICES;
      const double hemisphere_camera = mean[12] * SLICES;
      std::printf("%-4.0f %-5.2f | %.4f %.4f %.4f      | %.4f %.4f %.4f      | %.4f %.4f %.4f      | %.4f %.4f     | %.4f %.4f   %zu of %u inexact, open %.4f\n",
                  view_degrees, bar.r, 1 - mean[0], 1 - mean[1], 1 - mean[2], 1 - mean[3], 1 - mean[4], 1 - mean[5], 1 - mean[6], 1 - mean[7],
                  1 - mean[8], 1 - hemisphere_full, 1 - hemisphere_camera, mean[14], mean[9], inexact, SLICES, 1 - mean[13]);
      if (inexact != 0 || mean[13] != 0.) {
        std::printf("FAIL r 0: a weighted count differs from countbits, or open ground is not 1\n");
        ++failures;
      }
      if (view_degrees != 60.) continue;
      if (!(1 - mean[0] <= 0.015 && std::abs((1 - mean[1]) - bar.camera) <= 0.01 && std::abs((1 - mean[2]) - bar.behind) <= 0.01)) {
        std::printf("FAIL S3-FLAT (r %.2f): full %.4f (<= 0.015), camera side %.4f (%.3f +- 0.01), behind %.4f (%.3f +- 0.01)\n", bar.r, 1 - mean[0],
                    1 - mean[1], bar.camera, 1 - mean[2], bar.behind);
        ++failures;
      }
      // The lobe's change against the same estimator at r 0 (its cosine count: the horizon sectors' own bias, 0.0165
      // here), and the hemisphere integral's against 0.5: printed for the hand-back (the bar above is absolute).
      const double cosine_camera = 1 - mean[14];
      const double hemisphere_behind = 1 - (hemisphere_full - hemisphere_camera);
      std::printf("  lobe change from r 0: B camera %+.4f behind %+.4f; H camera %+.4f behind %+.4f; difference %+.4f %+.4f\n",
                  (1 - mean[1]) - cosine_camera, (1 - mean[2]) - (1 - cosine_camera), (1 - hemisphere_camera) - 0.5, hemisphere_behind - 0.5,
                  ((1 - mean[1]) - cosine_camera) - ((1 - hemisphere_camera) - 0.5), ((1 - mean[2]) - (1 - cosine_camera)) - (hemisphere_behind - 0.5));
      const bool per_sample = 1 - mean[3] <= 0.015 && std::abs((1 - mean[4]) - bar.camera) <= 0.01 && std::abs((1 - mean[5]) - bar.behind) <= 0.01;
      std::printf("  per-sample form (information): %s S3-FLAT at r %.2f\n", per_sample ? "passes" : "fails", bar.r);
      if (!(mean[9] > 0.015)) {
        std::printf("CONTROL FAILED: the per-slice saturate leaves %.4f at full occlusion (r %.2f), within the bar\n", mean[9], bar.r);
        ++failures;
      }
    }
  }
  std::printf("lobe probe: %d failure(s)\n", failures);
  return failures;
}

}  // namespace

int main(int argc, char** argv) {
  const bool lobe = argc == 3 && std::strcmp(argv[1], "--lobe") == 0;
  const bool lobe_shader = argc == 3 && std::strcmp(argv[1], "--lobe-shader") == 0;
  if (!lobe && !lobe_shader && argc != 2 && argc != 3) {
    std::fprintf(stderr,
                 "usage: gtvbao_flat <ground GT-VBAO .hlsl> [options.y: 1 Exact Depth Samples]\n"
                 "       gtvbao_flat --lobe <repository> | --lobe-shader <ground GT-VBAO .hlsl>\n");
    return 2;
  }
  const float exact_depth = (argc == 3 && !lobe && !lobe_shader) ? std::strtof(argv[2], nullptr) : 0.f;
  const float p00 = static_cast<float>(RowLength(0));
  const float p11 = static_cast<float>(RowLength(1));
  const double a_double = RowLength(2) / RowLength(3);
  const float a = static_cast<float>(a_double);
  const float b = static_cast<float>(VIEW_PROJECTION[11] - (a_double * VIEW_PROJECTION[15]));
  std::printf("camera: P00 %.6f P11 %.6f A %.8f B %.3f (near %.0f, far %.3g), radius on screen at %.0f: %.1f px\n", p00, p11, a, b, -b / a,
              b / (1. - a), DISTANCE, 0.5 * RADIUS * p11 / DISTANCE * HEIGHT);

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::fprintf(stderr, "no device\n");
    return 4;
  }
  if (lobe) return LobeProbe(device.Get(), context.Get(), argv[2]);
  const std::string shader_path = lobe_shader ? argv[2] : argv[1];
  const std::wstring path(shader_path.begin(), shader_path.end());
  // `roughness`: BITMASK_DIFFUSE_ROUGHNESS's text (nullptr: the pass's own, options.z 0: the row off as built).
  const auto compile = [&](const char* roughness) {
    const std::array<D3D_SHADER_MACRO, 2> macros = {D3D_SHADER_MACRO{"BITMASK_DIFFUSE_ROUGHNESS", roughness}, D3D_SHADER_MACRO{nullptr, nullptr}};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    ComPtr<ID3D11ComputeShader> compiled;
    Includes includes(shader_path.substr(0, shader_path.find_last_of("\\/")));
    if (FAILED(D3DCompileFromFile(path.c_str(), (roughness != nullptr) ? macros.data() : nullptr, &includes, "main", "cs_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      std::fprintf(stderr, "compile failed: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return compiled;
    }
    device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, compiled.GetAddressOf());
    return compiled;
  };
  ComPtr<ID3D11ComputeShader> shader = compile(nullptr);
  if (shader == nullptr) return 3;

  D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                               .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
  ComPtr<ID3D11Texture2D> output;
  ComPtr<ID3D11UnorderedAccessView> output_view;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, output.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf()))) return 6;
  desc.BindFlags = 0;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return 7;
  D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = 128, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  if (FAILED(device->CreateBuffer(&buffer_desc, nullptr, constants.GetAddressOf()))) return 8;

  std::vector<float> last_values;  // the last run's output, every pixel
  const auto run = [&](const Scene& scene, float radius, float thickness) {
    const double pitch = scene.pitch_degrees * 3.14159265358979323846 / 180.;
    const double eye_height = DISTANCE * std::sin(pitch);
    // View space x right, y up, z forward; the world's up there, and the ground's forward axis.
    const std::array<double, 3> up = {0, std::cos(pitch), -std::sin(pitch)};
    const std::array<double, 3> forward = {0, std::sin(pitch), std::cos(pitch)};
    const std::array<double, 3> centre = {0, 0, DISTANCE};
    const double half = 0.25 * (DISTANCE * 0.414 * 2);  // the harness's plateau: half the ground quad's half size
    std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT, 1.f);
    std::vector<uint8_t> on_plateau(depth.size());
    std::vector<std::array<double, 3>> ground_point(depth.size());
    std::vector<uint8_t> is_ground(depth.size());
    const auto dot = [](const std::array<double, 3>& l, const std::array<double, 3>& r) { return (l[0] * r[0]) + (l[1] * r[1]) + (l[2] * r[2]); };
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
        const std::array<double, 3> direction = {((x + 0.5) / WIDTH * 2 - 1) / p00, (1 - ((y + 0.5) / HEIGHT * 2)) / p11, 1};
        const double toward = dot(up, direction);
        if (toward >= 0) continue;
        double z = -eye_height / toward;
        if (scene.plateau != 0) {
          const double top = -(eye_height - scene.plateau) / toward;
          const std::array<double, 3> hit = {direction[0] * top, direction[1] * top, top};
          const std::array<double, 3> offset = {hit[0] - centre[0], hit[1] - centre[1], hit[2] - centre[2]};
          const bool inside = std::abs(offset[0]) < half && std::abs(dot(offset, forward) - (scene.plateau * dot(up, forward))) < half;
          if (inside) {
            z = top;
            on_plateau[index] = 1;
          }
        }
        if (on_plateau[index] == 0) {
          is_ground[index] = 1;
          ground_point[index] = {direction[0] * z, direction[1] * z, z};
        }
        double value = a_double + (b / z);
        if (value >= 1.) continue;
        if (scene.quantize) value = std::round(value * 16777215.) / 16777215.;
        depth[index] = static_cast<float>(value);
      }
    }
    // The plateau's pixels summed over the screen's top-left rectangles: a square's count in four reads.
    std::vector<uint32_t> plateau_sum((static_cast<size_t>(WIDTH) + 1) * (HEIGHT + 1), 0);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t at = ((static_cast<size_t>(y) + 1) * (WIDTH + 1)) + x + 1;
        plateau_sum[at] = on_plateau[(static_cast<size_t>(y) * WIDTH) + x] + plateau_sum[at - 1] + plateau_sum[at - (WIDTH + 1)] - plateau_sum[at - (WIDTH + 1) - 1];
      }
    }
    // A plateau pixel within `reach` pixels of (x, y) on each axis.
    const auto plateau_within = [&](int x, int y, int reach) {
      const size_t left = std::max(x - reach, 0);
      const size_t top = std::max(y - reach, 0);
      const size_t right = std::min(x + reach + 1, static_cast<int>(WIDTH));
      const size_t bottom = std::min(y + reach + 1, static_cast<int>(HEIGHT));
      const auto sum = [&](size_t column, size_t row) { return plateau_sum[(row * (WIDTH + 1)) + column]; };
      return sum(right, bottom) - sum(left, bottom) - sum(right, top) + sum(left, top) > 0;
    };
    D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = depth.data(), .SysMemPitch = WIDTH * 4};
    depth_texture.Reset();
    depth_view.Reset();
    device->CreateTexture2D(&depth_desc, &data, depth_texture.GetAddressOf());
    device->CreateShaderResourceView(depth_texture.Get(), nullptr, depth_view.GetAddressOf());
    std::array<float, 32> settings = {p00, p11, a, b, WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT, radius, thickness, 0.f, 1.f};
    settings[29] = exact_depth;
    context->UpdateSubresource(constants.Get(), 0, nullptr, settings.data(), 0, 0);
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    ID3D11UnorderedAccessView* no_uav = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    std::vector<float>& value = last_values;
    value.resize(depth.size());
    for (UINT y = 0; y < HEIGHT; ++y) std::memcpy(value.data() + (y * WIDTH), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), WIDTH * 4);
    context->Unmap(staging.Get(), 0);

    // RENODX_GTVBAO_DUMP: a file for the raw output of the flat 13.6 degree R32F run (a probe copy's per-pixel values).
    if (const char* dump = std::getenv("RENODX_GTVBAO_DUMP"); dump != nullptr && scene.pitch_degrees == 13.6 && !scene.quantize && scene.plateau == 0
                                                      && thickness == THICKNESS) {
      if (FILE* file = std::fopen(dump, "wb"); file != nullptr) {
        std::fwrite(value.data(), sizeof(float), value.size(), file);
        std::fclose(file);
      }
    }
    Result result;
    size_t under = 0;
    for (int y = 0; y < static_cast<int>(HEIGHT); ++y) {
      for (int x = 0; x < static_cast<int>(WIDTH); ++x) {
        const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
        if (is_ground[index] == 0 || depth[index] >= 1.f) continue;
        const auto& point = ground_point[index];
        const double radius_pixels = 0.5 * radius * p11 / point[2] * HEIGHT;
        if (radius_pixels < 1) continue;  // the shader leaves 1
        const double v = value[index];
        ++result.shaded;
        result.mean += v;
        result.lowest = std::min(result.lowest, v);
        under += (v < 0.95) ? 1 : 0;
        if (scene.plateau == 0) continue;
        if (!plateau_within(x, y, OPEN_PIXELS)) {
          ++result.open_screen;
          result.open_screen_mean += v;
          result.open_screen_lowest = std::min(result.open_screen_lowest, v);
        } else if (plateau_within(x, y, BESIDE_PIXELS)) {
          ++result.beside;
          result.beside_mean += v;
        }
        // 3D: the point's distance to the plateau's square (its plane at the plateau's height).
        const std::array<double, 3> offset = {point[0] - centre[0], point[1] - centre[1], point[2] - centre[2]};
        const double across = std::max(0., std::abs(offset[0]) - half);
        const double along = std::max(0., std::abs(dot(offset, forward)) - half);
        const double distance = std::sqrt((across * across) + (along * along) + (scene.plateau * scene.plateau));
        if (distance > radius) {
          ++result.open3d;
          result.open3d_mean += v;
          result.open3d_lowest = std::min(result.open3d_lowest, v);
        }
      }
    }
    result.mean /= std::max<size_t>(result.shaded, 1);
    result.under = static_cast<double>(under) / std::max<size_t>(result.shaded, 1);
    result.open_screen_mean /= std::max<size_t>(result.open_screen, 1);
    result.open3d_mean /= std::max<size_t>(result.open3d, 1);
    result.beside_mean /= std::max<size_t>(result.beside, 1);
    return result;
  };

  int failures = 0;
  if (lobe_shader) {
    const std::array<Scene, 4> scenes = {Scene{.pitch_degrees = 13.6}, Scene{.pitch_degrees = 45.}, Scene{.pitch_degrees = 90.},
                                         Scene{.pitch_degrees = 13.6, .plateau = 1000.}};
    std::array<std::vector<float>, 4> off;
    std::array<Result, 4> off_result;
    for (size_t i = 0; i < scenes.size(); ++i) {
      off_result[i] = run(scenes[i], RADIUS, THICKNESS);
      off[i] = last_values;
    }
    for (const char* roughness : {"0.f", "1e-3f", "0.15f", "0.40f"}) {
      shader = compile(roughness);
      if (shader == nullptr) return 3;
      for (size_t i = 0; i < scenes.size(); ++i) {
        const Result on = run(scenes[i], RADIUS, THICKNESS);
        size_t changed = 0;
        size_t open = 0;
        size_t open_moved = 0;
        for (size_t p = 0; p < last_values.size(); ++p) {
          changed += (std::memcmp(&last_values[p], &off[i][p], 4) != 0) ? 1 : 0;
          if (off[i][p] != 1.f) continue;
          ++open;
          open_moved += (last_values[p] != 1.f) ? 1 : 0;
        }
        std::printf("r %-6s pitch %-5.1f plateau %-5.0f: %zu of %zu outputs changed; open (1 undefined) %zu, of them not 1 %zu; mean %.4f -> %.4f, "
                    "plateau side %.4f -> %.4f\n",
                    roughness, scenes[i].pitch_degrees, scenes[i].plateau, changed, last_values.size(), open, open_moved, off_result[i].mean, on.mean,
                    off_result[i].beside_mean, on.beside_mean);
        if (std::strcmp(roughness, "0.f") == 0 && changed != 0) {
          std::printf("FAIL: r 0 changed %zu outputs\n", changed);
          ++failures;
        }
        if (open_moved != 0) {
          std::printf("FAIL: open ground (1 undefined) moved on %zu pixels\n", open_moved);
          ++failures;
        }
        if (scenes[i].plateau == 0) continue;
        if (std::strcmp(roughness, "1e-3f") == 0 && changed == 0) {
          std::printf("CONTROL FAILED: r 1e-3 changed nothing (the weight doesn't reach the pass)\n");
          ++failures;
        }
        if (std::strcmp(roughness, "0.40f") == 0 && !(std::abs(on.beside_mean - off_result[i].beside_mean) > 1e-3)) {
          std::printf("CONTROL FAILED: r 0.40 left the plateau side's mean (%.4f)\n", on.beside_mean);
          ++failures;
        }
      }
    }
    std::printf("lobe shader: %d failure(s)\n", failures);
    return failures;
  }
  std::printf("%-6s %-5s %-8s %7s %8s %8s %7s | %-28s | %-28s | %s\n", "pitch", "depth", "plateau", "shaded", "mean", "lowest", "<0.95", ("open " + std::to_string(OPEN_PIXELS) + " px (n mean lowest)").c_str(),
              "open 3D (n mean lowest)", "beside (n mean)");
  for (const double pitch : {5., 8., 13.6, 20., 30., 45., 60., 75., 90.}) {
    for (const bool quantize : {false, true}) {
      for (const double plateau : {0., 1000.}) {
        const Result r = run({.pitch_degrees = pitch, .quantize = quantize, .plateau = plateau}, RADIUS, THICKNESS);
        std::printf("%-6.1f %-5s %-8.0f %7zu %8.4f %8.4f %7.4f | %6zu %8.4f %8.4f    | %6zu %8.4f %8.4f    | %zu %.4f\n", pitch, quantize ? "d24" : "f32", plateau,
                    r.shaded, r.mean, r.lowest, r.under, r.open_screen, r.open_screen_mean, r.open_screen_lowest, r.open3d, r.open3d_mean, r.open3d_lowest, r.beside,
                    r.beside_mean);
      }
    }
  }
  // Control: the plateau must darken the ground beside it (else the dispatch did nothing); thickness 0 beside. Its pixels
  // counted at least 100 at 256 x 144: SCALE x SCALE as many here.
  const Result thin = run({.pitch_degrees = 13.6}, RADIUS, 0.f);
  const Result beside = run({.pitch_degrees = 13.6, .plateau = 1000.}, RADIUS, THICKNESS);
  std::printf("thickness 0, flat 13.6: mean %.4f lowest %.4f; control: plateau beside (%zu pixels, > %d) mean %.4f, open 3D %.4f\n", thin.mean,
              thin.lowest, beside.beside, 100 * SCALE * SCALE, beside.beside_mean, beside.open3d_mean);
  if (!(beside.beside > 100 * SCALE * SCALE && beside.beside_mean < beside.open3d_mean - 0.03)) {
    std::printf("CONTROL FAILED: the plateau doesn't darken its side\n");
    ++failures;
  }
  return failures;
}
