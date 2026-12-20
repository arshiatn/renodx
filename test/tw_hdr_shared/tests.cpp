// The Total War add-ons' shared HDR code (src/games/twattila) as fxc compiles it with the build's flags (shared_hdr.hlsl).
// Bars set before the first run (12-20); the 1e-5 of part 2 was set after it:
// 1. PsychoV31's Gamut Compression (R-2336 S3) over a grid of BT.709 colours (-0.5 - 100 a channel) x 6 slider sets: at 0
//    and at 1 (the default) every output bit the old code's (the control: any value above 0 fits the whole way).
// 2. Between them the slider blends: how far a colour stays outside the target gamut (its most negative channel over its
//    largest, in the target's primaries) falls by at most 5 % at slider 0.01 and never rises by more than 0.001 from one
//    value to the next, for every colour more than 1 % outside at 0. The control must miss the first (over 90 % gone).
//    Printed, as the display gets them (HdrToFrame, then the swap chain proxy's own pass): how many colours the change moves
//    by more than 0.001 of Paper White at each value (the pass's PQ in single precision is off by up to 0.0005), the largest
//    move in a channel, on HDR10 in 10-bit codes too.
//    First run (12-20): 20.13 % at 0.01. The slider also drives PsychoV31's own compression (custom_psychotm_test31, upstream's
//    code), which runs before the fit and is not this check's subject. So the 5 % is now measured from V31's output at the
//    same slider without the fit (the third shader), whose own share is printed beside it; and the blend is checked itself:
//    each channel within 1e-5 of its magnitude (at least 1) of slider x the old code + (1 - slider) x that output.
//    V31's own compression is a blend too (bar set before its first run): with Saturation 2, whose colours have no shift that
//    reads the slider, that output is within 1e-4 of the blend of its own values at 0 and 1. Control: the old code's misses it.
// 3. The bloom's tap (R-2337d S12): Rendering Mode SDR the game's own (every bit of its sampler's), the HDR modes the
//    cubic B-spline's every bit. Control: the cubic one, which SDR read before, must differ from the game's tap.
// 4. PsychoV35's presets (R-2336 N7): Defaults gives the 13 values it gave when they were written out beside the rows.
// hdr_shared.exe <v31 cso> <v31 control cso> <v31 without the fit cso> <proxy cso> <bloom cso>; exit code 0 when every check holds.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "src/games/twattila/psycho35_settings.hpp"
#include "src/games/twattila/shared.h"

#include "../tw_device.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "tw_hdr_shared";

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static std::vector<Float4> Run(const std::filesystem::path& path, const ShaderInjectData& settings, const std::vector<Float4>& cases,
                               UINT results_per_case, ID3D11ShaderResourceView* texture, ID3D11SamplerState* sampler) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> code = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  REQUIRE(!code.empty());
  ComPtr<ID3D11ComputeShader> shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)));
  const auto count = static_cast<UINT>(cases.size());
  const auto output_bytes = static_cast<UINT>(count * results_per_case * sizeof(Float4));

  std::vector<char> constants((sizeof(ShaderInjectData) + 15) / 16 * 16);
  std::memcpy(constants.data(), &settings, sizeof(settings));
  const D3D11_BUFFER_DESC constant_desc = {static_cast<UINT>(constants.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA constant_init = {constants.data(), 0, 0};
  ComPtr<ID3D11Buffer> constant_buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&constant_desc, &constant_init, &constant_buffer)));
  const D3D11_BUFFER_DESC input_desc = {static_cast<UINT>(count * sizeof(Float4)), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                                        D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Float4)};
  const D3D11_SUBRESOURCE_DATA input_init = {cases.data(), 0, 0};
  ComPtr<ID3D11Buffer> input;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&input_desc, &input_init, &input)));
  ComPtr<ID3D11ShaderResourceView> input_view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(input.Get(), nullptr, &input_view)));
  const D3D11_BUFFER_DESC output_desc = {output_bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                                         D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Float4)};
  ComPtr<ID3D11Buffer> output;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&output_desc, nullptr, &output)));
  ComPtr<ID3D11UnorderedAccessView> output_view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, &output_view)));

  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(13, 1, constant_buffer.GetAddressOf());
  ID3D11ShaderResourceView* const views[] = {texture, input_view.Get()};
  context->CSSetShaderResources(0, 2, views);
  context->CSSetSamplers(0, 1, &sampler);
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->Dispatch((count + 63) / 64, 1, 1);

  const D3D11_BUFFER_DESC staging_desc = {output_bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Float4> results(count * results_per_case);
  std::memcpy(results.data(), mapped.pData, output_bytes);
  context->Unmap(staging.Get(), 0);
  return results;
}

