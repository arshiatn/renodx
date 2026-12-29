// The interface's 0..1 limit (twattila/ui_limit.hpp): every shader of the nine Total War games' UI_LIMIT_SHADERS on the graphics card.
// tests.exe <folder with each game's addon.cpp> <shaders.tsv> <folder of the games' shader dumps> (run.ps1).
// 1. Each addon.cpp's list is shaders.tsv's, and is installed and uninstalled once.
// 2. Through the add-on's create callback: every listed shader comes back with the saturate bit on each write of o0 and nothing else
//    changed (Microsoft's disassembly, line by line), also behind another patch (its own hash no longer the game's: view_share.hpp
//    OriginalHash); every 20th other pixel shader of the game comes back as it was. Patch refuses a write it doesn't know, a vertex
//    shader and bytes cut short.
// 3. Drawn 64 x 64 (64 tiles, each its own vertex values) with the same textures, constants and vertex values, without a blend and with
//    the interface's: the game's bytes into R8G8B8A8_UNORM as the game does, ours into R16G16B16A16_FLOAT as the add-on does. Both
//    against the exact numbers of the game's draw (Expected: its colours as R32G32B32A32_FLOAT, limited and blended by Direct3D 11's
//    rules), each within its own format's rounding (OURS_*, GAME_*; written before the first run with them), no not-a-number in ours.
//    Not the two pictures against each other: the card blends an 8-bit target at 8 bits, up to 1.4 steps off the exact number.
//    Numbers: those that shipped layouts hold (PARAMETERS), then random ones from -2 to 4 (whatever a mod's layout may hold).
//    A sum or a premultiplied draw can pass 1 behind the shader's limit (our target keeps it; no shader can limit that): ours limited to
//    0..1 first.
//    CONTROL: the game's bytes into the 16-bit target must be more than one 8-bit step off for every shader, else the draws don't reach
//    the fault.
// 4. Warhammer's own target is R11G11B10_FLOAT: no upper limit, only its screen stopped at 1. Each of its listed shaders, at full vertex
//    alpha and with a shipped layout's numbers, must stand nearer to that screen with the limit than without. Its text outline must
//    not ("out" in shaders.tsv: not in its list): at strength 2 its alpha passes 1 under a letter's soft edge, which the limit would change.
#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// run.ps1's planted fault is another copy of the header.
#if !defined(UI_LIMIT_HEADER)
#define UI_LIMIT_HEADER "src/games/twattila/ui_limit.hpp"
#endif
#include UI_LIMIT_HEADER
#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace ui_limit = twattila::ui_limit;
namespace view_share = twattila::view_share;

extern "C" __declspec(dllexport) const char* const NAME = "Interface limit test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
// ReShade's module is the one with these (reshade.hpp get_reshade_module_handle).
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

static constexpr UINT TARGET_SIZE = 64, TILES = 8, REGISTERS = 32;
static constexpr float STEP = 1.f / 255.f;
// The bars (Direct3D 11's functional spec). Ours: a half has steps of 1/2048 below 1, and a conversion to it goes toward zero (3.2.2): one
// step, and a tenth for the last bits of two programs; with a blend at most 4.5: the colour and what lies below it (together one,
// by their weights), the alpha (one, x their distance), the two products (1.5), their sum (one).
static constexpr float OURS_PLAIN = 1.1f / 2048.f;
static constexpr float OURS_BLENDED = 4.5f / 2048.f;
// The game's: 0.6 of a step for a conversion (3.2.3.6); a blend needs no more than the target's own precision (17.5): the colour's,
// the alpha's and the result's conversion and the two products' rounding (0.5 each).
static constexpr float GAME_PLAIN = 0.6f * STEP;
static constexpr float GAME_BLENDED = 2.8f * STEP;
static constexpr float NOT_DRAWN = -12345.f;  // in the R32G32B32A32_FLOAT target
using Float4 = std::array<float, 4>;
using Bytes = std::vector<uint8_t>;
using Picture = std::vector<float>;  // TARGET_SIZE x TARGET_SIZE x 4

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

static void Fail(const std::string& what) {
  ++failures;
  if (failures <= 60) std::printf("FAIL: %s\n", what.c_str());
}

static Bytes Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

struct Row {
  std::string game;
  uint32_t hash = 0;
  std::string kind;
  int clip = -1;  // the input register with the clip rectangle (left, bottom, right, top); the next holds the pixel's place, the one before the layout's numbers
  bool out = false;  // not in its game's list (4.)
};

// The layout's numbers that take a kind of shader out of 0..1 (shipped layouts of the games).
static const std::map<std::string, std::vector<Float4>> PARAMETERS = {
    {"grey", {{1.f, 1.5f, 0.f, 0.f}, {1.f, 10.f, 0.f, 0.f}}},
    {"sepia", {{1.f, 0.f, 0.f, 0.f}}},
    {"outline", {{1.f, 1.f, 1.f, 2.f}, {0.f, 0.f, 0.f, 2.f}}},
    {"shadow", {{1.f, 1.f, 3.f, 1.f}}},
    {"globe", {{1.f, 2.f, 0.8f, 0.f}}},
    {"smoke", {{1.f, 4.f, 4.f, 2.f}}},
    {"overlay", {{3.f, 0.f, 0.f, 0.f}}},
};

