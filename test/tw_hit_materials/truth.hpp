// What Attila's own G-buffer pixel shaders (their packs' bytes) write of planted textures, constants and vertex shader
// outputs, decoded as the game's lights read it (tw_point_light.hlsli): the truth of the materials at ray hits (R-2386), made
// without any code of ours that decodes a material. One draw a shader: one triangle over 64 x 64 pixels, its three vertices'
// values random and different, through a vertex shader made to the pixel shader's input signature.
#pragma once

#include <windows.h>

#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/rt_material.hpp"

namespace truth {

using Microsoft::WRL::ComPtr;
namespace material = twattila::rt_material;

constexpr UINT SIDE = 64;
constexpr UINT TEXELS = SIDE * SIDE;
constexpr float UNTOUCHED = -12345.f;  // the targets' clear: what the shader discards stays so

// What a run plants beside its random values.
struct Planted {
  uint32_t seed = 1;
  bool shroud = false;         // the campaign's fog of war on
  bool ambient_white = false;  // s_ambient_map (the second colour map) white: none
  bool rain = true;
  float snow = 0.6f;
  float time = 123.4f;
  std::string_view other_texture;  // the texture of this name holds other random texels
};

// A texel of the G-buffer as the lights read it, or of the terrain's three sums as they are.
struct Texel {
  bool written = false;
  std::array<float, 3> albedo = {};
  float reflectance = 0;
  std::array<float, 3> normal = {};
  float gloss = 0;
  std::array<float, 3> specular = {};
  std::array<std::array<float, 4>, 3> raw = {};
};

struct Drawn {
  bool made = false;
  bool sums = false;  // a terrain accumulator: raw alone
  bool skin = false;
  size_t targets = 0;  // the colours it writes
  std::string error;
  std::vector<Texel> texels;
};

// The terrain's layers, rocks and custom tiles: they add to three sums that a join divides. (truth_tests.cpp's P5 holds the list
// against the shaders themselves.)
constexpr bool WritesSums(uint32_t hash) {
  constexpr auto ACCUMULATORS = std::to_array<uint32_t>({0x60A41D54, 0xF8E3854B, 0x1235D351, 0x17F0F5DC, 0x315E9639, 0xFC1FFD63, 0x9AE10D4F, 0x932C7489,
                                                         0x0C3433AB, 0x41741DC5, 0x78D5A2EC});
  return std::ranges::find(ACCUMULATORS, hash) != ACCUMULATORS.end();
}

class Painter {
 public:
  Painter(ID3D11Device* device, ID3D11DeviceContext* context) : device_(device), context_(context) {
    const CD3D11_SAMPLER_DESC wrap(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0,
                                   1, D3D11_COMPARISON_NEVER, nullptr, 0, D3D11_FLOAT32_MAX);
    const CD3D11_SAMPLER_DESC compare(D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                      D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_LESS_EQUAL, nullptr, 0, D3D11_FLOAT32_MAX);
    const CD3D11_RASTERIZER_DESC raster(D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE);
    D3D11_DEPTH_STENCIL_DESC depth = CD3D11_DEPTH_STENCIL_DESC(D3D11_DEFAULT);
    depth.DepthEnable = FALSE;
    device_->CreateSamplerState(&wrap, wrap_.GetAddressOf());
    device_->CreateSamplerState(&compare, compare_.GetAddressOf());
    device_->CreateRasterizerState(&raster, raster_.GetAddressOf());
    device_->CreateDepthStencilState(&depth, depth_.GetAddressOf());
  }

