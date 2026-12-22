// Ryse's pixel shader permutations of ShaderCache.pak that no frame trace has shown yet (the tone mapper without its
// colour chart, SSDO without the terrain, the 13 sun shadow masks of the other shadow settings, the other TAA), and the
// passes their files share code with, on the graphics card: the add-on's built shader at the game's own settings
// (Rendering Mode SDR, the game's SSDO, Sun Shadow Softness 0) against the game's bytes, with the same constants, textures
// and samplers. Both shaders' inputs come from the game's own reflection: the vertex shader is written from its input
// signature, each constant by its name (NamedConstants; the rest fixed pseudo-random values), each texture by its name.
// Compared as the game's 8-bit targets hold them (0 - 1).
// Bars, set before the first run: the tone mapper and TAA within 1 / 1024 everywhere (a quarter of an 8-bit step); SSDO and
// the masks, whose depth comparisons jump, over 1 / 255 on at most 0.01 % of the pixels. The game's picture must not be flat
// (over 0.1 between its darkest and brightest value).
// Controls: the row's own setting must change the picture on over 1 % of the pixels (HDR; the rays' AO in SSDO's place;
// Sun Shadow Softness 1 degree). The other TAA on a still highlight of 4 x Paper White (encoded 2): the game's pulls the
// history down to Paper White over the frames and holds it there (a history at 1 stays 1), with HDR it stays 2 from both.
// Arguments: the repository (its build's csos), the screen's width and height, then the folders with the game's
// 0x<hash>.ps_5_0.cso files. All only read.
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
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

enum class Family : uint8_t { TONE, TAA, SSDO, MASK };

struct Case {
  const char* hash;
  const char* name;
  Family family;
};

constexpr std::array CASES = {
    Case{"0xB9B672AA", "tonemap00", Family::TONE},
    Case{"0xC3970136", "tonemap01", Family::TONE},
    Case{"0x6A057F66", "taa01", Family::TAA},
    Case{"0xA65B60AF", "ssdo02", Family::SSDO},
    Case{"0x06EE6A8E", "ssdo03", Family::SSDO},
    Case{"0xE9264ADE", "sunshadow00", Family::MASK},
    Case{"0xB5DC6E36", "sunshadow01", Family::MASK},
    Case{"0xF2B4EF30", "sunshadow02", Family::MASK},
    Case{"0xF864A048", "sunshadow03", Family::MASK},
    Case{"0xF81C7168", "sunshadow04", Family::MASK},
    Case{"0x2324CF7A", "sunshadow05", Family::MASK},
    Case{"0x3017167D", "sunshadow06", Family::MASK},
    Case{"0x34BADB04", "sunshadow07", Family::MASK},
    Case{"0x361344F1", "sunshadow08", Family::MASK},
    Case{"0x3D8309D7", "sunshadow09", Family::MASK},
    Case{"0x51BA8CEA", "sunshadow10", Family::MASK},
    Case{"0x64E43791", "sunshadow11", Family::MASK},
    Case{"0x954DEA3C", "sunshadow13", Family::MASK},
    Case{"0xAB2EF5E5", "sunshadow14", Family::MASK},
    Case{"0xC3C994D9", "sunshadow15", Family::MASK},
    Case{"0xC7EEE343", "sunshadow16", Family::MASK},
    Case{"0xD52F4576", "sunshadow17", Family::MASK},
    Case{"0xD8BC3AE2", "sunshadow18", Family::MASK},
};

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  std::exit(2);
}

// Fixed pseudo-random, 0 - 1.
float Random(uint32_t* seed) {
  *seed = (*seed * 1664525u) + 1013904223u;
  return static_cast<float>(*seed >> 8) / 16777216.f;
}

