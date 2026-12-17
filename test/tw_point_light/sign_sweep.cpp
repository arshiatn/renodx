/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R-960 (O-DI6): where would DiTarget's negative branch come from? sign_sweep_cs.hlsl (dxc cs_6_5 -O3, D3D12 WARP) sweeps
// TwPointLight + Luminance over the G-buffer byte range and the light geometry, as DiLight calls it, and counts the sign
// classes of the target before rt_rtxdi_bridge.hlsli's `target > 0 ? target : 0`.
// Gates (sweep, 2^26 cases): B1 no negative luminance; B1c no negative rgb channel; B2 no NaN / infinity.
// Controls (2^20 cases each; each must fail, else the detector is blind): C1 colour.g negated -> negatives; C2 colour.r
// +inf -> NaN; C3 slm reflectance out of the byte range (1 + byte / 255) -> negatives.
// sign_sweep.exe <repository> <folder of dxcompiler.dll and dxil.dll>; exit 0 when every gate passes and every control
// fails.
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

// sign_sweep_cs.hlsl's results words.
enum Word : uint32_t {
  NEGATIVE,
  NEGATIVE_ZERO,
  NOT_A_NUMBER,
  INFINITY_COUNT,
  MOST_NEGATIVE,
  LARGEST,
  NEGATIVE_SLM,
  NEGATIVE_SKIN,
  LIT,
  NEGATIVE_CHANNEL,
  EXAMPLE_COUNT,
};
constexpr uint32_t EXAMPLES = 16;
constexpr uint32_t EXAMPLE_WORDS = 24;
constexpr uint32_t MAX_EXAMPLES = 8;
constexpr uint32_t RESULT_WORDS = EXAMPLES + MAX_EXAMPLES * EXAMPLE_WORDS;
constexpr uint32_t GROUP = 64;
constexpr uint32_t SLICE_GROUPS = 32768;