  Drawn Draw(uint32_t hash, const std::vector<uint8_t>& code, const Planted& planted) {
    Drawn drawn = {.sums = WritesSums(hash)};
    ComPtr<ID3D11ShaderReflection> reflection;
    ComPtr<ID3D11PixelShader> pixel;
    if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))
        || FAILED(device_->CreatePixelShader(code.data(), code.size(), nullptr, pixel.GetAddressOf()))) {
      drawn.error = "no pixel shader";
      return drawn;
    }
    // Each shader its own random values, the same in every run of a seed.
    rng_.seed((planted.seed * 7919u) ^ hash);
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    context_->ClearState();
    if (!BindInputs(hash, reflection.Get(), desc, code, &drawn.error)) return drawn;
    BindResources(reflection.Get(), desc, planted, &drawn.skin);
    BindConstants(reflection.Get(), desc, planted);
    // Targets of the outputs' own component types.
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    for (UINT i = 0; i < desc.OutputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC output = {};
      reflection->GetOutputParameterDesc(i, &output);
      if (output.SystemValueType != D3D_NAME_TARGET) continue;
      ++drawn.targets;
      const DXGI_FORMAT format = (output.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32 ? DXGI_FORMAT_R32G32B32A32_FLOAT
                                  : output.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_SINT);
      targets[output.SemanticIndex] = Target(output.SemanticIndex, format);
      constexpr std::array<float, 4> CLEAR = {UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED};
      context_->ClearRenderTargetView(targets[output.SemanticIndex], CLEAR.data());
    }
    context_->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    context_->OMSetDepthStencilState(depth_.Get(), 0);
    context_->RSSetState(raster_.Get());
    const D3D11_VIEWPORT viewport = {0, 0, SIDE, SIDE, 0, 1};
    context_->RSSetViewports(1, &viewport);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->PSSetShader(pixel.Get(), nullptr, 0);
    context_->Draw(3, 0);
    std::array<std::vector<float>, 3> raw;
    for (UINT slot = 0; slot < raw.size(); ++slot) raw[slot] = ReadTarget(slot);
    drawn.texels.resize(TEXELS);
    for (size_t i = 0; i < TEXELS; ++i) {
      Texel& texel = drawn.texels[i];
      texel.written = raw[0][i * 4] != UNTOUCHED;
      for (size_t slot = 0; slot < 3; ++slot) std::memcpy(texel.raw[slot].data(), &raw[slot][i * 4], 16);
      if (drawn.sums) continue;
      // tw_point_light.hlsli's channels 1 to 3: the normal x 0.5 + 0.5 and gloss; the colour (its square is the albedo, skin's
      // the albedo itself) and reflectance; the specular colour.
      float length = 0;
      for (size_t axis = 0; axis < 3; ++axis) {
        texel.normal[axis] = (texel.raw[0][axis] * 2.f) - 1.f;
        length += texel.normal[axis] * texel.normal[axis];
        texel.albedo[axis] = drawn.skin ? texel.raw[1][axis] : texel.raw[1][axis] * texel.raw[1][axis];
        texel.specular[axis] = texel.raw[2][axis];
      }
      for (float& axis : texel.normal) axis /= std::sqrt(length);
      texel.gloss = texel.raw[0][3];
      texel.reflectance = texel.raw[1][3];
    }
    drawn.made = true;
    return drawn;
  }

 private:
  float Random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng_); }

  // A vertex shader whose outputs lie in the registers and components the pixel shader reads (D3D11 links them by those), and
  // its three vertices' values.
  bool BindInputs(uint32_t hash, ID3D11ShaderReflection* reflection, const D3D11_SHADER_DESC& desc, const std::vector<uint8_t>& code, std::string* error) {
    std::map<UINT, std::vector<D3D11_SIGNATURE_PARAMETER_DESC>> registers;
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(i, &input);
      if (input.SystemValueType == D3D_NAME_UNDEFINED || input.SystemValueType == D3D_NAME_POSITION) registers[input.Register].push_back(input);
    }
    // A register's interpolation (dcl_input_ps's bits 11-14): fxc never packs two modes together.
    std::map<UINT, uint32_t> modes;
    const auto program = twattila::dxbc::Read(code);
    for (size_t at = 2; at < program.tokens.size();) {
      const uint32_t opcode = program.tokens[at] & 0x7FF;
      const size_t length = twattila::dxbc::Length(program.tokens, at);
      if (length == 0) break;
      if (opcode == twattila::dxbc::OP_DCL_INPUT_PS) modes[program.tokens[at + 2]] = (program.tokens[at] >> 11) & 0xF;
      at += length;
    }
    std::string outputs;
    std::string body;
    const UINT last = (registers.empty() ? 0 : registers.rbegin()->first);
    int pads = 0;
    bool position = false;
    std::vector<std::pair<std::string, UINT>> expected;
    for (UINT index = 0; index <= last; ++index) {
      auto elements = registers[index];
      std::ranges::sort(elements, {}, [](const auto& element) { return std::countr_zero(element.Mask); });
      UINT component = 0;
      const char* mode = (modes[index] == 1 ? "nointerpolation " : modes[index] == 3 ? "centroid " : modes[index] == 4 ? "noperspective " : "");
      const auto add = [&](const std::string& semantic, UINT count, UINT first) {
        const std::string name = std::format("o{}_{}", index, first);
        outputs += std::format("  {}float{} {} : {};\n", mode, count, name, semantic);
        body += std::format("  o.{} = values.Load((id * 32) + {}).{};\n", name, index, std::string_view("xyzw").substr(first, count));
      };
      for (const auto& element : elements) {
        if (element.SystemValueType == D3D_NAME_POSITION) {
          position = true;
          outputs += "  float4 position : SV_Position;\n";
          component = 4;
          continue;
        }
        const auto first = static_cast<UINT>(std::countr_zero(element.Mask));
        const auto count = static_cast<UINT>(std::popcount(element.Mask));
        if (first > component) add(std::format("PAD{}", pads++), first - component, component);
        const std::string semantic = std::format("{}{}", element.SemanticName, element.SemanticIndex);
        // Its bits as a float also where the pixel shader reads an integer: fxc would give an integer its own register.
        add(semantic, count, first);
        expected.emplace_back(semantic, (index * 4) + first);
        component = first + count;
      }
      if (component < 4) add(std::format("PAD{}", pads++), 4 - component, component);
    }
    if (!position) outputs += "  float4 position : SV_Position;\n";
    const std::string source = std::format(R"(Buffer<float4> values : register(t0);
struct Output {{
{}}};
void main(uint id : SV_VertexID, out Output o)
{{
{}  o.position = float4(id == 1 ? 3.f : -1.f, id == 2 ? -3.f : 1.f, 0.5f, 1.f);
}}
)", outputs, body);
    auto& blob = vertex_codes_[source];
    ComPtr<ID3DBlob> messages;
    if (!blob
        && FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, blob.GetAddressOf(),
                          messages.GetAddressOf()))) {
      *error = std::format("its vertex shader: {}\n{}", static_cast<const char*>(messages->GetBufferPointer()), source);
      return false;
    }
    ComPtr<ID3D11ShaderReflection> made;
    D3DReflect(blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(made.GetAddressOf()));
    D3D11_SHADER_DESC made_desc = {};
    made->GetDesc(&made_desc);
    size_t linked = 0;
    for (UINT i = 0; i < made_desc.OutputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC output = {};
      made->GetOutputParameterDesc(i, &output);
      const std::pair<std::string, UINT> place = {std::format("{}{}", output.SemanticName, output.SemanticIndex),
                                                  (output.Register * 4) + static_cast<UINT>(std::countr_zero(output.Mask))};
      linked += (std::ranges::find(expected, place) != expected.end() ? 1 : 0);
    }
    if (linked != expected.size()) {
      *error = std::format("{} of {} inputs at their registers\n{}", linked, expected.size(), source);
      return false;
    }
    std::array<std::array<float, 4>, 3 * 32> values = {};
    const bool decal = material::FamilyOf(hash) == material::Family::RIGIDPROJECTEDDECAL;
    const float replaced = static_cast<float>(rng_() % 4u);  // the instance colour's w: 1 to 3 pick which layer it tints
    for (UINT vertex = 0; vertex < 3; ++vertex) {
      for (const auto& [index, elements] : registers) {
        for (const auto& element : elements) {
          const std::string_view semantic = element.SemanticName;
          for (UINT component = 0; component < 4; ++component) {
            if ((element.Mask >> component & 1) == 0) continue;
            float value = Random(0.1f, 0.9f);
            // The world position; the frame (units' and rigid objects'; a skewed one).
            if (semantic == "TEXCOORD" && element.SemanticIndex == 0) value = Random(-40.f, 40.f);
            if (semantic == "TEXCOORD" && element.SemanticIndex >= 2 && element.SemanticIndex <= 4) value = Random(-1.f, 1.f);
            // A projected decal's box (its size's root) round what the random camera makes of the depth.
            if (decal && semantic == "TEXCOORD" && element.SemanticIndex == 3 && component < 3) value = Random(40.f, 60.f);
            // The rigid objects' fade, its whole part in thousandths (it multiplies the diffuse map's alpha): 1000, all of the object.
            if (semantic == "TEXCOORD" && element.SemanticIndex == 5 && component == 3 && element.Mask == 0xF) value = 1000.f + Random(0.f, 0.9f);
            if ((semantic == "NORMAL" || (semantic == "POSITION" && element.SemanticIndex == 1)) && component == 3) value = replaced;
            values[(vertex * 32) + index][component] = value;
          }
        }
      }
    }
    const D3D11_BUFFER_DESC buffer_desc = {sizeof(values), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {values.data(), 0, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_SRV_DIMENSION_BUFFER};
    view_desc.Buffer.NumElements = static_cast<UINT>(values.size());
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11VertexShader> vertex_shader;
    if (FAILED(device_->CreateBuffer(&buffer_desc, &init, buffer.GetAddressOf()))
        || FAILED(device_->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf()))
        || FAILED(device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()))) {
      *error = "its vertex shader's objects";
      return false;
    }
    context_->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context_->VSSetShaderResources(0, 1, view.GetAddressOf());
    return true;
  }

  // A random texture of the kind the shader declares, one a slot (`number`), kept over all shaders.
  ID3D11ShaderResourceView* Texture(const D3D11_SHADER_INPUT_BIND_DESC& binding, uint32_t number, bool white) {
    const bool integer = binding.ReturnType == D3D_RETURN_TYPE_UINT || binding.ReturnType == D3D_RETURN_TYPE_SINT;
    auto& view = textures_[{static_cast<uint32_t>(binding.Dimension) | (integer ? 256u : 0u), white ? ~0u : number}];
    if (view) return view.Get();
    std::mt19937 texels(number + 77u);
    const bool volume = binding.Dimension == D3D_SRV_DIMENSION_TEXTURE3D;
    const bool cube = binding.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
    const bool samples = binding.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS;
    const UINT slices = (cube ? 6u : (volume || binding.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) ? 16u : 1u);
    std::vector<uint32_t> data(size_t{SIDE} * SIDE * slices);
    for (uint32_t& texel : data) texel = (white ? 0xFFFFFFFFu : integer ? static_cast<uint32_t>(texels() & 0x07070707u) : static_cast<uint32_t>(texels()));
    // Alphas the alpha tests let through, most of them.
    for (uint32_t& texel : data) texel |= (integer ? 0u : 0xC0000000u);
    const DXGI_FORMAT format = (integer ? DXGI_FORMAT_R8G8B8A8_UINT : DXGI_FORMAT_R8G8B8A8_UNORM);
    ComPtr<ID3D11Resource> resource;
    if (volume) {
      const D3D11_TEXTURE3D_DESC desc = {SIDE, SIDE, slices, 1, format, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {data.data(), SIDE * 4, TEXELS * 4};
      ComPtr<ID3D11Texture3D> texture;
      device_->CreateTexture3D(&desc, &init, texture.GetAddressOf());
      resource = texture;
    } else {
      const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, slices, format, {samples ? 4u : 1u, 0}, samples ? D3D11_USAGE_DEFAULT : D3D11_USAGE_IMMUTABLE,
                                         static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | (samples ? D3D11_BIND_RENDER_TARGET : 0)), 0,
                                         cube ? static_cast<UINT>(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u};
      std::vector<D3D11_SUBRESOURCE_DATA> init(slices);
      for (UINT slice = 0; slice < slices; ++slice) init[slice] = {data.data() + (size_t{slice} * TEXELS), SIDE * 4, 0};
      ComPtr<ID3D11Texture2D> texture;
      device_->CreateTexture2D(&desc, samples ? nullptr : init.data(), texture.GetAddressOf());
      if (samples && texture) {
        // The frame's depth or normals under a projected decal: one value.
        ComPtr<ID3D11RenderTargetView> target;
        constexpr std::array<float, 4> VALUE = {0.6f, 0.7f, 0.8f, 0.5f};
        device_->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf());
        context_->ClearRenderTargetView(target.Get(), VALUE.data());
      }
      resource = texture;
    }
    if (resource) {
      // A 2D array of 16 also where the shader names it so alone; a 2D texture's view is the whole texture's.
      device_->CreateShaderResourceView(resource.Get(), nullptr, view.GetAddressOf());
    }
    return view.Get();
  }

  void BindResources(ID3D11ShaderReflection* reflection, const D3D11_SHADER_DESC& desc, const Planted& planted, bool* skin) {
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D11_SHADER_INPUT_BIND_DESC binding = {};
      reflection->GetResourceBindingDesc(i, &binding);
      if (binding.Type == D3D_SIT_SAMPLER) {
        ID3D11SamplerState* sampler = ((binding.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0 ? compare_ : wrap_).Get();
        context_->PSSetSamplers(binding.BindPoint, 1, &sampler);
      } else if (binding.Type == D3D_SIT_TEXTURE) {
        *skin |= std::string_view(binding.Name) == "s_skin_mask_map";
        ID3D11ShaderResourceView* view = Texture(binding, binding.BindPoint + (binding.Name == planted.other_texture ? 128u : 0u),
                                                 planted.ambient_white && std::string_view(binding.Name) == "s_ambient_map");
        context_->PSSetShaderResources(binding.BindPoint, 1, &view);
      }
    }
  }

  // Every constant random in (0.05, 0.95), an integer 0 to 2, but the weather, time, fog of war and what a random value makes
  // no picture of.
  void BindConstants(ID3D11ShaderReflection* reflection, const D3D11_SHADER_DESC& desc, const Planted& planted) {
    for (UINT i = 0; i < desc.ConstantBuffers; ++i) {
      ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByIndex(i);
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      if (FAILED(buffer->GetDesc(&buffer_desc)) || buffer_desc.Type != D3D_CT_CBUFFER) continue;
      D3D11_SHADER_INPUT_BIND_DESC binding = {};
      if (FAILED(reflection->GetResourceBindingDescByName(buffer_desc.Name, &binding))) continue;
      std::vector<float> values((buffer_desc.Size + 15) / 16 * 4);
      for (UINT v = 0; v < buffer_desc.Variables; ++v) {
        ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        D3D11_SHADER_TYPE_DESC type = {};
        variable->GetDesc(&variable_desc);
        variable->GetType()->GetDesc(&type);
        const std::string_view name = variable_desc.Name;
        for (UINT word = variable_desc.StartOffset / 4; word < (variable_desc.StartOffset + variable_desc.Size) / 4; ++word) {
          float value = Random(0.05f, 0.95f);
          const uint32_t whole = rng_() % 3u;
          if (type.Type != D3D_SVT_FLOAT) value = std::bit_cast<float>(whole);
          if (name == "time_in_sec") value = planted.time;
          if (name == "g_snowing_intensity") value = planted.snow;
          if (name == "g_weather_type") value = std::bit_cast<float>(planted.rain ? 1 : 0);
          if (name == "g_shroud_enabled") value = (planted.shroud ? 1.f : 0.f);
          // (g_untextured past a half: the editor's view of a rigid object without its maps.)
          if (name == "g_dissolve_enable" || name == "g_unlit" || name == "g_untextured") value = 0.f;
          // The *_ms shaders discard where alpha + 0.1 of these samples is less than one: 4, as the textures below have.
          if (name == "g_num_of_samples") value = std::bit_cast<float>(4);
          if (name == "g_screen_size" || name == "g_viewport_dimensions") value = (word % 4 < 2 ? float(SIDE) : 1.f / float(SIDE));
          values[word] = value;
        }
      }
      const D3D11_BUFFER_DESC made_desc = {static_cast<UINT>(values.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
      const D3D11_SUBRESOURCE_DATA init = {values.data(), 0, 0};
      ComPtr<ID3D11Buffer> made;
      device_->CreateBuffer(&made_desc, &init, made.GetAddressOf());
      context_->PSSetConstantBuffers(binding.BindPoint, 1, made.GetAddressOf());
    }
  }

  ID3D11RenderTargetView* Target(UINT slot, DXGI_FORMAT format) {
    auto& [texture, view] = targets_[{slot, format}];
    if (!view) {
      const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
      device_->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
      device_->CreateRenderTargetView(texture.Get(), nullptr, view.GetAddressOf());
    }
    return view.Get();
  }

  std::vector<float> ReadTarget(UINT slot) {
    std::vector<float> values(size_t{TEXELS} * 4);
    const auto& texture = targets_[{slot, DXGI_FORMAT_R32G32B32A32_FLOAT}].first;
    if (!staging_) {
      const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
      device_->CreateTexture2D(&desc, nullptr, staging_.GetAddressOf());
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (!texture) return values;
    context_->CopyResource(staging_.Get(), texture.Get());
    if (SUCCEEDED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      for (UINT row = 0; row < SIDE; ++row) std::memcpy(&values[size_t{row} * SIDE * 4], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), SIDE * 16);
      context_->Unmap(staging_.Get(), 0);
    }
    return values;
  }

  ID3D11Device* device_;
  ID3D11DeviceContext* context_;
  std::mt19937 rng_;
  ComPtr<ID3D11SamplerState> wrap_;
  ComPtr<ID3D11SamplerState> compare_;
  ComPtr<ID3D11RasterizerState> raster_;
  ComPtr<ID3D11DepthStencilState> depth_;
  ComPtr<ID3D11Texture2D> staging_;
  std::map<std::string, ComPtr<ID3DBlob>> vertex_codes_;  // by their source
  std::map<std::pair<uint32_t, uint32_t>, ComPtr<ID3D11ShaderResourceView>> textures_;
  std::map<std::pair<UINT, DXGI_FORMAT>, std::pair<ComPtr<ID3D11Texture2D>, ComPtr<ID3D11RenderTargetView>>> targets_;
};

}  // namespace truth
