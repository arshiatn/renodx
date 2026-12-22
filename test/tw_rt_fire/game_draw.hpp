/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Draws with the game's own G-buffer pixel shaders, one pixel a cell, and reads back the linear colour each left in the
// second target (its square root). Everything a shader reads that the caller does not name is 0: textures, constants (no
// weather) and vertex values. The vertex shader is made from the pixel shader's input signature.
#pragma once

#include <d3dcompiler.h>

#include <algorithm>
#include <bit>
#include <fstream>
#include <iterator>

#include "../tw_rt_neeat/gpu.hpp"

namespace game {

using gpu::ComPtr;

struct Shader {
  const char* hash;
  const char* model;  // ps_4_0, ps_5_0
  bool from_mod;
  uint32_t form;
  uint32_t uv;    // the register whose xy is the UV
  uint32_t burn;  // register x 4 + component
  std::array<float, 4> burns;
};

struct Cell {
  std::array<float, 2> uv;
  float burn;
  float time;
  std::map<std::string, ID3D12Resource*> textures;  // by the shader's name for them
};

inline void Check(HRESULT result, const std::string& what) {
  if (FAILED(result)) gpu::Fail(std::format("{} ({:08X})", what, static_cast<uint32_t>(result)));
}

// The colours of `cells`; -1 where the shader dropped the pixel.
inline std::vector<std::array<float, 4>> Draw(gpu::Device* gpu, const std::string& folder, const Shader& shader, const std::vector<Cell>& cells) {
  constexpr uint32_t TEXTURES = 16;
  constexpr uint32_t BUFFERS = 8;
  constexpr uint32_t TARGETS = 5;
  constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const std::string path = std::format("{}\\0x{}.{}.cso", folder, shader.hash, shader.model);
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (code.empty()) gpu::Fail("no " + path);
  ComPtr<ID3D12ShaderReflection> reflection;
  Check(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)), "reflection of " + path);
  D3D12_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);

  // The vertex shader.
  std::vector<D3D12_SIGNATURE_PARAMETER_DESC> inputs;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D12_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType == D3D_NAME_UNDEFINED) inputs.push_back(input);
  }
  std::ranges::stable_sort(inputs, {}, [](const D3D12_SIGNATURE_PARAMETER_DESC& input) { return input.Register * 4 + std::countr_zero(static_cast<unsigned>(input.Mask)); });
  std::string members;
  std::string values;
  for (const D3D12_SIGNATURE_PARAMETER_DESC& input : inputs) {
    const uint32_t components = std::popcount(static_cast<unsigned>(input.Mask));
    const std::string name = std::format("{}{}", input.SemanticName, input.SemanticIndex);
    // The two stages must agree on the type (the meshes' POSITION1 is a uint) and the register: a float
    // shares one with an integer, as the cloth's TEXCOORD9 and POSITION2 do, only when it is not interpolated either. The
    // pixel shader's own modes are the ones used.
    const char* type = (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32) ? "uint" : ((input.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? "int" : "float");
    const bool shares = std::ranges::any_of(inputs, [&](const D3D12_SIGNATURE_PARAMETER_DESC& other) { return other.Register == input.Register && other.ComponentType != input.ComponentType; });
    members += std::format("  {}{}{} {} : {};\n", shares ? "nointerpolation " : "", type, components, "v_" + name, name);
    std::string value;
    for (uint32_t component = 0; component < 4; ++component) {
      if ((input.Mask & (1u << component)) == 0) continue;
      std::string part = "0.f";
      if (input.Register == shader.uv && component < 2) part = (component == 0) ? "uv.x" : "uv.y";
      if (input.Register * 4 + component == shader.burn) part = "burn";
      // The rigid meshes' distance fade: a thousandth of this times the alpha.
      if (shader.burn == 8 * 4 && input.Register * 4 + component == 6 * 4 + 3) part = "1000.f";
      // The leaves' occlusion by the crown: it darkens all their colour, the glow too. The formula leaves it out; 1 = none.
      if (shader.burn == 2 * 4 + 3 && input.Register * 4 + component == 4 * 4 + 3) part = "1.f";
      value += (value.empty() ? "" : ", ") + part;
    }
    values += std::format("  result.v_{} = {}{}({});\n", name, type, components, value);
  }
  const std::string source = "cbuffer Draw : register(b13) { float2 uv; float burn; };\nstruct Result {\n  float4 position : SV_Position;\n" + members
                             + "};\nResult main(uint id : SV_VertexID) {\n  Result result;\n  result.position = float4((id == 1u) ? 3.f : -1.f, (id == 2u) ? 3.f : -1.f, 0.5f, 1.f);\n"
                             + values + "  return result;\n}\n";
  ComPtr<ID3DBlob> vertex;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex, &errors))) {
    gpu::Fail(std::string("vertex shader of ") + shader.hash + ": " + static_cast<const char*>(errors->GetBufferPointer()));
  }

  // One table of textures, every constant buffer, every sampler repeating.
  const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = TEXTURES};
  std::vector<D3D12_ROOT_PARAMETER> parameters = {
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 13, .Num32BitValues = 3}, .ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL}};
  for (UINT slot = 0; slot < BUFFERS; ++slot) {
    parameters.push_back({.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = slot}, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL});
  }
  std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
  for (UINT slot = 0; slot < TEXTURES; ++slot) {
    samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = slot, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL});
  }
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data(), .NumStaticSamplers = TEXTURES, .pStaticSamplers = samplers.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3D12RootSignature> root;
  Check(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors), "root signature of the draws");
  Check(gpu->device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)), "root signature of the draws");
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(),
                                                      .VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()},
                                                      .PS = {code.data(), code.size()},
                                                      .SampleMask = UINT_MAX,
                                                      .RasterizerState = {.FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE, .DepthClipEnable = TRUE},
                                                      .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
                                                      .NumRenderTargets = TARGETS,
                                                      .SampleDesc = {.Count = 1}};
  for (uint32_t target = 0; target < TARGETS; ++target) {
    pipeline_desc.RTVFormats[target] = FORMAT;
    pipeline_desc.BlendState.RenderTarget[target].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  }
  ComPtr<ID3D12PipelineState> pipeline;
  if (FAILED(gpu->device->CreateGraphicsPipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)))) {
    // With the debug layer (run.ps1 -DebugLayer): why.
    std::string why;
    ComPtr<ID3D12InfoQueue> messages;
    if (SUCCEEDED(gpu->device.As(&messages)) && messages->GetNumStoredMessages() != 0) {
      SIZE_T size = 0;
      messages->GetMessage(messages->GetNumStoredMessages() - 1, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      messages->GetMessage(messages->GetNumStoredMessages() - 1, reinterpret_cast<D3D12_MESSAGE*>(bytes.data()), &size);
      why = reinterpret_cast<const D3D12_MESSAGE*>(bytes.data())->pDescription;
    }
    gpu::Fail(std::format("pipeline of {}: {}", shader.hash, why));
  }

  // The targets, a pixel a cell.
  const D3D12_HEAP_PROPERTIES card = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC target_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = cells.size(), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .Format = FORMAT, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
  const D3D12_DESCRIPTOR_HEAP_DESC target_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = TARGETS};
  ComPtr<ID3D12DescriptorHeap> target_heap;
  Check(gpu->device->CreateDescriptorHeap(&target_heap_desc, IID_PPV_ARGS(&target_heap)), "target heap");
  std::array<ComPtr<ID3D12Resource>, TARGETS> targets;
  std::array<D3D12_CPU_DESCRIPTOR_HANDLE, TARGETS> target_views;
  constexpr std::array<float, 4> NOTHING = {-1.f, -1.f, -1.f, -1.f};
  const D3D12_CLEAR_VALUE clear = {.Format = FORMAT, .Color = {-1.f, -1.f, -1.f, -1.f}};
  for (uint32_t target = 0; target < TARGETS; ++target) {
    Check(gpu->device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &target_desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, IID_PPV_ARGS(&targets[target])), "target");
    target_views[target] = target_heap->GetCPUDescriptorHandleForHeapStart();
    target_views[target].ptr += target * gpu->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    gpu->device->CreateRenderTargetView(targets[target].Get(), nullptr, target_views[target]);
    gpu->list->ClearRenderTargetView(target_views[target], NOTHING.data(), 0, nullptr);
  }

  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = static_cast<UINT>(TEXTURES * cells.size()), .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  Check(gpu->device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)), "texture heap");
  const UINT step = gpu->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  std::vector<ComPtr<ID3D12Resource>> kept;
  ID3D12DescriptorHeap* heaps[] = {heap.Get()};
  gpu->list->SetDescriptorHeaps(1, heaps);
  gpu->list->SetGraphicsRootSignature(root.Get());
  gpu->list->SetPipelineState(pipeline.Get());
  gpu->list->OMSetRenderTargets(TARGETS, target_views.data(), FALSE, nullptr);
  gpu->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  for (size_t cell = 0; cell < cells.size(); ++cell) {
    D3D12_CPU_DESCRIPTOR_HANDLE view = heap->GetCPUDescriptorHandleForHeapStart();
    view.ptr += cell * TEXTURES * step;
    D3D12_GPU_DESCRIPTOR_HANDLE table = heap->GetGPUDescriptorHandleForHeapStart();
    table.ptr += cell * TEXTURES * step;
    for (UINT slot = 0; slot < TEXTURES; ++slot) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC none = {.Format = FORMAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
      gpu->device->CreateShaderResourceView(nullptr, &none, {view.ptr + slot * step});
    }
    std::array<std::vector<float>, BUFFERS> buffers;
    buffers.fill(std::vector<float>(1024, 0.f));
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      const std::string name = bind.Name;
      if (bind.Type == D3D_SIT_TEXTURE && cells[cell].textures.contains(name)) {
        gpu->device->CreateShaderResourceView(cells[cell].textures.at(name), nullptr, {view.ptr + bind.BindPoint * step});
      } else if (bind.Type == D3D_SIT_CBUFFER && name == "camera_VS_PS") {
        buffers.at(bind.BindPoint)[416 / 4] = cells[cell].time;
        // The samples a pixel: the leaves' ps_5_0 forms write a coverage mask of that many bits.
        buffers.at(bind.BindPoint)[560 / 4] = std::bit_cast<float>(1);
      } else if (bind.Type == D3D_SIT_CBUFFER && name == "vegetation_tint_colours") {
        std::fill_n(buffers.at(bind.BindPoint).begin(), 12, 1.f);
      }
    }
    for (UINT slot = 0; slot < BUFFERS; ++slot) {
      kept.push_back(gpu->Upload(buffers[slot].data(), buffers[slot].size() * 4));
      gpu->list->SetGraphicsRootConstantBufferView(2 + slot, kept.back()->GetGPUVirtualAddress());
    }
    const std::array<float, 3> vertex_values = {cells[cell].uv[0], cells[cell].uv[1], cells[cell].burn};
    gpu->list->SetGraphicsRoot32BitConstants(0, 3, vertex_values.data(), 0);
    gpu->list->SetGraphicsRootDescriptorTable(1, table);
    const D3D12_VIEWPORT viewport = {.TopLeftX = static_cast<float>(cell), .Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
    const D3D12_RECT scissor = {.left = static_cast<LONG>(cell), .right = static_cast<LONG>(cell) + 1, .bottom = 1};
    gpu->list->RSSetViewports(1, &viewport);
    gpu->list->RSSetScissorRects(1, &scissor);
    gpu->list->DrawInstanced(3, 1, 0, 0);
  }
  const D3D12_RESOURCE_BARRIER to_copy = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = targets[1].Get(), .StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
  gpu->list->ResourceBarrier(1, &to_copy);
  std::vector<std::array<float, 4>> colours = gpu->ReadTexture<std::array<float, 4>>(targets[1].Get());
  for (std::array<float, 4>& colour : colours) {
    if (colour[0] < 0.f) continue;
    for (float& channel : colour) channel *= channel;
  }
  return colours;
}

}  // namespace game
