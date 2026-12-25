// Divinity: Original Sin EE's replaced passes besides the tone map (bloom, depth of field, vignette, UI, SMAA's edges, the sun
// shadows' filter) on the GPU, Vanilla exact: in Rendering Mode SDR each add-on shader gives the game's own bytes' picture, and
// a deliberately wrong copy of it (its output * 0.99 + 0.004, written by run.ps1) must not. The tone map has its own test
// (test/tw_divinity1).
// Inputs as the game's shader declares them (its reflection, the game's shaders ship it): every 2D texture a 3840 x 2160
// screen buffer, but game data at the game's size (a line's t<slot>=<width>x<height>: SMAA's area / search textures,
// the PCSS cascade atlas; cube and array shadow maps 64 x 64), all of fixed noise (0 - 1 for passes after the tone map,
// 0 - 4 before it), every constant buffer of fixed values 0 - 1 (a third set 0 - 16), samplers by
// name (Point / Wrap / comparison), the interpolants from one vertex shader made from the game's input signature (fixed
// functions of the position; both shaders get the same). The add-on's shader data at b10: Rendering Mode SDR, every row
// at its default.
// Compared: passes after the tone map through saturate (the game's UNORM targets), passes before it as they are
// (R11G11B10F / RGBA16F targets), relative to max(1, |game|). The gate is the shipped bytes, what runs in the game
// (refactoringAllowed set in the game's and ours, as they ship): a gap there is a real one in our shader (godsrays
// 0x940951FA's 0.00262 at 4K was our DXBC's float tap counter and multiply position, R-661). Printed only, a
// diagnostic: both with the flag cleared ("as written", R-649a).
// tests.exe <manifest>: lines "<hash> <pre|post> <game cso> <add-on cso> <mutant cso> [soft] [cut] [camera] [cb<slot>=<file> ...]
// [t<slot>=<width>x<height> ...]"; exit code 0 when every check holds. cut: the game's pass read an 8-bit picture, the add-on's
// reads the same one uncut: the game's bytes get the inputs cut at 1, and on the uncut ones they must differ. camera: in the
// fourth set TEXCOORD1 is the ray to the far plane and TEXCOORD2 the camera of that set's PerView (cb12), as the game draws a
// full-screen pass that finds the place behind a pixel. A line's cb<slot> files (floats, whitespace
// apart, zeros after them) are a fourth input set's constant buffers at those slots: values that reach a pass's branch
// the noise does not.
// Built with DIVINITY2 (test/tw_d2_passes/run.ps1): Divinity: Original Sin 2 DE's passes, its shader data (Rendering Mode
// Off, every row at its default); a "soft" pass (the PCSS sun shadows) at Sun Shadow Softness 2 must change the game's
// shadow (the inputs reach the scaled light size).
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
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
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_tiles.hpp"
#include "src/games/twattila/dxbc.hpp"

namespace divinity {
#ifdef DIVINITY2
#include "src/games/divinity2originalsindefinitive/shared.h"
#else
#include "src/games/divinityoriginalsinenhanced/shared.h"
#endif
}  // namespace divinity

using Microsoft::WRL::ComPtr;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

using tw_test::SCREEN_HEIGHT;
using tw_test::SCREEN_WIDTH;
constexpr UINT SHADOW_MAP_SIZE = 64;
constexpr float TOLERANCE = 1e-5f;
constexpr UINT INJECTION_SLOT = 10;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Fixed noise: the same numbers every run.
static float Noise(uint32_t* state) {
  *state = *state * 1664525u + 1013904223u;
  return static_cast<float>(*state >> 8) / 16777216.f;
}

#ifdef DIVINITY2
// Rendering Mode Off (the game's own), every row at its default (addon.cpp).
static divinity::ShaderInjectData VanillaInjection() {
  return {.peak_white_nits = 1000.f, .diffuse_white_nits = 203.f, .graphics_white_nits = 203.f, .bloom = 1.f, .tonemap_type = 0.f,
          .sun_shadow_softness = 1.f};
}

#else
// Rendering Mode SDR, every row at its default (addon.cpp).
static divinity::ShaderInjectData VanillaInjection() {
  return {
      .peak_white_nits = 1000.f, .diffuse_white_nits = 203.f, .graphics_white_nits = 203.f, .swap_chain_encoding = 1.f,
      .rendering_mode = RENDERING_MODE_SDR, .gamma_correction = 1.f, .hue_clip = 0.9f, .highlight_saturation_shift = 0.5f,
      .bloom = 1.f, .vignette = 1.f, .depth_of_field = 1.f, .sun_shadow_softness = 1.f,
  };
}
#endif