// The constants whose values the picture hangs on; {} = pseudo-random.
std::vector<float> NamedConstants(std::string_view name, Family family, float width, float height) {
  static const std::map<std::string_view, std::vector<float>> NAMED = {
      // The tone mapper (test/tw_ryse_tonemap's).
      {"HDRParams1", {0.1f, 0.f, 0.f, 0.f}},
      {"HDRColorBalance", {1.f, 0.98f, 0.95f, 1.1f}},
      {"SunShafts_SunCol", {1.f, 0.85f, 0.6f, 1.f}},
      {"HDREyeAdaptation", {0.f, 0.25f, 8.f, 0.f}},
      {"HDRFilmCurve", {0.22f, 0.3f, 0.01f, 11.2f}},
      {"HDRParams0", {1.f, 0.f, 0.f, 0.f}},
      {"HDRBloomColor", {0.15f, 0.15f, 0.15f, 0.f}},
      {"HDRParams2", {0.f, 1.f, 1.f, 0.f}},
      // The TAA: the last frame's camera a little beside this one (positions = uv, plus the offset), its row 3 the w.
      {"mViewProjPrev", {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.001f, 0.002f, 0.f, 1.f}},
      {"vParams", {0.5f, 0.f, 1.f, 12.f}},
      {"WorldViewPos", {0.0005f, 0.0003f, 0.f, 0.f}},
      // SSDO: a camera turned by 30 degrees, 90 degrees across, 1000 m far, radii that span some 10 - 100 pixels.
      {"SSDO_CameraMatrix", {0.8660254f, 0.f, 0.5f, 0.f, 0.f, 1.f, 0.f, 0.f, -0.5f, 0.f, 0.8660254f, 0.f}},
      {"SSDO_CameraMatrixInv", {0.8660254f, 0.f, -0.5f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.5f, 0.f, 0.8660254f, 0.f}},
      {"PS_NearFarClipDist", {0.25f, 1000.f, 0.001f, 4.f}},
      {"SSDOParams", {0.004f, 0.007f, 0.002f, 0.1f}},
      {"ViewSpaceParams", {2.f, -1.125f, -1.f, 0.5625f}},
      // The sun masks: the screen onto the cascade's map (TextureOf's depthMapSampler0), its depth 0.3 - 0.65.
      {"vWBasisX", {1.f, 0.f, 0.1f, 0.f}},
      {"vWBasisY", {0.f, 1.f, 0.05f, 0.f}},
      {"vWBasisZ", {0.f, 0.f, 0.2f, 0.f}},
      {"vCamPos", {0.f, 0.f, 0.3f, 1.f}},
      {"fDepthTestBias", {0.001f, 0.001f, 0.001f, 0.001f}},
      {"vInvShadowMapSize", {1.f / 1024.f, 1.f / 1024.f, 1.f / 1024.f, 1.f / 1024.f}},
      {"fKernelRadius", {3.f, 0.7f, 3.f, 3.f}},
      {"KernelAdjustmentParams", {0.5f, 2.f, 1.5f, 1.f}},
      {"fShadowFadingDist", {1.f, 1.f, 1.f, 1.f}},
      {"BlendInfo", {0.f, 0.f, 0.3f, 2.f}},
      {"fOneDivFarDist", {0.9f, 0.9f, 0.9f, 0.9f}},
  };
  if (name == "PS_ScreenSize") {
    // The TAA's: half a pixel in zw (its four neighbours between the texels, as CryEngine's).
    const float scale = (family == Family::TAA) ? 0.5f : 1.f;
    return {width, height, scale / width, scale / height};
  }
  if (name == "vBasisMagnitudes") return {1.f / width, 1.f / height, 1.f, 0.f};
  const auto found = NAMED.find(name);
  return (found != NAMED.end()) ? found->second : std::vector<float>{};
}

struct Picture {
  UINT width;
  UINT height;
  std::vector<std::array<float, 4>> texels;
};

template <typename Function>
Picture Fill(UINT width, UINT height, const Function& function) {
  Picture picture = {.width = width, .height = height, .texels = std::vector<std::array<float, 4>>(size_t{width} * height)};
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      picture.texels[(size_t{y} * width) + x] = function((static_cast<float>(x) + 0.5f) / static_cast<float>(width),
                                                         (static_cast<float>(y) + 0.5f) / static_cast<float>(height));
    }
  }
  return picture;
}

// A smooth wave, 0 - 1.
float Wave(float u, float v, float across, float down, float phase) {
  return 0.5f + (0.25f * std::sin((across * u) + phase)) + (0.25f * std::cos((down * v) + (0.7f * phase)));
}

