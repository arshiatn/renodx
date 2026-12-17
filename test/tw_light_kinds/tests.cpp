/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// W-L3 (designs/d_r1639_1217.md 6.1 (a)): the helper's decode of a light's bridge v38 kind word and of the light
// surface's w, compiled from the helper's own includes by dxc cs_6_5 -O3 and run on D3D12 WARP (kinds_cs.hlsl).
//   falloff  LightLinear(light) = bit 0 for kinds 0..7 (the old whole-byte `kind == LIGHT_LINEAR` reads 3, 5, 7 smooth).
//   lowdef   LightLowDef(light, model) = bit 1 at slm, bit 2 at skinlm, for kinds 0..7 (W_L3_LOWDEF).
//   surface  TwSurfaceModel(w) = w & 3 and TwSurfaceSsao(w) the packed SSAO bit for bit, for the models 0..3 x s in
//            {0, the smallest denormal, 0.25, 0.5, 0.7, 1, 1.9999999}, w = (asuint(s) << 2) | model (W_L3_SURFACE).
// A form that does not build is its gate's failure (before R-1639's helper code: lowdef and surface do not build, and
// the falloff gate fails at kinds 3, 5 and 7: the gate fires on today's code, its own control).
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll>; exit 0 when every gate passes.
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t THREADS = 32;
constexpr uint32_t KINDS = 8;
constexpr std::array<float, 7> SSAO = {0.f, std::bit_cast<float>(1u), 0.25f, 0.5f, 0.7f, 1.f, 1.9999999f};

