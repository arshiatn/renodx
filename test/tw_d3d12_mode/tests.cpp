/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A game that can also start in a DirectX 12 mode (twattila/d3d11_alone.hpp), played by this program under ReShade with
// the add-on beside it (run.ps1 stages the folders and compares the runs' lines).
// d3d12_mode.exe <d3d11|d3d12|d3d12_start|d3d11_trace|d3d12_trace> <Warhammer's light meter .cso, or none> <the game's pixel shaders' .cso ...>
// 1. The bytes of Warhammer's shadow setup (twwarhammer2/shadow_cascades.hpp) stand in a code section of this program, with
//    the highest setting's 4 cascades, before the device is made: "cascades" once it is there and after the last present.
// 2. A device and a flip swap chain (RGBA8, as the game asks; its window never shown): "chain" is its back buffers' format
//    (ReShade's GetDesc1 gives the format the game asked for).
// 3. Four frames: the light meter dispatched (nothing bound), each pixel shader drawn over a 64 x 64 half-float target
//    (every 2D texture one noise texture, every cube one cube, every constant from one table, a whole number 1 to 3, its
//    inputs from a vertex shader made to its signature), then the present. "picture" is a hash of the last frame's target.
//    d3d12_start: the pipelines made, nothing sent to the card.
//    d3d11_trace, d3d12_trace: 125 frames, so that the add-on finds the file renodx_trace_now (looked for each 60 presents) and
//    traces one; no picture. d3d12_trace records its lists and never sends them: a hook that took a Direct3D 12 list for a
//    Direct3D 11 context may have written anything into them.

#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <include/reshade.hpp>

#include "../../src/games/twwarhammer2/shadow_cascades.hpp"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "DirectX 12 mode test";

#pragma section(".twsetup", read, write, execute)
__declspec(allocate(".twsetup")) uint8_t shadow_setup[1024] = {1};

