// Rows of the add-ons' shader tables that name an input of a game's own shader, each against that shader's bytes on the card.
// tests.exe <repo> <folder of the Total War dumps> <folder of the Tales of Arise csos> [waters | masks]
// 1. "waters": the battles' waterplane of Troy and Pharaoh (WATER_SHADERS' rows with WATER_PLANE_OPACITY; twattila/water_effects.hpp's PatchWaterCaustics,
//    then PatchWaterAbsorption, as OnWaterDraw does it), 1280 x 720, a bed 0 to 30 m behind the surface, four targets:
//    A. every waterplane pixel shader of the game (names.tsv) has a row, and no other shader has such a row.
//    B. Water Clarity 1, no caustics bound: the game's bits.
//    C. Water Clarity 4: the light (target 3) of the game's shader over water a quarter as deep, within 1e-4 of it; the other targets the game's bits.
//       CONTROL: the game's own light is apart at more than a tenth of the pixels. PLANTED: the opacity's number off by one bit: not patched.
//    D. Water Caustics from a tile that is 1 in its left half and 0 in its right: the game's light over a bed twice as bright where the world's
//       x lies in the left half of a 4 m tile, its own elsewhere, within 1e-4. PLANTED: the row's world position from the input before it.
// 2. "masks": Tales of Arise's MASKED_SHADERS (talesofarise_dlss/rt_shadows.hpp): the game's pixel shader over a random picture, the registers its row
//    names from 1 to 1.45, every other constant 0 (no fade): it keeps a pixel exactly where the picture's alpha at UV x the row's scale, x the row's
//    factors, is 0.3333 or more: the hole the rays cut. CHECKED: the shaders in CHECKED_MASKS; the others are a report.
//    PLANTED: the first factor from the component beside the row's; the second factor left out.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "water_patch.h"

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// The lines of `path` between the one with `begin` and the next "}};".
static std::vector<std::string> TableRows(const std::string& path, const std::string& begin) {
  std::ifstream file(path, std::ios::binary);
  std::vector<std::string> rows;
  bool inside = false;
  for (std::string line; std::getline(file, line);) {
    if (inside && line.starts_with("}};")) return rows;
    if (inside) rows.push_back(line);
    inside = inside || line.find(begin) != std::string::npos;
  }
  return {};
}

// `.name = <number>` of a row, `fallback` without one.
static uint32_t Field(const std::string& row, const std::string& name, uint32_t fallback) {
  std::smatch match;
  if (!std::regex_search(row, match, std::regex("\\." + name + " = (0x[0-9A-F]+|\\d+)"))) return fallback;
  return static_cast<uint32_t>(std::stoul(match[1], nullptr, 0));
}

// A full-screen triangle that gives `shader` (a pixel shader's reflection) its inputs, register for register, each by `value`.
template <typename Value>
static ComPtr<ID3D11VertexShader> VertexShaderFor(ID3D11ShaderReflection* shader, const Value& value) {
  D3D11_SHADER_DESC desc = {};
  shader->GetDesc(&desc);
  std::string outputs;
  std::string body;
  for (UINT i = 0; i < desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    shader->GetInputParameterDesc(i, &parameter);
    if (parameter.SystemValueType == D3D_NAME_IS_FRONT_FACE) continue;  // the rasterizer's, behind the others
    outputs += std::format(", out float4 o{} : {}{}", i, parameter.SemanticName, parameter.SemanticIndex);
    body += std::format(" o{} = {};", i, (parameter.SystemValueType == D3D_NAME_POSITION ? "float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1)" : value(parameter)));
  }
  const std::string source = "void main(uint id : SV_VertexID" + outputs + ") { float2 uv = float2((id << 1) & 2, id & 2);" + body + " }";
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  ComPtr<ID3D11VertexShader> vertex_shader;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, &errors))) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    return nullptr;
  }
  device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader);
  return vertex_shader;
}