// "soft" passes: twice the sun's light size.
static divinity::ShaderInjectData ChangedInjection() {
  auto changed = VanillaInjection();
  changed.sun_shadow_softness = 2.f;
  return changed;
}

// A game-data texture's own size by slot (the manifest's t<slot>=<width>x<height>).
using TextureSizes = std::map<UINT, std::pair<UINT, UINT>>;

// What a manifest line says about its pass's inputs.
struct Line {
  std::map<UINT, std::vector<float>> fixed;  // the fourth set's constant buffers by slot
  TextureSizes sizes;
  bool soft = false;
  bool cut = false;
  bool camera = false;
};

// What one pass reads, made from the game's shader's reflection.
struct Inputs {
  ComPtr<ID3D11VertexShader> vertex_shader;
  std::vector<std::pair<UINT, ComPtr<ID3D11ShaderResourceView>>> textures;
  std::vector<std::pair<UINT, ComPtr<ID3D11SamplerState>>> samplers;
  std::vector<std::pair<UINT, ComPtr<ID3D11Buffer>>> constants;
  std::string skipped;  // a binding this harness cannot make
};

static ComPtr<ID3D11Buffer> MakeConstants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = (bytes + 15u) & ~15u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), data, bytes);
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

// `fixed`: the line's own constant buffers (else noise in every one). `limit`: no texel above it.
static Inputs MakeInputs(const std::vector<char>& game_code, const Line& line, float range, float limit, float constant_scale, uint32_t seed,
                         bool fixed) {
  Inputs inputs;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(game_code.data(), game_code.size(), IID_PPV_ARGS(&reflection)))) {
    inputs.skipped = "no reflection in the game's shader";
    return inputs;
  }
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);

  // The vertex shader: the game's input signature in its order, each a fixed function of the position.
  std::string outputs = "float4 position : SV_Position;\n";
  std::string writes;
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> parameters(shader_desc.InputParameters);
  for (UINT index = 0; index < shader_desc.InputParameters; ++index) reflection->GetInputParameterDesc(index, &parameters[index]);
  std::ranges::sort(parameters, [](const auto& a, const auto& b) {
    return (a.Register != b.Register) ? (a.Register < b.Register) : (std::countr_zero(a.Mask) < std::countr_zero(b.Mask));
  });
  int member = 0;
  for (const auto& parameter : parameters) {
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const int components = std::popcount(static_cast<unsigned>(parameter.Mask));
    const bool integer = parameter.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32;
    const std::string type = std::format("{}{}", (integer ? "nointerpolation uint" : "float"), (components > 1 ? std::to_string(components) : ""));
    outputs += std::format("{} v{} : {}{};\n", type, member, parameter.SemanticName, parameter.SemanticIndex);
    const std::string swizzle = std::string("xyzw").substr(0, components);
    if (fixed && line.camera && parameter.SemanticIndex != 0) {
      // global_View's rows are the camera's axes, global_ViewPos its place, global_ViewInfo.x its far plane.
      const auto& view = line.fixed.at(12);
      std::array<std::string, 3> axes;
      for (size_t axis = 0; axis < 3; ++axis) axes[axis] = std::format("float3({}, {}, {})", view[axis * 4], view[axis * 4 + 1], view[axis * 4 + 2]);
      if (parameter.SemanticIndex == 1) {
        writes += std::format("o.v{} = {} * ({} * ((uv.x * 2.0 - 1.0) / {}) + {} * ((1.0 - uv.y * 2.0) / {}) + {});\n", member, view[13 * 4], axes[0],
                              view[4 * 4], axes[1], view[5 * 4 + 1], axes[2]);
      } else {
        writes += std::format("o.v{} = float3({}, {}, {});\n", member, view[12 * 4], view[12 * 4 + 1], view[12 * 4 + 2]);
      }
      ++member;
      continue;
    }
    writes += std::format("o.v{} = ({})(float4(uv.x, uv.y, 1.0 - uv.x, uv.y * 0.5 + 0.25) * {:.3f} + {:.3f}).{};\n", member, type.substr(integer ? 16 : 0),
                          1.f + 0.37f * member, 0.05f * member, swizzle);
    ++member;
  }
  const std::string source = "struct Out {\n" + outputs + "};\nOut main(uint id : SV_VertexID) {\n  float2 uv = float2((id << 1) & 2, id & 2);\n"
                             "  Out o;\n  o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n" + writes + "  return o;\n}\n";
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, &errors))) {
    inputs.skipped = "vertex shader: " + std::string(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return inputs;
  }
  device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &inputs.vertex_shader);

  uint32_t state = seed;
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    switch (bind.Type) {
      case D3D_SIT_TEXTURE: {
        // 2D, cube (a point light's shadow) and 2D arrays (4 slices): each face or slice its own noise.
        const bool cube = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
        const bool array = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
        if (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D && !cube && !array) {
          inputs.skipped = std::format("texture {} (t{}) of dimension {}", name, bind.BindPoint, static_cast<int>(bind.Dimension));
          return inputs;
        }
        const UINT slices = cube ? 6u : (array ? 4u : 1u);
        auto [width, height] = (cube || array) ? std::pair{SHADOW_MAP_SIZE, SHADOW_MAP_SIZE} : std::pair{SCREEN_WIDTH, SCREEN_HEIGHT};
        if (const auto size = line.sizes.find(bind.BindPoint); size != line.sizes.end()) std::tie(width, height) = size->second;
        std::vector<float> texels(size_t{width} * height * 4 * slices);
        for (float& texel : texels) texel = std::min(Noise(&state) * range, limit);
        std::vector<D3D11_SUBRESOURCE_DATA> init(slices);
        for (UINT slice = 0; slice < slices; ++slice) {
          init[slice] = {&texels[size_t{slice} * width * height * 4], static_cast<UINT>(width * 4 * sizeof(float)), 0};
        }
        const D3D11_TEXTURE2D_DESC desc = {width, height, 1, slices, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_SHADER_RESOURCE, 0, (cube ? static_cast<UINT>(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u)};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        device->CreateTexture2D(&desc, init.data(), &texture);
        D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT};
        if (cube) {
          view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
          view_desc.TextureCube = {.MostDetailedMip = 0, .MipLevels = 1};
        } else if (array) {
          view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
          view_desc.Texture2DArray = {.MostDetailedMip = 0, .MipLevels = 1, .FirstArraySlice = 0, .ArraySize = slices};
        } else {
          view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
          view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
        }
        device->CreateShaderResourceView(texture.Get(), &view_desc, &view);
        inputs.textures.emplace_back(bind.BindPoint, view);
        break;
      }
      case D3D_SIT_SAMPLER: {
        // cut: between two texels the cut before and after the filter differ; the game's pass reads at their centres.
        const bool point = line.cut || name.find("Point") != std::string::npos;
        const bool wrap = name.find("Wrap") != std::string::npos;
        const bool comparison = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
        const auto address = wrap ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        D3D11_FILTER filter = point ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        if (comparison) filter = point ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR;
        const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = address, .AddressV = address, .AddressW = address,
                                         .ComparisonFunc = (comparison ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_NEVER),
                                         .MaxLOD = D3D11_FLOAT32_MAX};
        ComPtr<ID3D11SamplerState> sampler;
        device->CreateSamplerState(&desc, &sampler);
        inputs.samplers.emplace_back(bind.BindPoint, sampler);
        break;
      }
      case D3D_SIT_CBUFFER: {
        D3D11_SHADER_BUFFER_DESC buffer_desc = {};
        reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
        std::vector<float> values(buffer_desc.Size / 4);
        for (float& value : values) value = Noise(&state) * constant_scale;
        if (fixed && line.fixed.contains(bind.BindPoint)) {
          const auto& file_values = line.fixed.at(bind.BindPoint);
          std::ranges::fill(values, 0.f);
          std::copy_n(file_values.begin(), std::min(file_values.size(), values.size()), values.begin());
        }
        inputs.constants.emplace_back(bind.BindPoint, MakeConstants(values.data(), buffer_desc.Size));
        break;
      }
      default:
        inputs.skipped = std::format("binding {} of type {}", name, static_cast<int>(bind.Type));
        return inputs;
    }
  }
  return inputs;
}

