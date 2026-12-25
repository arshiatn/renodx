/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One of the add-on's D3D11 shaders run alone by a test: textures made from arrays, constants and bindings by their names (from
// the shader's reflection; what is not given stays unbound or 0), the sources as they are or with one text changed.
#pragma once

#include <d3d11.h>
#include <d3d11shader.h>
#include <windows.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "./tw_device.hpp"
#include "./tw_fxc_cache.hpp"

namespace tw_d3d11 {

using Microsoft::WRL::ComPtr;

[[noreturn]] inline void Fail(const std::string& what) {
  std::printf("FAIL setup: %s\n", what.c_str());
  std::exit(2);
}

inline void Need(HRESULT result, const std::string& what) {
  if (FAILED(result)) Fail(what);
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
};

struct Shader {
  ComPtr<ID3D11ComputeShader> compute;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11ShaderReflection> reflection;
  std::map<std::string, std::vector<uint8_t>> constants;  // each cbuffer's bytes
};

// `text` with its one `from` made `to`.
inline std::string Changed(std::string text, const std::string& from, const std::string& to) {
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) Fail("not there once: " + from);
  return text.replace(at, from.size(), to);
}

// A source file, its line ends \n.
inline std::string Source(const std::string& path) {
  std::ifstream file(path);
  if (!file) Fail("no " + path);
  return {std::istreambuf_iterator<char>(file), {}};
}

class Device {
 public:
  Device() {
    Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                           context.GetAddressOf()),
         "device");
  }

  // `views`: D3D11_BIND_UNORDERED_ACCESS or D3D11_BIND_RENDER_TARGET beside the shader view; `texels`: `texel_size` bytes each, or null.
  Texture MakeTexture(UINT width, UINT height, DXGI_FORMAT format, UINT views, const void* texels = nullptr, UINT texel_size = 0) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | views};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * texel_size};
    Texture made;
    Need(device->CreateTexture2D(&desc, (texels != nullptr) ? &data : nullptr, made.texture.GetAddressOf()), "texture");
    Need(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf()), "shader view");
    if ((views & D3D11_BIND_UNORDERED_ACCESS) != 0) Need(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf()), "unordered view");
    if ((views & D3D11_BIND_RENDER_TARGET) != 0) Need(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf()), "target view");
    return made;
  }

  template <typename Texel>
  std::vector<Texel> Read(const Texture& source) const {
    D3D11_TEXTURE2D_DESC desc = {};
    source.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Need(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "staging");
    context->CopyResource(staging.Get(), source.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
    for (UINT y = 0; y < desc.Height; ++y) {
      std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
    }
    context->Unmap(staging.Get(), 0);
    return texels;
  }

  // `text` compiled with the build's flags as if it stood at `path` (its includes from there), for `target` cs_5_0 or ps_5_0.
  Shader Compile(const std::string& path, const std::string& text, const char* target, std::initializer_list<D3D_SHADER_MACRO> defines = {}) const {
    std::vector<D3D_SHADER_MACRO> macros = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}};
    macros.insert(macros.end(), defines);
    macros.push_back({nullptr, nullptr});
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(tw_test::CompileKept(text.data(), text.size(), path.c_str(), macros.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      Fail(path + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
    }
    Shader shader;
    if (target[0] == 'c') {
      Need(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.compute.GetAddressOf()), path);
    } else {
      Need(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.pixel.GetAddressOf()), path);
    }
    Need(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(shader.reflection.GetAddressOf())), "reflection of " + path);
    ForEachBinding(shader, [&](const D3D11_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type != D3D_SIT_CBUFFER) return;
      D3D11_SHADER_BUFFER_DESC desc = {};
      shader.reflection->GetConstantBufferByName(bind.Name)->GetDesc(&desc);
      shader.constants[bind.Name].resize((desc.Size + 15u) & ~15u);
    });
    return shader;
  }

  // The constant `name` of `cbuffer`.
  template <typename Value>
  static void Set(Shader* shader, const char* cbuffer, const char* name, const Value& value) {
    D3D11_SHADER_VARIABLE_DESC variable = {};
    if (!shader->constants.contains(cbuffer) || FAILED(shader->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable))
        || variable.Size < sizeof(value)) {
      Fail(std::string("no ") + cbuffer + "." + name);
    }
    std::memcpy(shader->constants[cbuffer].data() + variable.StartOffset, &value, sizeof(value));
  }

  // One dispatch (a compute shader) or a triangle over `targets` (a pixel shader), `x` x `y` groups or pixels.
  void Run(const Shader& shader, const std::map<std::string, const Texture*>& views, UINT x, UINT y, const std::vector<const Texture*>& targets = {}) {
    context->ClearState();
    ForEachBinding(shader, [&](const D3D11_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type == D3D_SIT_CBUFFER) {
        const std::vector<uint8_t>& bytes = shader.constants.at(bind.Name);
        const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
        ComPtr<ID3D11Buffer> buffer;
        Need(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()), "constants");
        context->CSSetConstantBuffers(bind.BindPoint, 1, buffer.GetAddressOf());
        context->PSSetConstantBuffers(bind.BindPoint, 1, buffer.GetAddressOf());
        return;
      }
      const auto view = views.find(bind.Name);
      if (view == views.end()) return;
      if (bind.Type == D3D_SIT_UAV_RWTYPED) {
        context->CSSetUnorderedAccessViews(bind.BindPoint, 1, view->second->uav.GetAddressOf(), nullptr);
      } else {
        context->CSSetShaderResources(bind.BindPoint, 1, view->second->srv.GetAddressOf());
        context->PSSetShaderResources(bind.BindPoint, 1, view->second->srv.GetAddressOf());
      }
    });
    if (shader.compute) {
      context->CSSetShader(shader.compute.Get(), nullptr, 0);
      context->Dispatch(x, y, 1);
    } else {
      if (!triangle_) {
        constexpr char TRIANGLE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4((id == 1u) ? 3.f : -1.f, (id == 2u) ? -3.f : 1.f, 0.f, 1.f); }";
        ComPtr<ID3DBlob> code;
        Need(D3DCompile(TRIANGLE, sizeof(TRIANGLE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr), "triangle");
        Need(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, triangle_.GetAddressOf()), "triangle");
      }
      std::vector<ID3D11RenderTargetView*> bound;
      for (const Texture* target : targets) bound.push_back(target->rtv.Get());
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(x), .Height = static_cast<float>(y), .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(triangle_.Get(), nullptr, 0);
      context->PSSetShader(shader.pixel.Get(), nullptr, 0);
      context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
      context->Draw(3, 0);
    }
    context->ClearState();
  }

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;

 private:
  template <typename Each>
  static void ForEachBinding(const Shader& shader, const Each& each) {
    D3D11_SHADER_DESC desc = {};
    shader.reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      shader.reflection->GetResourceBindingDesc(index, &bind);
      each(bind);
    }
  }

  ComPtr<ID3D11VertexShader> triangle_;
};

}  // namespace tw_d3d11
