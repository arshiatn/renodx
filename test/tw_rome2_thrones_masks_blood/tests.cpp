// Rome II and Thrones of Britannia on the card, against the games' own shader bytes (their pack dumps, names.tsv: which entry of
// which pack; a later pack's entry replaces an earlier one's).
// tests.exe <Rome II's addon.cpp> <Thrones' addon.cpp> <dump root> <the blood packs' dumps: rome2, thrones> <folder of our blood shaders, <hash>.cso>
// 1. Cut-outs with the game's shadows off. Every rigid G-buffer pixel shader that alpha-tests (rigid* ps30_gbuffer_alpha_test*,
//    ps30_gbuffer_shroud* and ps30_gbuffer_unlit) draws a ramp of the 256 alphas of its t0, read at TEXCOORD1 alone (the other coordinates stand on alpha
//    1), on a face turned to the camera (the campaign's builds also drop faces seen edge-on). The rays cut its texture out only if the add-on registers the shader (RIGID_CUT_OUT_PIXEL_SHADERS, else the mesh is
//    solid), below 0.35 in Rome II (SCENE_SHADERS' alpha_cutoff) and 0.5 in Thrones (the helper's).
//    BAR: 0 of 256 alphas apart between the game and the rays, every shader; no listed shader that is none of these.
//    CONTROLS: every shader discards some alphas and not all; at the other game's cut-off 38 alphas are apart.
// 2. Blood Splash brightness. The 18 pixel shaders of blood_rome2.pack's six effects, the game's and ours (none: the add-on draws
//    the game's), with the same random inputs, 24 draws of 256 x 256.
//    BAR: at slider 1 the game's picture, at 3 and 6 three and six times its colour, 0 texels apart (relative 1e-3), no NaN.
//    CONTROL: each draws lit texels.
// It fails before the change: 56 + 54 shaders in part 1, 15 in part 2 (run.ps1 -Revision 99065172e).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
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
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twrome2/shared.h"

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

static std::string Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

struct Packs {
  std::vector<std::string> dumps;
  std::map<std::string, std::pair<int, uint32_t>> entries;  // an entry's pack order and shader

  std::set<uint32_t> Loaded(const std::string& pattern) const {
    std::set<uint32_t> found;
    const std::regex expression(pattern);
    for (const auto& [entry, loaded] : entries) {
      if (std::regex_search(entry, expression)) found.insert(loaded.second);
    }
    return found;
  }

  std::string Bytes(uint32_t hash) const {
    for (const std::string& dump : dumps) {
      for (const char* target : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
        if (std::string code = Load(std::format("{}/cso/0x{:08X}.{}.cso", dump, hash, target)); !code.empty()) return code;
      }
    }
    return {};
  }
};

static Packs ReadPacks(const std::vector<std::string>& dumps) {
  constexpr std::array<const char*, 5> ORDER = {"boot.pack", "data.pack", "data_rome2.pack", "blood.pack", "blood_rome2.pack"};
  Packs packs = {.dumps = dumps};
  for (const std::string& dump : dumps) {
    std::ifstream names(dump + "/names.tsv");
    std::string line;
    while (std::getline(names, line)) {
      const size_t pack = line.find('\t') + 1;
      const size_t entry = line.find('\t', pack) + 1;
      const std::string pack_name = line.substr(pack, entry - pack - 1);
      const int order = static_cast<int>(std::ranges::find(ORDER, pack_name) - ORDER.begin());
      CHECK(order != static_cast<int>(ORDER.size()), "%s: a pack without its order", pack_name.c_str());
      auto& loaded = packs.entries[line.substr(entry, line.find('\t', entry) - entry)];
      if (order >= loaded.first) loaded = {order, static_cast<uint32_t>(std::stoul(line.substr(0, 10), nullptr, 16))};
    }
  }
  return packs;
}