static ComPtr<ID3D11ShaderResourceView> FloatTexture(UINT width, UINT height, const std::vector<Float4>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels.data(), width * static_cast<UINT>(sizeof(Float4)), 0};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture)));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
  return view;
}

static ComPtr<ID3D11SamplerState> ClampSampler(D3D11_FILTER filter) {
  D3D11_SAMPLER_DESC desc = {};
  desc.Filter = filter;
  desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  desc.MaxLOD = D3D11_FLOAT32_MAX;
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, &sampler)));
  return sampler;
}

static int DifferentBits(const std::vector<Float4>& a, const std::vector<Float4>& b) {
  int different = 0;
  for (size_t i = 0; i < a.size(); ++i) different += (std::memcmp(&a[i], &b[i], sizeof(Float4)) != 0);
  return different;
}

using Matrix = std::array<Float3, 3>;
constexpr Matrix BT709 = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}};
// ITU-R BT.2087-0 and its like for Display P3 (D65).
constexpr Matrix BT709_TO_BT2020 = {{{0.627403914f, 0.329283038f, 0.0433130655f}, {0.0690972894f, 0.919540405f, 0.0113623133f}, {0.0163914394f, 0.0880133077f, 0.895595253f}}};
constexpr Matrix BT709_TO_DISPLAY_P3 = {{{0.822461969f, 0.177538031f, 0.f}, {0.0331941989f, 0.966805801f, 0.f}, {0.0170826307f, 0.0723974407f, 0.910519929f}}};

static Float3 Multiply(const Matrix& matrix, const Float4& color) {
  Float3 result = {};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) result[row] += matrix[row][column] * color[column];
  }
  return result;
}

// How far outside a gamut: its most negative channel over its largest, 0 inside.
static float Outside(const Matrix& to_target, const Float4& color) {
  const Float3 target = Multiply(to_target, color);
  const float largest = std::max({std::abs(target[0]), std::abs(target[1]), std::abs(target[2])});
  return (largest > 0.f) ? std::max(0.f, -std::min({target[0], target[1], target[2]})) / largest : 0.f;
}