// The game's texture `name`; `history` (0: none): the TAA's colour a still 2 (its encoded 4 x Paper White), its history this.
Picture TextureOf(std::string_view name, Family family, float history) {
  const auto depth = [](float middle, float bumps) {
    // A slope with bumps and steps (edges for the comparisons and SSDO's occluders).
    return Fill(1024, 1024, [=](float u, float v) {
      const float step = (std::fmod((u * 7.f) + (v * 3.f), 1.f) > 0.6f) ? 0.5f : 0.f;
      const float value = middle * (1.f + (bumps * (Wave(u, v, 40.f, 31.f, 0.3f) - 0.5f + step - 0.25f)));
      return std::array<float, 4>{value, value, value, value};
    });
  };
  if (family == Family::MASK) {
    if (name == "sceneDepthSampler") {
      return Fill(1024, 1024, [](float u, float v) {
        const float value = 0.75f + (0.2f * Wave(u, v, 9.f, 7.f, 1.f));
        return std::array<float, 4>{value, value, value, value};
      });
    }
    if (name == "sRotSampler") {
      uint32_t seed = 7;
      return Fill(64, 64, [&seed](float, float) {
        const float angle = 6.2831853f * Random(&seed);
        return std::array<float, 4>{std::cos(angle), std::sin(angle), 0.f, 0.f};
      });
    }
    if (name == "depthMapSampler0") return depth(0.5f, 0.6f);
    return Fill(512, 512, [](float u, float v) {
      const float value = Wave(u, v, 25.f, 19.f, 2.f);
      return std::array<float, 4>{value, value, value, value};
    });
  }
  if (family == Family::SSDO) {
    if (name == "_tex0") {
      // Normals, encoded.
      return Fill(1024, 1024, [](float u, float v) {
        const std::array<float, 3> normal = {Wave(u, v, 20.f, 9.f, 0.f) - 0.5f, Wave(u, v, 8.f, 23.f, 1.f) - 0.5f, -1.f};
        const float length = std::hypot(normal[0], normal[1], normal[2]);
        return std::array<float, 4>{0.5f + (0.5f * normal[0] / length), 0.5f + (0.5f * normal[1] / length), 0.5f + (0.5f * normal[2] / length), 1.f};
      });
    }
    return depth(0.012f, 0.05f);
  }
  if (family == Family::TAA) {
    if (name == "_tex0" || name == "_tex1") {
      if (history != 0.f) {
        const float value = (name == "_tex0") ? 2.f : history;
        return Fill(4, 4, [value](float, float) { return std::array<float, 4>{value, value, value, 1.f}; });
      }
      const float phase = (name == "_tex0") ? 0.f : 0.4f;
      return Fill(1920, 1080, [phase](float u, float v) {
        return std::array<float, 4>{Wave(u, v, 300.f, 210.f, phase), Wave(u, v, 70.f, 400.f, 1.f + phase), Wave(u, v, 160.f, 90.f, 2.f + phase), 1.f};
      });
    }
    if (name == "_tex3") {
      // The packed velocity: none (0: the camera's) on half the screen, small ones on the rest.
      return Fill(256, 256, [](float u, float v) {
        if (u < 0.5f) return std::array<float, 4>{};
        return std::array<float, 4>{0.498039216f + (0.04f * (Wave(u, v, 30.f, 10.f, 0.f) - 0.5f)), 0.498039216f + (0.04f * (Wave(u, v, 12.f, 25.f, 1.f) - 0.5f)), 0.f, 0.f};
      });
    }
    return Fill(256, 256, [](float u, float v) {
      const float value = 0.98f + (0.02f * Wave(u, v, 15.f, 12.f, 0.f));
      return std::array<float, 4>{value, value, value, value};
    });
  }
  // The tone mapper: the scene an exposure ramp (2^-10 to 2^8) in four hues, the rest as test/tw_ryse_tonemap has it.
  if (name == "baseMap") {
    constexpr std::array<std::array<float, 3>, 4> HUES = {{{1.f, 1.f, 1.f}, {1.f, 0.35f, 0.08f}, {0.12f, 0.3f, 1.f}, {0.2f, 1.f, 0.3f}}};
    return Fill(2048, 4, [&](float u, float v) {
      const float level = std::exp2(-10.f + (18.f * u));
      const auto& hue = HUES[static_cast<size_t>(v * 4.f)];
      return std::array<float, 4>{level * hue[0], level * hue[1], level * hue[2], 1.f};
    });
  }
  const auto flat = [](std::array<float, 4> value) { return Picture{.width = 1, .height = 1, .texels = {value}}; };
  if (name == "lumMap") return flat({0.25f, 0.f, 0.f, 0.f});
  if (name == "bloomMap0") return flat({0.04f, 0.03f, 0.02f, 1.f});
  if (name == "_tex3") return flat({0.f, 0.f, 1.f, 1.f});
  if (name == "vignettingMap") return flat({0.9f, 0.9f, 0.9f, 1.f});
  if (name == "sunshaftsMap") return flat({0.2f, 0.18f, 0.12f, 1.f});
  // The 16^3 colour chart, unwrapped, slightly graded.
  return Fill(256, 16, [](float u, float v) {
    const auto x = static_cast<int>(u * 256.f);
    return std::array<float, 4>{std::pow(static_cast<float>(x % 16) / 15.f, 1.1f), static_cast<float>(static_cast<int>(v * 16.f)) / 15.f,
                                std::min(static_cast<float>(x / 16) / 15.f * 1.05f, 1.f), 1.f};
  });
}