// A full-screen triangle with the inputs `shader` reads, each by `value` (its index, semantic index and components).
template <typename Value>
static ComPtr<ID3D11VertexShader> VertexShaderFor(ID3D11ShaderReflection* shader, const Value& value) {
  D3D11_SHADER_DESC desc = {};
  shader->GetDesc(&desc);
  std::string outputs;
  std::string body;
  for (UINT i = 0; i < desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    shader->GetInputParameterDesc(i, &parameter);
    if (parameter.SystemValueType == D3D_NAME_POSITION) continue;
    outputs += std::format(", out float4 o{} : {}{}", i, parameter.SemanticName, parameter.SemanticIndex);
    body += std::format(" o{} = {};", i, value(i, parameter));
  }
  const std::string source = "cbuffer Seed : register(b0) { float4 seed; }\n"
                             "float4 Any(uint k, uint id) { float4 h = frac(sin(float4(1, 2, 3, 4) * (k * 17.13 + id * 5.71 + seed.x * 3.37 + 0.5)) * 43758.5453);"
                             " return h * (k % 3 == 1 ? 1 : 1.3) - (k % 3 == 1 ? 0 : 0.1); }\n"
                             "void main(uint id : SV_VertexID, out float4 p : SV_Position" + outputs
                             + ") { float2 uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);" + body + " }";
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

static ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, UINT slices, const std::vector<float>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = slices,
      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
      .SampleDesc = {.Count = 1},
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
      .MiscFlags = (slices == 6) ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u,
  };
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT slice = 0; slice < slices; ++slice) data[slice] = {texels.data() + (size_t{slice} * width * height * 4), width * 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateTexture2D(&desc, data.data(), &texture);
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

static void BindConstants(UINT slot, const std::vector<float>& values, bool vertex) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((values.size() + 3) / 4 * 16), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<float> padded = values;
  padded.resize(desc.ByteWidth / 4);
  const D3D11_SUBRESOURCE_DATA data = {padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &data, &buffer);
  if (vertex) {
    context->VSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  } else {
    context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  }
}

constexpr float UNTOUCHED = -77.f;

// The bound draw's first target, cleared to UNTOUCHED before.
static std::vector<float> Draw(UINT width, UINT height) {
  D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> view;
  device->CreateTexture2D(&desc, nullptr, &target);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  device->CreateTexture2D(&desc, nullptr, &staging);
  device->CreateRenderTargetView(target.Get(), nullptr, &view);
  constexpr std::array<float, 4> CLEAR = {UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED};
  context->ClearRenderTargetView(view.Get(), CLEAR.data());
  context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->Draw(3, 0);
  context->CopyResource(staging.Get(), target.Get());
  std::vector<float> texels(size_t{width} * height * 4);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  for (UINT y = 0; y < height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * width * 4), static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * 16);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// The add-on's RIGID_CUT_OUT_PIXEL_SHADERS, if it registers them for the cut-out textures' callback; else none.
static std::set<uint32_t> Registered(const std::string& addon) {
  const std::string text = Load(addon);
  CHECK(!text.empty(), "%s", addon.c_str());
  std::set<uint32_t> hashes;
  const size_t list = text.find("RIGID_CUT_OUT_PIXEL_SHADERS = {");
  if (text.find("UNIT_CUT_OUT_PIXEL_SHADERS, RIGID_CUT_OUT_PIXEL_SHADERS);") == std::string::npos || list == std::string::npos) return hashes;
  const std::string body = text.substr(list, text.find('}', list) - list);
  const std::regex hash("0x([0-9A-F]{8})");
  for (auto match = std::sregex_iterator(body.begin(), body.end(), hash); match != std::sregex_iterator(); ++match) {
    hashes.insert(static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)));
  }
  return hashes;
}

constexpr UINT ALPHAS = 256;