// `texels`: `channels` floats a texel (1 or 4), slice after slice.
static ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, UINT slices, UINT channels, const std::vector<float>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = slices,
      .Format = (channels == 1 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT),
      .SampleDesc = {.Count = 1},
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
      .MiscFlags = (slices > 1 ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u),
  };
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT slice = 0; slice < slices; ++slice) data[slice] = {texels.data() + (size_t{slice} * width * height * channels), width * channels * 4};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), &texture)), "a texture of %u x %u", width, height);
  if (!texture) return nullptr;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
  if (slices > 1) {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    view_desc.TextureCubeArray = {.MostDetailedMip = 0, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = slices / 6};
  } else {
    view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
  }
  device->CreateShaderResourceView(texture.Get(), &view_desc, &view);
  return view;
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {values.data()};
  ComPtr<ID3D11Buffer> buffer;
  CHECK(SUCCEEDED(device->CreateBuffer(&desc, &data, &buffer)), "a constant buffer");
  return buffer;
}

static ComPtr<ID3D11SamplerState> Sampler(bool comparison, D3D11_FILTER filter) {
  const D3D11_SAMPLER_DESC desc = {
      .Filter = (comparison ? D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT : filter),
      .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
      .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
      .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
      .ComparisonFunc = (comparison ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_NEVER),
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&desc, &sampler);
  return sampler;
}

constexpr float UNTOUCHED = -77.f;
using Pictures = std::vector<std::vector<float>>;

// The bound shaders over `targets` pictures of width x height, cleared to UNTOUCHED before.
static Pictures Draw(UINT width, UINT height, UINT targets) {
  D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::vector<ComPtr<ID3D11Texture2D>> textures(targets);
  std::vector<ComPtr<ID3D11RenderTargetView>> views(targets);
  std::vector<ID3D11RenderTargetView*> bound;
  constexpr std::array<float, 4> CLEAR = {UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED};
  for (UINT target = 0; target < targets; ++target) {
    device->CreateTexture2D(&desc, nullptr, &textures[target]);
    device->CreateRenderTargetView(textures[target].Get(), nullptr, &views[target]);
    context->ClearRenderTargetView(views[target].Get(), CLEAR.data());
    bound.push_back(views[target].Get());
  }
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->OMSetRenderTargets(targets, bound.data(), nullptr);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  Pictures pictures;
  for (const auto& texture : textures) {
    context->CopyResource(staging.Get(), texture.Get());
    std::vector<float> texels(size_t{width} * height * 4);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(texels.data() + (size_t{y} * width * 4), static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * 16);
    }
    context->Unmap(staging.Get(), 0);
    pictures.push_back(std::move(texels));
  }
  return pictures;
}

// 1.
constexpr UINT WIDTH = 1280;
constexpr UINT HEIGHT = 720;
constexpr float SURFACE_DEPTH = 10.f;  // m from the camera's plane
constexpr float WORLD_WIDTH = 40.f;    // m over the picture
constexpr double LIGHT_BAR = 1e-4;     // of the light

struct WaterScene {
  float depth_share = 1.f;  // of the water's 0 to 30 m
  float bed = 1.f;          // x the bed's colour
  float clarity = 1.f;
  bool caustics = false;
};