// A full-screen vertex shader with the outputs `reflection`'s input signature reads: the position, else the screen's uv in
// xy and again in zw (as positions and rays: a smooth plane).
std::string VertexShader(ID3D11ShaderReflection* reflection) {
  D3D11_SHADER_DESC shader = {};
  reflection->GetDesc(&shader);
  std::string outputs;
  std::string writes;
  for (UINT index = 0; index < shader.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    const int components = std::popcount(static_cast<unsigned>(input.Mask));
    outputs += std::format("  float{} v{} : {}{};\n", components, index, input.SemanticName, input.SemanticIndex);
    const bool position = input.SystemValueType == D3D_NAME_POSITION;
    writes += std::format("  o.v{} = (float{}){};\n", index, components,
                          position ? "float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f)" : "float4(uv, uv)");
  }
  return "struct Output {\n" + outputs + "};\nOutput main(uint id : SV_VertexID) {\n  const float2 uv = float2((id << 1) & 2, id & 2);\n  Output o;\n"
         + writes + "  return o;\n}\n";
}

struct Difference {
  float worst = 0.f;
  size_t over = 0;        // pixels over 1 / 255 in some channel
  size_t not_finite = 0;  // in one of the two only
};

Difference Compare(const std::vector<std::array<float, 4>>& a, const std::vector<std::array<float, 4>>& b) {
  Difference difference;
  for (size_t index = 0; index < a.size(); ++index) {
    float worst = 0.f;
    for (size_t channel = 0; channel < 4; ++channel) {
      const float left = a[index][channel];
      const float right = b[index][channel];
      if (std::isfinite(left) != std::isfinite(right)) ++difference.not_finite;
      if (!std::isfinite(left) || !std::isfinite(right)) continue;
      worst = std::max(worst, std::abs(std::clamp(left, 0.f, 1.f) - std::clamp(right, 0.f, 1.f)));
    }
    difference.worst = std::max(difference.worst, worst);
    difference.over += (worst > 1.f / 255.f) ? 1 : 0;
  }
  return difference;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("usage: ryse_permutations.exe <repository> <width> <height> <folder with the game's csos> ...\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const auto width = static_cast<UINT>(std::atoi(argv[2]));
  const auto height = static_cast<UINT>(std::atoi(argv[3]));

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(),
                         nullptr, context.GetAddressOf()),
       "device");
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  D3D11_TEXTURE2D_DESC staging_desc = target_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> target_view;
  Need(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf()), "target");
  Need(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()), "staging");
  Need(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf()), "target view");

  const auto make_buffer = [&](const void* data, size_t bytes) {
    std::vector<uint8_t> padded((bytes + 15) & ~size_t{15}, 0);
    std::memcpy(padded.data(), data, bytes);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> buffer;
    Need(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constant buffer");
    return buffer;
  };

  for (const Case& test : CASES) {
    std::vector<char> game;
    for (int index = 4; index < argc && game.empty(); ++index) {
      game = ReadFile(std::filesystem::path(argv[index]) / (std::string(test.hash) + ".ps_5_0.cso"));
    }
    const auto built = ReadFile(repository / "build/rysesonofrome.include/embed" / (std::string(test.hash) + ".cso"));
    if (game.empty() || built.empty()) {
      std::printf("%s: missing %s\n", test.name, game.empty() ? "the game's cso" : "the build's cso");
      ++failures;
      continue;
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    Need(D3DReflect(game.data(), game.size(), IID_PPV_ARGS(reflection.GetAddressOf())), "reflection");
    const std::string vertex_source = VertexShader(reflection.Get());
    ComPtr<ID3DBlob> vertex_code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(vertex_source.data(), vertex_source.size(), "vs", nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_code.GetAddressOf(),
                          errors.GetAddressOf()))) {
      std::printf("vs: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return 2;
    }
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11PixelShader> game_shader;
    ComPtr<ID3D11PixelShader> built_shader;
    Need(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()), "vs");
    Need(device->CreatePixelShader(game.data(), game.size(), nullptr, game_shader.GetAddressOf()), "the game's ps");
    Need(device->CreatePixelShader(built.data(), built.size(), nullptr, built_shader.GetAddressOf()), "the built ps");

    // What the game's shader reads.
    D3D11_SHADER_DESC shader_desc = {};
    reflection->GetDesc(&shader_desc);
    std::array<ComPtr<ID3D11SamplerState>, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers;
    std::map<UINT, std::string> textures;
    std::vector<uint8_t> constants;
    std::vector<uint32_t> turned;  // TexGen2's m33 (byte offsets): its blend on or off
    uint32_t seed = 99;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_TEXTURE) {
        textures[bind.BindPoint] = bind.Name;
      } else if (bind.Type == D3D_SIT_SAMPLER) {
        const bool compares = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
        const D3D11_TEXTURE_ADDRESS_MODE address = (std::string_view(bind.Name) == "sRotSampler") ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        const D3D11_SAMPLER_DESC desc = {.Filter = compares ? D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                         .AddressU = address, .AddressV = address, .AddressW = address,
                                         .ComparisonFunc = compares ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_NEVER,
                                         .MaxLOD = D3D11_FLOAT32_MAX};
        Need(device->CreateSamplerState(&desc, samplers[bind.BindPoint].GetAddressOf()), "sampler");
      } else if (bind.Type == D3D_SIT_CBUFFER) {
        CHECK(bind.BindPoint == 0 && constants.empty());
        auto* buffer = reflection->GetConstantBufferByName(bind.Name);
        D3D11_SHADER_BUFFER_DESC buffer_desc = {};
        buffer->GetDesc(&buffer_desc);
        constants.resize(buffer_desc.Size);
        for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
          D3D11_SHADER_VARIABLE_DESC variable_desc = {};
          buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
          const bool kernel = std::string_view(variable_desc.Name) == "irreg_kernel_2d";
          std::vector<float> values = NamedConstants(variable_desc.Name, test.family, static_cast<float>(width), static_cast<float>(height));
          while (values.size() < variable_desc.Size / 4) {
            const float value = Random(&seed);
            values.push_back(kernel ? (2.f * value) - 1.f : 0.1f + (0.8f * value));
          }
          std::memcpy(constants.data() + variable_desc.StartOffset, values.data(), variable_desc.Size);
          if (std::string_view(variable_desc.Name) == "TexGen2") turned.push_back(variable_desc.StartOffset + 60);
        }
      }
    }

    const auto draw = [&](ID3D11PixelShader* shader, const ShaderInjectData& injection, float history, bool blend) {
      std::vector<uint8_t> used = constants;
      for (const uint32_t offset : turned) {
        const float value = blend ? 1.f : 0.f;
        std::memcpy(used.data() + offset, &value, 4);
      }
      const auto batch = make_buffer(used.data(), used.size());
      const auto settings = make_buffer(&injection, sizeof(injection));
      context->ClearState();
      static std::map<std::string, ComPtr<ID3D11ShaderResourceView>> made;
      for (const auto& [slot, name] : textures) {
        auto& view = made[std::format("{} {} {}", static_cast<int>(test.family), name, history)];
        if (!view) {
          const Picture picture = TextureOf(name, test.family, history);
          const D3D11_TEXTURE2D_DESC desc = {.Width = picture.width, .Height = picture.height, .MipLevels = 1, .ArraySize = 1,
                                             .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
                                             .BindFlags = D3D11_BIND_SHADER_RESOURCE};
          // The shadow map alone needs a format the comparison sampler reads.
          const bool compared = name == "depthMapSampler0";
          std::vector<float> reds;
          D3D11_TEXTURE2D_DESC used_desc = desc;
          D3D11_SUBRESOURCE_DATA initial = {.pSysMem = picture.texels.data(), .SysMemPitch = picture.width * 16};
          if (compared) {
            for (const auto& texel : picture.texels) reds.push_back(texel[0]);
            used_desc.Format = DXGI_FORMAT_R32_FLOAT;
            initial = {.pSysMem = reds.data(), .SysMemPitch = picture.width * 4};
          }
          ComPtr<ID3D11Texture2D> texture;
          Need(device->CreateTexture2D(&used_desc, &initial, texture.GetAddressOf()), "texture");
          Need(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "texture view");
        }
        context->PSSetShaderResources(slot, 1, view.GetAddressOf());
      }
      for (UINT slot = 0; slot < samplers.size(); ++slot) context->PSSetSamplers(slot, 1, samplers[slot].GetAddressOf());
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(shader, nullptr, 0);
      context->PSSetConstantBuffers(0, 1, batch.GetAddressOf());
      context->PSSetConstantBuffers(13, 1, settings.GetAddressOf());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
      context->Draw(3, 0);
      context->CopyResource(staging.Get(), target.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
      std::vector<std::array<float, 4>> pixels(size_t{width} * height);
      for (UINT y = 0; y < height; ++y) {
        std::memcpy(pixels.data() + (size_t{y} * width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * 16);
      }
      context->Unmap(staging.Get(), 0);
      return pixels;
    };

    // The page's neutral values; the game's own look (HDR 0, its SSDO, its shadow filter).
    ShaderInjectData injection = {};
    injection.peak_white_nits = 1000.f;
    injection.diffuse_white_nits = 203.f;
    injection.graphics_white_nits = 203.f;
    injection.swap_chain_encoding = 1.f;
    for (float* multiplier : {&injection.bloom, &injection.vignette, &injection.sun_shafts, &injection.lens_flare, &injection.film_grain,
                              &injection.ext_exposure, &injection.ext_highlights, &injection.ext_shadows, &injection.ext_contrast,
                              &injection.ext_saturation, &injection.ext_highlight_saturation}) {
      *multiplier = 1.f;
    }
    const auto pixel_count = static_cast<double>(size_t{width} * height);
    for (const bool blend : {true, false}) {
      if (!blend && turned.empty()) continue;
      const auto game_pixels = draw(game_shader.Get(), injection, 0.f, blend);
      const Difference same = Compare(game_pixels, draw(built_shader.Get(), injection, 0.f, blend));
      std::array<float, 2> range = {1.f, 0.f};
      for (const auto& pixel : game_pixels) {
        const auto [low, high] = std::minmax({pixel[0], pixel[1], pixel[2]});
        range[0] = std::min(range[0], low);
        range[1] = std::max(range[1], high);
      }
      ShaderInjectData changed = injection;
      if (test.family == Family::TONE || test.family == Family::TAA) changed.hdr = 1.f;
      if (test.family == Family::SSDO) changed.ao_method = 2.f;
      if (test.family == Family::MASK) changed.sun_shadow_softness = 1.f;
      const Difference control = Compare(game_pixels, draw(built_shader.Get(), changed, 0.f, blend));
      std::printf("%-12s %s%s worst %.2g, over 1/255 on %.5f %%, not finite in one %zu; the game's picture %.2f - %.2f; its row on changes %.1f %%\n",
                  test.name, test.hash, turned.empty() ? "" : (blend ? " blended" : " whole"), same.worst, 100.0 * static_cast<double>(same.over) / pixel_count,
                  same.not_finite, range[0], range[1], 100.0 * static_cast<double>(control.over) / pixel_count);
      CHECK(same.not_finite == 0);
      CHECK(range[1] - range[0] > 0.1f);
      if (test.family == Family::TONE || test.family == Family::TAA) {
        CHECK(same.worst <= 1.f / 1024.f);
      } else {
        CHECK(static_cast<double>(same.over) <= 1e-4 * pixel_count);
      }
      // The TAA's row changes only what lies above Paper White: the highlight below.
      if (test.family != Family::TAA) CHECK(static_cast<double>(control.over) > 0.01 * pixel_count);
      if (test.family == Family::TAA) {
        const auto next = [&](ID3D11PixelShader* shader, const ShaderInjectData& settings, float history) {
          return draw(shader, settings, history, blend)[size_t{width} * (height / 2)][0];
        };
        const std::array<float, 2> game_next = {next(game_shader.Get(), injection, 1.f), next(game_shader.Get(), injection, 2.f)};
        const std::array<float, 2> ours_next = {next(built_shader.Get(), changed, 1.f), next(built_shader.Get(), changed, 2.f)};
        std::printf("%-12s a still highlight of 2, its history 1 / 2: the game's next %.4f / %.4f, ours with HDR %.4f / %.4f\n", test.name,
                    game_next[0], game_next[1], ours_next[0], ours_next[1]);
        CHECK(std::abs(game_next[0] - 1.f) < 1e-4f && game_next[1] < 1.99f);
        CHECK(std::abs(ours_next[0] - 2.f) < 1e-3f && std::abs(ours_next[1] - 2.f) < 1e-3f);
      }
    }
  }
  std::printf("%s: %d failure(s)\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