static std::vector<std::array<float, 4>> Draw(const std::vector<char>& code, const Inputs& inputs, ID3D11Buffer* injection) {
  ComPtr<ID3D11PixelShader> pixel_shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) return {};
  const D3D11_TEXTURE2D_DESC target_desc = {SCREEN_WIDTH, SCREEN_HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                            D3D11_BIND_RENDER_TARGET, 0, 0};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateTexture2D(&target_desc, nullptr, &target);
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  context->ClearState();
  const FLOAT clear[4] = {};
  context->ClearRenderTargetView(target_view.Get(), clear);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 1};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(inputs.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  for (const auto& [slot, view] : inputs.textures) context->PSSetShaderResources(slot, 1, view.GetAddressOf());
  for (const auto& [slot, sampler] : inputs.samplers) context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
  for (const auto& [slot, buffer] : inputs.constants) context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  context->PSSetConstantBuffers(INJECTION_SLOT, 1, &injection);
  context->Draw(3, 0);
  const D3D11_TEXTURE2D_DESC staging_desc = {SCREEN_WIDTH, SCREEN_HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_STAGING, 0,
                                             D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<std::array<float, 4>> texels(size_t{SCREEN_WIDTH} * SCREEN_HEIGHT);
  for (UINT row = 0; row < SCREEN_HEIGHT; ++row) {
    std::memcpy(&texels[size_t{row} * SCREEN_WIDTH], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch),
                SCREEN_WIDTH * sizeof(texels[0]));
  }
  context->Unmap(staging.Get(), 0);
  // D3D11 destroys released resources only at a flush: without one each draw's 4K target, staging copy and inputs
  // stayed alive, and a whole manifest's run ended in a fail-fast (0xC0000409) at five draws a set.
  context->ClearState();
  context->Flush();
  return texels;
}

