/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A ray generation shader whose rays are ray queries: its state object, its record in a shader table and its dispatch, with no miss and no hit
// group. rt_d3d12.hpp runs the passes that walk paths with it, test\tw_rt_pt asks the same passes by the same code.

#pragma once

#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <span>

namespace twattila::dlaa_helper {

inline constexpr uint64_t RAY_RECORD = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;  // a ray generation shader's in its table

// The state object of `code`'s ray generation shader `name` under `root_signature`, its identifier written to `record` of a shader table. There is no
// TraceRay in it: nothing is carried [dev: RTXPT's path payload], no depth, and no flag for micromaps, which TraceRay alone asks and a card
// without them refuses [DirectX-Specs Raytracing.md:1396-1398, :2574-2596; hlsl-specs 0024 "Device Capability"]. Null: it could not be made.
// `result` (optional): CreateStateObject's HRESULT.
inline Microsoft::WRL::ComPtr<ID3D12StateObject> MakeRayGeneration(ID3D12Device5* device, ID3D12RootSignature* root_signature,
                                                                   std::span<const unsigned char> code, const wchar_t* name, uint8_t* record,
                                                                   HRESULT* result = nullptr) {
  D3D12_EXPORT_DESC ray_generation = {.Name = name};
  const D3D12_DXIL_LIBRARY_DESC library = {.DXILLibrary = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()},
                                           .NumExports = 1,
                                           .pExports = &ray_generation};
  const D3D12_RAYTRACING_SHADER_CONFIG shader_config = {.MaxPayloadSizeInBytes = 4, .MaxAttributeSizeInBytes = 8};
  const D3D12_RAYTRACING_PIPELINE_CONFIG1 pipeline_config = {
      .MaxTraceRecursionDepth = 0,
#if defined(CONTROL_PIPELINE_MICROMAPS)  // tests only: the flag a card without micromaps refuses
      .Flags = D3D12_RAYTRACING_PIPELINE_FLAG_ALLOW_OPACITY_MICROMAPS,
#else
      .Flags = D3D12_RAYTRACING_PIPELINE_FLAG_NONE,
#endif
  };
  const D3D12_GLOBAL_ROOT_SIGNATURE global = {.pGlobalRootSignature = root_signature};
  const std::array<D3D12_STATE_SUBOBJECT, 4> subobjects = {{
      {.Type = D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, .pDesc = &library},
      {.Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, .pDesc = &shader_config},
      {.Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1, .pDesc = &pipeline_config},
      {.Type = D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, .pDesc = &global},
  }};
  const D3D12_STATE_OBJECT_DESC state_desc = {.Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE,
                                              .NumSubobjects = static_cast<UINT>(subobjects.size()),
                                              .pSubobjects = subobjects.data()};
  Microsoft::WRL::ComPtr<ID3D12StateObject> made;
  Microsoft::WRL::ComPtr<ID3D12StateObjectProperties> properties;
  HRESULT made_result = device->CreateStateObject(&state_desc, IID_PPV_ARGS(made.GetAddressOf()));
  if (SUCCEEDED(made_result)) {
    made_result = made.As(&properties);
  }
  const void* identifier = (SUCCEEDED(made_result) ? properties->GetShaderIdentifier(name) : nullptr);
  if (result != nullptr) {
    *result = made_result;
  }
  if (identifier == nullptr) return nullptr;
  std::memcpy(record, identifier, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
  return made;
}

// A ray a pixel of `width` x `height` by `state`, whose record is number `index` in `records`.
inline void DispatchRayGeneration(ID3D12GraphicsCommandList4* list, ID3D12StateObject* state, ID3D12Resource* records, size_t index, uint32_t width,
                                  uint32_t height) {
  list->SetPipelineState1(state);
  const D3D12_DISPATCH_RAYS_DESC rays = {
      .RayGenerationShaderRecord = {.StartAddress = records->GetGPUVirtualAddress() + (RAY_RECORD * index), .SizeInBytes = D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES},
      .Width = width,
      .Height = height,
      .Depth = 1,
  };
  list->DispatchRays(&rays);
}

}  // namespace twattila::dlaa_helper