namespace {

constexpr UINT SIZE = 64;
constexpr UINT FRAMES = 4;
constexpr UINT TRACE_FRAMES = 125;
constexpr UINT CONSTANT_BYTES = 65536;
constexpr size_t CASCADE_COUNT_AT = 74;  // shadow_cascades::Make's code_offset of the count
int failures = 0;

void Fail(const std::string& text) {
  std::printf("FAIL %s\n", text.c_str());
  ++failures;
}

struct Shader {
  std::string name;
  std::vector<uint8_t> code;
  std::vector<uint8_t> vertex_code;
  std::vector<D3D11_SHADER_INPUT_BIND_DESC> binds;
  std::vector<std::vector<float>> constants;  // a table for each of `binds` that is a constant buffer
  UINT targets = 0;
};

std::vector<uint8_t> FileBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<float> Constants() {
  std::vector<float> values(CONSTANT_BYTES / 4);
  for (size_t index = 0; index < values.size(); ++index) values[index] = 0.25f + (0.125f * static_cast<float>(index % 7));
  return values;
}

// The whole numbers of a constant at byte `at` become 1 to 3, all its bytes counted: the table's floats read as a count of
// lights are a loop of a thousand million rounds, which resets the graphics card for every program on it.
size_t WriteWholeNumbers(ID3D11ShaderReflectionType* type, size_t at, std::vector<float>* values) {
  D3D11_SHADER_TYPE_DESC desc = {};
  type->GetDesc(&desc);
  size_t bytes = 0;
  size_t stride = 0;
  for (UINT element = 0; element < std::max(desc.Elements, 1u); ++element) {
    const size_t begin = at + (element * stride);
    if (desc.Class == D3D_SVC_STRUCT) {
      for (UINT member = 0; member < desc.Members; ++member) {
        auto* member_type = type->GetMemberTypeByIndex(member);
        D3D11_SHADER_TYPE_DESC member_desc = {};
        member_type->GetDesc(&member_desc);
        bytes = member_desc.Offset + WriteWholeNumbers(member_type, begin + member_desc.Offset, values);
      }
    } else {
      const UINT rows = (desc.Class == D3D_SVC_MATRIX_COLUMNS) ? desc.Columns : desc.Rows;
      const UINT columns = (desc.Class == D3D_SVC_MATRIX_COLUMNS) ? desc.Rows : desc.Columns;
      bytes = ((rows - 1) * 16) + (columns * 4);
      if (desc.Type == D3D_SVT_INT || desc.Type == D3D_SVT_UINT || desc.Type == D3D_SVT_BOOL) {
        for (size_t index = begin / 4; index < std::min((begin + bytes) / 4, values->size()); ++index) {
          (*values)[index] = std::bit_cast<float>(1u + static_cast<uint32_t>(index % 3));
        }
      }
    }
    stride = (bytes + 15) & ~size_t{15};
  }
  return ((std::max(desc.Elements, 1u) - 1) * stride) + bytes;
}

Shader Load(const char* path) {
  Shader shader = {.name = std::filesystem::path(path).filename().string(), .code = FileBytes(path)};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(shader.code.data(), shader.code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) {
    Fail(shader.name + ": no reflection");
    return shader;
  }
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    const auto& bind = shader.binds.emplace_back();
    reflection->GetResourceBindingDesc(index, &shader.binds.back());
    if (bind.Type != D3D_SIT_CBUFFER) continue;
    auto* const buffer = reflection->GetConstantBufferByName(bind.Name);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    auto& values = shader.constants.emplace_back(Constants());
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      WriteWholeNumbers(buffer->GetVariableByIndex(variable)->GetType(), variable_desc.StartOffset, &values);
    }
  }
  for (UINT index = 0; index < desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC output = {};
    reflection->GetOutputParameterDesc(index, &output);
    if (output.Register != UINT_MAX) shader.targets = std::max(shader.targets, output.Register + 1);
  }
  if (D3D11_SHVER_GET_TYPE(desc.Version) == D3D11_SHVER_COMPUTE_SHADER) return shader;
  // Its inputs from a vertex shader with the same signature: Direct3D 12 links two stages by register and component, so what
  // the pixel shader leaves free before an input is an output of its own (PAD).
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> inputs;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType == D3D_NAME_IS_FRONT_FACE || input.SystemValueType == D3D_NAME_SAMPLE_INDEX) continue;
    inputs.push_back(input);
  }
  std::ranges::sort(inputs, {}, [](const auto& input) { return (input.Register * 4) + static_cast<UINT>(std::countr_zero(static_cast<uint32_t>(input.Mask))); });
  std::string members;
  std::string values;
  bool has_position = false;
  UINT next = 0;  // the first free component, registers x 4
  // A register with a whole number in it is not interpolated, its floats neither: fxc packs like with like.
  const auto interpolation = [&](UINT place) {
    return std::ranges::any_of(inputs, [&](const auto& input) { return input.Register == place / 4 && input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32; })
               ? "nointerpolation " : "";
  };
  for (size_t index = 0; index < inputs.size(); ++index) {
    const auto& input = inputs[index];
    const UINT place = (input.Register * 4) + static_cast<UINT>(std::countr_zero(static_cast<uint32_t>(input.Mask)));
    while (next < place) {
      const UINT width = std::min(place, (next / 4 * 4) + 4) - next;
      members += std::format("  {}float{} pad{} : PAD{};\n", interpolation(next), width, next, next);
      values += std::format("  o.pad{} = 0;\n", next);
      next += width;
    }
    const auto width = static_cast<UINT>(std::popcount(static_cast<uint32_t>(input.Mask)));
    next = place + width;
    const bool position = input.SystemValueType == D3D_NAME_POSITION;
    has_position |= position;
    const char* const type = (input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32) ? "float" : ((input.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? "int" : "uint");
    members += std::format("  {}{}{} v{} : {}{};\n", interpolation(place), type, width, index, input.SemanticName, input.SemanticIndex);
    values += position ? std::format("  o.v{} = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n", index)
                       : std::format("  o.v{0} = {1};\n", index,
                                     (input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
                                         ? std::format("float4(uv, 0.5, 1).{}", std::string_view("xyzw").substr(0, width))
                                         : "0");
  }
  if (!has_position) {
    members += "  float4 position : SV_Position;\n";
    values += "  o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n";
  }
  const std::string source = "struct Out {\n" + members + "};\nOut main(uint id : SV_VertexID) {\n  Out o;\n  const float2 uv = float2((id << 1) & 2, id & 2);\n"
                             + values + "  return o;\n}\n";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), "inputs", nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    Fail(shader.name + ": its vertex shader: " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?"));
    return shader;
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  shader.vertex_code.assign(bytes, bytes + code->GetBufferSize());
  ComPtr<ID3D11ShaderReflection> made;
  D3DReflect(bytes, shader.vertex_code.size(), IID_PPV_ARGS(made.GetAddressOf()));
  made->GetDesc(&desc);
  for (const auto& input : inputs) {
    bool written = false;
    for (UINT index = 0; index < desc.OutputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC output = {};
      made->GetOutputParameterDesc(index, &output);
      written |= std::string_view(output.SemanticName) == input.SemanticName && output.SemanticIndex == input.SemanticIndex
                 && output.Register == input.Register && output.Mask == input.Mask;
    }
    if (!written) Fail(std::format("{}: its input {}{} is not where its vertex shader writes it", shader.name, input.SemanticName, input.SemanticIndex));
  }
  return shader;
}

std::vector<float> Noise() {
  std::vector<float> values(static_cast<size_t>(SIZE) * SIZE * 4);
  uint32_t state = 12345;
  for (float& value : values) {
    state = (state * 1664525u) + 1013904223u;
    value = static_cast<float>(state >> 8) / 16777216.f;
  }
  return values;
}

std::vector<float> CubeFaces() {
  std::vector<float> values(24);
  for (size_t index = 0; index < values.size(); ++index) values[index] = 0.1f + (0.03f * static_cast<float>(index));
  return values;
}

void PrintPicture(const Shader& shader, const uint8_t* rows, size_t row_pitch) {
  uint64_t hash = 0xCBF29CE484222325ull;
  uint32_t lit = 0;
  for (UINT row = 0; row < SIZE; ++row) {
    for (UINT byte = 0; byte < SIZE * 8; ++byte) {
      const uint8_t value = rows[(row * row_pitch) + byte];
      hash = (hash ^ value) * 0x100000001B3ull;
      lit += (value != 0) ? 1 : 0;
    }
  }
  std::printf("picture %s %016llX %u\n", shader.name.c_str(), static_cast<unsigned long long>(hash), lit);
}

HWND HiddenWindow() {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"d3d12_mode"};
  RegisterClassW(&window_class);
  return CreateWindowW(L"d3d12_mode", L"d3d12_mode", WS_OVERLAPPEDWINDOW, 40, 40, 1280, 720, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void PumpMessages() {
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
}

constexpr DXGI_SWAP_CHAIN_DESC1 CHAIN_DESC = {
    .Width = 1280,
    .Height = 720,
    .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
    .SampleDesc = {.Count = 1},
    .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
    .BufferCount = 2,
    .Scaling = DXGI_SCALING_STRETCH,
    .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
};

void PrintCascades(const char* when) {
  std::printf("cascades %s %u\n", when, static_cast<unsigned>(shadow_setup[CASCADE_COUNT_AT]));
}

void RunD3D11(IDXGIFactory4* factory, IDXGIAdapter1* adapter, const Shader* meter, const std::vector<Shader>& shaders, bool trace) {
  const UINT frames = (trace ? TRACE_FRAMES : FRAMES);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    return Fail("D3D11CreateDevice");
  }
  PrintCascades("start");
  HWND window = HiddenWindow();
  ComPtr<IDXGISwapChain1> chain;
  if (FAILED(factory->CreateSwapChainForHwnd(device.Get(), window, &CHAIN_DESC, nullptr, nullptr, chain.GetAddressOf()))) return Fail("the D3D11 swap chain");
  {
    ComPtr<ID3D11Texture2D> back_buffer;
    D3D11_TEXTURE2D_DESC desc = {};
    if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(back_buffer.GetAddressOf())))) return Fail("the D3D11 back buffer");
    back_buffer->GetDesc(&desc);
    std::printf("chain %u\n", static_cast<unsigned>(desc.Format));
  }

  const auto noise_values = Noise();
  const auto cube_values = CubeFaces();
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = CONSTANT_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<std::vector<ComPtr<ID3D11Buffer>>> constants(shaders.size());
  for (size_t index = 0; index < shaders.size(); ++index) {
    for (const auto& values : shaders[index].constants) {
      const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = values.data()};
      device->CreateBuffer(&constants_desc, &constants_data, constants[index].emplace_back().GetAddressOf());
    }
  }
  D3D11_TEXTURE2D_DESC texture_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA noise_data = {.pSysMem = noise_values.data(), .SysMemPitch = SIZE * 16};
  ComPtr<ID3D11Texture2D> noise;
  device->CreateTexture2D(&texture_desc, &noise_data, noise.GetAddressOf());
  texture_desc.Width = texture_desc.Height = 1;
  texture_desc.ArraySize = 6;
  texture_desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
  std::array<D3D11_SUBRESOURCE_DATA, 6> cube_data = {};
  for (size_t face = 0; face < 6; ++face) cube_data[face] = {.pSysMem = &cube_values[face * 4], .SysMemPitch = 16};
  ComPtr<ID3D11Texture2D> cube;
  device->CreateTexture2D(&texture_desc, cube_data.data(), cube.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> noise_view;
  ComPtr<ID3D11ShaderResourceView> cube_view;
  device->CreateShaderResourceView(noise.Get(), nullptr, noise_view.GetAddressOf());
  device->CreateShaderResourceView(cube.Get(), nullptr, cube_view.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  texture_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                  .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::array<ComPtr<ID3D11Texture2D>, 8> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 8> target_views;
  for (size_t index = 0; index < targets.size(); ++index) {
    device->CreateTexture2D(&texture_desc, nullptr, targets[index].GetAddressOf());
    device->CreateRenderTargetView(targets[index].Get(), nullptr, target_views[index].GetAddressOf());
  }
  texture_desc.Usage = D3D11_USAGE_STAGING;
  texture_desc.BindFlags = 0;
  texture_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&texture_desc, nullptr, staging.GetAddressOf());

  ComPtr<ID3D11ComputeShader> meter_shader;
  if (meter != nullptr && FAILED(device->CreateComputeShader(meter->code.data(), meter->code.size(), nullptr, meter_shader.GetAddressOf()))) Fail("the light meter");
  std::vector<ComPtr<ID3D11VertexShader>> vertex(shaders.size());
  std::vector<ComPtr<ID3D11PixelShader>> pixel(shaders.size());
  for (size_t index = 0; index < shaders.size(); ++index) {
    device->CreateVertexShader(shaders[index].vertex_code.data(), shaders[index].vertex_code.size(), nullptr, vertex[index].GetAddressOf());
    if (FAILED(device->CreatePixelShader(shaders[index].code.data(), shaders[index].code.size(), nullptr, pixel[index].GetAddressOf()))) Fail(shaders[index].name);
  }
  for (UINT frame = 0; frame < frames; ++frame) {
    PumpMessages();
    if (meter_shader) {
      context->CSSetShader(meter_shader.Get(), nullptr, 0);
      context->Dispatch(1, 1, 1);
    }
    for (size_t index = 0; index < shaders.size(); ++index) {
      context->ClearState();
      auto table = constants[index].begin();
      for (const auto& bind : shaders[index].binds) {
        if (bind.Type == D3D_SIT_CBUFFER) context->PSSetConstantBuffers(bind.BindPoint, 1, (table++)->GetAddressOf());
        if (bind.Type == D3D_SIT_SAMPLER) context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
        if (bind.Type != D3D_SIT_TEXTURE) continue;
        if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D) context->PSSetShaderResources(bind.BindPoint, 1, noise_view.GetAddressOf());
        if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) context->PSSetShaderResources(bind.BindPoint, 1, cube_view.GetAddressOf());
      }
      constexpr std::array<float, 4> CLEAR = {};
      std::array<ID3D11RenderTargetView*, 8> bound = {};
      for (UINT target = 0; target < shaders[index].targets; ++target) {
        bound[target] = target_views[target].Get();
        context->ClearRenderTargetView(bound[target], CLEAR.data());
      }
      const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex[index].Get(), nullptr, 0);
      context->PSSetShader(pixel[index].Get(), nullptr, 0);
      context->OMSetRenderTargets(shaders[index].targets, bound.data(), nullptr);
      context->Draw(3, 0);
      context->ClearState();
      if (trace || frame + 1 < FRAMES) continue;
      context->CopyResource(staging.Get(), targets[0].Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        PrintPicture(shaders[index], static_cast<const uint8_t*>(mapped.pData), mapped.RowPitch);
        context->Unmap(staging.Get(), 0);
      }
    }
    chain->Present(0, 0);
    Sleep(50);
  }
  PrintCascades("end");
  if (FAILED(device->GetDeviceRemovedReason())) Fail("the D3D11 device was removed");
  context->ClearState();
  context->Flush();
  chain.Reset();
  DestroyWindow(window);
}