// The largest difference (relative to max(1, |game|)); through saturate for a pass after the tone map. A NaN on one
// side only counts as infinite.
static float Difference(const std::vector<std::array<float, 4>>& game, const std::vector<std::array<float, 4>>& ours, bool post) {
  if (game.size() != ours.size() || game.empty()) return INFINITY;
  float worst = 0.f;
  for (size_t index = 0; index < game.size(); ++index) {
    for (int channel = 0; channel < 4; ++channel) {
      float a = game[index][channel];
      float b = ours[index][channel];
      if (std::isnan(a) || std::isnan(b)) {
        if (std::isnan(a) != std::isnan(b)) return INFINITY;
        continue;
      }
      if (post) {
        a = std::clamp(a, 0.f, 1.f);
        b = std::clamp(b, 0.f, 1.f);
      }
      worst = std::max(worst, std::abs(a - b) / std::max(1.f, std::abs(a)));
    }
  }
  return worst;
}

int main(int argc, char** argv) {
  if (argc < 2 || FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("FAIL: usage or no device\n");
    return 1;
  }
  const auto vanilla = VanillaInjection();
  const ComPtr<ID3D11Buffer> injection = MakeConstants(&vanilla, sizeof(vanilla));
  const auto changed = ChangedInjection();
  const ComPtr<ID3D11Buffer> changed_injection = MakeConstants(&changed, sizeof(changed));
  // `code` with dcl_globalFlags' refactoringAllowed (D3D10_SB_GLOBAL_FLAG_REFACTORING_ALLOWED, bit 11) cleared, its
  // checksum again: a diagnostic only (the gate is the shipped bytes, what runs in the game).
  const auto as_written = [](const std::vector<char>& code) {
    const std::span bytes(reinterpret_cast<const uint8_t*>(code.data()), code.size());
    auto program = twattila::dxbc::Read(bytes);
    if (program.tokens.size() < 3 || (program.tokens[2] & 0x7FF) != twattila::dxbc::OP_DCL_GLOBAL_FLAGS) return code;
    program.tokens[2] &= ~(uint32_t{1} << 11);
    const auto written = twattila::dxbc::Write(bytes, program);
    return std::vector<char>(written.begin(), written.end());
  };
  std::ifstream manifest(argv[1]);
  int passes = 0;
  for (std::string text; std::getline(manifest, text);) {
    std::istringstream fields(text);
    std::string hash, stage, game_path, addon_path, mutant_path;
    if (!(fields >> hash >> stage >> game_path >> addon_path >> mutant_path)) continue;
    Line line;
    for (std::string token; fields >> token;) {
      if (const size_t equals = token.find('='); token.starts_with("cb") && equals != std::string::npos) {
        std::ifstream values_file(token.substr(equals + 1));
        auto& values = line.fixed[static_cast<UINT>(std::stoul(token.substr(2, equals - 2)))];
        for (float value = 0.f; values_file >> value;) values.push_back(value);
        CHECK(!values.empty());
      } else if (const size_t by = token.find('x', equals); token.starts_with("t") && equals != std::string::npos && by != std::string::npos) {
        line.sizes[static_cast<UINT>(std::stoul(token.substr(1, equals - 1)))] = {static_cast<UINT>(std::stoul(token.substr(equals + 1, by - equals - 1))),
                                                                              static_cast<UINT>(std::stoul(token.substr(by + 1)))};
      } else {
        line.soft |= token == "soft";
        line.cut |= token == "cut";
        line.camera |= token == "camera";
      }
    }
    const bool post = stage == "post";
    const auto game_code = ReadFile(game_path);
    const auto addon_code = ReadFile(addon_path);
    const auto mutant_code = ReadFile(mutant_path);
    CHECK(!game_code.empty() && !addon_code.empty() && !mutant_code.empty());
    const auto game_as_written = as_written(game_code);
    const auto addon_as_written = as_written(addon_code);
    float worst = 0.f;
    float as_written_worst = 0.f;  // printed only: both programs with refactoringAllowed cleared
    float mutant_worst = 0.f;  // caught when any input set shows it (saturate hides it where a set's output is past 1)
    float cut_change = 0.f;    // a cut pass: the game's bytes on the uncut inputs against the cut ones
    float soft_change = 0.f;   // a soft pass at Sun Shadow Softness 2 against the game's shadow
    bool flat = true;  // the game's output one value everywhere: these inputs reach one branch only
    std::string skipped;
    // Three noise sets: other values everywhere, the third with constants 0 - 16 (other branches of a pass's tests); a
    // fourth with the line's own constant buffers.
    struct InputSet {
      uint32_t seed;
      float constant_scale;
      bool fixed;
    };
    std::vector<InputSet> sets = {{0x1234567u, 1.f, false}, {0x89ABCDEu, 1.f, false}, {0x2468ACEu, 16.f, false}};
    if (!line.fixed.empty()) sets.push_back({0x13579BDu, 1.f, true});
    for (const auto& set : sets) {
      const auto make_inputs = [&](float limit) {
        return MakeInputs(game_code, line, (post ? 1.f : 4.f), limit, set.constant_scale,
                          set.seed ^ static_cast<uint32_t>(std::hash<std::string>{}(hash)), set.fixed);
      };
      const Inputs inputs = make_inputs(INFINITY);
      if (!inputs.skipped.empty()) {
        skipped = inputs.skipped;
        break;
      }
      const Inputs game_inputs = (line.cut ? make_inputs(1.f) : inputs);
      const auto game = Draw(game_code, game_inputs, injection.Get());
      for (const auto& texel : game) {
        if (!game.empty() && texel != game[0]) flat = false;
      }
      worst = std::max(worst, Difference(game, Draw(addon_code, inputs, injection.Get()), post));
      as_written_worst = std::max(as_written_worst, Difference(Draw(game_as_written, game_inputs, injection.Get()),
                                                               Draw(addon_as_written, inputs, injection.Get()), post));
      mutant_worst = std::max(mutant_worst, Difference(game, Draw(mutant_code, inputs, injection.Get()), post));
      if (line.cut) cut_change = std::max(cut_change, Difference(game, Draw(game_code, inputs, injection.Get()), post));
      if (line.soft) soft_change = std::max(soft_change, Difference(game, Draw(addon_code, inputs, changed_injection.Get()), post));
    }
    if (!skipped.empty()) {
      std::printf("0x%s: NOT CHECKED (%s)\n", hash.c_str(), skipped.c_str());
      CHECK(skipped.empty());
      continue;
    }
    std::printf("0x%s (%s): add-on against the game's bytes %.3g (as written %.3g, printed only), the wrong copy "
                "%.3g%s", hash.c_str(), stage.c_str(), worst, as_written_worst, mutant_worst,
                (flat ? " (the game's output one value: one branch only)" : ""));
    if (line.cut) std::printf("; the game's bytes on the uncut picture %.3g", cut_change);
    if (line.soft) std::printf("; Sun Shadow Softness 2 against the game's shadow %.3g", soft_change);
    std::printf("\n");
    CHECK(worst <= TOLERANCE);
    CHECK(mutant_worst > TOLERANCE);
    CHECK(!line.cut || cut_change > TOLERANCE);
    CHECK(!line.soft || soft_change > TOLERANCE);
    ++passes;
  }
#ifdef DIVINITY2
  constexpr const char* NAME = "tw_d2_passes";
#else
  constexpr const char* NAME = "tw_d1_post";
#endif
  if (failures == 0) {
    std::printf("%s: %d passes Vanilla exact, every wrong copy caught\n", NAME, passes);
  } else {
    std::printf("%s: %d passes run, %d checks failed\n", NAME, passes, failures);
  }
  return failures == 0 ? 0 : 1;
}