static std::string Disassembly(std::span<const uint8_t> code) {
  ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, &text))) return {};
  return {static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()};
}

static Bytes Compile(const std::string& source, const char* target) {
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n%s\n", source.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return {};
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

// `code` as the game creates it, through the add-on's create callbacks: what the driver gets (empty: unchanged).
static std::span<const uint8_t> Create(mock::Device* game_device, std::span<const uint8_t> code) {
  reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
  const bool modified = renodx::utils::pipeline::OnCreatePipeline(game_device, {}, 1, &subobject);
  if (modified != (desc.code != code.data())) Fail("a create callback says something else than it did");
  if (!modified) return {};
  return {static_cast<const uint8_t*>(desc.code), desc.code_size};
}

// Every write of o0 with the saturate bit, and no other line changed.
static void CheckText(const std::string& name, std::span<const uint8_t> game, std::span<const uint8_t> ours) {
  std::istringstream before(Disassembly(game)), after(Disassembly(ours));
  std::string old_line, new_line;
  int writes = 0;
  const std::regex write(R"(^(\s*)([a-z0-9]+?)(_sat)?( o0\..*)$)");
  while (std::getline(before, old_line)) {
    if (!std::getline(after, new_line)) return Fail(name + ": ours is shorter");
    std::smatch parts;
    const bool declared = old_line.find("dcl_") != std::string::npos;
    if (!declared && std::regex_match(old_line, parts, write)) {
      ++writes;
      old_line = parts[1].str() + parts[2].str() + "_sat" + parts[4].str();
    }
    if (old_line != new_line) Fail(name + ": \"" + new_line + "\" instead of \"" + old_line + "\"");
  }
  if (std::getline(after, new_line)) Fail(name + ": ours is longer");
  if (writes == 0) Fail(name + ": no write of o0");
}

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> view;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

static Target MakeTarget(DXGI_FORMAT format) {
  Target target = {.format = format};
  D3D11_TEXTURE2D_DESC desc = {.Width = TARGET_SIZE, .Height = TARGET_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {1, 0},
                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  device->CreateTexture2D(&desc, nullptr, &target.texture);
  device->CreateRenderTargetView(target.texture.Get(), nullptr, &target.view);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  device->CreateTexture2D(&desc, nullptr, &target.staging);
  return target;
}

static float Half(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  const float mantissa = static_cast<float>(half & 1023);
  const float sign = (half & 0x8000) != 0 ? -1.f : 1.f;
  if (exponent == 0) return sign * std::ldexp(mantissa, -24);
  if (exponent == 31) return mantissa != 0.f ? std::nanf("") : sign * INFINITY;
  return sign * std::ldexp(mantissa + 1024.f, exponent - 25);
}

static Picture ReadBack(const Target& target) {
  context->CopyResource(target.staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(target.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  Picture picture(size_t{TARGET_SIZE} * TARGET_SIZE * 4);
  for (UINT y = 0; y < TARGET_SIZE; ++y) {
    const auto* line = static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch;
    for (UINT x = 0; x < TARGET_SIZE; ++x) {
      float* pixel = &picture[(size_t{y} * TARGET_SIZE + x) * 4];
      if (target.format == DXGI_FORMAT_R8G8B8A8_UNORM) {
        for (int channel = 0; channel < 4; ++channel) pixel[channel] = static_cast<float>(line[x * 4 + channel]) / 255.f;
      } else if (target.format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
        std::memcpy(pixel, line + x * 16, 16);
      } else if (target.format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        for (int channel = 0; channel < 4; ++channel) {
          uint16_t half = 0;
          std::memcpy(&half, line + x * 8 + channel * 2, 2);
          pixel[channel] = Half(half);
        }
      } else {  // R11G11B10_FLOAT: 5 bits of exponent, 6 or 5 of mantissa, no sign: a half's upper bits
        uint32_t packed = 0;
        std::memcpy(&packed, line + x * 4, 4);
        pixel[0] = Half(static_cast<uint16_t>((packed & 0x7FF) << 4));
        pixel[1] = Half(static_cast<uint16_t>(((packed >> 11) & 0x7FF) << 4));
        pixel[2] = Half(static_cast<uint16_t>(((packed >> 22) & 0x3FF) << 5));
        pixel[3] = 0.f;
      }
    }
  }
  context->Unmap(target.staging.Get(), 0);
  return picture;
}

// As an 8-bit target takes a value: not a number is 0.
static float Limit(float value) {
  return (value > 0.f ? std::min(value, 1.f) : 0.f);
}

// How a draw meets what lies below it. The alpha's factors: ONE and the colour's destination factor.
struct Blending {
  ComPtr<ID3D11BlendState> state;  // null: no blend
  D3D11_BLEND source = D3D11_BLEND_ONE;
  D3D11_BLEND destination = D3D11_BLEND_ZERO;
};

// What an 8-bit target makes of `colours` (the shader's, as R32G32B32A32_FLOAT) over `below`, before its rounding: each value limited to
// 0..1 before the blend and the result again (Direct3D 11's functional spec, 17.5).
static Picture Expected(const Picture& colours, const Picture& below, const Blending& blending) {
  Picture expected = below;
  for (size_t at = 0; at < colours.size(); at += 4) {
    if (colours[at] == NOT_DRAWN) continue;
    const float alpha = Limit(colours[at + 3]);
    float kept = 0.f;
    if (blending.destination == D3D11_BLEND_ONE) {
      kept = 1.f;
    } else if (blending.destination == D3D11_BLEND_INV_SRC_ALPHA) {
      kept = 1.f - alpha;
    }
    for (size_t channel = 0; channel < 4; ++channel) {
      const float weight = (blending.source == D3D11_BLEND_SRC_ALPHA && channel < 3 ? alpha : 1.f);
      expected[at + channel] = Limit((Limit(colours[at + channel]) * weight) + (below[at + channel] * kept));
    }
  }
  return expected;
}

// Values of `picture` further than `bar` from the expected ones, a not-a-number counted as one; `limited`: limited to 0..1 first.
static size_t Apart(const Picture& expected, const Picture& picture, bool limited, float bar, float* largest) {
  size_t apart = 0;
  for (size_t at = 0; at < expected.size(); ++at) {
    const float difference = std::fabs(expected[at] - (limited ? Limit(picture[at]) : picture[at]));
    if (std::isfinite(difference)) *largest = std::max(*largest, difference);
    if (!(difference <= bar)) ++apart;
  }
  return apart;
}

// The vertex shader for a pixel shader's inputs: each register's value from a buffer, by vertex.
static ComPtr<ID3D11VertexShader> VertexShader(ID3D11ShaderReflection* pixel, const std::string& name) {
  static std::map<std::string, ComPtr<ID3D11VertexShader>> made;
  D3D11_SHADER_DESC desc = {};
  pixel->GetDesc(&desc);
  std::string fields, writes;
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> inputs(desc.InputParameters);
  for (UINT index = 0; index < desc.InputParameters; ++index) pixel->GetInputParameterDesc(index, &inputs[index]);
  std::erase_if(inputs, [](const auto& input) { return input.SystemValueType == D3D_NAME_IS_FRONT_FACE; });  // the rasterizer's own
  for (size_t index = 0; index < inputs.size(); ++index) {
    const auto& input = inputs[index];
    std::string components;
    for (int component = 0; component < 4; ++component) {
      if ((input.Mask >> component) & 1) components += "xyzw"[component];
    }
    // A whole number isn't interpolated, and the compiler keeps a register to one kind: what shares it with one isn't either.
    const bool flat = std::ranges::any_of(inputs, [&input](const auto& other) { return other.Register == input.Register && other.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32; });
    const char* type = (input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32 ? "float" : "uint");
    fields += std::format("  {}{}{} e{} : {}{};\n", flat ? "nointerpolation " : "", type, components.size(), index, input.SemanticName, input.SemanticIndex);
    writes += std::format("  o.e{} = values[id * {} + {}].{};\n", index, REGISTERS, input.Register, components);
  }
  const std::string source = "Buffer<float4> values : register(t0);\nstruct Out {\n" + fields + "};\nOut main(uint id : SV_VertexID) {\n  Out o;\n" + writes + "  return o;\n}\n";
  auto& shader = made[source];
  if (shader) return shader;
  const Bytes code = Compile(source, "vs_5_0");
  ComPtr<ID3D11ShaderReflection> vertex;
  if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&vertex)))) {
    Fail(name + ": no vertex shader");
    return {};
  }
  // The rasterizer joins the two by register: the same places or the draw means nothing.
  for (size_t index = 0; index < inputs.size(); ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC output = {};
    vertex->GetOutputParameterDesc(static_cast<UINT>(index), &output);
    if (output.Register != inputs[index].Register || output.Mask != inputs[index].Mask) Fail(name + ": the vertex shader's register is not the pixel shader's");
  }
  device->CreateVertexShader(code.data(), code.size(), nullptr, &shader);
  return shader;
}