static void CheckCutOuts(const char* game, const std::string& addon, const Packs& packs, float cutoff, float other_cutoff, size_t expected) {
  const std::set<uint32_t> registered = Registered(addon);
  const std::set<uint32_t> shaders = packs.Loaded(R"([_\\]rigid\w*\.hlsl_ps_ps30_gbuffer_(alpha_test|shroud|unlit))");
  CHECK(shaders.size() == expected, "%s: %zu alpha-testing rigid G-buffer shaders in the packs, %zu known", game, shaders.size(), expected);
  std::vector<float> ramp(ALPHAS * 4);
  for (UINT x = 0; x < ALPHAS; ++x) ramp[(x * 4) + 3] = static_cast<float>(x) / 255.f;
  const auto ramp_view = Texture(ALPHAS, 1, 1, ramp);
  const auto white = Texture(1, 1, 1, {1.f, 1.f, 1.f, 1.f});
  const D3D11_SAMPLER_DESC point_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
      .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  ComPtr<ID3D11SamplerState> point;
  device->CreateSamplerState(&point_desc, &point);
  size_t solid = 0;
  size_t apart_shaders = 0;
  size_t blind = 0;
  size_t other_apart = 0;
  size_t without_camera = 0;
  for (const uint32_t hash : shaders) {
    const std::string code = packs.Bytes(hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    ComPtr<ID3D11PixelShader> pixel_shader;
    if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))
        || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader))) {
      CHECK(false, "%s %08X: no shader", game, hash);
      continue;
    }
    // TEXCOORD0: the place in the world, a face of z 0 below the camera; TEXCOORD5.w: the object's fade in thousandths, whole here.
    const auto vertex_shader = VertexShaderFor(reflection.Get(), [](UINT, const D3D11_SIGNATURE_PARAMETER_DESC& parameter) {
      switch (parameter.SemanticIndex) {
        case 0:  return "float4(uv, 0, 1)";
        case 1:  return "float4(uv, 0, 0)";
        default: return "float4(1, 1, 1, 1000)";
      }
    });
    CHECK(vertex_shader, "%s %08X: no vertex shader", game, hash);
    context->ClearState();
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    for (UINT slot = 0; slot < 16; ++slot) {
      context->PSSetShaderResources(slot, 1, (slot == 0) ? ramp_view.GetAddressOf() : white.GetAddressOf());
      context->PSSetSamplers(slot, 1, point.GetAddressOf());
    }
    D3D11_SHADER_INPUT_BIND_DESC camera = {};
    if (SUCCEEDED(reflection->GetResourceBindingDescByName("camera_VS_PS", &camera))) {
      std::vector<float> camera_constants(64 * 4);
      std::ranges::copy(std::array{0.5f, 0.5f, 100.f}, camera_constants.begin());  // camera_position
      BindConstants(camera.BindPoint, camera_constants, false);
    } else {
      ++without_camera;
    }
    const std::vector<float> drawn = Draw(ALPHAS, 1);
    CHECK(drawn.size() == ALPHAS * 4, "%s %08X: no picture", game, hash);
    if (drawn.empty()) continue;
    const bool masked = registered.contains(hash);
    size_t discarded = 0;
    size_t apart = 0;
    for (UINT x = 0; x < ALPHAS; ++x) {
      const bool hole = drawn[x * 4] == UNTOUCHED;
      const float alpha = ramp[(x * 4) + 3];
      discarded += hole ? 1 : 0;
      apart += (hole != (masked && alpha < cutoff)) ? 1 : 0;
      other_apart += (hole != (alpha < other_cutoff)) ? 1 : 0;
    }
    solid += masked ? 0 : 1;
    apart_shaders += (apart != 0) ? 1 : 0;
    if (apart != 0 && apart_shaders <= 3) std::printf("  %s %08X: %zu of 256 alphas apart, the game cuts %zu\n", game, hash, apart, discarded);
    if (discarded == 0 || discarded == ALPHAS) ++blind;
  }
  const size_t strangers = std::ranges::count_if(registered, [&](uint32_t hash) { return !shaders.contains(hash); });
  std::printf("1 %s: %zu shaders with holes, solid in the rays %zu, apart from the game %zu; listed but none of them %zu; control: at %.2f %zu alphas apart in all\n",
              game, shaders.size(), solid, apart_shaders, strangers, other_cutoff, other_apart);
  CHECK(without_camera == 1, "%s: %zu shaders without the camera, only the self-lit one has none", game, without_camera);
  CHECK(apart_shaders == 0, "%s: the rays' holes are not the game's", game);
  CHECK(strangers == 0, "%s: a listed shader without an alpha test", game);
  CHECK(blind == 0, "%s: %zu shaders cut nothing or everything", game, blind);
  CHECK(other_apart == shaders.size() * 38, "%s: the control's alphas", game);
}

