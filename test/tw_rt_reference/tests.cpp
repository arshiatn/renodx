// The reference build's samplers (reference suite step 1, G1 / M1 / M7: src/games/twattila/dlaa_helper/rt_reference.hlsli)
// on the GPU, through samplers.hlsl: each against its own closed form, computed here in double precision.
// 1. RefRandom (pcg4d) over the 4K view's texels: uniform (mean, variance, 2025 bins of 4096 samples), no correlation
//    between its dimensions, neighbouring texels or consecutive samples.
// 2. RefConcentricDisk: the unit disk's moments from a 1024 x 1024 grid of u, equal areas (8 rings x 16 sectors: chi-square)
//    from 2^22 random u.
// 3. RefCosineDirection over six normals (the basis's z = -1 corner too): unit, above the surface, E[n.d] = 2/3,
//    E[d d^T] = (I + n n^T) / 4, the cube faces' cosine means (1 + n_a^2) / 8 +- n_a / 4 (rt_reference.hlsli's
//    RefCubeCosineMean, rt_sky.hlsli SkyCalibration), cos^2 uniform.
// 4. RefBasis: orthonormal and right-handed over 200000 normals.
// 5. RefVisibleNormal with RefVisibleNormalWeight (Heitz 2018, G2 / G1) over GGX widths and views: E[G2 / G1] equals the
//    lobe's albedo integrated over D (in D sampling's variable, tan theta = alpha tan s, an 8192 x 2048 grid: the most
//    different measure), and the microfacet normals of random u fall in each band of xi = sin^2 s as the visible-normal
//    density says. CONTROL: the share of samples above the horizon (the helper's estimator before I5) must miss the
//    albedo for rough lobes.
// 6. RefSobol (Burley 2020's Owen-scrambled Sobol, R-1017) over 4096 seed sets of 512 points (a group at 4096 spp): every
//    aligned block of 2^m points a (0,m,2)-net (m = 1..9), every value in [0, 1), each point uniform over the sets (a
//    64-bin chi-square a dimension at points 0, 1 and 511; index 0 jointly on 16 x 16), four exact values equal to
//    sobol_selftest.py's uint32 mirror (tools/tw/testbin/scratch/sobol_1209). CONTROLS: the index mixed by a non-nested
//    hash first must break the nets; one scramble shared by every set must fail the uniformity.
// 7. The reference's grass (R-2509 step 0; grass.hlsl): at 4K a wall with a card before it in each of eight columns: grass as
//    shown (0x08), a swaying blade (0x10), its still copy (0x20), something solid, grass 0.08 % of the distance off the wall, nothing, grass
//    behind a still copy of the same mesh, and a swaying blade half a millimetre before its still copy (a blade's root). For each mask of a run (none, `no_grass`, `all`, `all_still`) every texel of a
//    column must answer alike: whether a light and the sun are seen, whether the camera's first hit lies on its pixel
//    (RefPrimary: 1 on it, 2 more than 0.1 % of its distance off), and with REF_GRASS_HITS which rays grass and a still copy blocked. CONTROLS: 0xC5
//    under the name `all` must fail the grass as shown (the light seen), 0xFD the still copy (not seen); a build that does not
//    count (no mask, no REF_GRASS_HITS) says 1 where something solid stands 10 cm before the wall.
// 8. No ray ends (REF_NO_END, R-2422; far.hlsl): one path a texel from the middle of a closed solid box, 24 km a side, under
//    a sky and a sun of 1: the light is exactly 0 in every texel. Without REF_NO_END (10 km a ray) every texel is lit.
//    CONTROL: later rays that end at 10 km (MUTANT_REF_LATER_END) must bring light.
// 9. The direct light of a texel's own surface and of a path's hit (R-2985; surface_light.hlsl), the sun's radius 3 degrees: across the
//    half shadow of a straight edge the light and the sun's visible share equal the integral over the seen part of the disk, from both
//    sides of the edge; a leaf whose triangle looks away from the light while its drawn normal is lit gets the whole sun and a torch's
//    light, and nothing behind a wall; a hit turned one degree toward or past the sun takes angle and side by the drawn point; no sun, no
//    light. CONTROLS (MUTANT_REF_SURFACE_LIGHT): 1 a sky without a sun still aims, 2 every ray from the camera's side, 3 the angle to the
//    disk's middle at the pixel, 4 the share with the angle in it, 5 a hit's angle and side by the disk's middle.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [<dump folder>]: the dump folder gets each sampler's inputs
// and outputs (disk.bin, cosine.bin, vndf.bin: float32 records) for tools/tw/reference/xcheck.
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr double PI = 3.14159265358979323846;
// RefRandom's texels: the game's 4K view (R-631; 512 x 512 before), its uniformity bins 4096 samples each as then.
constexpr uint32_t TEXELS_WIDTH = 3840;
constexpr uint32_t TEXELS_HEIGHT = 2160;
constexpr int RANDOM_BINS = static_cast<int>(TEXELS_WIDTH * TEXELS_HEIGHT / 4096);  // 2025

struct TestInput {
  std::array<float, 4> u = {};
  std::array<float, 4> frame = {};
};

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