static ComPtr<ID3D11ShaderResourceView> RandomTexture(D3D_SRV_DIMENSION dimension, std::mt19937* rng) {
  const bool cube = dimension == D3D_SRV_DIMENSION_TEXTURECUBE || dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
  const bool several = dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY || dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
  const bool volume = dimension == D3D_SRV_DIMENSION_TEXTURE3D;
  if (!cube && !several && !volume && dimension != D3D_SRV_DIMENSION_TEXTURE2D) return {};
  const UINT side = (cube || volume ? 16 : 64);
  const UINT layers = (volume ? 16 : (cube ? 6 : 1) * (several ? 2 : 1));
  std::vector<uint32_t> texels(size_t{side} * side * layers);
  // Blocks of 4 x 4 texels, a third of the channels black and a third white, so that a sample keeps the extremes.
  for (UINT layer = 0; layer < layers; ++layer) {
    for (UINT y = 0; y < side; y += 4) {
      for (UINT x = 0; x < side; x += 4) {
        uint32_t colour = 0;
        for (int channel = 0; channel < 4; ++channel) {
          const uint32_t pick = (*rng)();
          colour |= (pick % 3 == 0 ? 0u : pick % 3 == 1 ? 255u : (pick >> 8) & 255u) << (8 * channel);
        }
        for (UINT row = 0; row < 4; ++row) std::fill_n(texels.begin() + (size_t{layer} * side + y + row) * side + x, 4, colour);
      }
    }
  }
  ComPtr<ID3D11ShaderResourceView> view;
  if (volume) {
    const D3D11_TEXTURE3D_DESC desc = {.Width = side, .Height = side, .Depth = layers, .MipLevels = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = side * 4, .SysMemSlicePitch = side * side * 4};
    ComPtr<ID3D11Texture3D> texture;
    device->CreateTexture3D(&desc, &data, &texture);
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = layers, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = (cube ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
  std::array<D3D11_SUBRESOURCE_DATA, 12> data = {};
  for (UINT layer = 0; layer < layers; ++layer) data[layer] = {.pSysMem = &texels[size_t{layer} * side * side], .SysMemPitch = side * 4};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, data.data(), &texture);
  const CD3D11_SHADER_RESOURCE_VIEW_DESC view_desc(texture.Get(), dimension);
  device->CreateShaderResourceView(texture.Get(), &view_desc, &view);
  return view;
}

// A constant buffer as the game may fill it, by its constants' names; the others 0 or (`fill`) random, 0..1.
static ComPtr<ID3D11Buffer> Constants(ID3D11ShaderReflectionConstantBuffer* reflected, bool fill, std::mt19937* rng) {
  D3D11_SHADER_BUFFER_DESC desc = {};
  reflected->GetDesc(&desc);
  std::vector<uint32_t> data((desc.Size + 15) / 16 * 4, 0u);
  const auto random = [rng] { return std::uniform_real_distribution<float>(0.f, 1.f)(*rng); };
  for (UINT index = 0; index < desc.Variables; ++index) {
    auto* variable = reflected->GetVariableByIndex(index);
    D3D11_SHADER_VARIABLE_DESC place = {};
    variable->GetDesc(&place);
    D3D11_SHADER_TYPE_DESC type = {};
    variable->GetType()->GetDesc(&type);
    std::string name = place.Name;
    std::ranges::transform(name, name.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    const auto has = [&name](std::string_view word) { return name.find(word) != std::string::npos; };
    for (UINT at = place.StartOffset / 4; at < (place.StartOffset + place.Size) / 4; ++at) {
      const UINT component = at - place.StartOffset / 4;
      if (type.Type != D3D_SVT_FLOAT) {
        // The probes' light would be this test's textures, 0..1: the ambient cube's instead.
        data[at] = (fill && !has("spherical_harmonics") ? (*rng)() & 1u : 0u);
        continue;
      }
      float value = (fill ? random() : 0.f);
      if (has("clip_rect")) value = (component < 2 ? -9.f : 9.f);  // left, bottom, right, top: nothing is cut
      else if (has("inv_gamma")) value = 1.f / 2.2f;
      else if (has("gamma")) value = 2.2f;
      else if (has("brightness")) value = 1.f;
      else if (has("sun_colour")) value = 1.f + random() * 3.f;  // light, not a colour of 0..1
      else if (has("ambient_cube")) value = random() * 8.f;
      else if (has("fog_lerp") || has("fudge")) value = 1.f;  // the fog's and the ambient light's strength
      else if (has("force_fog")) value = static_cast<float>(component) * 0.5f;  // full fog from half a metre on
      else if (has("global_alpha")) value = 0.f;  // a texture layer that is not used: else the eight together drop every pixel
      else if (has("time")) value = random() * 60.f;
      else if (has("texture_dimensions") && component >= 2) value = 1.f / static_cast<float>(TARGET_SIZE);  // a texel: the step to a letter's neighbours
      else if (has("dimension") || has("resolution") || has("viewport") || has("screen_size")) value = static_cast<float>(TARGET_SIZE);
      else if (has("enabled") || has("switch")) value = (fill && random() < 0.5f ? 1.f : 0.f);
      std::memcpy(&data[at], &value, 4);
    }
  }
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = static_cast<UINT>(data.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&buffer_desc, &init, &buffer);
  return buffer;
}

struct Scene {
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11ShaderResourceView> values;
  std::map<UINT, ComPtr<ID3D11ShaderResourceView>> textures;
  std::map<UINT, ComPtr<ID3D11Buffer>> constants;
};

// What a shader draws with: `numbers` in the layout's register, or (null) random ones; `shown`: at full vertex alpha.
static Scene MakeScene(const Row& row, const std::string& name, ID3D11ShaderReflection* pixel, const Float4* numbers, bool fill, bool shown, uint32_t seed) {
  std::mt19937 rng(seed);
  const auto random = [&rng](float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); };
  Scene scene = {.vertex_shader = VertexShader(pixel, name)};
  D3D11_SHADER_DESC desc = {};
  pixel->GetDesc(&desc);
  // Two triangles a tile; a corner's values are its own, so they run across the tile.
  constexpr std::array<std::array<int, 2>, 6> CORNERS = {{{0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1}}};
  std::vector<Float4> values(size_t{TILES} * TILES * 6 * REGISTERS);
  for (UINT tile = 0; tile < TILES * TILES; ++tile) {
    std::array<std::array<Float4, REGISTERS>, 4> corners = {};
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      pixel->GetInputParameterDesc(index, &input);
      const bool colour = std::strcmp(input.SemanticName, "COLOR") == 0;
      const int place = static_cast<int>(input.Register);
      for (int component = 0; component < 4; ++component) {
        if (((input.Mask >> component) & 1) == 0) continue;
        // A colour: a third of the tiles 1 or 0 throughout. A layout's number: one a tile.
        const float pick = random(0.f, 1.f);
        float number = random(-2.f, 4.f);
        // The drop shadow's fourth picks one of two colours; from 2 on it reads behind them, which Direct3D leaves undefined.
        if (row.kind == "shadow" && component == 3) number = std::min(number, 1.5f);
        for (auto& corner : corners) {
          float value = random(0.f, 1.f);
          if (colour && pick < 0.3f) value = (pick < 0.2f ? 1.f : 0.f);
          if (colour && shown && component == 3) value = 1.f;
          if (row.clip >= 0 && place == row.clip) value = (component == 0 || component == 3 ? -9.f : 9.f);
          if (row.clip >= 0 && place == row.clip - 1) value = (numbers != nullptr ? (*numbers)[component] : number);
          corner[input.Register][component] = value;
        }
      }
    }
    const UINT x = tile % TILES, y = tile / TILES;
    for (size_t vertex = 0; vertex < 6; ++vertex) {
      auto corner = corners[static_cast<size_t>(CORNERS[vertex][0] + CORNERS[vertex][1] * 2)];
      corner[0] = {(static_cast<float>(x + CORNERS[vertex][0]) / TILES * 2.f) - 1.f, 1.f - (static_cast<float>(y + CORNERS[vertex][1]) / TILES * 2.f), 0.5f, 1.f};
      std::ranges::copy(corner, values.begin() + static_cast<std::ptrdiff_t>((size_t{tile} * 6 + vertex) * REGISTERS));
    }
  }
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = static_cast<UINT>(values.size() * sizeof(Float4)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&buffer_desc, &init, &buffer);
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                     .Buffer = {.FirstElement = 0, .NumElements = static_cast<UINT>(values.size())}};
  device->CreateShaderResourceView(buffer.Get(), &view_desc, &scene.values);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC binding = {};
    pixel->GetResourceBindingDesc(index, &binding);
    if (binding.Type == D3D_SIT_TEXTURE) {
      auto texture = RandomTexture(binding.Dimension, &rng);
      if (!texture) Fail(name + ": a texture this test can't make");
      scene.textures[binding.BindPoint] = texture;
    } else if (binding.Type == D3D_SIT_CBUFFER) {
      scene.constants[binding.BindPoint] = Constants(pixel->GetConstantBufferByName(binding.Name), fill, &rng);
    } else if (binding.Type == D3D_SIT_STRUCTURED && std::strcmp(binding.Name, "g_auto_exposure_input_buffer") == 0) {
      const float exposure = random(0.f, 4.f);  // its one element
      const D3D11_BUFFER_DESC exposure_desc = {.ByteWidth = 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                               .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
      const D3D11_SUBRESOURCE_DATA exposure_init = {.pSysMem = &exposure};
      ComPtr<ID3D11Buffer> exposure_buffer;
      device->CreateBuffer(&exposure_desc, &exposure_init, &exposure_buffer);
      device->CreateShaderResourceView(exposure_buffer.Get(), nullptr, &scene.textures[binding.BindPoint]);
    } else if (binding.Type != D3D_SIT_SAMPLER) {
      Fail(name + ": a binding this test doesn't know");
    }
  }
  return scene;
}