static Pictures DrawWater(const std::vector<uint8_t>& code, ID3D11ShaderReflection* reflection, const WaterScene& scene) {
  ComPtr<ID3D11PixelShader> pixel_shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) return {};
  // TEXCOORD0 and 1 the waves' coordinates, TEXCOORD3 the world and the surface's depth.
  const auto vertex_shader = VertexShaderFor(reflection, [](const D3D11_SIGNATURE_PARAMETER_DESC& parameter) {
    switch (parameter.SemanticIndex) {
      case 0:  return std::string("float4(uv * 7, 0, 0)");
      case 1:  return std::string("float4(uv.yx * 5, uv * 3)");
      default: return std::format("float4(uv.x * {}, 0, uv.y * {}, {})", WORLD_WIDTH, WORLD_WIDTH, SURFACE_DEPTH);
    }
  });
  if (!vertex_shader) return {};
  context->ClearState();
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::mt19937 random(20261225);
  std::uniform_real_distribution<float> share(0.05f, 1.f);
  for (UINT resource = 0; resource < shader_desc.BoundResources; ++resource) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(resource, &bind);
    const std::string_view name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
      std::vector<float> values((buffer_desc.Size + 15) / 16 * 4);
      for (float& value : values) value = share(random);
      const auto put = [&](size_t row, std::array<float, 4> value) { std::ranges::copy(value, values.begin() + static_cast<std::ptrdiff_t>(row * 4)); };
      if (name == "camera") {
        put(0, {WORLD_WIDTH / 2.f, 30.f, WORLD_WIDTH / 2.f, 0.f});
        put(19, {0.f, 0.f, 0.f, 1.f});  // the depth's distance: 1 / depth
        put(20, {0.f, 0.f, 1.f, 0.f});
        put(27, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
        put(28, {0.f, 0.f, 0.f, 0.f});
        put(36, {0.f, 0.f, 0.f, std::bit_cast<float>(1)});  // no MSAA
      } else if (name == "lighting_VS_PS") {
        put(1, {0.4f, -0.8f, 0.447f, 0.f});          // the sun
        put(3, {30000.f, 28000.f, 25000.f, 0.f});
        values[(14 * 4) + 3] = 0.f;                   // no reflections of the screen
      }
      context->PSSetConstantBuffers(bind.BindPoint, 1, Constants(values).GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      context->PSSetSamplers(bind.BindPoint, 1, Sampler((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0, D3D11_FILTER_MIN_MAG_MIP_LINEAR).GetAddressOf());
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) {
      continue;
    } else {
      ComPtr<ID3D11ShaderResourceView> view;
      if (name == "gbuffer_channel_4_texture" || name == "t_depth_r32f_texture_waterplane") {
        const bool distance = name != "gbuffer_channel_4_texture";
        std::vector<float> texels(size_t{WIDTH} * HEIGHT);
        for (float& value : texels) value = (distance ? 45.f + (25.f * share(random)) : 1.f / (SURFACE_DEPTH + (30.f * scene.depth_share * share(random))));
        view = Texture(WIDTH, HEIGHT, 1, 1, texels);
      } else if (name.find("ShadowBuffer") != std::string_view::npos) {
        std::vector<float> texels(64 * 64);
        for (float& value : texels) value = share(random);
        view = Texture(64, 64, 1, 1, texels);
      } else {
        const bool cubes = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
        const UINT side = (cubes ? 8 : 64);
        std::vector<float> texels(size_t{side} * side * 4 * (cubes ? 12 : 1));
        for (float& value : texels) value = share(random);
        if (name == "t_terrain_refraction") {
          for (size_t texel = 0; texel < texels.size(); ++texel) texels[texel] *= (texel % 4 == 3 ? 1.f : scene.bed);
        }
        view = Texture(side, side, (cubes ? 12 : 1), 4, texels);
      }
      context->PSSetShaderResources(bind.BindPoint, 1, view.GetAddressOf());
    }
  }
  context->PSSetConstantBuffers(water_patch::WATER_CLARITY_SLOT, 1, Constants({1.f / scene.clarity, 0.f, 0.f, 0.f}).GetAddressOf());
  if (scene.caustics) {
    constexpr UINT SIDE = 256;
    std::vector<float> tile(size_t{SIDE} * SIDE);
    for (size_t texel = 0; texel < tile.size(); ++texel) tile[texel] = (texel % SIDE < SIDE / 2 ? 1.f : 0.f);
    context->PSSetShaderResources(water_patch::WATER_CAUSTICS_SLOT, 1, Texture(SIDE, SIDE, 1, 1, tile).GetAddressOf());
  }
  return Draw(WIDTH, HEIGHT, 4);
}

// The pixels where `a`'s light is not `b`'s within LIGHT_BAR; `counted`: which pixels, by their column.
template <typename Counted>
static size_t LightApart(const Pictures& a, const Pictures& b, const Counted& counted) {
  size_t apart = 0;
  for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
    if (!counted(pixel % WIDTH)) continue;
    bool same = true;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double x = a[3][(pixel * 4) + channel];
      const double y = b[3][(pixel * 4) + channel];
      same = same && std::abs(x - y) <= LIGHT_BAR * std::max(1e-3, std::abs(y));  // false for a value that is no number
    }
    apart += (same ? 0 : 1);
  }
  return apart;
}

// The values of the first `targets` pictures that have not the same bits.
static size_t OtherBits(const Pictures& a, const Pictures& b, size_t targets) {
  size_t other = 0;
  for (size_t target = 0; target < targets; ++target) {
    for (size_t value = 0; value < a[target].size(); ++value) other += (std::bit_cast<uint32_t>(a[target][value]) != std::bit_cast<uint32_t>(b[target][value]) ? 1 : 0);
  }
  return other;
}