double Dot(const Vec3& a, const Vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Normalize(const Vec3& v) {
  const double length = std::sqrt(Dot(v, v));
  return {v.x / length, v.y / length, v.z / length};
}

// Smith's Lambda for GGX of width alpha (the same closed form as RefSmithLambda, in double).
double Lambda(double cosine, double alpha) {
  const double c2 = std::max(cosine * cosine, 1e-12);
  return 0.5 * (-1.0 + std::sqrt(1.0 + alpha * alpha * (1.0 - c2) / c2));
}

// Integrals over the GGX lobe of width alpha seen from `view` by the midpoint rule in (s, phi), tan theta = alpha tan s
// (D sampling's own variable: xi = sin^2 s, its density D (n.h) uniform in (xi, phi); the grid's density follows the
// lobe at every width): the albedo, the integral of D G2 (v.h) / (n.v) where the reflected direction is above the surface
// (E[G2 / G1] under visible normals), and the visible-normal density's mass G1 (v.h)+ D / (n.v) in 8 bands of xi.
struct LobeIntegrals {
  double albedo = 0.0;
  std::array<double, 8> bands = {};
};
LobeIntegrals IntegrateLobe(const Vec3& view, double alpha) {
  constexpr int S_STEPS = 8192;
  constexpr int PHI_STEPS = 2048;
  LobeIntegrals integrals;
  const double lambda_view = Lambda(view.z, alpha);
  const double cell = (PI / 2.0 / S_STEPS) * (2.0 * PI / PHI_STEPS);
  for (int i = 0; i < S_STEPS; ++i) {
    const double s = (i + 0.5) / S_STEPS * (PI / 2.0);
    const double t = std::tan(s);
    const double cos_theta = 1.0 / std::sqrt(1.0 + alpha * alpha * t * t);
    const double sin_theta = alpha * t * cos_theta;
    // D sin(theta) d(theta) / ds: D = 1 / (pi alpha^2 cos^4 (1 + t^2)^2), d(theta) / ds = alpha (1 + t^2) / (1 + alpha^2 t^2).
    const double d_term = 1.0 / (PI * alpha * alpha * std::pow(cos_theta, 4.0) * (1.0 + t * t) * (1.0 + t * t)) * sin_theta
                          * (alpha * (1.0 + t * t) / (1.0 + alpha * alpha * t * t)) * cell;
    const int band = std::min(static_cast<int>(std::sin(s) * std::sin(s) * 8.0), 7);
    for (int j = 0; j < PHI_STEPS; ++j) {
      const double phi = 2.0 * PI * (j + 0.5) / PHI_STEPS;
      const Vec3 half_vector = {sin_theta * std::cos(phi), sin_theta * std::sin(phi), cos_theta};
      const double view_half = Dot(view, half_vector);
      if (view_half <= 0.0) continue;
      const double weight = d_term * view_half / view.z;
      integrals.bands[band] += weight / (1.0 + lambda_view);
      const double light_z = 2.0 * view_half * cos_theta - view.z;
      if (light_z <= 0.0) continue;
      integrals.albedo += weight / (1.0 + lambda_view + Lambda(light_z, alpha));
    }
  }
  return integrals;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder> [<dump folder>]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const std::string dump_folder = (argc > 3) ? argv[3] : "";
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));
  ComPtr<IDxcIncludeHandler> includes;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&includes)));
  const std::wstring wide_repository(repository.begin(), repository.end());
  const std::wstring helper_folder = wide_repository + L"\\src\\games\\twattila\\dlaa_helper";
  // A shader of this folder (null: it did not compile).
  const auto compile = [&](const wchar_t* file, const std::vector<const wchar_t*>& defines) {
    const std::wstring path = wide_repository + L"\\test\\tw_rt_reference\\" + file;
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) return object;
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-I", helper_folder.c_str()};
    for (const wchar_t* define : defines) arguments.insert(arguments.end(), {L"-D", define});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    HRESULT status = compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    if (SUCCEEDED(status)) result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      if (result != nullptr) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return object;
    }
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    return object;
  };
  const ComPtr<IDxcBlob> object = compile(L"samplers.hlsl", {});
  CHECK(object != nullptr);

  // RENODX_TW_TEST_D3D12_DEBUG: the debug layer, its errors the test's too (a changed scene's first run).
  const bool debug_layer = GetEnvironmentVariableA("RENODX_TW_TEST_D3D12_DEBUG", nullptr, 0) != 0;
  if (debug_layer) {
    ComPtr<ID3D12Debug> debug;
    CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))));
    debug->EnableDebugLayer();
  }
  // Checked: D3D12CreateDevice(nullptr) would take the default adapter.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;

  // b1 the Reference cbuffer's eight words, t100 the inputs, u100 the outputs.
  const std::array<D3D12_ROOT_PARAMETER, 3> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 100}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 100}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  CHECK(SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)));
  ComPtr<ID3D12RootSignature> root;
  CHECK(SUCCEEDED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root))));
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(),
                                                           .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
  ComPtr<ID3D12PipelineState> pipeline;
  CHECK(SUCCEEDED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline))));

  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  // One sampler over the inputs (word: the sampler, extra: ref_b): its outputs, one float4 an input.
  const auto run = [&](uint32_t word, uint32_t extra, const std::vector<TestInput>& inputs) {
    const auto count = static_cast<uint32_t>(inputs.size());
    ComPtr<ID3D12Resource> input_buffer = buffer(inputs.size() * sizeof(TestInput), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    input_buffer->Map(0, nullptr, &mapped);
    std::memcpy(mapped, inputs.data(), inputs.size() * sizeof(TestInput));
    input_buffer->Unmap(0, nullptr);
    const uint64_t output_size = uint64_t{count} * 16;
    ComPtr<ID3D12Resource> output_buffer = buffer(output_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ComPtr<ID3D12Resource> readback = buffer(output_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    const std::array<uint32_t, 8> words = {word, count, extra, 0u, 0u, 0u, TEXELS_WIDTH, TEXELS_HEIGHT};
    list->SetComputeRootSignature(root.Get());
    list->SetPipelineState(pipeline.Get());
    list->SetComputeRoot32BitConstants(0, 8, words.data(), 0);
    list->SetComputeRootShaderResourceView(1, input_buffer->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(2, output_buffer->GetGPUVirtualAddress());
    // Rows of 1024 groups of 64 (65536 ids a row): D3D12 takes at most 65535 groups a dimension (part 1 needs 129600).
    list->Dispatch(1024, (count + 65535) / 65536, 1);
    const D3D12_RESOURCE_BARRIER to_copy = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = output_buffer.Get(),
                                                           .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                           .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list->ResourceBarrier(1, &to_copy);
    list->CopyBufferRegion(readback.Get(), 0, output_buffer.Get(), 0, output_size);
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    std::vector<std::array<float, 4>> outputs(count);
    readback->Map(0, nullptr, &mapped);
    std::memcpy(outputs.data(), mapped, output_size);
    readback->Unmap(0, nullptr);
    return outputs;
  };
  const auto dump = [&](const char* name, const std::vector<TestInput>& inputs, const std::vector<std::array<float, 4>>& outputs) {
    if (dump_folder.empty()) return;
    std::ofstream file(dump_folder + "\\" + name, std::ios::binary | std::ios::app);
    for (size_t index = 0; index < inputs.size(); ++index) {
      file.write(reinterpret_cast<const char*>(&inputs[index]), sizeof(TestInput));
      file.write(reinterpret_cast<const char*>(outputs[index].data()), 16);
    }
  };
  if (!dump_folder.empty()) {
    for (const char* name : {"disk.bin", "cosine.bin", "vndf.bin"}) std::remove((dump_folder + "\\" + name).c_str());
  }
  int failures = 0;
  const auto expect = [&](const char* what, double measured, double expected, double tolerance) {
    const bool ok = std::abs(measured - expected) <= tolerance;
    failures += ok ? 0 : 1;
    std::printf("  %-58s %+.6f expected %+.6f (+- %.6f) %s\n", what, measured, expected, tolerance, ok ? "ok" : "FAIL");
  };
  // A grid of side x side uniform points (the strata's centres): deterministic quadrature for the samplers' moments.
  const auto grid = [](int side, const std::array<float, 4>& frame, float alpha) {
    std::vector<TestInput> inputs(static_cast<size_t>(side) * side);
    for (int y = 0; y < side; ++y) {
      for (int x = 0; x < side; ++x) {
        inputs[static_cast<size_t>(y) * side + x] = {.u = {(x + 0.5f) / side, (y + 0.5f) / side, alpha, 0.f}, .frame = frame};
      }
    }
    return inputs;
  };

  // 1. RefRandom: 3840 x 2160 texels, sample 7 and 8.
  {
    std::printf("RefRandom (pcg4d), %u x %u texels\n", TEXELS_WIDTH, TEXELS_HEIGHT);
    const std::vector<TestInput> none(size_t{TEXELS_WIDTH} * TEXELS_HEIGHT);
    const auto first = run(0, 7, none);
    const auto second = run(0, 8, none);
    const double n = static_cast<double>(first.size());
    const auto correlation = [&](const auto& a_of, const auto& b_of, size_t count) {
      double sa = 0.0, sb = 0.0, saa = 0.0, sbb = 0.0, sab = 0.0;
      for (size_t index = 0; index < count; ++index) {
        const double a = a_of(index);
        const double b = b_of(index);
        sa += a;
        sb += b;
        saa += a * a;
        sbb += b * b;
        sab += a * b;
      }
      const double c = static_cast<double>(count);
      return (sab / c - (sa / c) * (sb / c)) / std::sqrt((saa / c - (sa / c) * (sa / c)) * (sbb / c - (sb / c) * (sb / c)));
    };
    for (int dimension = 0; dimension < 4; ++dimension) {
      double sum = 0.0, squares = 0.0;
      std::vector<double> bins(RANDOM_BINS, 0.0);
      for (const auto& value : first) {
        sum += value[dimension];
        squares += value[dimension] * value[dimension];
        bins[std::min(static_cast<int>(double{value[dimension]} * RANDOM_BINS), RANDOM_BINS - 1)] += 1.0;
      }
      double chi = 0.0;
      for (const double bin : bins) chi += (bin - n / RANDOM_BINS) * (bin - n / RANDOM_BINS) / (n / RANDOM_BINS);
      const std::string label = "dimension " + std::to_string(dimension);
      expect((label + ": mean").c_str(), sum / n, 0.5, 4.0 * std::sqrt(1.0 / 12.0 / n));
      expect((label + ": variance").c_str(), squares / n - (sum / n) * (sum / n), 1.0 / 12.0, 4.0 * std::sqrt(1.0 / 180.0 / n));
      const double freedom = RANDOM_BINS - 1.0;
      expect((label + ": chi-square of " + std::to_string(RANDOM_BINS) + " bins (" + std::to_string(RANDOM_BINS - 1) + " dof)").c_str(), chi, freedom, 4.0 * std::sqrt(2.0 * freedom));
    }
    const double limit = 4.0 / std::sqrt(n);
    expect("dimensions 0 / 1 correlation", correlation([&](size_t i) { return first[i][0]; }, [&](size_t i) { return first[i][1]; }, first.size()), 0.0, limit);
    expect("dimensions 0 / 3 correlation", correlation([&](size_t i) { return first[i][0]; }, [&](size_t i) { return first[i][3]; }, first.size()), 0.0, limit);
    expect("neighbouring texels' correlation", correlation([&](size_t i) { return first[i][0]; }, [&](size_t i) { return first[i + 1][0]; }, first.size() - 1), 0.0, limit);
    expect("samples 7 / 8 correlation", correlation([&](size_t i) { return first[i][0]; }, [&](size_t i) { return second[i][0]; }, first.size()), 0.0, limit);
  }

  // 2. RefConcentricDisk.
  {
    std::printf("RefConcentricDisk, 1024 x 1024 grid\n");
    const std::vector<TestInput> inputs = grid(1024, {}, 0.f);
    const auto outputs = run(1, 0, inputs);
    dump("disk.bin", inputs, outputs);
    double mean_x = 0.0, mean_y = 0.0, r2 = 0.0, x2 = 0.0, largest = 0.0;
    for (const auto& value : outputs) {
      const double radius2 = double{value[0]} * value[0] + double{value[1]} * value[1];
      mean_x += value[0];
      mean_y += value[1];
      r2 += radius2;
      x2 += double{value[0]} * value[0];
      largest = std::max(largest, radius2);
    }
    const double n = static_cast<double>(outputs.size());
    expect("E[x]", mean_x / n, 0.0, 1e-5);
    expect("E[y]", mean_y / n, 0.0, 1e-5);
    expect("E[r^2]", r2 / n, 0.5, 1e-5);
    expect("E[x^2]", x2 / n, 0.25, 1e-5);
    expect("largest r^2 (inside the disk)", std::min(largest, 1.0), largest, 1e-6);
    std::mt19937 generator(2026u);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    std::vector<TestInput> random_inputs(size_t{1} << 22);
    for (TestInput& input : random_inputs) input.u = {uniform(generator), uniform(generator), 0.f, 0.f};
    const auto random_outputs = run(1, 0, random_inputs);
    std::array<double, 128> areas = {};
    for (const auto& value : random_outputs) {
      const double radius2 = double{value[0]} * value[0] + double{value[1]} * value[1];
      const double angle = std::atan2(double{value[1]}, double{value[0]}) + PI;
      areas[std::min(static_cast<int>(radius2 * 8.0), 7) * 16 + std::min(static_cast<int>(angle / (2.0 * PI) * 16.0), 15)] += 1.0;
    }
    const double expected_count = static_cast<double>(random_outputs.size()) / 128.0;
    double chi = 0.0;
    for (const double area : areas) chi += (area - expected_count) * (area - expected_count) / expected_count;
    expect("8 rings x 16 sectors: chi-square (127 dof)", chi, 127.0, 4.0 * std::sqrt(2.0 * 127.0));
  }

  // 3. RefCosineDirection.
  {
    const std::array<Vec3, 6> normals = {{{0, 0, 1}, {0, 0, -1}, {0, 1, 0}, Normalize({1, 1, 1}), Normalize({0.3, -0.2, -0.93}), Normalize({1e-4, 0, -1})}};
    for (const Vec3& normal : normals) {
      std::printf("RefCosineDirection around (%.4f, %.4f, %.4f), 1024 x 1024 grid\n", normal.x, normal.y, normal.z);
      const std::vector<TestInput> inputs = grid(1024, {static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z), 0.f}, 0.f);
      const auto outputs = run(2, 0, inputs);
      dump("cosine.bin", inputs, outputs);
      const double n = static_cast<double>(outputs.size());
      const std::array<double, 3> axis = {normal.x, normal.y, normal.z};
      double length_error = 0.0, lowest = 1.0, cosine = 0.0, cosine2 = 0.0;
      std::array<double, 9> moments = {};
      std::array<double, 6> faces = {};
      std::array<double, 9> below = {};
      for (const auto& value : outputs) {
        const std::array<double, 3> d = {value[0], value[1], value[2]};
        const double c = d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2];
        length_error = std::max(length_error, std::abs(std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - 1.0));
        lowest = std::min(lowest, c);
        cosine += c;
        cosine2 += c * c;
        for (int row = 0; row < 3; ++row) {
          for (int column = 0; column < 3; ++column) moments[row * 3 + column] += d[row] * d[column];
          faces[row * 2 + ((d[row] < 0.0) ? 1 : 0)] += d[row] * d[row];
        }
        for (int step = 1; step <= 9; ++step) below[step - 1] += (c * c < step / 10.0) ? 1.0 : 0.0;
      }
      expect("|d| - 1 (largest)", length_error, 0.0, 1e-5);
      expect("lowest n.d (above the surface)", std::min(lowest, 0.0), 0.0, 1e-6);
      expect("E[n.d]", cosine / n, 2.0 / 3.0, 1e-4);
      expect("E[(n.d)^2]", cosine2 / n, 0.5, 1e-4);
      double worst_moment = 0.0;
      double worst_face = 0.0;
      double worst_cdf = 0.0;
      for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
          const double expected = (((row == column) ? 1.0 : 0.0) + axis[row] * axis[column]) / 4.0;
          worst_moment = std::max(worst_moment, std::abs(moments[row * 3 + column] / n - expected));
        }
        const double base = (1.0 + axis[row] * axis[row]) / 8.0;
        worst_face = std::max({worst_face, std::abs(faces[row * 2] / n - (base + axis[row] / 4.0)), std::abs(faces[row * 2 + 1] / n - (base - axis[row] / 4.0))});
      }
      for (int step = 1; step <= 9; ++step) worst_cdf = std::max(worst_cdf, std::abs(below[step - 1] / n - step / 10.0));
      expect("E[d d^T] - (I + n n^T) / 4 (largest entry)", worst_moment, 0.0, 1e-4);
      expect("cube faces' cosine means - (1 + n_a^2) / 8 +- n_a / 4", worst_face, 0.0, 1e-4);
      expect("P(cos^2 < c) - c, c = 0.1 .. 0.9 (largest)", worst_cdf, 0.0, 2e-3);
    }
  }

  // 4. RefBasis.
  {
    std::printf("RefBasis, 200000 normals\n");
    std::vector<TestInput> inputs;
    uint32_t seed = 12345u;
    const auto random = [&seed]() {
      seed = seed * 1664525u + 1013904223u;
      return static_cast<double>(seed >> 8) / 16777216.0;
    };
    for (const Vec3& corner : {Vec3{0, 0, 1}, Vec3{0, 0, -1}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, -1, 0}, Normalize({1e-6, 0, -1}), Normalize({0, 1e-6, 1})}) {
      inputs.push_back({.frame = {static_cast<float>(corner.x), static_cast<float>(corner.y), static_cast<float>(corner.z), 0.f}});
    }
    while (inputs.size() < 200000) {
      const double z = 2.0 * random() - 1.0;
      const double angle = 2.0 * PI * random();
      const double radius = std::sqrt(std::max(1.0 - z * z, 0.0));
      inputs.push_back({.frame = {static_cast<float>(radius * std::cos(angle)), static_cast<float>(radius * std::sin(angle)), static_cast<float>(z), 0.f}});
    }
    const auto outputs = run(3, 0, inputs);
    double worst_dot = 0.0;
    double worst_handed = 0.0;
    for (const auto& value : outputs) {
      worst_dot = std::max({worst_dot, std::abs(double{value[0]}), std::abs(double{value[1]}), std::abs(double{value[2]})});
      worst_handed = std::max(worst_handed, std::abs(double{value[3]} - 1.0));
    }
    expect("largest |t.b|, |t.n|, |b.n|", worst_dot, 0.0, 1e-5);
    expect("largest |(t x b).n - 1| (right-handed)", worst_handed, 0.0, 1e-5);
  }

  // 5. RefVisibleNormal with its G2 / G1 weight.
  {
    for (const double alpha : {0.0064, 0.05, 0.25, 0.6, 1.0}) {
      for (const double view_cosine : {0.05, 0.3, 0.7, 1.0}) {
        const Vec3 view = {std::sqrt(std::max(1.0 - view_cosine * view_cosine, 0.0)), 0.0, view_cosine};
        std::printf("RefVisibleNormal alpha %.4f, n.v %.2f, 512 x 512 grid\n", alpha, view_cosine);
        const std::vector<TestInput> inputs = grid(512, {static_cast<float>(view.x), static_cast<float>(view.y), static_cast<float>(view.z), 0.f}, static_cast<float>(alpha));
        const auto outputs = run(4, 0, inputs);
        dump("vndf.bin", inputs, outputs);
        const LobeIntegrals integrals = IntegrateLobe(view, alpha);
        const double n = static_cast<double>(outputs.size());
        double weight = 0.0, above = 0.0, lowest_view_half = 1.0, lowest_z = 1.0;
        for (const auto& value : outputs) {
          const Vec3 half_vector = {value[0], value[1], value[2]};
          const double view_half = Dot(view, half_vector);
          weight += value[3];
          above += (2.0 * view_half * half_vector.z - view.z > 0.0) ? 1.0 : 0.0;
          lowest_view_half = std::min(lowest_view_half, view_half);
          lowest_z = std::min(lowest_z, half_vector.z);
        }
        expect("E[G2 / G1] - the albedo by D sampling", weight / n, integrals.albedo, 1e-3);
        expect("lowest v.h (visible normals only)", std::min(lowest_view_half, 0.0), 0.0, 1e-4);
        expect("lowest h.z", std::min(lowest_z, 0.0), 0.0, 1e-6);
        // The density: random u (a band's edge crosses the grid's cells unevenly at grazing views), each band's share within
        // 4 standard errors of the multinomial's plus the quadrature's 2e-4.
        std::mt19937 generator(static_cast<uint32_t>(alpha * 1e4 + view_cosine * 1e2));
        std::uniform_real_distribution<float> uniform(0.f, 1.f);
        std::vector<TestInput> random_inputs = inputs;
        for (TestInput& input : random_inputs) input.u = {uniform(generator), uniform(generator), static_cast<float>(alpha), 0.f};
        const auto random_outputs = run(4, 0, random_inputs);
        std::array<double, 8> bands = {};
        for (const auto& value : random_outputs) {
          const double cos2 = double{value[2]} * value[2];
          const double tan2 = (1.0 - cos2) / std::max(cos2, 1e-30);
          bands[std::min(static_cast<int>(tan2 / (alpha * alpha + tan2) * 8.0), 7)] += 1.0;
        }
        double worst_band = 0.0;
        double total_mass = 0.0;
        for (int band = 0; band < 8; ++band) {
          const double share = integrals.bands[band];
          total_mass += share;
          worst_band = std::max(worst_band, std::abs(bands[band] / n - share) / (4.0 * std::sqrt(std::max(share * (1.0 - share), 1e-12) / n) + 2e-4));
        }
        expect("visible-normal density: total mass (quadrature)", total_mass, 1.0, 1e-4);
        expect("visible-normal mass in 8 bands of xi (worst, in 4 sigma)", worst_band, 0.0, 1.0);
        // CONTROL: the share above the horizon stands for the albedo only where the lobe is narrow or the view steep.
        if (alpha >= 0.6 && view_cosine <= 0.3) {
          const bool caught = std::abs(above / n - integrals.albedo) > 1e-2;
          failures += caught ? 0 : 1;
          std::printf("  CONTROL: share above the horizon %.4f vs albedo %.4f: %s\n", above / n, integrals.albedo, caught ? "caught (ok)" : "NOT CAUGHT (FAIL)");
        }
      }
    }
  }

  // 6. RefSobol.
  {
    constexpr uint32_t POINTS = 512;
    constexpr uint32_t SETS = 4096;
    std::printf("RefSobol, %u seed sets x %u points\n", SETS, POINTS);
    const std::vector<TestInput> none(size_t{SETS} * POINTS);
    const auto sobol = run(5, POINTS, none);
    // Blocks failing the (0,m,2)-net: per set, m = 1..9, every aligned block of 2^m points and each of its m + 1 shapes
    // 2^-k x 2^-(m-k) must hold one point a cell.
    const auto net_failures = [&](const std::vector<std::array<float, 4>>& points) {
      int failed = 0;
      std::vector<int> cells(POINTS);
      for (uint32_t set = 0; set < SETS; ++set) {
        const std::array<float, 4>* first = &points[size_t{set} * POINTS];
        for (int m = 1; m <= 9; ++m) {
          const uint32_t size = 1u << m;
          for (uint32_t start = 0; start < POINTS; start += size) {
            for (int k = 0; k <= m; ++k) {
              std::fill_n(cells.begin(), size, 0);
              bool net = true;
              for (uint32_t i = start; i < start + size; ++i) {
                const auto column = static_cast<uint32_t>(double{first[i][0]} * (1u << k));
                const auto row = static_cast<uint32_t>(double{first[i][1]} * (1u << (m - k)));
                net = (++cells[std::min(column * (1u << (m - k)) + row, size - 1)] == 1) && net;
              }
              failed += net ? 0 : 1;
            }
          }
        }
      }
      return failed;
    };
    // A point's chi-square over the sets: cells of bins_x x bins_y in (u0, u1) (a bin count of 1: that dimension ignored).
    const auto chi_square = [&](const std::vector<std::array<float, 4>>& points, uint32_t index, int bins_x, int bins_y) {
      std::vector<double> counts(static_cast<size_t>(bins_x) * bins_y, 0.0);
      for (uint32_t set = 0; set < SETS; ++set) {
        const std::array<float, 4>& point = points[size_t{set} * POINTS + index];
        const int column = std::min(static_cast<int>(double{point[0]} * bins_x), bins_x - 1);
        const int row = std::min(static_cast<int>(double{point[1]} * bins_y), bins_y - 1);
        counts[static_cast<size_t>(row) * bins_x + column] += 1.0;
      }
      const double expected = static_cast<double>(SETS) / static_cast<double>(counts.size());
      double chi = 0.0;
      for (const double count : counts) chi += (count - expected) * (count - expected) / expected;
      return chi;
    };
    double smallest = 1.0;
    double largest = 0.0;
    for (const auto& value : sobol) {
      smallest = std::min({smallest, double{value[0]}, double{value[1]}});
      largest = std::max({largest, double{value[0]}, double{value[1]}});
    }
    expect("(0,m,2)-net failures, m 1..9, every aligned block", net_failures(sobol), 0.0, 0.0);
    expect("smallest u (not below 0)", std::max(smallest, 0.0), smallest, 0.0);
    expect("largest u (at most 1 - 2^-24: never 1)", std::min(largest, 1.0 - 1.0 / 16777216.0), largest, 0.0);
    const double chi_limit = 4.0 * std::sqrt(2.0 * 63.0);
    for (const uint32_t index : {0u, 1u, 511u}) {
      expect(("point " + std::to_string(index) + " u0: chi-square of 64 bins over the sets (63 dof)").c_str(), chi_square(sobol, index, 64, 1), 63.0, chi_limit);
      expect(("point " + std::to_string(index) + " u1: chi-square of 64 bins over the sets (63 dof)").c_str(), chi_square(sobol, index, 1, 64), 63.0, chi_limit);
    }
    expect("point 0 (u0, u1): chi-square of 16 x 16 cells over the sets (255 dof)", chi_square(sobol, 0, 16, 16), 255.0, 4.0 * std::sqrt(2.0 * 255.0));
    // sobol_selftest.py's mirror (Pcg4d, RefOwenScramble, RefSobol in uint32): (set, point) -> u x 2^24.
    const std::array<std::array<uint32_t, 4>, 4> goldens = {{{0, 0, 2416052, 5533001}, {1, 1, 1006782, 12616983}, {7, 511, 4560270, 2253154}, {4095, 300, 1004604, 3790839}}};
    double worst_golden = 0.0;
    for (const auto& [set, index, x, y] : goldens) {
      const std::array<float, 4>& point = sobol[size_t{set} * POINTS + index];
      worst_golden = std::max({worst_golden, std::abs(double{point[0]} * 16777216.0 - x), std::abs(double{point[1]} * 16777216.0 - y)});
    }
    expect("4 values against the uint32 mirror (largest error, units of 2^-24)", worst_golden, 0.0, 0.0);
    // CONTROLS.
    const int mixed_failures = net_failures(run(6, POINTS, none));
    failures += (mixed_failures > 0) ? 0 : 1;
    std::printf("  CONTROL: index mixed by a non-nested hash: %d net failures: %s\n", mixed_failures, (mixed_failures > 0) ? "caught (ok)" : "NOT CAUGHT (FAIL)");
    const double shared_chi = chi_square(run(7, POINTS, none), 0, 64, 1);
    const bool shared_caught = shared_chi > 63.0 + chi_limit;
    failures += shared_caught ? 0 : 1;
    std::printf("  CONTROL: one scramble in every set: point 0 u0 chi-square %.1f: %s\n", shared_chi, shared_caught ? "caught (ok)" : "NOT CAUGHT (FAIL)");
  }

  // 7. The grass scene.
  {
    std::printf("The reference's grass, %u x %u texels\n", TEXELS_WIDTH, TEXELS_HEIGHT);
    ComPtr<ID3D12Device5> device5;
    ComPtr<ID3D12GraphicsCommandList4> list4;
    CHECK(SUCCEEDED(device.As(&device5)));
    CHECK(SUCCEEDED(list.As(&list4)));
    const auto upload = [&](const void* data, size_t size) {
      ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
      void* mapped = nullptr;
      resource->Map(0, nullptr, &mapped);
      std::memcpy(mapped, data, size);
      resource->Unmap(0, nullptr);
      return resource;
    };
    const auto execute = [&] {
      list->Close();
      ID3D12CommandList* lists[] = {list.Get()};
      tw_test::EndIfAsked();
      queue->ExecuteCommandLists(1, lists);
      queue->Signal(fence.Get(), ++fence_value);
      fence->SetEventOnCompletion(fence_value, nullptr);
      allocator->Reset();
      list->Reset(allocator.Get(), nullptr);
    };

    // The camera at the origin (the light and the sun there too) looks along +z at a wall WALL metres off, a centimetre a texel.
    constexpr float WALL = 10.f;
    constexpr float TEXEL = 0.01f;
    constexpr uint32_t COLUMNS = 8;
    constexpr uint32_t COUNTS = 14;
    struct Card {
      uint32_t column = 0;
      float before = 0.1f;  // metres before the wall
      uint8_t mask = 0;     // rt_d3d12.hpp's
      bool solid = false;
    };
    const std::vector<Card> cards = {{.column = 0, .mask = 0x08}, {.column = 1, .mask = 0x10}, {.column = 2, .mask = 0x20}, {.column = 3, .mask = 0x01, .solid = true},
                                     {.column = 4, .before = 0.008f, .mask = 0x08}, {.column = 6, .before = 0.2f, .mask = 0x20}, {.column = 6, .mask = 0x08},
                                     {.column = 7, .mask = 0x10}, {.column = 7, .before = 0.0995f, .mask = 0x20}};
    // One quad for all of them, as a mesh's instances share theirs: record 0 grass (alpha-tested, every texel passes), 1 solid.
    const std::array<std::array<float, 3>, 6> quad = {{{-1.f, -1.f, 0.f}, {-1.f, 1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {1.f, -1.f, 0.f}}};
    const ComPtr<ID3D12Resource> quad_buffer = upload(quad.data(), sizeof(quad));
    const std::array<std::array<uint32_t, 4>, 2> record_words = {{{0u, 0u, (1u | 8u) << 16, 0u}, {0u, 0u, 0u, 0u}}};
    const ComPtr<ID3D12Resource> record_buffer = upload(record_words.data(), sizeof(record_words));
    const std::array<uint32_t, 6> zero_words = {};
    const ComPtr<ID3D12Resource> zero_buffer = upload(zero_words.data(), sizeof(zero_words));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = 6, .VertexBuffer = {.StartAddress = quad_buffer->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom = {
        .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry};
    const auto structure = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs, ComPtr<ID3D12Resource>* scratch) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      device5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      *scratch = buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      ComPtr<ID3D12Resource> result = buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                             D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = result->GetGPUVirtualAddress(),
                                                                        .Inputs = inputs,
                                                                        .ScratchAccelerationStructureData = (*scratch)->GetGPUVirtualAddress()};
      list4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
      const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = result.Get()}};
      list4->ResourceBarrier(1, &built);
      return result;
    };
    ComPtr<ID3D12Resource> bottom_scratch;
    const ComPtr<ID3D12Resource> blas = structure(bottom, &bottom_scratch);
    const float half_column = 0.5f * TEXELS_WIDTH * TEXEL / COLUMNS;
    const auto place = [&](float x, float z, float half_width, uint8_t mask, bool solid) {
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = solid ? 1u : 0u,
                                                 .InstanceMask = mask,
                                                 .Flags = static_cast<UINT>(solid ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE),
                                                 .AccelerationStructure = blas->GetGPUVirtualAddress()};
      instance.Transform[0][0] = half_width;
      instance.Transform[1][1] = TEXELS_HEIGHT * TEXEL;
      instance.Transform[2][2] = 1.f;
      instance.Transform[0][3] = x;
      instance.Transform[2][3] = z;
      return instance;
    };
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances = {place(0.f, WALL, TEXELS_WIDTH * TEXEL, 0x01, true)};
    for (const Card& card : cards) {
      instances.push_back(place(half_column * (2.f * card.column + 1.f - COLUMNS), WALL - card.before, half_column, card.mask, card.solid));
    }
    const ComPtr<ID3D12Resource> instance_buffer = upload(instances.data(), instances.size() * sizeof(instances[0]));
    ComPtr<ID3D12Resource> top_scratch;
    const ComPtr<ID3D12Resource> tlas = structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                                   .NumDescs = static_cast<UINT>(instances.size()),
                                                   .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                   .InstanceDescs = instance_buffer->GetGPUVirtualAddress()},
                                                  &top_scratch);

    // The wall at every texel, and the sun's texture (0 toward the sun, 1 the camera, its w 1: the ground is drawn where it is traced).
    const auto texture = [&](UINT width, UINT height, const std::vector<std::array<float, 4>>& texels, ComPtr<ID3D12Resource>* staging) {
      const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                        .Width = width,
                                        .Height = height,
                                        .DepthOrArraySize = 1,
                                        .MipLevels = 1,
                                        .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        .SampleDesc = {.Count = 1}};
      ComPtr<ID3D12Resource> resource;
      device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource));
      *staging = upload(texels.data(), texels.size() * 16);  // both widths' rows are whole multiples of 256 bytes
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
      const D3D12_TEXTURE_COPY_LOCATION from = {
          .pResource = staging->Get(),
          .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
          .PlacedFootprint = {.Footprint = {.Format = desc.Format, .Width = width, .Height = height, .Depth = 1, .RowPitch = width * 16}}};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      const D3D12_RESOURCE_BARRIER readable = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                               .Transition = {.pResource = resource.Get(),
                                                              .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                              .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST,
                                                              .StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}};
      list->ResourceBarrier(1, &readable);
      return resource;
    };
    std::vector<std::array<float, 4>> places(size_t{TEXELS_WIDTH} * TEXELS_HEIGHT);
    for (uint32_t y = 0; y < TEXELS_HEIGHT; ++y) {
      for (uint32_t x = 0; x < TEXELS_WIDTH; ++x) {
        const float across = (x + 0.5f - 0.5f * TEXELS_WIDTH) * TEXEL;
        const float up = (0.5f * TEXELS_HEIGHT - y - 0.5f) * TEXEL;
        places[size_t{y} * TEXELS_WIDTH + x] = {across, up, WALL, std::sqrt(across * across + up * up + WALL * WALL)};
      }
    }
    std::vector<std::array<float, 4>> sun_texels(16);
    sun_texels[0] = {0.f, 0.f, -1.f, 1.f};
    sun_texels[1] = {0.f, 0.f, 0.f, 1.f};
    ComPtr<ID3D12Resource> places_staging;
    ComPtr<ID3D12Resource> sun_staging;
    const ComPtr<ID3D12Resource> places_texture = texture(TEXELS_WIDTH, TEXELS_HEIGHT, places, &places_staging);
    const ComPtr<ID3D12Resource> sun_texture = texture(16, 1, sun_texels, &sun_staging);
    execute();

    // t0 the scene, t18 the corners, b0 / b3 the settings and the camera (zeros but for the size), b4 one light at the camera's place,
    // t1-t6 a table, b1 the Reference cbuffer's words, u100 the counts.
    std::array<uint32_t, 64> settings_words = {};
    settings_words[4] = TEXELS_WIDTH;
    settings_words[5] = TEXELS_HEIGHT;
    const ComPtr<ID3D12Resource> settings_buffer = upload(settings_words.data(), sizeof(settings_words));
    std::vector<float> camera_words(1024);
    for (const int row : {0, 1, 3}) camera_words[row * 4 + std::min(row, 2)] = 1.f;  // clip = (x, y, a near plane of 1 m, z)
    camera_words[11] = 1.f;
    const ComPtr<ID3D12Resource> camera_buffer = upload(camera_words.data(), camera_words.size() * 4);
    std::vector<uint32_t> light_words(2048);
    const float light_reach = 1000.f;
    std::memcpy(&light_words[3], &light_reach, 4);
    light_words[128 * 4] = 1;
    const ComPtr<ID3D12Resource> light_buffer = upload(light_words.data(), light_words.size() * 4);
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 8 + twattila::dlaa_helper::CORNER_PIECES, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    ComPtr<ID3D12DescriptorHeap> heap;
    CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    const UINT handle_step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto view = [&](ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC& desc) {
      device->CreateShaderResourceView(resource, &desc, handle);
      handle.ptr += handle_step;
    };
    const D3D12_SHADER_RESOURCE_VIEW_DESC texture_view = {
        .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    const auto buffer_view = [](DXGI_FORMAT format, UINT count) {
      return D3D12_SHADER_RESOURCE_VIEW_DESC{
          .Format = format, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = count}};
    };
    view(places_texture.Get(), texture_view);
    view(sun_texture.Get(), texture_view);
    view(record_buffer.Get(), buffer_view(DXGI_FORMAT_R32G32B32A32_UINT, 2));
    view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32_UINT, 6));
    view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32_UINT, 6));
    view(nullptr, {.Format = DXGI_FORMAT_R8_UNORM,
                   .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                   .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                   .Texture2DArray = {.MipLevels = 1, .ArraySize = 1}});
    view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32G32B32A32_FLOAT, 1));  // t7: no mesh's corners are there
    // t17: no blue noise (rt_scene.hlsli FadeNumber, which every alpha-tested ray can ask): it takes its white numbers.
    const D3D12_SHADER_RESOURCE_VIEW_DESC no_noise = {.Format = DXGI_FORMAT_R8G8_UNORM,
                                                      .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .Texture2DArray = {.MipLevels = 1, .ArraySize = 1}};
    view(nullptr, no_noise);
    // t53 on (rt_scene_pieces.hlsli): nothing here moves, so no corner lies there.
    const auto no_pieces = [&] {
      for (uint32_t piece = 0; piece < twattila::dlaa_helper::CORNER_PIECES; ++piece) {
        view(nullptr, {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                       .Buffer = {.NumElements = 1, .Flags = D3D12_BUFFER_SRV_FLAG_RAW}});
      }
    };
    no_pieces();
    const std::array<D3D12_DESCRIPTOR_RANGE, 3> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 7, .BaseShaderRegister = 1},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 17, .OffsetInDescriptorsFromTableStart = 7},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = twattila::dlaa_helper::CORNER_PIECES, .BaseShaderRegister = 53, .OffsetInDescriptorsFromTableStart = 8},
    }};
    const D3D12_DESCRIPTOR_RANGE masks_range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = UINT_MAX, .RegisterSpace = 11};
    const std::array<D3D12_ROOT_PARAMETER, 12> grass_parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 18}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 3}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 4}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 100}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 15}},  // the smoke's scene: none is met
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 52}},                       // the cluster sets: no record has any
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 10}},  // the masks' table, 0: a leaf without its mask is solid
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &masks_range}},
    }};
    // s0 and the masks' s2 to s9 (rt_scene.hlsli): no mask is there, so one kind does for all.
    std::array<D3D12_STATIC_SAMPLER_DESC, 9> samplers = {};
    for (UINT index = 0; index < samplers.size(); ++index) {
      samplers[index] = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                         .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                         .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                         .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                         .MaxLOD = D3D12_FLOAT32_MAX,
                         .ShaderRegister = (index == 0) ? 0 : (index + 1)};
    }
    const D3D12_ROOT_SIGNATURE_DESC grass_root_desc = {
        .NumParameters = static_cast<UINT>(grass_parameters.size()), .pParameters = grass_parameters.data(), .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> grass_serialized;
    CHECK(SUCCEEDED(D3D12SerializeRootSignature(&grass_root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &grass_serialized, nullptr)));
    ComPtr<ID3D12RootSignature> grass_root;
    CHECK(SUCCEEDED(device->CreateRootSignature(0, grass_serialized->GetBufferPointer(), grass_serialized->GetBufferSize(), IID_PPV_ARGS(&grass_root))));

    // A build of one of this folder's shaders (null: it does not compile or fit its root signature).
    const auto pipeline_of = [&](ID3D12RootSignature* signature, const wchar_t* file, const std::vector<const wchar_t*>& defines) {
      ComPtr<ID3D12PipelineState> made;
      const ComPtr<IDxcBlob> code = compile(file, defines);
      if (code == nullptr) return made;
      const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = signature,
                                                      .CS = {.pShaderBytecode = code->GetBufferPointer(), .BytecodeLength = code->GetBufferSize()}};
      device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&made));
      return made;
    };
    // A build of grass.hlsl and its counts for a run's mask (REF_MASK_*).
    const auto grass_pipeline = [&](const std::vector<const wchar_t*>& defines) { return pipeline_of(grass_root.Get(), L"grass.hlsl", defines); };
    const auto count_columns = [&](ID3D12PipelineState* build, uint32_t mask) {
      constexpr uint64_t SIZE = COLUMNS * COUNTS * 4;
      const ComPtr<ID3D12Resource> counts_buffer = buffer(SIZE, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const ComPtr<ID3D12Resource> counts_zero = upload(std::array<uint32_t, COLUMNS * COUNTS>{}.data(), SIZE);
      const ComPtr<ID3D12Resource> counts_readback = buffer(SIZE, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
      const auto turn = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                                .Transition = {.pResource = counts_buffer.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
        list->ResourceBarrier(1, &barrier);
      };
      list->CopyBufferRegion(counts_buffer.Get(), 0, counts_zero.Get(), 0, SIZE);
      turn(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      ID3D12DescriptorHeap* heaps[] = {heap.Get()};
      list->SetDescriptorHeaps(1, heaps);
      list->SetComputeRootSignature(grass_root.Get());
      list->SetPipelineState(build);
      const std::array<uint32_t, 8> words = {mask << 17, COLUMNS, 0u, 0u, 0u, 0u, TEXELS_WIDTH, TEXELS_HEIGHT};
      list->SetComputeRoot32BitConstants(0, 8, words.data(), 0);
      list->SetComputeRootShaderResourceView(1, tlas->GetGPUVirtualAddress());
      list->SetComputeRootShaderResourceView(2, quad_buffer->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(3, settings_buffer->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(4, camera_buffer->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(5, light_buffer->GetGPUVirtualAddress());
      list->SetComputeRootDescriptorTable(6, heap->GetGPUDescriptorHandleForHeapStart());
      list->SetComputeRootUnorderedAccessView(7, counts_buffer->GetGPUVirtualAddress());
      list->SetComputeRootShaderResourceView(8, tlas->GetGPUVirtualAddress());
      for (const UINT unread : {9u, 10u}) list->SetComputeRootShaderResourceView(unread, zero_buffer->GetGPUVirtualAddress());
      list->SetComputeRootDescriptorTable(11, heap->GetGPUDescriptorHandleForHeapStart());
      list->Dispatch(TEXELS_WIDTH / 8, TEXELS_HEIGHT / 8, 1);
      turn(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->CopyBufferRegion(counts_readback.Get(), 0, counts_buffer.Get(), 0, SIZE);
      execute();
      std::array<std::array<uint32_t, COUNTS>, COLUMNS> counts = {};
      void* mapped = nullptr;
      counts_readback->Map(0, nullptr, &mapped);
      std::memcpy(counts.data(), mapped, SIZE);
      counts_readback->Unmap(0, nullptr);
      return counts;
    };

    // What each column answers, left to right (`-`: this build does not say).
    struct Answers {
      const char* first = "";  // 0 no surface, 1 on the pixel, 2 off it
      const char* light = "";  // 1 seen
      const char* sun = "";    // from what the screen shows
      const char* path_sun = "";  // from a path's hit
      const char* camera_grass = "00000000";
      const char* camera_still = "00000000";
      const char* light_grass = "00000000";
      const char* light_still = "00000000";
      const char* sun_grass = "00000000";
      const char* sun_still = "00000000";
    };
    // The columns that do not answer so in every texel (an empty string: all do).
    const auto wrong = [&](const std::array<std::array<uint32_t, COUNTS>, COLUMNS>& counts, const Answers& answers) {
      std::string found;
      for (uint32_t column = 0; column < COLUMNS; ++column) {
        const std::array<uint32_t, COUNTS>& count = counts[column];
        const auto differs = [&](const char* what, uint32_t index, bool set) {
          if (count[index] != (set ? count[0] : 0u)) {
            found += " " + std::string(what) + " in column " + std::to_string(column) + ": " + std::to_string(count[index]) + " of " + std::to_string(count[0]) + ";";
          }
        };
        if (count[0] < TEXELS_WIDTH * TEXELS_HEIGHT / COLUMNS / 2u) found += " column " + std::to_string(column) + " has " + std::to_string(count[0]) + " texels;";
        for (uint32_t first = 0; first < 3; ++first) differs("first hits", 1 + first, answers.first[column] == static_cast<char>('0' + first));
        differs("light", 4, answers.light[column] == '1');
        differs("sun", 5, answers.sun[column] == '1');
        differs("path's sun", 13, answers.path_sun[column] == '1');
        differs("overflow", 6, false);
        const std::array<const char*, 6> hits = {answers.camera_grass, answers.camera_still, answers.light_grass, answers.light_still, answers.sun_grass, answers.sun_still};
        for (uint32_t kind = 0; kind < hits.size(); ++kind) differs("grass hits", 7 + kind, hits[kind][column] == '1');
      }
      return found;
    };
    const auto judge = [&](const char* what, ID3D12PipelineState* build, uint32_t mask, const Answers& answers) {
      const std::string found = wrong(count_columns(build, mask), answers);
      failures += found.empty() ? 0 : 1;
      std::printf("  %-58s %s%s\n", what, found.empty() ? "ok" : "FAIL:", found.c_str());
    };

    const ComPtr<ID3D12PipelineState> plain = grass_pipeline({});
    const ComPtr<ID3D12PipelineState> counting = grass_pipeline({L"REF_GRASS_HITS"});
    CHECK(plain != nullptr);
    CHECK(counting != nullptr);
    constexpr uint32_t UNSET = 0;
    constexpr uint32_t NO_GRASS = 1;
    constexpr uint32_t ALL = 2;
    constexpr uint32_t ALL_STILL = 3;
    const Answers all = {.first = "22121122", .light = "00100100", .sun = "00100100", .path_sun = "00100100"};
    judge("no mask: lights seen through grass, the sun not", plain.Get(), UNSET, {.first = "11111111", .light = "11101111", .sun = "00000100", .path_sun = "00000100"});
    judge("no_grass: a path's rays pass grass, its sun's too; the camera's and the screen's sun meet a blade once", plain.Get(), NO_GRASS,
          {.first = "22121122", .light = "11101111", .sun = "00100100", .path_sun = "11101111"});
    judge("all: grass blocks, a still copy does not", plain.Get(), ALL, all);
    judge("all_still: the still copies too", plain.Get(), ALL_STILL, {.first = "22221122", .light = "00000100", .sun = "00000100", .path_sun = "00000100"});
    judge("counting, no mask: the solid card off its pixel", counting.Get(), UNSET,
          {.first = "11121111", .light = "11101111", .sun = "00000100", .path_sun = "00000100", .sun_grass = "11101011", .sun_still = "00100000"});
    judge("counting, all", counting.Get(), ALL,
          {.first = "22121122", .light = "00100100", .sun = "00100100", .path_sun = "00100100", .camera_grass = "11001011", .light_grass = "11001011", .sun_grass = "11001011"});
    judge("counting, all_still", counting.Get(), ALL_STILL,
          {.first = "22221122",
           .light = "00000100",
           .sun = "00000100",
           .path_sun = "00000100",
           .camera_grass = "11001001",
           .camera_still = "00100010",
           .light_grass = "11101011",
           .light_still = "00100000",
           .sun_grass = "11101011",
           .sun_still = "00100000"});
    // CONTROLS: each must miss `all`'s answers, and in the column it is for.
    const auto control = [&](const char* what, const wchar_t* define, const char* expected) {
      const ComPtr<ID3D12PipelineState> build = grass_pipeline({define});
      const std::string found = (build != nullptr) ? wrong(count_columns(build.Get(), ALL), all) : "";
      const bool caught = found.find(expected) != std::string::npos;
      failures += caught ? 0 : 1;
      std::printf("  CONTROL: %s: %s\n", what, caught ? "caught (ok)" : "NOT CAUGHT (FAIL)");
    };
    control("0xC5 under the name all: the light through the grass", L"MUTANT_REF_MASK_ALL=0xC5u", "light in column 0:");
    control("0xFD under the name all: the still copy blocks the light", L"MUTANT_REF_MASK_ALL=0xFDu", "light in column 2:");
    control("0xFD for a path hit's sun: the still copy blocks it", L"MUTANT_REF_HIT_SUN=0xFDu", "path's sun in column 2:");
    control("half NVIDIA's limit: the grass at 0.08 % lies off its pixel", L"MUTANT_REF_OFF_PIXEL=5e-4f", "first hits in column 4:");
    control("a limit of 2 %: the grass 10 cm before the wall lies on it", L"MUTANT_REF_OFF_PIXEL=2e-2f", "first hits in column 0:");

    // 8. The closed box, with part 7's record 0 made solid, its camera and its lights.
    std::printf("No ray ends: a closed box 24 km a side, %u x %u paths\n", TEXELS_WIDTH, TEXELS_HEIGHT);
    constexpr float HALF_BOX = 12000.f;
    std::vector<std::array<float, 3>> box;  // two triangles a side; the corners' coordinates are the same bits in every triangle
    for (int axis = 0; axis < 3; ++axis) {
      for (const float side : {-HALF_BOX, HALF_BOX}) {
        for (const auto& [u, v] : std::array<std::array<float, 2>, 6>{{{-1.f, -1.f}, {-1.f, 1.f}, {1.f, 1.f}, {-1.f, -1.f}, {1.f, 1.f}, {1.f, -1.f}}}) {
          std::array<float, 3> corner = {};
          corner[axis] = side;
          corner[(axis + 1) % 3] = u * HALF_BOX;
          corner[(axis + 2) % 3] = v * HALF_BOX;
          box.push_back(corner);
        }
      }
    }
    const ComPtr<ID3D12Resource> box_buffer = upload(box.data(), box.size() * sizeof(box[0]));
    const D3D12_RAYTRACING_GEOMETRY_DESC box_geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .VertexCount = static_cast<UINT>(box.size()),
                      .VertexBuffer = {.StartAddress = box_buffer->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    ComPtr<ID3D12Resource> box_bottom_scratch;
    const ComPtr<ID3D12Resource> box_blas = structure(
        {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &box_geometry},
        &box_bottom_scratch);
    D3D12_RAYTRACING_INSTANCE_DESC box_instance = {.InstanceMask = 0x01, .Flags = D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE, .AccelerationStructure = box_blas->GetGPUVirtualAddress()};
    for (int row = 0; row < 3; ++row) box_instance.Transform[row][row] = 1.f;
    const ComPtr<ID3D12Resource> box_instance_buffer = upload(&box_instance, sizeof(box_instance));
    ComPtr<ID3D12Resource> box_top_scratch;
    const ComPtr<ID3D12Resource> box_tlas = structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                                       .NumDescs = 1,
                                                       .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                       .InstanceDescs = box_instance_buffer->GetGPUVirtualAddress()},
                                                      &box_top_scratch);
    std::vector<std::array<float, 4>> open_texels(16);
    open_texels[0] = {0.f, 1.f, 0.f, 1.f};                                                  // toward the sun
    open_texels[1] = {0.f, 0.f, 0.f, 1.f};                                                  // the camera
    for (size_t texel = 2; texel <= 8; ++texel) open_texels[texel] = {1.f, 1.f, 1.f, 1.f};  // the sun's light, the sky's six sides
    ComPtr<ID3D12Resource> open_staging;
    const ComPtr<ID3D12Resource> open_texture = texture(16, 1, open_texels, &open_staging);
    execute();

    std::vector<float> box_camera_words = camera_words;
    const uint32_t path_ambient = 262144;                                      // rt_path.hlsli PATH_AMBIENT
    std::memcpy(&box_camera_words[35], &path_ambient, 4);                      // path_flags
    for (const size_t range : {38, 39, 40}) box_camera_words[range] = 1000.f;  // the request's own ranges: no ray of these may take them
    const ComPtr<ID3D12Resource> box_camera_buffer = upload(box_camera_words.data(), box_camera_words.size() * 4);
    constexpr uint32_t CACHE_ENTRIES = 1u << 20;  // rt_path.hlsli's; every key 0: an empty cache
    const ComPtr<ID3D12Resource> cache_buffer = buffer(uint64_t{CACHE_ENTRIES} * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    // box_ranges' table with a sun's texture and `count` records; the rest is empty.
    const auto box_table = [&](ID3D12Resource* sun_texels_there, ID3D12Resource* records_there, UINT count) {
      const D3D12_DESCRIPTOR_HEAP_DESC box_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 17 + twattila::dlaa_helper::CORNER_PIECES, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
      ComPtr<ID3D12DescriptorHeap> table;
      if (FAILED(device->CreateDescriptorHeap(&box_heap_desc, IID_PPV_ARGS(&table)))) return table;
      handle = table->GetCPUDescriptorHandleForHeapStart();
      view(places_texture.Get(), texture_view);
      view(sun_texels_there, texture_view);
      view(records_there, buffer_view(DXGI_FORMAT_R32G32B32A32_UINT, count));
      view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32_UINT, 6));
      view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32_UINT, 6));
      view(nullptr, {.Format = DXGI_FORMAT_R8_UNORM,
                     .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                     .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                     .Texture2DArray = {.MipLevels = 1, .ArraySize = 1}});
      view(zero_buffer.Get(), buffer_view(DXGI_FORMAT_R32G32B32A32_FLOAT, 1));  // t7: no mesh's corners are there
      for (int guide = 0; guide < 2; ++guide) view(nullptr, texture_view);
      D3D12_SHADER_RESOURCE_VIEW_DESC no_normals = texture_view;
      no_normals.Format = DXGI_FORMAT_R32_UINT;
      view(nullptr, no_normals);  // t30: no drawn triangles' normals
      for (const DXGI_FORMAT format : {DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32B32A32_FLOAT}) {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {
            .Format = format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = (format == DXGI_FORMAT_R32G32B32A32_FLOAT) ? CACHE_ENTRIES / 2 : CACHE_ENTRIES}};
        device->CreateUnorderedAccessView(cache_buffer.Get(), nullptr, &desc, handle);
        handle.ptr += handle_step;
      }
      // t21, t24: no sky map (rt_env.hlsli): its null record says form 0, the paths' own sky.
      view(nullptr, {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .TextureCube = {.MipLevels = 1}});
      view(nullptr, {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = 1, .StructureByteStride = 288}});
      // t34: no cube of the fog's sky, so no haze.
      view(nullptr, {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .TextureCubeArray = {.MipLevels = 1, .NumCubes = 1}});
      view(nullptr, no_noise);
      no_pieces();
      return table;
    };
    const ComPtr<ID3D12DescriptorHeap> box_heap = box_table(open_texture.Get(), zero_buffer.Get(), 1);
    CHECK(box_heap != nullptr);
    const std::array<D3D12_DESCRIPTOR_RANGE, 11> box_ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 7, .BaseShaderRegister = 1, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 12, .OffsetInDescriptorsFromTableStart = 7},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 30, .OffsetInDescriptorsFromTableStart = 9},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .BaseShaderRegister = 10, .OffsetInDescriptorsFromTableStart = 10},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .BaseShaderRegister = 13, .OffsetInDescriptorsFromTableStart = 11},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .BaseShaderRegister = 15, .OffsetInDescriptorsFromTableStart = 12},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 21, .OffsetInDescriptorsFromTableStart = 13},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 24, .OffsetInDescriptorsFromTableStart = 14},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 34, .OffsetInDescriptorsFromTableStart = 15},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 17, .OffsetInDescriptorsFromTableStart = 16},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = twattila::dlaa_helper::CORNER_PIECES, .BaseShaderRegister = 53, .OffsetInDescriptorsFromTableStart = 17},
    }};
    std::array<D3D12_ROOT_PARAMETER, 12> box_parameters = grass_parameters;
    box_parameters[6].DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(box_ranges.size()), .pDescriptorRanges = box_ranges.data()};
    D3D12_ROOT_SIGNATURE_DESC box_root_desc = grass_root_desc;
    box_root_desc.pParameters = box_parameters.data();
    ComPtr<ID3DBlob> box_serialized;
    CHECK(SUCCEEDED(D3D12SerializeRootSignature(&box_root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &box_serialized, nullptr)));
    ComPtr<ID3D12RootSignature> box_root;
    CHECK(SUCCEEDED(device->CreateRootSignature(0, box_serialized->GetBufferPointer(), box_serialized->GetBufferSize(), IID_PPV_ARGS(&box_root))));

    struct BoxScene {
      ID3D12DescriptorHeap* table = nullptr;  // box_table's
      ID3D12Resource* tlas = nullptr;
      ID3D12Resource* corners = nullptr;
      ID3D12Resource* settings = nullptr;
      ID3D12Resource* camera = nullptr;
      ID3D12Resource* light_list = nullptr;
    };
    // One dispatch over the Reference words' grid (ref_f x ref_g): the `size` bytes it wrote into u100.
    const auto box_run = [&](ID3D12PipelineState* build, const BoxScene& scene, const std::array<uint32_t, 8>& words, uint64_t size) {
      const ComPtr<ID3D12Resource> written = buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const ComPtr<ID3D12Resource> readback = buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
      list->SetDescriptorHeaps(1, &scene.table);
      list->SetComputeRootSignature(box_root.Get());
      list->SetPipelineState(build);
      list->SetComputeRoot32BitConstants(0, 8, words.data(), 0);
      list->SetComputeRootShaderResourceView(1, scene.tlas->GetGPUVirtualAddress());
      list->SetComputeRootShaderResourceView(2, scene.corners->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(3, scene.settings->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(4, scene.camera->GetGPUVirtualAddress());
      list->SetComputeRootConstantBufferView(5, scene.light_list->GetGPUVirtualAddress());
      list->SetComputeRootDescriptorTable(6, scene.table->GetGPUDescriptorHandleForHeapStart());
      list->SetComputeRootUnorderedAccessView(7, written->GetGPUVirtualAddress());
      list->SetComputeRootShaderResourceView(8, scene.tlas->GetGPUVirtualAddress());
      for (const UINT unread : {9u, 10u}) list->SetComputeRootShaderResourceView(unread, zero_buffer->GetGPUVirtualAddress());
      for (const UINT unread : {9u, 10u}) list->SetComputeRootShaderResourceView(unread, zero_buffer->GetGPUVirtualAddress());
      list->SetComputeRootDescriptorTable(11, box_heap->GetGPUDescriptorHandleForHeapStart());
      list->SetComputeRootDescriptorTable(11, scene.table->GetGPUDescriptorHandleForHeapStart());
      list->Dispatch((words[6] + 7) / 8, (words[7] + 7) / 8, 1);
      const D3D12_RESOURCE_BARRIER to_copy = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = written.Get(),
                                                             .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                             .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                             .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
      list->ResourceBarrier(1, &to_copy);
      list->CopyBufferRegion(readback.Get(), 0, written.Get(), 0, size);
      execute();
      std::vector<uint8_t> bytes(size);
      void* mapped = nullptr;
      readback->Map(0, nullptr, &mapped);
      std::memcpy(bytes.data(), mapped, size);
      readback->Unmap(0, nullptr);
      return bytes;
    };

    // far.hlsl's counts (the texels, those with light, the capped rays) for a run's word; nothing where it does not compile.
    const auto count_lit = [&](const std::vector<const wchar_t*>& defines, uint32_t word) {
      std::array<uint32_t, 3> counts = {};
      const ComPtr<ID3D12PipelineState> build = pipeline_of(box_root.Get(), L"far.hlsl", defines);
      if (build == nullptr) return counts;
      const std::vector<uint8_t> bytes = box_run(build.Get(),
                                                 {.table = box_heap.Get(),
                                                  .tlas = box_tlas.Get(),
                                                  .corners = box_buffer.Get(),
                                                  .settings = settings_buffer.Get(),
                                                  .camera = box_camera_buffer.Get(),
                                                  .light_list = light_buffer.Get()},
                                                 {word, 0u, 0u, 0u, 0u, 0u, TEXELS_WIDTH, TEXELS_HEIGHT}, sizeof(counts));
      std::memcpy(counts.data(), bytes.data(), sizeof(counts));
      return counts;
    };
    constexpr uint32_t NO_END = 1u << 19;  // rt_reference.hlsli REF_NO_END
    constexpr uint32_t TEXELS = TEXELS_WIDTH * TEXELS_HEIGHT;
    const auto box_line = [&](const char* what, const std::array<uint32_t, 3>& counts, bool ok) {
      failures += ok ? 0 : 1;
      std::printf("  %-58s %u of %u texels lit, %u capped rays: %s\n", what, counts[1], counts[0], counts[2], ok ? "ok" : "FAIL");
    };
    const std::array<uint32_t, 3> closed = count_lit({}, NO_END);
    box_line("no end: no light comes in", closed, closed[0] == TEXELS && closed[1] == 0 && closed[2] == 0);
    const std::array<uint32_t, 3> ended = count_lit({}, 0);
    box_line("rays of 10 km: every texel sees the sky", ended, ended[0] == TEXELS && ended[1] == TEXELS && ended[2] == 0);
    const std::array<uint32_t, 3> mutant = count_lit({L"MUTANT_REF_LATER_END"}, NO_END);
    box_line("CONTROL: later rays that end at 10 km bring light", mutant, mutant[0] == TEXELS && mutant[1] != 0);

    // 9. A surface's own light, on part 7's quad and part 8's table: record 0 a leaf (its mask not there: solid), 1 a solid.
    constexpr uint32_t SIDE = 512;
    constexpr uint32_t DRAWS = 64;
    const double sun_radius = std::tan(3.0 * PI / 180.0);  // rt_scene.hlsli sun_cone
    std::printf("A surface's direct light: %u x %u texels, %u draws each, the sun's radius 3 degrees\n", SIDE, SIDE, DRAWS);
    std::vector<ComPtr<ID3D12Resource>> kept;  // what the tables show and the builds below read
    const auto light_scene = [&](const std::vector<D3D12_RAYTRACING_INSTANCE_DESC>& placed) {
      const ComPtr<ID3D12Resource> placed_buffer = upload(placed.data(), placed.size() * sizeof(placed[0]));
      ComPtr<ID3D12Resource> scratch;
      const ComPtr<ID3D12Resource> made = structure({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                                     .NumDescs = static_cast<UINT>(placed.size()),
                                                     .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                     .InstanceDescs = placed_buffer->GetGPUVirtualAddress()},
                                                    &scratch);
      kept.insert(kept.end(), {placed_buffer, scratch});
      return made;
    };
    const D3D12_RAYTRACING_INSTANCE_DESC leaf = place(1.f, 0.f, 3.f, 0x01, false);  // off the middle: no ray along the quad's diagonal
    const ComPtr<ID3D12Resource> half_plane = light_scene({place(-100.f, -10.f, 100.f, 0x01, true)});  // its edge at x 0
    const ComPtr<ID3D12Resource> leaf_alone = light_scene({leaf});
    const ComPtr<ID3D12Resource> leaf_walled = light_scene({leaf, place(0.f, 5.f, 50.f, 0x01, true)});
    const ComPtr<ID3D12Resource> open_air = light_scene({place(0.f, 500.f, 50.f, 0x01, true)});  // past every light here
    const std::array<std::array<uint32_t, 4>, 2> leaf_record_words = {{{0u, 0u, 1u << 16, 0u}, {0u, 0u, 0u, 0u}}};  // rt_scene.hlsli RECORD_MASKED
    const ComPtr<ID3D12Resource> leaf_records = upload(leaf_record_words.data(), sizeof(leaf_record_words));
    const auto sun_table = [&](const std::array<float, 4>& toward_sun) {
      std::vector<std::array<float, 4>> texels(16);
      texels[0] = toward_sun;
      texels[1] = {0.f, 0.f, 0.f, 1.f};  // the camera
      texels[2] = {1.f, 1.f, 1.f, 1.f};  // the sun's light, there without a sun too
      ComPtr<ID3D12Resource> staging;
      const ComPtr<ID3D12Resource> texels_there = texture(16, 1, texels, &staging);
      kept.insert(kept.end(), {staging, texels_there});
      return box_table(texels_there.Get(), leaf_records.Get(), 2);
    };
    const ComPtr<ID3D12DescriptorHeap> sun_ahead = sun_table({0.f, 0.f, -1.f, 1.f});
    const ComPtr<ID3D12DescriptorHeap> sun_past_leaf = sun_table({0.f, 0.6f, 0.8f, 1.f});
    const ComPtr<ID3D12DescriptorHeap> no_sun = sun_table({});
    CHECK(sun_ahead != nullptr && sun_past_leaf != nullptr && no_sun != nullptr);
    execute();
    std::array<uint32_t, 64> sun_settings_words = settings_words;
    const auto sun_cone = static_cast<float>(sun_radius);
    std::memcpy(&sun_settings_words[6], &sun_cone, 4);
    const ComPtr<ID3D12Resource> sun_settings = upload(sun_settings_words.data(), sizeof(sun_settings_words));
    std::vector<float> torch_camera_words = camera_words;
    const uint32_t path_local_lights = 8192;                        // rt_path.hlsli PATH_LOCAL_LIGHTS
    std::memcpy(&torch_camera_words[35], &path_local_lights, 4);  // path_flags
    const ComPtr<ID3D12Resource> torch_camera = upload(torch_camera_words.data(), torch_camera_words.size() * 4);
    std::vector<uint32_t> torch_words = light_words;
    const std::array<float, 4> torch_place = {0.f, 3.f, 4.f, light_reach};
    std::memcpy(torch_words.data(), torch_place.data(), sizeof(torch_place));
    const std::array<float, 3> torch_colour = {1.f, 1.f, 1.f};
    std::memcpy(&torch_words[516], torch_colour.data(), sizeof(torch_colour));  // light_colours[0]
    const ComPtr<ID3D12Resource> torch_list = upload(torch_words.data(), torch_words.size() * 4);

    using TexelSums = std::vector<std::array<float, 4>>;  // surface_light.hlsl's: the light, the share, the capped rays, the draws not finite
    enum Cell : uint32_t { CELL_EDGE, CELL_SURFACE, CELL_TORCH, CELL_HIT };  // surface_light.hlsl's
    const auto light_sums = [&](ID3D12PipelineState* build, Cell cell, ID3D12DescriptorHeap* table, ID3D12Resource* scene) {
      TexelSums sums(size_t{SIDE} * SIDE);
      const std::vector<uint8_t> bytes = box_run(build,
                                                 {.table = table,
                                                  .tlas = scene,
                                                  .corners = quad_buffer.Get(),
                                                  .settings = sun_settings.Get(),
                                                  .camera = (cell == CELL_TORCH) ? torch_camera.Get() : camera_buffer.Get(),
                                                  .light_list = torch_list.Get()},
                                                 {0u, cell, DRAWS, 0u, 0u, 1u, SIDE, SIDE}, sums.size() * sizeof(sums[0]));
      std::memcpy(sums.data(), bytes.data(), bytes.size());
      return sums;
    };
    struct CellMean {
      double light = 0.0;
      double share = 0.0;
      double spoiled = 0.0;  // the capped rays and the draws not finite, in all
    };
    double spoiled = 0.0;  // the product's cells'
    const auto mean_of = [&](const TexelSums& sums) {
      CellMean mean;
      for (const auto& [light, share, capped, not_finite] : sums) {
        mean.light += light;
        mean.share += share;
        mean.spoiled += double{capped} + not_finite;
      }
      const double draws = static_cast<double>(sums.size()) * DRAWS;
      mean.light /= draws;
      mean.share /= draws;
      return mean;
    };
    const auto light_build = [&](std::vector<const wchar_t*> defines, const wchar_t* fault = nullptr) {
      if (fault != nullptr) defines.push_back(fault);
      return pipeline_of(box_root.Get(), L"surface_light.hlsl", defines);
    };
    const auto caught = [&](const char* what, bool found) {
      failures += found ? 0 : 1;
      std::printf("  CONTROL: %s: %s\n", what, found ? "caught (ok)" : "NOT CAUGHT (FAIL)");
    };

    // Across the edge's half shadow: texels at x, the edge 10 m off, so t = -x / (10 R) of the disk's radius is where the edge cuts it. The
    // light is the integral of the drawn direction's n.d over the seen part (x > t along e, e toward the open side): its area f, first
    // moment g, and with R^2 the direction's unit length. Bars: 4 standard errors (the texels are independent), at most 0.2 % of the full light.
    constexpr double EDGE_REACH = 0.628893;  // 12 R
    const double facing = std::sin(PI / 18.0);  // n.v: the surface 10 degrees off the sun's rays
    struct EdgeRow {
      std::string what;
      double measured = 0.0;
      double expected = 0.0;
      double tolerance = 0.0;
      [[nodiscard]] bool Holds() const { return std::abs(measured - expected) <= tolerance; }
    };
    const auto edge_rows = [&](const TexelSums& sums, double across) {
      struct Bin {
        double texels = 0.0;
        std::array<double, 2> expected = {};  // the light, the share
        std::array<double, 2> off = {};
        std::array<double, 2> off_squares = {};
      };
      std::array<Bin, 7> bins = {};
      for (uint32_t x = 0; x < SIDE; ++x) {
        const double edge = -(((x + 0.5) / SIDE * 2.0) - 1.0) * EDGE_REACH / (10.0 * sun_radius);
        const double t = std::clamp(edge, -1.0, 1.0);
        const double h = std::sqrt(1.0 - t * t);
        const double f = (std::acos(t) - t * h) / PI;
        const double g = 2.0 * h * h * h / (3.0 * PI);
        const double j = ((std::acos(t) + t * h * (1.0 - 2.0 * t * t)) / 4.0 + (3.0 * std::acos(t) - t * h * (5.0 - 2.0 * t * t)) / 12.0) / PI;
        const double k = (2.0 * h * h * h / 3.0 - 4.0 * h * h * h * h * h / 15.0) / PI;
        const double r2 = sun_radius * sun_radius;
        const std::array<double, 2> expected = {facing * (f - r2 * j / 2.0) + sun_radius * across * (g - r2 * k / 2.0), f};
        Bin& bin = bins[(edge <= -1.0) ? 0 : (edge >= 1.0) ? 6 : 1 + std::clamp(static_cast<int>(std::floor((edge + 1.0) * 2.5)), 0, 4)];
        for (uint32_t y = 0; y < SIDE; ++y) {
          bin.texels += 1.0;
          for (size_t value = 0; value < 2; ++value) {
            const double off = double{sums[size_t{y} * SIDE + x][value]} / DRAWS - expected[value];
            bin.expected[value] += expected[value];
            bin.off[value] += off;
            bin.off_squares[value] += off * off;
          }
        }
      }
      std::vector<EdgeRow> rows;
      for (size_t value = 0; value < 2; ++value) {
        const double full = (value == 0) ? facing : 1.0;
        for (size_t index = 0; index < bins.size(); ++index) {
          const Bin& bin = bins[index];
          const double off = bin.off[value] / bin.texels;
          const double error = std::sqrt(std::max(bin.off_squares[value] / bin.texels - off * off, 0.0) / (bin.texels - 1.0));
          rows.push_back({.what = std::string((value == 0) ? "light" : "share") + ", part " + std::to_string(index) + " of 7",
                          .measured = bin.expected[value] / bin.texels + off,
                          .expected = bin.expected[value] / bin.texels,
                          .tolerance = std::min(4.0 * error, 0.002 * full) + 1e-9});
        }
      }
      return rows;
    };
    const std::vector<const wchar_t*> edge_toward = {L"CELL_NORMAL=float3(0.984808f, 0.f, -0.173648f)", L"CELL_FACE=float3(0.f, 0.f, 0.f)", L"CELL_REACH=0.628893f"};
    const std::vector<const wchar_t*> edge_away = {L"CELL_NORMAL=float3(-0.984808f, 0.f, -0.173648f)", L"CELL_FACE=float3(0.f, 0.f, 0.f)", L"CELL_REACH=0.628893f"};
    for (const bool toward : {true, false}) {
      const ComPtr<ID3D12PipelineState> build = light_build(toward ? edge_toward : edge_away);
      CHECK(build != nullptr);
      const TexelSums sums = light_sums(build.Get(), CELL_EDGE, sun_ahead.Get(), half_plane.Get());
      spoiled += mean_of(sums).spoiled;
      for (const EdgeRow& row : edge_rows(sums, (toward ? 1.0 : -1.0) * std::cos(PI / 18.0))) {
        expect((std::string(toward ? "edge, turned to the open side: " : "edge, turned to the wall: ") + row.what).c_str(), row.measured, row.expected, row.tolerance);
      }
    }
    for (const auto& [fault, what, first] : {std::tuple{L"MUTANT_REF_SURFACE_LIGHT=3", "the angle to the disk's middle: the half shadow's light", size_t{0}},
                                             std::tuple{L"MUTANT_REF_SURFACE_LIGHT=4", "the share with the angle in it: the half shadow's share", size_t{7}}}) {
      const ComPtr<ID3D12PipelineState> build = light_build(edge_toward, fault);
      CHECK(build != nullptr);
      const std::vector<EdgeRow> rows = edge_rows(light_sums(build.Get(), CELL_EDGE, sun_ahead.Get(), half_plane.Get()), std::cos(PI / 18.0));
      caught(what, std::any_of(rows.begin() + first + 1, rows.begin() + first + 6, [](const EdgeRow& row) { return !row.Holds(); }));
    }

    // A leaf whose triangle looks at the camera's side while its drawn normal is lit from the far one.
    const std::vector<const wchar_t*> leaf_cell = {L"CELL_NORMAL=float3(0.f, 1.f, 0.f)", L"CELL_FACE=float3(0.f, 0.f, -1.f)", L"CELL_REACH=0.f"};
    const ComPtr<ID3D12PipelineState> leaf_build = light_build(leaf_cell);
    CHECK(leaf_build != nullptr);
    const double leaf_light = 0.6 * (1.0 - sun_radius * sun_radius / 4.0);
    const CellMean leaf_lit = mean_of(light_sums(leaf_build.Get(), CELL_SURFACE, sun_past_leaf.Get(), leaf_alone.Get()));
    expect("a leaf turned away: the sun's visible share", leaf_lit.share, 1.0, 1.0 / 512.0);
    expect("a leaf turned away: its light", leaf_lit.light, leaf_light, 1e-4 * leaf_light);
    const CellMean leaf_dark = mean_of(light_sums(leaf_build.Get(), CELL_SURFACE, sun_past_leaf.Get(), leaf_walled.Get()));
    expect("the same behind a wall: the share", leaf_dark.share, 0.0, 0.0);
    expect("the same behind a wall: the light", leaf_dark.light, 0.0, 0.0);
    const TexelSums torch_open = light_sums(leaf_build.Get(), CELL_TORCH, sun_past_leaf.Get(), open_air.Get());
    const TexelSums torch_leaf = light_sums(leaf_build.Get(), CELL_TORCH, sun_past_leaf.Get(), leaf_alone.Get());
    const CellMean torch_mean = mean_of(torch_open);
    const bool torch_same = torch_mean.light > 0.0 && std::memcmp(torch_open.data(), torch_leaf.data(), torch_open.size() * sizeof(torch_open[0])) == 0;
    failures += torch_same ? 0 : 1;
    std::printf("  %-58s %.6f, %s\n", "a torch behind the leaf: the light without the leaf", torch_mean.light, torch_same ? "the same in every bit: ok" : "not the same: FAIL");
    const CellMean dark_sky = mean_of(light_sums(leaf_build.Get(), CELL_SURFACE, no_sun.Get(), open_air.Get()));
    expect("no sun: the light", dark_sky.light, 0.0, 0.0);
    expect("no sun: the share", dark_sky.share, 0.0, 0.0);
    spoiled += leaf_lit.spoiled + leaf_dark.spoiled + torch_mean.spoiled + mean_of(torch_leaf).spoiled + dark_sky.spoiled;
    const ComPtr<ID3D12PipelineState> one_side = light_build(leaf_cell, L"MUTANT_REF_SURFACE_LIGHT=2");
    const ComPtr<ID3D12PipelineState> aims_without_sun = light_build(leaf_cell, L"MUTANT_REF_SURFACE_LIGHT=1");
    CHECK(one_side != nullptr && aims_without_sun != nullptr);
    caught("every ray from the camera's side: the leaf in its own shadow", mean_of(light_sums(one_side.Get(), CELL_SURFACE, sun_past_leaf.Get(), leaf_alone.Get())).share == 0.0);
    caught("every ray from the camera's side: the torch behind the leaf", mean_of(light_sums(one_side.Get(), CELL_TORCH, sun_past_leaf.Get(), leaf_alone.Get())).light == 0.0);
    const CellMean aimed = mean_of(light_sums(aims_without_sun.Get(), CELL_SURFACE, no_sun.Get(), open_air.Get()));
    caught("a sky without a sun still aims: light", aimed.light != 0.0 || aimed.spoiled != 0.0);

    // A leaf's hit one degree toward the sun and one past it: the drawn point picks the side. The disk's part before it is given back by
    // what the leaf does not let through, the part behind it comes through [NV: RTXPT PathTracer/BSDFs/BxDF.hlsli:845-846, :884, :895].
    const std::vector<const wchar_t*> hit_toward = {L"CELL_NORMAL=float3(0.999848f, 0.f, -0.0174524f)", L"CELL_FACE=float3(0.999848f, 0.f, -0.0174524f)", L"CELL_REACH=0.f"};
    const std::vector<const wchar_t*> hit_past = {L"CELL_NORMAL=float3(0.999848f, 0.f, 0.0174524f)", L"CELL_FACE=float3(0.999848f, 0.f, 0.0174524f)", L"CELL_REACH=0.f"};
    for (const double degrees : {1.0, -1.0}) {
      const std::vector<const wchar_t*>& hit_cell = ((degrees > 0.0) ? hit_toward : hit_past);
      constexpr double LEAF_THROUGH = 0.25;  // rt_scene.hlsli LEAF_TRANSMITTANCE
      constexpr int STEPS = 20000;
      const double turned = std::sin(degrees * PI / 180.0);
      double hit_light = 0.0;  // the disk's strips across the surface's plane
      for (int step = 0; step < STEPS; ++step) {
        const double strip = (step + 0.5) / STEPS * 2.0 - 1.0;
        const double angle = turned + sun_radius * std::cos(degrees * PI / 180.0) * strip;
        hit_light += 2.0 / PI * std::sqrt(1.0 - strip * strip) * ((angle > 0.0) ? (angle * (1.0 - LEAF_THROUGH)) : (-angle * LEAF_THROUGH)) * (2.0 / STEPS);
      }
      const ComPtr<ID3D12PipelineState> build = light_build(hit_cell);
      const ComPtr<ID3D12PipelineState> by_middle = light_build(hit_cell, L"MUTANT_REF_SURFACE_LIGHT=5");
      CHECK(build != nullptr && by_middle != nullptr);
      const CellMean hit = mean_of(light_sums(build.Get(), CELL_HIT, sun_ahead.Get(), open_air.Get()));
      spoiled += hit.spoiled;
      expect((degrees > 0.0) ? "a hit turned one degree to the sun" : "a hit turned one degree past the sun", hit.light, hit_light, 0.01 * hit_light);
      const double middle = mean_of(light_sums(by_middle.Get(), CELL_HIT, sun_ahead.Get(), open_air.Get())).light;
      caught((degrees > 0.0) ? "a hit's angle and side by the disk's middle, toward the sun" : "a hit's angle and side by the disk's middle, past the sun",
             std::abs(middle - hit_light) > 0.01 * hit_light);
    }
    expect("every cell: capped rays, draws not finite", spoiled, 0.0, 0.0);
  }
  if (debug_layer) {
    ComPtr<ID3D12InfoQueue> messages;
    CHECK(SUCCEEDED(device.As(&messages)));
    int reported = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<char> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(messages->GetMessage(index, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      if (++reported <= 20) std::printf("  debug layer: %s\n", message->pDescription);
    }
    failures += reported;
    std::printf("debug layer: %d message(s)\n", reported);
  }
  std::printf("%s (%d failed)\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