// The light the display makes of the proxy's value, 1 = Paper White: PQ (SMPTE ST 2084) at 203 nits, Output SDR gamma 2.2.
static double Light(double value, bool sdr) {
  if (sdr) return std::pow(value, 2.2);
  const double root = std::pow(value, 1. / 78.84375);
  return std::pow(std::max(root - 0.8359375, 0.) / (18.8515625 - 18.6875 * root), 1. / 0.1593017578125) * 10000. / 203.;
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 6);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));

  // 1, 2. PsychoV31's Gamut Compression.
  constexpr std::array<float, 14> LEVELS = {-0.5f, -0.1f, -0.02f, 0.f, 0.01f, 0.05f, 0.18f, 0.5f, 1.f, 2.f, 5.f, 10.f, 30.f, 100.f};
  std::vector<Float4> colours;
  for (const float red : LEVELS) {
    for (const float green : LEVELS) {
      for (const float blue : LEVELS) colours.push_back({red, green, blue, 1.f});
    }
  }
  ShaderInjectData base = {};
  base.peak_white_nits = 1000.f;
  base.diffuse_white_nits = 203.f;
  base.graphics_white_nits = 203.f;
  base.gamma_correction = 1.f;
  base.hdr = 2.f;
  for (float* row : {&base.v31_exposure, &base.v31_highlights, &base.v31_shadows, &base.v31_contrast, &base.v31_highlight_contrast,
                     &base.v31_shadow_contrast, &base.v31_saturation, &base.v31_highlight_saturation, &base.v31_roll_off,
                     &base.v31_gamut_compression_mode}) {
    *row = 1.f;
  }
  struct Set {
    const char* name;
    ShaderInjectData settings;
    Matrix to_target;
  };
  ShaderInjectData shipped = base;  // addon.cpp's defaults
  shipped.v31_highlight_saturation = 0.7f;
  shipped.v31_highlight_hue_shift = 0.04f;
  std::vector<Set> sets = {{"V31's rows at their defaults", shipped, BT709_TO_BT2020}};
  ShaderInjectData shifted = base;
  shifted.v31_highlight_hue_shift = 1.f;
  shifted.v31_highlight_saturation_shift = 1.f;
  sets.push_back({"both highlight shifts 1", shifted, BT709_TO_BT2020});
  ShaderInjectData saturated = base;
  saturated.v31_saturation = 2.f;
  sets.push_back({"Saturation 2", saturated, BT709_TO_BT2020});
  ShaderInjectData narrow = shifted;
  narrow.v31_gamut_compression_mode = 0.f;
  sets.push_back({"both shifts 1, into BT.709", narrow, BT709});
  ShaderInjectData p3 = shifted;
  p3.v31_gamut_compression_mode = 3.f;
  sets.push_back({"both shifts 1, into Display P3", p3, BT709_TO_DISPLAY_P3});
  ShaderInjectData sdr = shifted;
  sdr.swap_chain_encoding = 2.f;
  sets.push_back({"both shifts 1, Output SDR", sdr, BT709});

  // ApplyPsychoV31's colours, and what the proxy makes of their frame, each a texel.
  std::vector<Float4> texel_centres(colours.size());
  for (size_t i = 0; i < colours.size(); ++i) texel_centres[i] = {(i + 0.5f) / colours.size(), 0.5f, 0.f, 0.f};
  const ComPtr<ID3D11SamplerState> point_sampler = ClampSampler(D3D11_FILTER_MIN_MAG_MIP_POINT);
  struct Drawn {
    std::vector<Float4> tone_mapped, shown;
  };
  const auto draw = [&](const char* shader, const ShaderInjectData& settings) {
    const std::vector<Float4> both = Run(shader, settings, colours, 2, nullptr, nullptr);
    Drawn drawn;
    std::vector<Float4> frame;
    for (size_t i = 0; i < colours.size(); ++i) {
      drawn.tone_mapped.push_back(both[i * 2]);
      frame.push_back(both[i * 2 + 1]);
    }
    drawn.shown = Run(argv[4], settings, texel_centres, 1, FloatTexture(static_cast<UINT>(colours.size()), 1, frame).Get(), point_sampler.Get());
    return drawn;
  };
  constexpr std::array<float, 7> STRENGTHS = {0.f, 0.01f, 0.25f, 0.5f, 0.75f, 0.99f, 1.f};
  float worst_lost = 0.f;
  float worst_lost_whole = 0.f;
  float worst_lost_own = 0.f;
  float worst_blend = 0.f;
  float worst_rise = 0.f;
  float control_lost = 0.f;
  int outside_count = 0;
  for (const Set& set : sets) {
    std::printf("1, 2. %s: %zu colours\n", set.name, colours.size());
    std::vector<std::vector<Float4>> ours;
    std::vector<std::vector<Float4>> own_compression;
    std::vector<std::vector<Float4>> old_code;
    for (const float strength : STRENGTHS) {
      ShaderInjectData settings = set.settings;
      settings.v31_gamut_compression = strength;
      const Drawn now = draw(argv[1], settings);
      const Drawn before = draw(argv[2], settings);
      ours.push_back(now.tone_mapped);
      const std::vector<Float4>& control = before.tone_mapped;
      const std::vector<Float4> without_fit = draw(argv[3], settings).tone_mapped;
      own_compression.push_back(without_fit);
      old_code.push_back(control);
      for (size_t i = 0; i < colours.size(); ++i) {
        for (int c = 0; c < 3; ++c) {
          const double expected = double(strength) * control[i][c] + (1. - strength) * without_fit[i][c];
          const double magnitude = std::max({1., std::abs(double(control[i][c])), std::abs(double(without_fit[i][c]))});
          worst_blend = std::max(worst_blend, float(std::abs(ours.back()[i][c] - expected) / magnitude));
        }
      }
      if (strength == 0.f || strength == 1.f) {
        const int different = DifferentBits(ours.back(), control) + DifferentBits(now.shown, before.shown);
        std::printf("   slider %.0f: %d colours differ from the old code's bits\n", strength, different);
        CHECK(different == 0);
      } else {
        int moved = 0;
        double worst = 0.;
        double worst_codes = 0.;
        const bool sdr_output = settings.swap_chain_encoding == 2.f;
        for (size_t i = 0; i < colours.size(); ++i) {
          double difference = 0.;
          for (int c = 0; c < 3; ++c) {
            const double ours_value = now.shown[i][c];
            const double control_value = before.shown[i][c];
            difference = std::max(difference, std::abs(Light(ours_value, sdr_output) - Light(control_value, sdr_output)));
            worst_codes = std::max(worst_codes, 1023. * std::abs(ours_value - control_value));
          }
          moved += (difference > 1e-3);
          worst = std::max(worst, difference);
        }
        std::printf("   slider %.2f: %d colours shown move by over 0.001, at most %.4f of Paper White in a channel", strength, moved, worst);
        if (!sdr_output) std::printf(", %.1f of 1023 HDR10 codes", worst_codes);
        std::printf("\n");
      }
      for (const Float4& color : ours.back()) REQUIRE(std::isfinite(color[0]) && std::isfinite(color[1]) && std::isfinite(color[2]));
      if (strength == 0.01f) {
        for (size_t i = 0; i < colours.size(); ++i) {
          const float at_0 = Outside(set.to_target, ours[0][i]);
          if (at_0 <= 0.01f) continue;
          ++outside_count;
          const float own = Outside(set.to_target, without_fit[i]);
          if (own > 0.01f) worst_lost = std::max(worst_lost, 1.f - Outside(set.to_target, ours[1][i]) / own);
          worst_lost_own = std::max(worst_lost_own, 1.f - own / at_0);
          worst_lost_whole = std::max(worst_lost_whole, 1.f - Outside(set.to_target, ours[1][i]) / at_0);
          control_lost = std::max(control_lost, 1.f - Outside(set.to_target, control[i]) / at_0);
        }
      }
    }
    for (size_t i = 0; i < colours.size(); ++i) {
      if (Outside(set.to_target, ours[0][i]) <= 0.01f) continue;
      for (size_t s = 1; s < STRENGTHS.size(); ++s) {
        worst_rise = std::max(worst_rise, Outside(set.to_target, ours[s][i]) - Outside(set.to_target, ours[s - 1][i]));
      }
    }
    if (set.settings.v31_saturation == 2.f) {
      const auto off_its_ends = [&](const std::vector<std::vector<Float4>>& drawn) {
        double worst = 0.;
        for (size_t s = 0; s < STRENGTHS.size(); ++s) {
          for (size_t i = 0; i < colours.size(); ++i) {
            for (int c = 0; c < 3; ++c) {
              const double at_0 = drawn.front()[i][c];
              const double at_1 = drawn.back()[i][c];
              const double expected = double(STRENGTHS[s]) * at_1 + (1. - STRENGTHS[s]) * at_0;
              worst = std::max(worst, std::abs(drawn[s][i][c] - expected) / std::max({1., std::abs(at_0), std::abs(at_1)}));
            }
          }
        }
        return worst;
      };
      const double own = off_its_ends(own_compression);
      const double control = off_its_ends(old_code);
      std::printf("   V31's own compression off the blend of its two ends by at most %.2g (bar 1e-4), the old code %.2g (must miss it)\n", own, control);
      CHECK(own <= 1e-4);
      CHECK(control > 1e-4);
    }
  }
  std::printf("2. %d colours more than 1 %% outside the target at slider 0: at 0.01 the fit takes at most %.2f %% of it (bar 5), V31's own"
              " compression %.2f %%, both %.2f %%, the old code %.1f %% (must pass 90); the largest rise from a value to the next %.5f (bar"
              " 0.001); the blend off its two ends by at most %.2g (bar 1e-5)\n",
              outside_count, 100.f * worst_lost, 100.f * worst_lost_own, 100.f * worst_lost_whole, 100.f * control_lost, worst_rise, worst_blend);
  CHECK(outside_count > 0);
  CHECK(worst_lost <= 0.05f);
  CHECK(worst_blend <= 1e-5f);
  CHECK(control_lost > 0.9f);
  CHECK(worst_rise <= 0.001f);

  // 3. The bloom's tap.
  constexpr UINT WIDTH = 64;
  constexpr UINT HEIGHT = 36;
  std::mt19937 random(1220);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::vector<Float4> texels(WIDTH * HEIGHT);
  for (Float4& texel : texels) texel = {std::pow(unit(random), 8.f) * 150.f, std::pow(unit(random), 8.f) * 150.f, std::pow(unit(random), 8.f) * 150.f, unit(random)};
  const ComPtr<ID3D11ShaderResourceView> bloom = FloatTexture(WIDTH, HEIGHT, texels);
  const ComPtr<ID3D11SamplerState> linear_sampler = ClampSampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR);
  std::vector<Float4> positions(4096);
  for (Float4& position : positions) position = {unit(random), unit(random), 0.f, 0.f};
  for (const float mode : {0.f, 1.f, 2.f, 3.f}) {
    ShaderInjectData settings = base;
    settings.hdr = mode;
    const std::vector<Float4> taps = Run(argv[5], settings, positions, 3, bloom.Get(), linear_sampler.Get());
    int wrong = 0;
    int apart = 0;
    float worst = 0.f;
    for (size_t i = 0; i < positions.size(); ++i) {
      const Float4& ours = taps[i * 3];
      const Float4& stock = taps[i * 3 + 1];
      const Float4& cubic = taps[i * 3 + 2];
      wrong += (std::memcmp(&ours, (mode == 0.f) ? &stock : &cubic, sizeof(Float4)) != 0);
      apart += (std::memcmp(&stock, &cubic, sizeof(Float4)) != 0);
      for (int c = 0; c < 3; ++c) worst = std::max(worst, std::abs(stock[c] - cubic[c]));
    }
    std::printf("3. Rendering Mode %.0f: %d of %zu taps not the %s's bits; the two taps differ at %d, at most %.2f of 150\n", mode, wrong,
                positions.size(), (mode == 0.f) ? "game" : "cubic one", apart, worst);
    CHECK(wrong == 0);
    CHECK(apart > 4000);
  }

  // 4. PsychoV35's presets.
  const std::map<std::string, float> expected = {
      {"v35_exposure", 1.f}, {"v35_highlights", 1.f}, {"v35_shadows", 1.f}, {"v35_contrast", 1.f},
      {"v35_highlight_contrast", 1.f}, {"v35_shadow_contrast", 1.f}, {"v35_flare", 0.f}, {"v35_saturation", 1.f},
      {"v35_dechroma", 0.f}, {"v35_roll_off", 1.f}, {"v35_gamut_compression", 1.f}, {"v35_highlight_saturation", 1.f},
      {"hue_clip", 40.f},
  };
  const std::vector<std::pair<std::string, float>> defaults = twattila::psycho35::Defaults(40.f);
  std::printf("4. PsychoV35's presets: %zu values\n", defaults.size());
  CHECK(defaults.size() == expected.size());
  CHECK((std::map<std::string, float>(defaults.begin(), defaults.end()) == expected));

  if (failures == 0) {
    std::printf("tw_hdr_shared: all checks passed\n");
  } else {
    std::printf("tw_hdr_shared: %d checks failed\n", failures);
  }
  return (failures == 0) ? 0 : 1;
}