static void TestWaters(const std::string& repo, const std::string& dumps) {
  constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  for (const std::string game : {"twtroy", "twpharaohdynasties"}) {
    const std::string addon = repo + "/src/games/" + game + "/addon.cpp";
    const std::string pack = dumps + "/dump_shader_" + game + "_pack";
    std::set<uint32_t> shipped;
    std::ifstream names(pack + "/names.tsv");
    for (std::string line; std::getline(names, line);) {
      if (line.find("waterplane.hlsl") != std::string::npos && line.find("_ps_ps") != std::string::npos) shipped.insert(static_cast<uint32_t>(std::stoul(line.substr(0, 10), nullptr, 16)));
    }
    std::map<uint32_t, water_patch::WaterShader> rows;
    const std::string opacity = [&] {
      std::ifstream file(addon, std::ios::binary);
      for (std::string line; std::getline(file, line);) {
        if (line.find("WaterOpacity WATER_PLANE_OPACITY = ") != std::string::npos) return line;
      }
      return std::string();
    }();
    std::smatch literal;
    std::regex_search(opacity, literal, std::regex("\\.index = \\{(0x[0-9A-F]{8}), 0\\}"));
    CHECK(!literal.empty() && Field(opacity, "type", 0) == 4, "%s: no WATER_PLANE_OPACITY", game.c_str());
    if (literal.empty()) continue;
    const auto number = static_cast<uint32_t>(std::stoul(literal[1], nullptr, 16));
    for (const std::string& row : TableRows(addon, "> WATER_SHADERS = {{")) {
      if (row.find("WATER_PLANE_OPACITY") == std::string::npos) continue;
      const uint32_t hash = Field(row, "hash", 0);
      rows[hash] = {.hash = hash,
                    .world_input = Field(row, "world_input", 0),
                    .refraction_slot = Field(row, "refraction_slot", 0),
                    .normal_slot = Field(row, "normal_slot", 0),
                    .material_water = true,
                    .opacity = {.type = 4, .index = {number, 0}}};
    }
    std::set<uint32_t> listed;
    for (const auto& [hash, row] : rows) listed.insert(hash);
    std::printf("1 %s: %zu waterplane shaders shipped, %zu rows\n", game.c_str(), shipped.size(), listed.size());
    CHECK(shipped.size() == 5 && listed == shipped, "%s: the rows are not the game's waterplanes", game.c_str());

    for (const auto& [hash, row] : rows) {
      std::vector<uint8_t> code;
      for (const char* target : {"ps_5_0", "ps_4_1"}) {
        if (code.empty()) code = ReadFile(std::format("{}/cso/0x{:08X}.{}.cso", pack, hash, target));
      }
      ComPtr<ID3D11ShaderReflection> reflection;
      const bool read = !code.empty() && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)));
      CHECK(read, "%08X: no code", hash);
      if (!read) continue;
      const auto patch = [&](const water_patch::WaterShader& water) {
        const std::vector<uint8_t> lit = water_patch::PatchWaterCaustics(code, water);
        return lit.empty() ? lit : water_patch::PatchWaterAbsorption(lit, water.opacity);
      };
      const std::vector<uint8_t> ours = patch(row);
      CHECK(!ours.empty(), "%08X: not patched", hash);
      if (ours.empty()) continue;
      const Pictures game_picture = DrawWater(code, reflection.Get(), {});
      const Pictures shallow = DrawWater(code, reflection.Get(), {.depth_share = 0.25f});
      const Pictures bright = DrawWater(code, reflection.Get(), {.bed = 2.f});
      const Pictures neutral = DrawWater(ours, reflection.Get(), {});
      const Pictures clear = DrawWater(ours, reflection.Get(), {.clarity = 4.f});
      const Pictures lit = DrawWater(ours, reflection.Get(), {.caustics = true});
      const bool drawn = game_picture.size() == 4 && shallow.size() == 4 && bright.size() == 4 && neutral.size() == 4 && clear.size() == 4 && lit.size() == 4;
      CHECK(drawn, "%08X: a shader was refused or a picture is missing", hash);
      if (!drawn) continue;
      const auto everywhere = [](size_t) { return true; };
      // The tile's place of a column, away from its two edges (a linear sample there takes from both halves).
      const auto place = [](size_t column) {
        const float tiles = (static_cast<float>(column) + 0.5f) / WIDTH * WORLD_WIDTH / water_patch::WATER_CAUSTICS_TILE;
        return tiles - std::floor(tiles);
      };
      const auto on_light = [&](size_t column) { return place(column) > 0.02f && place(column) < 0.48f; };
      const auto beside = [&](size_t column) { return place(column) > 0.52f && place(column) < 0.98f; };
      const size_t bits = OtherBits(neutral, game_picture, 4);
      const size_t clear_apart = LightApart(clear, shallow, everywhere);
      const size_t clear_bits = OtherBits(clear, game_picture, 3);
      const size_t clear_control = LightApart(game_picture, shallow, everywhere);
      const size_t lit_apart = LightApart(lit, bright, on_light) + LightApart(lit, game_picture, beside);
      const size_t lit_control = LightApart(game_picture, bright, everywhere);
      std::printf("  %08X: clarity 1 %zu values not the game's bits; clarity 4 %zu pixels apart from a quarter of the depth, %zu other values (CONTROL %zu); caustics %zu pixels apart (CONTROL %zu)\n",
                  hash, bits, clear_apart, clear_bits, clear_control, lit_apart, lit_control);
      CHECK(bits == 0, "%08X: at the standard values not the game's picture", hash);
      CHECK(clear_apart == 0 && clear_bits == 0, "%08X: Water Clarity", hash);
      CHECK(clear_control > PIXELS / 10, "%08X: CONTROL the depth does not reach the light", hash);
      CHECK(lit_apart == 0, "%08X: Water Caustics", hash);
      CHECK(lit_control > PIXELS / 10, "%08X: CONTROL the bed does not reach the light", hash);

      water_patch::WaterShader wrong_number = row;
      wrong_number.opacity.index[0] ^= 1u;
      CHECK(patch(wrong_number).empty(), "%08X: PLANTED another number is patched", hash);
      water_patch::WaterShader wrong_place = row;
      --wrong_place.world_input;
      const Pictures misplaced = DrawWater(patch(wrong_place), reflection.Get(), {.caustics = true});
      const size_t planted = (misplaced.size() == 4 ? LightApart(misplaced, bright, on_light) + LightApart(misplaced, game_picture, beside) : 0);
      std::printf("  PLANTED %08X: the caustics' place from another input: %zu pixels apart\n", hash, planted);
      CHECK(planted > PIXELS / 10, "%08X: PLANTED another input passes", hash);
    }
  }
}