static void CheckBlood(const Packs& packs, const std::string& ours) {
  constexpr UINT SIDE = 256;
  constexpr int DRAWS = 24;
  constexpr std::array<float, 3> SLIDERS = {1.f, 3.f, 6.f};
  const std::set<uint32_t> shaders = packs.Loaded(R"(vfx_library_blood_\w+\.hlsl_ps_ps30_main)");
  CHECK(shaders.size() == 18, "%zu blood splash shaders", shaders.size());
  std::array<size_t, 3> wrong = {};
  size_t replaced = 0;
  for (const uint32_t hash : shaders) {
    const std::string game_code = packs.Bytes(hash);
    const std::string our_code = Load(std::format("{}/{:08X}.cso", ours, hash));
    replaced += our_code.empty() ? 0 : 1;
    const std::string& drawn_code = (our_code.empty() ? game_code : our_code);
    ComPtr<ID3D11ShaderReflection> reflection;
    ComPtr<ID3D11PixelShader> game_shader;
    ComPtr<ID3D11PixelShader> drawn_shader;
    if (game_code.empty() || FAILED(D3DReflect(game_code.data(), game_code.size(), IID_PPV_ARGS(&reflection)))
        || FAILED(device->CreatePixelShader(game_code.data(), game_code.size(), nullptr, &game_shader))
        || FAILED(device->CreatePixelShader(drawn_code.data(), drawn_code.size(), nullptr, &drawn_shader))) {
      CHECK(false, "blood %08X: no shader", hash);
      continue;
    }
    const auto vertex_shader = VertexShaderFor(reflection.Get(), [](UINT i, const D3D11_SIGNATURE_PARAMETER_DESC&) { return std::format("Any({}, id)", i); });
    CHECK(vertex_shader, "blood %08X: no vertex shader", hash);
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::array<size_t, 3> off = {};
    size_t lit = 0;
    size_t nans = 0;
    for (int seed = 0; seed < DRAWS; ++seed) {
      std::mt19937 random((seed * 977) + 5);
      std::uniform_real_distribution<float> any(0.f, 1.f);
      context->ClearState();
      BindConstants(0, {static_cast<float>(seed)}, true);
      for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bind = {};
        reflection->GetResourceBindingDesc(i, &bind);
        if (bind.Type == D3D_SIT_CBUFFER) {
          D3D11_SHADER_BUFFER_DESC buffer = {};
          reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer);
          constexpr std::array<float, 4> SCALES = {0.2f, 1.f, 4.f, 40.f};
          std::vector<float> values(buffer.Size / 4);
          for (float& value : values) value = (any(random) - ((seed % 2 != 0) ? 0.3f : 0.f)) * SCALES[seed % 4];
          BindConstants(bind.BindPoint, values, false);
        } else if (bind.Type == D3D_SIT_SAMPLER) {
          const D3D11_SAMPLER_DESC linear = {
              .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
              .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
              .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
              .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
              .MaxLOD = D3D11_FLOAT32_MAX,
          };
          ComPtr<ID3D11SamplerState> sampler;
          device->CreateSamplerState(&linear, &sampler);
          context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
        } else {
          CHECK(bind.Type == D3D_SIT_TEXTURE && (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D || bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE),
                "blood %08X: input %s", hash, bind.Name);
          const UINT slices = (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) ? 6 : 1;
          std::vector<float> texels(size_t{32} * 32 * slices * 4);
          for (float& texel : texels) texel = any(random) * ((seed % 3 == 2) ? 3.f : 1.f);
          context->PSSetShaderResources(bind.BindPoint, 1, Texture(32, 32, slices, texels).GetAddressOf());
        }
      }
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(game_shader.Get(), nullptr, 0);
      const std::vector<float> game = Draw(SIDE, SIDE);
      context->PSSetShader(drawn_shader.Get(), nullptr, 0);
      for (size_t slider = 0; slider < SLIDERS.size(); ++slider) {
        std::vector<float> injected(sizeof(ShaderInjectData) / sizeof(float), 1.f);
        injected[offsetof(ShaderInjectData, vfxbloodsplash) / sizeof(float)] = SLIDERS[slider];
        BindConstants(13, injected, false);
        const std::vector<float> drawn = Draw(SIDE, SIDE);
        for (size_t texel = 0; texel < game.size(); texel += 4) {
          bool same = true;
          for (size_t channel = 0; channel < 4; ++channel) {
            const float value = game[texel + channel];
            if (!std::isfinite(value)) {
              ++nans;
              continue;
            }
            // The 8-bit target clamped the game's alpha.
            const float wanted = (channel == 3) ? std::clamp(value, 0.f, 1.f) : value * SLIDERS[slider];
            same = same && std::fabs(drawn[texel + channel] - wanted) <= 1e-3f * std::fmax(std::fabs(wanted), 0.01f);
          }
          off[slider] += same ? 0 : 1;
          lit += (slider == 0 && std::fabs(game[texel]) > 1e-4f) ? 1 : 0;
        }
      }
    }
    for (size_t slider = 0; slider < SLIDERS.size(); ++slider) wrong[slider] += (off[slider] != 0) ? 1 : 0;
    std::printf("  blood %08X %s: %zu lit of %zu, NaN %zu, texels apart at 1: %zu, at 3: %zu, at 6: %zu\n", hash, our_code.empty() ? "the game's" : "ours      ",
                lit, size_t{SIDE} * SIDE * DRAWS, nans, off[0], off[1], off[2]);
    CHECK(lit != 0 && nans == 0, "blood %08X: a blind draw", hash);
  }
  std::printf("2 blood: %zu shaders, %zu ours; wrong at slider 1: %zu, at 3: %zu, at 6: %zu\n", shaders.size(), replaced, wrong[0], wrong[1], wrong[2]);
  CHECK(std::ranges::all_of(wrong, [](size_t count) { return count == 0; }), "the slider does not reach every blood splash");
}

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  const auto adapter = tw_test::Adapter();
  if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  const std::string dumps = argv[3];
  const Packs rome2 = ReadPacks({dumps + "/dump_shader_twrome2_pack", std::string(argv[4]) + "/rome2"});
  CheckCutOuts("Rome II", argv[1], rome2, 0.35f, 0.5f, 56);
  CheckCutOuts("Thrones", argv[2], ReadPacks({dumps + "/dump_shader_twthronesofbritannia_pack", std::string(argv[4]) + "/thrones"}), 0.5f, 0.35f, 54);
  CheckBlood(rome2, argv[5]);
  CHECK(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
