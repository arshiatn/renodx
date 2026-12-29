/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's decode of a light's kind byte, compiled from the helper's own include by dxc cs_6_5 -O3 and run on the card, D3D12
// (kinds_cs.hlsl), for kinds 0..15:
//   falloff  LightLinear(light) = bit 0;
//   real     LightReal(light) = bit 3.
// CONTROL: the whole byte compared (as until 2026-12-22) must read the kinds 3, 5, .. 15 wrong.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll>; exit 0 when every gate passes.
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t THREADS = 32;
constexpr uint32_t KINDS = 16;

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

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D12Device> device;
  if (adapter == nullptr || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) {
    return setup_failed("no D3D12 device");
  }
  // b4: rt_scene.hlsli's Lights. Every uint4 of it holds lights 0..15's kinds 0..15 (four lights a word, a byte each), so
  // light_kinds reads them wherever the cbuffer puts it.
  std::vector<uint32_t> constants(8192 / 4, 0u);
  for (size_t at = 0; at < constants.size(); at += 4) {
    constants[at] = 0x03020100u;
    constants[at + 1] = 0x07060504u;
    constants[at + 2] = 0x0B0A0908u;
    constants[at + 3] = 0x0F0E0D0Cu;
  }
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 4, .RegisterSpace = 0}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 9}},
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
    std::vector<std::array<uint32_t, 4>> results;
    ComPtr<ID3D12PipelineState> pipeline;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
        .pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    const size_t kinds_size = THREADS * 16;
    const auto cbuffer = buffer(constants.size() * 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE, constants.data());
    const auto output = buffer(kinds_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, nullptr);
    const auto readback = buffer(kinds_size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE, nullptr);
    ComPtr<ID3D12CommandQueue> queue;
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    if (cbuffer == nullptr || output == nullptr || readback == nullptr
        || FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))
        || FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)))
        || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
        || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)))
        || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
      return results;
    }
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootConstantBufferView(0, cbuffer->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = output.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                           .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list->ResourceBarrier(1, &barrier);
    list->CopyResource(readback.Get(), output.Get());
    if (FAILED(list->Close())) return results;
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    void* mapped = nullptr;
    if (FAILED(queue->Signal(fence.Get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr)) || FAILED(device->GetDeviceRemovedReason())
        || FAILED(readback->Map(0, nullptr, &mapped))) {
      return results;
    }
    results.resize(THREADS);
    std::memcpy(results.data(), mapped, kinds_size);
    readback->Unmap(0, nullptr);
    return results;
  };

  // The kinds a bit of which comes out wrong; "-" for a form that does not build or run (its gate has failed then).
  const auto read_wrong = [&](const wchar_t* define, const char* name, size_t word, uint32_t bit) {
    const ComPtr<IDxcBlob> object = compile(define, name);
    if (object == nullptr) return std::string("-");
    const auto results = run(object.Get());
    if (results.empty()) return std::string("-");
    std::string wrong;
    for (uint32_t kind = 0; kind < KINDS; ++kind) {
      if (results[kind][word] != ((kind >> bit) & 1u)) wrong += std::to_string(kind) + " ";
    }
    return wrong;
  };
  const std::string falloff = read_wrong(nullptr, "the falloff", 0, 0);
  gate("LightLinear = bit 0, kinds 0..15", falloff.empty(), "kinds read wrong: " + falloff);
  const std::string real = read_wrong(nullptr, "the real lights", 1, 3);
  gate("LightReal = bit 3, kinds 0..15", real.empty(), "kinds read wrong: " + real);
  const std::string control = read_wrong(L"CONTROL_WHOLE_BYTE", "the control", 0, 0);
  gate("CONTROL the whole byte compared is seen", control == "3 5 7 9 11 13 15 ", "kinds read wrong: " + control);
  std::printf("\n%s: %d gate(s) failed\n", gates_failed == 0 ? "ALL OK" : "NOT OK", gates_failed);
  return gates_failed == 0 ? 0 : 1;
}