void RunD3D12(IDXGIFactory4* factory, IDXGIAdapter1* adapter, const Shader* meter, const std::vector<Shader>& shaders, bool start_alone, bool trace) {
  ComPtr<ID3D12Device> device;
  if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())))) return Fail("D3D12CreateDevice");
  PrintCascades("start");
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  ComPtr<ID3D12CommandQueue> queue;
  device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue.GetAddressOf()));
  HWND window = HiddenWindow();
  ComPtr<IDXGISwapChain1> chain;
  if (FAILED(factory->CreateSwapChainForHwnd(queue.Get(), window, &CHAIN_DESC, nullptr, nullptr, chain.GetAddressOf()))) return Fail("the D3D12 swap chain");
  {
    ComPtr<ID3D12Resource> back_buffer;
    if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(back_buffer.GetAddressOf())))) return Fail("the D3D12 back buffer");
    std::printf("chain %u\n", static_cast<unsigned>(back_buffer->GetDesc().Format));
  }

  const auto buffer = [&](D3D12_HEAP_TYPE heap, UINT64 bytes, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(resource.GetAddressOf())))) Fail("a buffer");
    return resource;
  };
  const auto texture = [&](UINT size, UINT16 slices, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = size, .Height = size, .DepthOrArraySize = slices,
                                      .MipLevels = 1, .Format = format, .SampleDesc = {.Count = 1}, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(resource.GetAddressOf())))) Fail("a texture");
    return resource;
  };
  const auto fill = [](ID3D12Resource* resource, size_t at, const void* data, size_t bytes) {
    uint8_t* mapped = nullptr;
    if (FAILED(resource->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return Fail("an upload");
    std::memcpy(mapped + at, data, bytes);
    resource->Unmap(0, nullptr);
  };
  size_t tables = (meter != nullptr) ? meter->constants.size() : 0;
  for (const auto& shader : shaders) tables += shader.constants.size();
  const auto constants = buffer(D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(CONSTANT_BYTES) * std::max<size_t>(tables, 1), D3D12_RESOURCE_STATE_GENERIC_READ);
  size_t tables_used = 0;
  const auto noise = texture(SIZE, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
  const auto cube = texture(1, 6, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
  constexpr UINT NOISE_PITCH = SIZE * 16;  // a multiple of D3D12_TEXTURE_DATA_PITCH_ALIGNMENT
  constexpr UINT CUBE_AT = NOISE_PITCH * SIZE;
  const auto upload = buffer(D3D12_HEAP_TYPE_UPLOAD, CUBE_AT + (6 * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT), D3D12_RESOURCE_STATE_GENERIC_READ);
  const auto noise_values = Noise();
  const auto cube_values = CubeFaces();
  fill(upload.Get(), 0, noise_values.data(), CUBE_AT);
  for (size_t face = 0; face < 6; ++face) fill(upload.Get(), CUBE_AT + (face * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT), &cube_values[face * 4], 16);
  std::array<ComPtr<ID3D12Resource>, 8> targets;
  const D3D12_DESCRIPTOR_HEAP_DESC target_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 8};
  ComPtr<ID3D12DescriptorHeap> target_heap;
  device->CreateDescriptorHeap(&target_heap_desc, IID_PPV_ARGS(target_heap.GetAddressOf()));
  const UINT target_step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  const auto target_handle = [&](size_t index) {
    return D3D12_CPU_DESCRIPTOR_HANDLE{.ptr = target_heap->GetCPUDescriptorHandleForHeapStart().ptr + (index * target_step)};
  };
  for (size_t index = 0; index < targets.size(); ++index) {
    targets[index] = texture(SIZE, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    device->CreateRenderTargetView(targets[index].Get(), nullptr, target_handle(index));
  }
  constexpr UINT READ_PITCH = SIZE * 8;
  constexpr UINT READ_BYTES = READ_PITCH * SIZE;
  const auto readback = buffer(D3D12_HEAP_TYPE_READBACK, static_cast<UINT64>(READ_BYTES) * std::max<size_t>(shaders.size(), 1), D3D12_RESOURCE_STATE_COPY_DEST);

  // Each program: a root signature of one table of its views, one of its samplers, and their descriptors.
  struct Program {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> state;
    UINT first_view = 0;
    UINT samplers = 0;
    UINT views = 0;
  };
  const D3D12_DESCRIPTOR_HEAP_DESC view_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 8192, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  const D3D12_DESCRIPTOR_HEAP_DESC sampler_heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, .NumDescriptors = 32, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> view_heap;
  ComPtr<ID3D12DescriptorHeap> sampler_heap;
  device->CreateDescriptorHeap(&view_heap_desc, IID_PPV_ARGS(view_heap.GetAddressOf()));
  device->CreateDescriptorHeap(&sampler_heap_desc, IID_PPV_ARGS(sampler_heap.GetAddressOf()));
  const UINT view_step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  const UINT sampler_step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
  const D3D12_SAMPLER_DESC sampler_desc = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                           .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, .MaxLOD = D3D12_FLOAT32_MAX};
  for (UINT index = 0; index < 32; ++index) {
    device->CreateSampler(&sampler_desc, {.ptr = sampler_heap->GetCPUDescriptorHandleForHeapStart().ptr + (static_cast<SIZE_T>(index) * sampler_step)});
  }
  UINT views_used = 0;
  const auto make_program = [&](const Shader& shader) {
    Program program = {.first_view = views_used};
    std::vector<D3D12_DESCRIPTOR_RANGE> view_ranges;
    std::vector<D3D12_DESCRIPTOR_RANGE> sampler_ranges;
    const size_t first_table = tables_used;
    for (const auto& bind : shader.binds) {
      if (bind.Type == D3D_SIT_SAMPLER) {
        sampler_ranges.push_back({.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, .NumDescriptors = bind.BindCount, .BaseShaderRegister = bind.BindPoint,
                                  .OffsetInDescriptorsFromTableStart = program.samplers});
        program.samplers += bind.BindCount;
        continue;
      }
      const bool constant = bind.Type == D3D_SIT_CBUFFER;
      const bool read_write = bind.Type != D3D_SIT_TEXTURE && bind.Type != D3D_SIT_STRUCTURED && bind.Type != D3D_SIT_BYTEADDRESS && !constant;
      const auto range = constant ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : (read_write ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV);
      view_ranges.push_back({.RangeType = range, .NumDescriptors = bind.BindCount, .BaseShaderRegister = bind.BindPoint,
                             .OffsetInDescriptorsFromTableStart = program.views});
      for (UINT entry = 0; entry < bind.BindCount; ++entry, ++program.views, ++views_used) {
        const D3D12_CPU_DESCRIPTOR_HANDLE handle = {.ptr = view_heap->GetCPUDescriptorHandleForHeapStart().ptr + (static_cast<SIZE_T>(views_used) * view_step)};
        const bool texture_2d = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D;
        const bool raw = bind.Type == D3D_SIT_BYTEADDRESS || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
        const bool structured = !raw && !constant && bind.Type != D3D_SIT_TEXTURE && bind.Type != D3D_SIT_UAV_RWTYPED;
        if (constant) {
          const size_t table_at = tables_used * CONSTANT_BYTES;
          fill(constants.Get(), table_at, shader.constants[tables_used++ - first_table].data(), CONSTANT_BYTES);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC desc = {.BufferLocation = constants->GetGPUVirtualAddress() + table_at, .SizeInBytes = CONSTANT_BYTES};
          device->CreateConstantBufferView(&desc, handle);
        } else if (read_write) {  // nothing bound
          D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = raw ? DXGI_FORMAT_R32_TYPELESS : (structured ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_FLOAT),
                                                   .ViewDimension = texture_2d ? D3D12_UAV_DIMENSION_TEXTURE2D : D3D12_UAV_DIMENSION_BUFFER};
          if (!texture_2d) {
            desc.Buffer = {.NumElements = 1, .StructureByteStride = structured ? bind.NumSamples : 0,
                           .Flags = raw ? D3D12_BUFFER_UAV_FLAG_RAW : D3D12_BUFFER_UAV_FLAG_NONE};
          }
          device->CreateUnorderedAccessView(nullptr, nullptr, &desc, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = static_cast<D3D12_SRV_DIMENSION>(bind.Dimension),
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
          ID3D12Resource* resource = nullptr;
          switch (bind.Dimension) {
            case D3D_SRV_DIMENSION_TEXTURE2D:
              resource = noise.Get();
              desc.Texture2D.MipLevels = 1;
              break;
            case D3D_SRV_DIMENSION_TEXTURECUBE:
              resource = cube.Get();
              desc.TextureCube.MipLevels = 1;
              break;
            case D3D_SRV_DIMENSION_TEXTURE2DARRAY: desc.Texture2DArray = {.MipLevels = 1, .ArraySize = 1}; break;
            case D3D_SRV_DIMENSION_TEXTURE3D:      desc.Texture3D.MipLevels = 1; break;
            case D3D_SRV_DIMENSION_TEXTURECUBEARRAY: desc.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1}; break;
            case D3D_SRV_DIMENSION_BUFFER:
            case D3D_SRV_DIMENSION_BUFFEREX:
              desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
              desc.Format = raw ? DXGI_FORMAT_R32_TYPELESS : (structured ? DXGI_FORMAT_UNKNOWN : desc.Format);
              desc.Buffer = {.NumElements = 1, .StructureByteStride = structured ? bind.NumSamples : 0,
                             .Flags = raw ? D3D12_BUFFER_SRV_FLAG_RAW : D3D12_BUFFER_SRV_FLAG_NONE};
              break;
            default: break;
          }
          device->CreateShaderResourceView(resource, &desc, handle);
        }
      }
    }
    std::vector<D3D12_ROOT_PARAMETER> parameters;
    for (const auto* ranges : {&view_ranges, &sampler_ranges}) {
      if (ranges->empty()) continue;
      parameters.push_back({.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                            .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges->size()), .pDescriptorRanges = ranges->data()}});
    }
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), errors.GetAddressOf()))
        || FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(program.root.GetAddressOf())))) {
      Fail(shader.name + ": its root signature");
      return program;
    }
    HRESULT made = E_FAIL;
    if (shader.vertex_code.empty()) {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = program.root.Get(), .CS = {shader.code.data(), shader.code.size()}};
      made = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(program.state.GetAddressOf()));
    } else {
      D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {.pRootSignature = program.root.Get(),
                                                 .VS = {shader.vertex_code.data(), shader.vertex_code.size()},
                                                 .PS = {shader.code.data(), shader.code.size()},
                                                 .SampleMask = UINT_MAX,
                                                 .RasterizerState = {.FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE, .DepthClipEnable = TRUE},
                                                 .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
                                                 .NumRenderTargets = shader.targets,
                                                 .SampleDesc = {.Count = 1}};
      for (auto& target : desc.BlendState.RenderTarget) target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
      for (UINT target = 0; target < shader.targets; ++target) desc.RTVFormats[target] = DXGI_FORMAT_R16G16B16A16_FLOAT;
      made = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(program.state.GetAddressOf()));
    }
    if (FAILED(made)) Fail(std::format("{}: its pipeline {:08X}", shader.name, static_cast<uint32_t>(made)));
    return program;
  };
  Program meter_program;
  if (meter != nullptr) meter_program = make_program(*meter);
  std::vector<Program> programs;
  for (const auto& shader : shaders) programs.push_back(make_program(shader));
  if (failures != 0 || start_alone) return;
  const UINT frames = (trace ? TRACE_FRAMES : FRAMES);

  ComPtr<ID3D12CommandAllocator> allocator;
  device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf()));
  ComPtr<ID3D12GraphicsCommandList> list;
  device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf()));
  ComPtr<ID3D12Fence> fence;
  device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()));
  HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  const auto barrier = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER transition = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                               .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &transition);
  };
  const auto copy_in = [&](ID3D12Resource* resource, UINT slice, UINT64 at, UINT size, UINT pitch) {
    const D3D12_TEXTURE_COPY_LOCATION into = {.pResource = resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                              .PlacedFootprint = {.Offset = at, .Footprint = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Width = size, .Height = size, .Depth = 1, .RowPitch = pitch}}};
    list->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
  };
  copy_in(noise.Get(), 0, 0, SIZE, NOISE_PITCH);
  for (UINT face = 0; face < 6; ++face) {
    copy_in(cube.Get(), face, CUBE_AT + (static_cast<UINT64>(face) * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT), 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
  }
  barrier(noise.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  barrier(cube.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  for (UINT frame = 0; frame < frames; ++frame) {
    PumpMessages();
    std::array<ID3D12DescriptorHeap*, 2> heaps = {view_heap.Get(), sampler_heap.Get()};
    list->SetDescriptorHeaps(2, heaps.data());
    const auto table = [&](const Program& program) {
      return D3D12_GPU_DESCRIPTOR_HANDLE{.ptr = view_heap->GetGPUDescriptorHandleForHeapStart().ptr + (static_cast<UINT64>(program.first_view) * view_step)};
    };
    if (meter != nullptr) {
      list->SetComputeRootSignature(meter_program.root.Get());
      list->SetPipelineState(meter_program.state.Get());
      if (meter_program.views != 0) list->SetComputeRootDescriptorTable(0, table(meter_program));
      if (meter_program.samplers != 0) list->SetComputeRootDescriptorTable((meter_program.views != 0) ? 1 : 0, sampler_heap->GetGPUDescriptorHandleForHeapStart());
      list->Dispatch(1, 1, 1);
    }
    for (size_t index = 0; index < shaders.size(); ++index) {
      const auto& program = programs[index];
      constexpr std::array<float, 4> CLEAR = {};
      for (UINT target = 0; target < shaders[index].targets; ++target) list->ClearRenderTargetView(target_handle(target), CLEAR.data(), 0, nullptr);
      const auto first_target = target_handle(0);
      const D3D12_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
      const D3D12_RECT scissor = {.right = SIZE, .bottom = SIZE};
      list->SetGraphicsRootSignature(program.root.Get());
      list->SetPipelineState(program.state.Get());
      if (program.views != 0) list->SetGraphicsRootDescriptorTable(0, table(program));
      if (program.samplers != 0) list->SetGraphicsRootDescriptorTable((program.views != 0) ? 1 : 0, sampler_heap->GetGPUDescriptorHandleForHeapStart());
      list->OMSetRenderTargets(shaders[index].targets, &first_target, TRUE, nullptr);
      list->RSSetViewports(1, &viewport);
      list->RSSetScissorRects(1, &scissor);
      list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      list->DrawInstanced(3, 1, 0, 0);
      if (trace || frame + 1 < FRAMES) continue;
      barrier(targets[0].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = targets[0].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
      const D3D12_TEXTURE_COPY_LOCATION into = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = {.Offset = static_cast<UINT64>(index) * READ_BYTES,
                                                                    .Footprint = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .Width = SIZE, .Height = SIZE, .Depth = 1, .RowPitch = READ_PITCH}}};
      list->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
      barrier(targets[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (FAILED(list->Close())) return Fail("the command list");
    if (!trace) {
      ID3D12CommandList* lists[] = {list.Get()};
      tw_test::EndIfAsked();
      queue->ExecuteCommandLists(1, lists);
    }
    chain->Present(0, 0);
    queue->Signal(fence.Get(), frame + 1);
    fence->SetEventOnCompletion(frame + 1, event);
    if (WaitForSingleObject(event, 10000) != WAIT_OBJECT_0) return Fail("a frame did not end");
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    Sleep(50);
  }
  list->Close();
  PrintCascades("end");
  if (FAILED(device->GetDeviceRemovedReason())) Fail("the D3D12 device was removed");
  uint8_t* mapped = nullptr;
  if (!trace && SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) {
    for (size_t index = 0; index < shaders.size(); ++index) PrintPicture(shaders[index], mapped + (index * READ_BYTES), READ_PITCH);
    readback->Unmap(0, nullptr);
  }
  CloseHandle(event);
  chain.Reset();
  DestroyWindow(window);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("d3d12_mode <d3d11|d3d12|d3d12_start|d3d11_trace|d3d12_trace> <light meter .cso, or none> <pixel shader .cso ...>\n");
    return 2;
  }
  constexpr std::string_view SETUP = twwarhammer2::shadow_cascades::WARHAMMER_SETUP;
  size_t bytes = 0;
  for (size_t at = 0; at + 1 < SETUP.size() && bytes < sizeof(shadow_setup); at += 3) {
    shadow_setup[bytes++] = (SETUP[at] == '?') ? 0 : static_cast<uint8_t>(std::stoi(std::string(SETUP.substr(at, 2)), nullptr, 16));
  }
  shadow_setup[CASCADE_COUNT_AT] = 4;

  std::vector<Shader> shaders;
  for (int index = 3; index < argc; ++index) shaders.push_back(Load(argv[index]));
  Shader meter;
  if (std::strcmp(argv[2], "none") != 0) meter = Load(argv[2]);
  ComPtr<IDXGIFactory4> factory;
  CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf()));
  const auto adapter = tw_test::Adapter();
  if (factory == nullptr || adapter == nullptr) {
    Fail("no adapter");
  } else if (failures == 0) {
    const Shader* const dispatched = (meter.code.empty() ? nullptr : &meter);
    const bool trace = std::string_view(argv[1]).ends_with("_trace");
    if (std::string_view(argv[1]).starts_with("d3d12")) {
      RunD3D12(factory.Get(), adapter.Get(), dispatched, shaders, std::strcmp(argv[1], "d3d12_start") == 0, trace);
    } else {
      RunD3D11(factory.Get(), adapter.Get(), dispatched, shaders, trace);
    }
  }
  std::printf(failures == 0 ? "RAN\n" : "FAILED %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