static ComPtr<ID3D11SamplerState> sampler;
static ComPtr<ID3D11RasterizerState> rasterizer;
static ComPtr<ID3D11VertexShader> background_vertex_shader;
static ComPtr<ID3D11PixelShader> background_pixel_shader;

// The random picture below every draw; NOT_DRAWN in the R32G32B32A32_FLOAT target.
static void DrawBackground(const Target& target) {
  context->ClearState();
  context->OMSetRenderTargets(1, target.view.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(TARGET_SIZE), .Height = static_cast<float>(TARGET_SIZE), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(rasterizer.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(background_vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(background_pixel_shader.Get(), nullptr, 0);
  if (target.format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
    constexpr std::array<float, 4> NOTHING = {NOT_DRAWN, NOT_DRAWN, NOT_DRAWN, NOT_DRAWN};
    context->ClearRenderTargetView(target.view.Get(), NOTHING.data());
  } else {
    context->Draw(3, 0);
  }
}

// `shader` over that picture, blended by `blend` (null: not); `drawn`: the pixels it kept.
static Picture Draw(const Scene& scene, ID3D11PixelShader* shader, const Target& target, ID3D11BlendState* blend, uint64_t* drawn) {
  DrawBackground(target);
  context->OMSetBlendState(blend, nullptr, 0xFFFFFFFFu);
  context->VSSetShader(scene.vertex_shader.Get(), nullptr, 0);
  context->VSSetShaderResources(0, 1, scene.values.GetAddressOf());
  context->PSSetShader(shader, nullptr, 0);
  for (const auto& [slot, texture] : scene.textures) context->PSSetShaderResources(slot, 1, texture.GetAddressOf());
  for (const auto& [slot, buffer] : scene.constants) context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  for (UINT slot = 0; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
  ComPtr<ID3D11Query> query;
  const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_OCCLUSION};
  device->CreateQuery(&query_desc, &query);
  context->Begin(query.Get());
  context->Draw(TILES * TILES * 6, 0);
  context->End(query.Get());
  auto picture = ReadBack(target);
  while (context->GetData(query.Get(), drawn, sizeof(*drawn), 0) == S_FALSE) Sleep(0);
  return picture;
}

static Blending Blend(D3D11_BLEND source, D3D11_BLEND destination) {
  D3D11_BLEND_DESC desc = {};
  desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = source, .DestBlend = destination, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                          .DestBlendAlpha = destination, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = 15};
  Blending blending = {.source = source, .destination = destination};
  device->CreateBlendState(&desc, &blending.state);
  return blending;
}

// 4.: how far our picture stands from Warhammer's screen with the limit and without, on average over the values it draws. Only what is
// past 1/32 counts: R11G11B10's own rounding stays below that. The game's not-a-numbers, black there, are left out.
static void CheckWarhammer(const Row& row, const std::string& name, ID3D11ShaderReflection* pixel, ID3D11PixelShader* game_shader, ID3D11PixelShader* our_shader,
                           const Target& game_target, const Target& our_target, ID3D11BlendState* blend) {
  const auto numbers = PARAMETERS.find(row.kind);
  double with = 0., without = 0.;
  float with_largest = 0.f, without_largest = 0.f;
  size_t values = 0;
  uint64_t kept = 0;
  for (uint32_t index = 0; index < 16; ++index) {
    const Scene scene = MakeScene(row, name, pixel, numbers != PARAMETERS.end() ? &numbers->second.back() : nullptr, index % 2 != 0, true, row.hash + 100 + index);
    uint64_t drawn = 0;
    const Picture game_picture = Draw(scene, game_shader, game_target, blend, &drawn);
    const Picture limited = Draw(scene, our_shader, our_target, blend, &drawn);
    const Picture unlimited = Draw(scene, game_shader, our_target, blend, &drawn);
    kept += drawn;
    values += static_cast<size_t>(drawn) * 3;
    for (size_t at = 0; at < game_picture.size(); ++at) {
      if (at % 4 == 3 || !std::isfinite(game_picture[at])) continue;
      const float screen = Limit(game_picture[at]);
      // Our output cuts below 0, not above 1.
      const float with_gap = std::fabs(screen - std::max(limited[at], 0.f)), without_gap = std::fabs(screen - std::max(unlimited[at], 0.f));
      if (with_gap > 1.f / 32.f) with += with_gap;
      if (without_gap > 1.f / 32.f) without += without_gap;
      with_largest = std::max(with_largest, with_gap);
      without_largest = std::max(without_largest, without_gap);
    }
  }
  std::printf("  %s into R11G11B10, off its screen: with the limit %.5f (largest %.3f), without %.5f (largest %.3f)\n", name.c_str(), with / static_cast<double>(std::max<size_t>(values, 1)),
              with_largest, without / static_cast<double>(std::max<size_t>(values, 1)), without_largest);
  if (kept < 1000) Fail(std::format("{}: only {} pixels drawn into R11G11B10", name, kept));
  if (row.out ? with <= without : with >= without) Fail(name + (row.out ? ": belongs into its list: the limit brings it nearer to Warhammer's screen" : ": the limit takes it further from Warhammer's screen"));
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::filesystem::path games = argv[1], dumps = argv[3];
  std::map<std::string, std::vector<Row>> rows;
  std::ifstream table(argv[2]);
  std::string line;
  std::getline(table, line);
  size_t count = 0;
  while (std::getline(table, line)) {
    std::istringstream words(line);
    std::string game, hash, kind, clip;
    if (!(words >> game >> hash >> kind >> clip)) continue;
    std::string out;
    words >> out;
    rows[game].push_back({.game = game, .hash = static_cast<uint32_t>(std::stoul(hash, nullptr, 16)), .kind = kind, .clip = (clip == "-" ? -1 : std::stoi(clip)), .out = out == "out"});
    ++count;
  }
  if (rows.size() != 9 || count != 109) {
    std::printf("NOTHING RAN: %zu games, %zu shaders in %s\n", rows.size(), count, argv[2]);
    return 2;
  }

  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 2;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &sampler);
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  device->CreateRasterizerState(&rasterizer_desc, &rasterizer);
  const Bytes background_vertex = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0.5, 1); }", "vs_5_0");
  // Whole 8-bit steps, so that both targets hold the same picture.
  const Bytes background_pixel = Compile("float4 main(float4 p : SV_Position) : SV_Target { uint2 q = uint2(p.xy); uint4 h = (q.x * uint4(73, 151, 199, 37) + q.y * uint4(109, 61, 13, 179)) * 2654435761u; "
                                         "return float4((h >> 24) / 255.0); }", "ps_5_0");
  device->CreateVertexShader(background_vertex.data(), background_vertex.size(), nullptr, &background_vertex_shader);
  device->CreatePixelShader(background_pixel.data(), background_pixel.size(), nullptr, &background_pixel_shader);
  const Target game_target = MakeTarget(DXGI_FORMAT_R8G8B8A8_UNORM);
  const Target our_target = MakeTarget(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target warhammer_target = MakeTarget(DXGI_FORMAT_R11G11B10_FLOAT);
  const Target exact_target = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Blending no_blend = {};
  const Blending usual_blend = Blend(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA);
  const Blending premultiplied_blend = Blend(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA);
  const Blending sum_blend = Blend(D3D11_BLEND_ONE, D3D11_BLEND_ONE);
  DrawBackground(game_target);
  const Picture below = ReadBack(game_target);

  // Patch alone: what it must refuse.
  const Bytes known = Compile("float4 a; float4 main() : SV_Target { return a * 2; }", "ps_5_0");
  const Bytes unknown = Compile("float4 a, b; float4 main() : SV_Target { return a / b; }", "ps_5_0");
  if (ui_limit::Patch(known).empty()) Fail("a multiply into o0 is not patched");
  if (!ui_limit::Patch(unknown).empty()) Fail("a divide into o0 is patched");
  if (!ui_limit::Patch(background_vertex).empty()) Fail("a vertex shader is patched");
  for (size_t size = 0; size < known.size(); size += 4) {
    if (!ui_limit::Patch(std::span(known).first(size)).empty()) Fail("a shader cut short is patched");
  }

  mock::Device game_device;
  size_t drawn_shaders = 0, others = 0;
  std::array<float, 2> game_largest = {}, our_largest = {};  // of all shaders: without a blend, with one
  for (const auto& [game, listed] : rows) {
    // 1.
    const Bytes text = Load(games / game / "addon.cpp");
    const std::string addon(text.begin(), text.end());
    static std::map<std::string, std::vector<uint32_t>> lists;  // kept: the header holds a span of each
    auto& list = lists[game];
    const size_t from = addon.find("UI_LIMIT_SHADERS = {");
    const size_t until = addon.find("};", from);
    if (from == std::string::npos || until == std::string::npos) {
      Fail(game + ": no UI_LIMIT_SHADERS in its addon.cpp");
      continue;
    }
    const std::string body = addon.substr(from, until - from);
    const std::regex number("\n\\s+0x([0-9A-F]{8}),");
    for (std::sregex_iterator match(body.begin(), body.end(), number); match != std::sregex_iterator(); ++match) list.push_back(static_cast<uint32_t>(std::stoul((*match)[1].str(), nullptr, 16)));
    std::set<uint32_t> wanted;
    for (const auto& row : listed) {
      if (!row.out) wanted.insert(row.hash);
    }
    for (const uint32_t hash : wanted) {
      if (std::ranges::count(list, hash) != 1) Fail(std::format("{}: {:08X} is not in its list once", game, hash));
    }
    for (const uint32_t hash : list) {
      if (!wanted.contains(hash)) Fail(std::format("{}: {:08X} is in its list, not in shaders.tsv", game, hash));
    }
    for (const std::string_view call : {"twattila::ui_limit::Install(UI_LIMIT_SHADERS);", "twattila::ui_limit::Uninstall();"}) {
      const size_t first = addon.find(call);
      if (first == std::string::npos || addon.find(call, first + 1) != std::string::npos) Fail(std::format("{}: not once: {}", game, call));
    }
    ui_limit::Install(list);

    // 2., the others.
    const auto folder = dumps / ("dump_shader_" + (game == "twshogun2completeedition" ? std::string("shogun2") : game) + "_pack") / "cso";
    std::map<uint32_t, std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      const std::string file = entry.path().filename().string();
      if (file.starts_with("0x") && file.ends_with(".cso") && file.find(".ps_") != std::string::npos) files.try_emplace(static_cast<uint32_t>(std::stoul(file.substr(2, 8), nullptr, 16)), entry.path());
    }
    size_t index = 0;
    for (const auto& [hash, path] : files) {
      if (index++ % 20 != 0 || std::ranges::find(list, hash) != list.end()) continue;
      ++others;
      if (!Create(&game_device, Load(path)).empty()) Fail(std::format("{}: {:08X} is not in the list and comes back changed", game, hash));
    }

    std::string summary;
    for (const auto& row : listed) {
      const std::string name = std::format("{} {:08X} ({})", game, row.hash, row.kind);
      const auto file = files.find(row.hash);
      const Bytes code = (file != files.end() ? Load(file->second) : Bytes{});
      if (renodx::utils::hash::ComputeCRC32(code.data(), code.size()) != row.hash) {
        Fail(name + ": no such file in " + folder.string());
        continue;
      }
      // 2.
      const auto ours = Create(&game_device, code);
      if (row.out) {
        if (!ours.empty()) Fail(name + ": not in the list and comes back changed");
      } else if (ours.empty()) {
        Fail(name + ": not patched");
      } else {
        CheckText(name, code, ours);
        if (view_share::OriginalHash(ours.data()) != row.hash) Fail(name + ": the patches behind this one no longer find the game's hash");
        // Behind another patch: other bytes, known by the game's hash.
        Bytes scaled = code;
        scaled[4] ^= 1;  // the checksum: another hash, the same program
        view_share::Repatched(code.data(), scaled.data(), row.hash);
        // Its bytes stay alive, as in the game: the modules know patched code by its address.
        static std::vector<Bytes> firsts;
        firsts.push_back(std::move(ui_limit::internal::runtime.patched[row.hash]));
        ui_limit::internal::runtime.patched.erase(row.hash);
        const auto behind = Create(&game_device, scaled);
        if (!std::ranges::equal(behind, firsts.back())) Fail(name + ": not patched behind another patch");
        view_share::internal::runtime.repatched.erase(scaled.data());
        view_share::internal::runtime.wanted_code.erase(scaled.data());
      }
      Bytes limited = code;
      if (row.out) {
        limited = ui_limit::Patch(code);
      } else if (!ours.empty()) {
        limited = ui_limit::internal::runtime.patched[row.hash];
      }
      ComPtr<ID3D11PixelShader> game_shader, our_shader;
      ComPtr<ID3D11ShaderReflection> reflection;
      if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &game_shader)) || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) {
        Fail(name + ": the game's bytes are refused");
        continue;
      }
      if (FAILED(device->CreatePixelShader(limited.data(), limited.size(), nullptr, &our_shader))) {
        Fail(name + ": ours is refused");
        continue;
      }
      // 4.
      if (game == "twwarhammer") {
        CheckWarhammer(row, name, reflection.Get(), game_shader.Get(), our_shader.Get(), warhammer_target, our_target, usual_blend.state.Get());
      }
      // 3.
      std::vector<const Float4*> numbers;
      if (const auto known_numbers = PARAMETERS.find(row.kind); known_numbers != PARAMETERS.end()) {
        for (const auto& set : known_numbers->second) numbers.push_back(&set);
      }
      numbers.insert(numbers.end(), 4, nullptr);
      const Blending* blend = &usual_blend;
      if (row.kind == "overlay") {
        blend = &sum_blend;
      } else if (row.kind == "dissolve") {
        blend = &premultiplied_blend;
      }
      uint64_t kept = 0;
      size_t apart = 0, control = 0, not_numbers = 0, game_apart = 0;
      float largest = 0.f, control_largest = 0.f, game_off = 0.f;
      uint32_t seed = row.hash;
      for (const Float4* set : numbers) {
        for (const bool fill : {false, true}) {
          const Scene scene = MakeScene(row, name, reflection.Get(), set, fill, false, seed++);
          uint64_t covered = 0;
          const Picture colours = Draw(scene, game_shader.Get(), exact_target, nullptr, &covered);
          for (const Blending* blending : {&no_blend, blend}) {
            const bool blended = blending->state != nullptr;
            // The sum of such a draw can pass 1; the alpha's too.
            const bool after_limit = blended && blending->source == D3D11_BLEND_ONE;
            uint64_t drawn = 0, ours_drawn = 0, unused = 0;
            const Picture expected = Expected(colours, below, *blending);
            const Picture game_picture = Draw(scene, game_shader.Get(), game_target, blending->state.Get(), &drawn);
            const Picture our_picture = Draw(scene, our_shader.Get(), our_target, blending->state.Get(), &ours_drawn);
            const Picture unlimited = Draw(scene, game_shader.Get(), our_target, blending->state.Get(), &unused);
            kept += drawn;
            if (drawn != ours_drawn || drawn != covered) Fail(std::format("{}: ours keeps {} pixels, the game's {} and {}", name, ours_drawn, drawn, covered));
            float draw_largest = 0.f, game_draw_largest = 0.f;
            game_apart += Apart(expected, game_picture, false, blended ? GAME_BLENDED : GAME_PLAIN, &game_draw_largest);
            apart += Apart(expected, our_picture, after_limit, blended ? OURS_BLENDED : OURS_PLAIN, &draw_largest);
            control += Apart(expected, unlimited, after_limit, STEP, &control_largest);
            not_numbers += static_cast<size_t>(std::ranges::count_if(our_picture, [](float value) { return !std::isfinite(value); }));
            largest = std::max(largest, draw_largest);
            game_off = std::max(game_off, game_draw_largest);
            our_largest[blended] = std::max(our_largest[blended], draw_largest);
            game_largest[blended] = std::max(game_largest[blended], game_draw_largest);
          }
        }
      }
      ++drawn_shaders;
      if (kept < 1000) Fail(std::format("{}: only {} pixels drawn", name, kept));
      if (game_apart != 0) Fail(std::format("{}: {} values of the game's own picture off Direct3D's rules (largest {}): Expected is wrong", name, game_apart, game_off));
      if (apart != 0 || not_numbers != 0) Fail(std::format("{}: {} values off the game's (largest {}), {} not numbers", name, apart, largest, not_numbers));
      if (control == 0) Fail(name + ": CONTROL PASSED: the game's bytes into the 16-bit target are the game's picture too");
      std::printf("  %s: %llu pixels, %zu off, largest %.5f; without the limit %zu off, largest %.3g\n", name.c_str(), static_cast<unsigned long long>(kept), apart, largest, control, control_largest);
    }
  }
  ui_limit::Uninstall();
  if (drawn_shaders != count) Fail(std::format("{} of {} shaders drawn", drawn_shaders, count));
  if (others < 500) Fail(std::format("only {} other shaders looked at", others));
  std::printf("Largest distance to the exact number, in 8-bit steps: the game's %.3f, blended %.3f; ours %.3f, blended %.3f\n", game_largest[0] / STEP, game_largest[1] / STEP,
              our_largest[0] / STEP, our_largest[1] / STEP);
  std::printf("%zu shaders drawn, %zu others unchanged\n%s (%d)\n", drawn_shaders, others, failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