struct Mode {
  uint32_t index;
  const char* name;
  uint32_t cases;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("FAIL setup: sign_sweep.exe <repository> <dxc folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const auto setup_failed = [](const char* what) {
    std::printf("FAIL setup: %s\n", what);
    return 2;
  };
  if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return setup_failed("no dxil.dll");
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  if (dxc_module == nullptr) return setup_failed("no dxcompiler.dll");
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  if (dxc_create == nullptr) return setup_failed("no DxcCreateInstance");
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  ComPtr<IDxcIncludeHandler> includes;
  ComPtr<IDxcBlobEncoding> source;
  if (FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) || FAILED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))
      || FAILED(utils->CreateDefaultIncludeHandler(&includes))) {
    return setup_failed("dxc instances");
  }
  const std::wstring probe = std::wstring(repository.begin(), repository.end()) + L"\\test\\tw_point_light\\sign_sweep_cs.hlsl";
  if (FAILED(utils->LoadFile(probe.c_str(), nullptr, &source))) return setup_failed("dxc probe source");
  const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
  // The helper's dxc flags (dlaa_helper build.ps1: -T cs_6_5 -E main -O3).
  std::vector<LPCWSTR> arguments = {probe.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
  ComPtr<IDxcResult> result;
  HRESULT status = E_FAIL;
  if (FAILED(compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)))
      || FAILED(result->GetStatus(&status))) {
    return setup_failed("dxc compile call");
  }
  ComPtr<IDxcBlobUtf8> errors;
  result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
  if (errors != nullptr && errors->GetStringLength() > 0) std::printf("dxc: %s\n", errors->GetStringPointer());
  if (FAILED(status)) return setup_failed("dxc cs_6_5");
  ComPtr<IDxcBlob> object;
  result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);

  // WARP: the sweep's verdict is the include's IEEE behaviour, not a driver's (README: the byte gate is WARP's).
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(true);
  if (adapter == nullptr) return setup_failed("no WARP adapter");
  ComPtr<ID3D12Device> device;
  if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) return setup_failed("no D3D12 device");
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 0, .RegisterSpace = 0, .Num32BitValues = 3}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3DBlob> root_errors;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))
      || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) {
    return setup_failed("D3D12 root signature");
  }
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
      .pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
  if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))) return setup_failed("D3D12 pipeline");
  const auto buffer = [&](D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = RESULT_WORDS * 4, .Height = 1,
                                      .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))
      || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
      || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)))
      || FAILED(list->Close()) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
    return setup_failed("D3D12 queue, allocator, list or fence");
  }
  uint64_t fence_value = 0;

  int failures = 0;
  const auto line = [&](const char* kind, const std::string& what, bool ok, const std::string& detail) {
    std::printf("%s %s: %s (%s)\n", ok ? "PASS" : "FAIL", (std::string(kind) + what).c_str(), ok ? "as it must" : "NOT as it must",
                detail.c_str());
    if (!ok) ++failures;
  };
  for (const Mode& mode : {Mode{0, "sweep", 1u << 26}, Mode{1, "C1 colour.g negated", 1u << 20}, Mode{2, "C2 colour.r +inf", 1u << 20},
                           Mode{3, "C3 reflectance out of the byte range", 1u << 20}}) {
    const ComPtr<ID3D12Resource> words = buffer(D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> zeros = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    const ComPtr<ID3D12Resource> readback = buffer(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    if (words == nullptr || zeros == nullptr || readback == nullptr) return setup_failed("D3D12 buffers");
    void* mapped = nullptr;
    if (FAILED(zeros->Map(0, nullptr, &mapped))) return setup_failed("map zeros");
    std::memset(mapped, 0, RESULT_WORDS * 4);
    zeros->Unmap(0, nullptr);
    const ULONGLONG start = GetTickCount64();
    if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(), pipeline.Get()))) return setup_failed("list reset");
    list->CopyResource(words.Get(), zeros.Get());
    D3D12_RESOURCE_BARRIER to_uav = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                     .Transition = {.pResource = words.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                    .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST,
                                                    .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    list->ResourceBarrier(1, &to_uav);
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootUnorderedAccessView(1, words->GetGPUVirtualAddress());
    const D3D12_RESOURCE_BARRIER uav = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = words.Get()}};
    for (uint32_t first = 0; first < mode.cases; first += SLICE_GROUPS * GROUP) {
      const std::array<uint32_t, 3> constants = {mode.index, first, 0x5EED0960u};
      list->SetComputeRoot32BitConstants(0, 3, constants.data(), 0);
      list->Dispatch(std::min(SLICE_GROUPS, (mode.cases - first) / GROUP), 1, 1);
      list->ResourceBarrier(1, &uav);
    }
    D3D12_RESOURCE_BARRIER to_copy = to_uav;
    to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &to_copy);
    list->CopyResource(readback.Get(), words.Get());
    if (FAILED(list->Close())) return setup_failed("list close");
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    if (FAILED(fence->SetEventOnCompletion(fence_value, nullptr))) return setup_failed("fence wait");
    if (FAILED(device->GetDeviceRemovedReason())) return setup_failed("device removed");
    std::array<uint32_t, RESULT_WORDS> r = {};
    if (FAILED(readback->Map(0, nullptr, &mapped))) return setup_failed("map readback");
    std::memcpy(r.data(), mapped, sizeof(r));
    readback->Unmap(0, nullptr);
    const double seconds = double(GetTickCount64() - start) / 1000.0;
    const float most_negative = (r[NEGATIVE] != 0) ? std::bit_cast<float>(r[MOST_NEGATIVE]) : 0.f;
    std::printf("%s: %u cases in %.1f s: lit %u, negative %u (slm %u, skinlm %u; most negative %.9g), -0 %u, NaN %u, inf %u, "
                "a channel negative %u, largest %.9g\n",
                mode.name, mode.cases, seconds, r[LIT], r[NEGATIVE], r[NEGATIVE_SLM], r[NEGATIVE_SKIN], most_negative, r[NEGATIVE_ZERO],
                r[NOT_A_NUMBER], r[INFINITY_COUNT], r[NEGATIVE_CHANNEL], std::bit_cast<float>(r[LARGEST]));
    for (uint32_t e = 0; e < std::min(r[EXAMPLE_COUNT], MAX_EXAMPLES); ++e) {
      const uint32_t* x = r.data() + EXAMPLES + e * EXAMPLE_WORDS;
      const auto f = [&](uint32_t i) { return std::bit_cast<float>(x[i]); };
      std::printf("  case %u: texel %08x %08x %08x model %u light (%.9g %.9g %.9g) reach %.9g colour (%.9g %.9g %.9g) scale %g "
                  "position (%.9g %.9g %.9g) linear %u camera (%.9g %.9g %.9g) -> target %.9g (0x%08x), rgb (%.9g %.9g %.9g)\n",
                  x[23], x[0], x[1], x[2], x[3], f(4), f(5), f(6), f(7), f(8), f(9), f(10), f(11), f(12), f(13), f(14), x[15], f(16),
                  f(17), f(18), f(19), x[19], f(20), f(21), f(22));
    }
    if (mode.index == 0) {
      line("B1 ", "no negative target", r[NEGATIVE] == 0, std::to_string(r[NEGATIVE]) + " negative");
      line("B1c ", "no negative rgb channel", r[NEGATIVE_CHANNEL] == 0, std::to_string(r[NEGATIVE_CHANNEL]) + " cases");
      line("B2 ", "no NaN / infinite target (finite colour)", r[NOT_A_NUMBER] + r[INFINITY_COUNT] == 0,
           std::to_string(r[NOT_A_NUMBER]) + " NaN, " + std::to_string(r[INFINITY_COUNT]) + " inf");
      line("setup ", "cases lit", r[LIT] > mode.cases / 8, std::to_string(r[LIT]) + " lit");
    } else if (mode.index == 2) {
      line("CONTROL ", std::string(mode.name) + " fails B2", r[NOT_A_NUMBER] > 0, std::to_string(r[NOT_A_NUMBER]) + " NaN");
    } else {
      line("CONTROL ", std::string(mode.name) + " fails B1", r[NEGATIVE] > 0, std::to_string(r[NEGATIVE]) + " negative");
    }
  }
  std::printf(failures == 0 ? "ALL OK\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