struct Results {
  std::vector<std::array<uint32_t, 4>> kinds;
  std::vector<std::array<uint32_t, 2>> surface;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <folder of dxcompiler.dll and dxil.dll>\n");
    return 2;
  }
  const std::filesystem::path probe = std::filesystem::path(argv[1]) / "test" / "tw_light_kinds" / "kinds_cs.hlsl";
  const std::string dxc_folder = argv[2];
  int gates_failed = 0;
  const auto gate = [&](const std::string& what, bool pass, const std::string& detail) {
    std::printf("%s %s: %s\n", pass ? "PASS" : "FAIL", what.c_str(), detail.c_str());
    gates_failed += pass ? 0 : 1;
  };
  const auto setup_failed = [](const char* what) {
    std::printf("FAIL setup: %s\n", what);
    return 1;
  };

  if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return setup_failed("no dxil.dll");
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  if (dxc_module == nullptr) return setup_failed("no dxcompiler.dll");
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  ComPtr<IDxcIncludeHandler> includes;
  ComPtr<IDxcBlobEncoding> source;
  if (dxc_create == nullptr || FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils)))
      || FAILED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) || FAILED(utils->CreateDefaultIncludeHandler(&includes))
      || FAILED(utils->LoadFile(probe.c_str(), nullptr, &source))) {
    return setup_failed("dxc instances or the probe's source");
  }
  const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
  // The probe built with `define` (nullptr: none); nothing when it does not build (its first error line printed).
  const auto compile = [&](const wchar_t* define, const char* name) {
    std::vector<LPCWSTR> arguments = {probe.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
    if (define != nullptr) {
      arguments.push_back(L"-D");
      arguments.push_back(define);
    }
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    ComPtr<IDxcBlob> object;
    if (FAILED(compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)))
        || FAILED(result->GetStatus(&status))) {
      gate(std::string("W-L3 build ") + name, false, "the compile call failed");
      return object;
    }
    ComPtr<IDxcBlobUtf8> errors;
    result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    std::string error_text = (errors != nullptr && errors->GetStringLength() > 0) ? errors->GetStringPointer() : "";
    if (const size_t line_end = error_text.find('\n'); line_end != std::string::npos) error_text.resize(line_end);
    gate(std::string("W-L3 build ") + name, SUCCEEDED(status), SUCCEEDED(status) ? "builds" : error_text);
    if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    return object;
  };

  // WARP: a decode test, no GPU ticket.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(/*warp=*/true);
  ComPtr<ID3D12Device> device;
  if (adapter == nullptr || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) {
    return setup_failed("no D3D12 WARP device");
  }
  // b4: rt_scene.hlsli's Lights. Every uint4 of it holds lights 0..7's kinds 0..7 (x lights 0-3, y 4-7, a byte each), so
  // light_kinds reads them wherever the cbuffer puts it; lights 8..15 kind 0.
  std::vector<uint32_t> constants(8192 / 4, 0u);
  for (size_t at = 0; at < constants.size(); at += 4) {
    constants[at] = 0x03020100u;
    constants[at + 1] = 0x07060504u;
  }
  std::vector<uint32_t> words(THREADS, 0u);
  for (uint32_t model = 0; model < 4; ++model) {
    for (size_t index = 0; index < SSAO.size(); ++index) {
      words[(model * SSAO.size()) + index] = (std::bit_cast<uint32_t>(SSAO[index]) << 2) | model;
    }
  }
  const std::array<D3D12_ROOT_PARAMETER, 4> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 4, .RegisterSpace = 0}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 9}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 9}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 1, .RegisterSpace = 9}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3DBlob> root_errors;
  ComPtr<ID3D12RootSignature> root;
  if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))
      || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) {
    return setup_failed("D3D12 root signature");
  }
  const auto buffer = [&](size_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags, const void* data) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1,
                                      .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)))) return resource;
    void* mapped = nullptr;
    if (data != nullptr && SUCCEEDED(resource->Map(0, nullptr, &mapped))) {
      std::memcpy(mapped, data, size);
      resource->Unmap(0, nullptr);
    }
    return resource;
  };
  // The probe `object` over THREADS threads; empty results on a failure.
  const auto run = [&](IDxcBlob* object) {
    Results results;
    ComPtr<ID3D12PipelineState> pipeline;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
        .pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    const size_t kinds_size = THREADS * 16;
    const size_t surface_size = THREADS * 8;
    const auto cbuffer = buffer(constants.size() * 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE, constants.data());
    const auto word_buffer = buffer(words.size() * 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE, words.data());
    const auto output = buffer(kinds_size + surface_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, nullptr);
    const auto readback = buffer(kinds_size + surface_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE, nullptr);
    ComPtr<ID3D12CommandQueue> queue;
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    if (cbuffer == nullptr || word_buffer == nullptr || output == nullptr || readback == nullptr
        || FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))
        || FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))
        || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
        || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)))
        || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
      return results;
    }
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootConstantBufferView(0, cbuffer->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(1, word_buffer->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(2, output->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(3, output->GetGPUVirtualAddress() + kinds_size);
    list->Dispatch(1, 1, 1);
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = output.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                           .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list->ResourceBarrier(1, &barrier);
    list->CopyResource(readback.Get(), output.Get());
    if (FAILED(list->Close())) return results;
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    void* mapped = nullptr;
    if (FAILED(queue->Signal(fence.Get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr)) || FAILED(device->GetDeviceRemovedReason())
        || FAILED(readback->Map(0, nullptr, &mapped))) {
      return results;
    }
    results.kinds.resize(THREADS);
    results.surface.resize(THREADS);
    std::memcpy(results.kinds.data(), mapped, kinds_size);
    std::memcpy(results.surface.data(), static_cast<const uint8_t*>(mapped) + kinds_size, surface_size);
    readback->Unmap(0, nullptr);
    return results;
  };

  // falloff
  if (const ComPtr<IDxcBlob> object = compile(nullptr, "the falloff decode"); object != nullptr) {
    const Results results = run(object.Get());
    if (results.kinds.empty()) return setup_failed("a falloff run");
    std::string wrong;
    for (uint32_t kind = 0; kind < KINDS; ++kind) {
      if (results.kinds[kind][0] != (kind & 1u)) wrong += std::to_string(kind) + " ";
    }
    gate("W-L3 LightLinear = bit 0, kinds 0..7", wrong.empty(), wrong.empty() ? "all 8" : "kinds read wrong: " + wrong);
  }
  // lowdef
  if (const ComPtr<IDxcBlob> object = compile(L"W_L3_LOWDEF", "LightLowDef"); object != nullptr) {
    const Results results = run(object.Get());
    if (results.kinds.empty()) return setup_failed("a lowdef run");
    std::string wrong;
    for (uint32_t kind = 0; kind < KINDS; ++kind) {
      if (results.kinds[kind][1] != ((kind >> 1) & 1u) || results.kinds[kind][2] != ((kind >> 2) & 1u)) wrong += std::to_string(kind) + " ";
    }
    gate("W-L3 LightLowDef = bit 1 at slm, bit 2 at skinlm, kinds 0..7", wrong.empty(), wrong.empty() ? "all 8 x 2" : "kinds read wrong: " + wrong);
  }
  // surface
  if (const ComPtr<IDxcBlob> object = compile(L"W_L3_SURFACE", "the w decode"); object != nullptr) {
    const Results results = run(object.Get());
    if (results.surface.empty()) return setup_failed("a surface run");
    size_t wrong = 0;
    for (uint32_t model = 0; model < 4; ++model) {
      for (size_t index = 0; index < SSAO.size(); ++index) {
        const auto& decoded = results.surface[(model * SSAO.size()) + index];
        wrong += (decoded[0] != model || decoded[1] != std::bit_cast<uint32_t>(SSAO[index])) ? 1 : 0;
      }
    }
    gate("W-L3 w decode (model, SSAO bits), 28 words", wrong == 0, std::to_string(wrong) + " of 28 decoded wrong");
  }
  std::printf("\n%s: %d gate(s) failed\n", gates_failed == 0 ? "ALL OK" : "NOT OK", gates_failed);
  return gates_failed == 0 ? 0 : 1;
}