// 2.
constexpr std::array<uint32_t, 5> CHECKED_MASKS = {0x6947F06E, 0x757450FD, 0x77054A28, 0x7F3925C0, 0xD47EC68C};
constexpr uint32_t NO_REGISTER = 0xFF;

struct Mask {
  uint32_t uv_index = 0;
  uint32_t uv_slot = NO_REGISTER;
  uint32_t uv_register = 0;
  uint32_t uv_components = 0;
  uint32_t alpha_slot = NO_REGISTER;
  uint32_t alpha_register = 0;
  uint32_t alpha_component = 0;
  uint32_t alpha_register_2 = NO_REGISTER;
  uint32_t alpha_component_2 = 0;
};

static void TestMasks(const std::string& repo, const std::string& dumps) {
  constexpr UINT SIDE = 256;
  constexpr UINT SLOTS = 6;
  constexpr UINT ROWS = 256;
  std::mt19937 random(4711);
  std::uniform_real_distribution<float> any(0.f, 1.f);
  std::vector<float> texels(size_t{SIDE} * SIDE * 4);
  for (float& value : texels) value = any(random);
  const auto picture = Texture(SIDE, SIDE, 1, 4, texels);
  const auto sampler = Sampler(false, D3D11_FILTER_MIN_MAG_MIP_POINT);
  // The holes of `code` over the picture; a pixel shader that writes nothing: its depth writes.
  const auto kept = [&](const std::vector<uint8_t>& code, ID3D11VertexShader* vertex_shader, const std::vector<ComPtr<ID3D11Buffer>>& constants) {
    std::vector<bool> result;
    ComPtr<ID3D11PixelShader> pixel_shader;
    if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) return result;
    context->ClearState();
    context->VSSetShader(vertex_shader, nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, picture.GetAddressOf());
    for (UINT slot = 0; slot < SLOTS; ++slot) {
      context->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
      context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
    }
    D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11Texture2D> staging;
    ComPtr<ID3D11DepthStencilView> view;
    device->CreateTexture2D(&desc, nullptr, &depth);
    device->CreateDepthStencilView(depth.Get(), nullptr, &view);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->ClearDepthStencilView(view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    context->OMSetRenderTargets(0, nullptr, view.Get());
    const D3D11_VIEWPORT viewport = {0.f, 0.f, SIDE, SIDE, 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CopyResource(staging.Get(), depth.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return result;
    for (UINT y = 0; y < SIDE; ++y) {
      const auto* line = reinterpret_cast<const float*>(static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < SIDE; ++x) result.push_back(line[x] == 0.5f);
    }
    context->Unmap(staging.Get(), 0);
    return result;
  };
  // The row's hole, as a pixel shader with the game's inputs.
  const auto model = [&](const Mask& mask, ID3D11ShaderReflection* reflection) {
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::string inputs;
    std::string uv;
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      if (parameter.SystemValueType == D3D_NAME_IS_FRONT_FACE) continue;
      inputs += std::format("{}float4 i{} : {}{}", (i == 0 ? "" : ", "), i, parameter.SemanticName, parameter.SemanticIndex);
      if (std::string_view(parameter.SemanticName) == "TEXCOORD" && parameter.SemanticIndex == mask.uv_index) uv = std::format("i{}.xy", i);
    }
    constexpr std::string_view COMPONENTS = "xyzw";
    std::string source = "Texture2D t : register(t0); SamplerState s : register(s0);";
    for (UINT slot = 0; slot < SLOTS; ++slot) source += std::format("cbuffer B{} : register(b{}) {{ float4 c{}[{}]; }}", slot, slot, slot, ROWS);
    if (mask.uv_slot != NO_REGISTER) {
      uv += std::format(" * c{}[{}].{}{}", mask.uv_slot, mask.uv_register, COMPONENTS[mask.uv_components & 3], COMPONENTS[(mask.uv_components >> 2) & 3]);
    }
    source += "void main(" + inputs + ") { float a = t.SampleLevel(s, " + uv + ", 0).w;";
    if (mask.alpha_slot != NO_REGISTER) {
      source += std::format("a *= c{}[{}].{};", mask.alpha_slot, mask.alpha_register, COMPONENTS[mask.alpha_component]);
      if (mask.alpha_register_2 != NO_REGISTER) {
        if (mask.alpha_register_2 != mask.alpha_register) source += "a = saturate(a);";
        source += std::format("a *= c{}[{}].{};", mask.alpha_slot, mask.alpha_register_2, COMPONENTS[mask.alpha_component_2]);
      }
    }
    source += "clip(a - 0.3333); }";
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors))) {
      std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
      return std::vector<uint8_t>();
    }
    const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + blob->GetBufferSize());
  };
  const auto apart = [](const std::vector<bool>& a, const std::vector<bool>& b) {
    if (a.empty() || a.size() != b.size()) return SIZE_MAX;
    size_t count = 0;
    for (size_t pixel = 0; pixel < a.size(); ++pixel) count += (a[pixel] != b[pixel] ? 1 : 0);
    return count;
  };

  const auto rows = TableRows(repo + "/src/games/talesofarise_dlss/rt_shadows.hpp", "> MASKED_SHADERS = {{");
  size_t checked = 0;
  size_t others = 0;
  size_t others_apart = 0;
  uint32_t last = 0;
  for (const std::string& row : rows) {
    const uint32_t hash = Field(row, "hash", 0);
    CHECK(hash > last, "%08X: the table is not sorted", hash);
    last = hash;
    if (row.find(".opacity = ") != std::string::npos) continue;
    const Mask mask = {
        .uv_index = Field(row, "uv_index", 0),
        .uv_slot = Field(row, "uv_slot", NO_REGISTER),
        .uv_register = Field(row, "uv_register", 0),
        .uv_components = Field(row, "uv_components", 0),
        .alpha_slot = Field(row, "alpha_slot", NO_REGISTER),
        .alpha_register = Field(row, "alpha_register", 0),
        .alpha_component = Field(row, "alpha_component", 0),
        .alpha_register_2 = Field(row, "alpha_register_2", NO_REGISTER),
        .alpha_component_2 = Field(row, "alpha_component_2", 0),
    };
    const std::vector<uint8_t> code = ReadFile(std::format("{}/0x{:08X}.ps_5_0.cso", dumps, hash));
    ComPtr<ID3D11ShaderReflection> reflection;
    const bool must = std::ranges::find(CHECKED_MASKS, hash) != CHECKED_MASKS.end();
    const bool read = !code.empty() && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)));
    CHECK(read, "%08X: no code", hash);
    if (!read) continue;
    const auto vertex_shader = VertexShaderFor(reflection.Get(), [&](const D3D11_SIGNATURE_PARAMETER_DESC& parameter) {
      const bool coordinate = std::string_view(parameter.SemanticName) == "TEXCOORD" && parameter.SemanticIndex == mask.uv_index;
      return std::string(coordinate ? "float4(uv, 0, 0)" : "float4(0, 0, 0, 0)");  // the colour's w is a fade
    });
    CHECK(vertex_shader, "%08X: no vertex shader", hash);
    if (!vertex_shader) continue;
    std::vector<ComPtr<ID3D11Buffer>> constants;
    for (UINT slot = 0; slot < SLOTS; ++slot) {
      std::vector<float> values(size_t{ROWS} * 4);
      const auto fill = [&](uint32_t used) {
        for (size_t component = 0; component < 4; ++component) values[(used * 4) + component] = 1.f + (0.15f * static_cast<float>(component));
      };
      if (slot == mask.uv_slot) fill(mask.uv_register);
      if (slot == mask.alpha_slot) fill(mask.alpha_register);
      if (slot == mask.alpha_slot && mask.alpha_register_2 != NO_REGISTER) fill(mask.alpha_register_2);
      constants.push_back(Constants(values));
    }
    const std::vector<bool> game = kept(code, vertex_shader.Get(), constants);
    const size_t off = apart(game, kept(model(mask, reflection.Get()), vertex_shader.Get(), constants));
    if (!must) {
      ++others;
      others_apart += (off != 0 ? 1 : 0);
      if (off != 0) std::printf("  REPORT %08X: %zu of %u pixels apart from its row\n", hash, off, SIDE * SIDE);
      continue;
    }
    ++checked;
    const auto holes = static_cast<size_t>(std::ranges::count(game, false));
    Mask planted = mask;
    planted.alpha_component = (mask.alpha_component + 1) % 4;
    const size_t other_component = apart(game, kept(model(planted, reflection.Get()), vertex_shader.Get(), constants));
    std::printf("  %08X: %zu of %u pixels apart from its row, %zu holes; PLANTED another component %zu", hash, off, SIDE * SIDE, holes, other_component);
    CHECK(off == 0, "%08X: the row's holes are not the game's", hash);
    CHECK(holes > SIDE * SIDE / 10 && holes < SIDE * SIDE * 9 / 10, "%08X: %zu holes", hash, holes);
    CHECK(other_component != SIZE_MAX && other_component > 100, "%08X: PLANTED another component passes", hash);
    if (mask.alpha_register_2 != NO_REGISTER) {
      planted = mask;
      planted.alpha_register_2 = NO_REGISTER;
      const size_t one_factor = apart(game, kept(model(planted, reflection.Get()), vertex_shader.Get(), constants));
      std::printf(", one factor %zu", one_factor);
      CHECK(one_factor != SIZE_MAX && one_factor > 100, "%08X: PLANTED one factor passes", hash);
    }
    std::printf("\n");
  }
  std::printf("2 masks: %zu rows, %zu checked; REPORT of the %zu others: %zu apart\n", rows.size(), checked, others, others_apart);
  CHECK(rows.size() == 96, "MASKED_SHADERS has %zu rows", rows.size());
  CHECK(checked == CHECKED_MASKS.size(), "%zu masks checked", checked);
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  const std::string part = (argc > 4 ? argv[4] : "");
  if (part.empty() || part == "waters") {
    TestWaters(argv[1], argv[2]);
  }
  if (part.empty() || part == "masks") {
    TestMasks(argv[1], argv[3]);
  }
  CHECK(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  std::printf("%s (%d failures)\n", (failures == 0 ? "PASS" : "FAILED"), failures);
  return failures == 0 ? 0 : 1;
}
