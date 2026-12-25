/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Hue Clip Emulation's sky and the in-game Brightness in HDR (lutbuilder.hlsli), through the add-on's built lut00
 * (lut_picture.hpp; Unreal 4.23's default film settings) on the graphics card. Bars set before the first run, from the
 * chain audit's numpy model (2026-11-23, variant V2):
 * 1. Hue: PsychoV35's OkLab hue against the game's SDR picture, the mean error over +1, +2, +3 stops of 4 sky colours, 3 at
 *    the red = green line (the purple pixels) and 2 fires, at Hue Clip 50, 70 and 100: the model's (sky 4.2 at each, line
 *    0.9 / 2.3 / 4.8, fire 7.7 / 3.8 / 1.5 degrees) and at most 1.5 more; the sky stops: 100 is 50's within 1 degree.
 * 2. Brightness 50 (InverseGamma.y 0.88): PsychoV35's grey still rises to 98 % of Peak 1000 (826 before), and is the gamma
 *    of Brightness 40's picture below Paper White (within 1 %); Brightness 0 (2.2): grey rises all the way, no flat top
 *    below 97 % of Peak.
 * 3. Since the sky is turned to the game's hue after the curve (2026-12-22): its mean error at most 1.5 degrees at 50, 70 and
 *    100 (the review's card run of that form: 0.9 / 0.5 / 1.1; the forms before 1.6 to 5.5). The bars above stay as they were.
 * 4. PsychoV35 meets Peak where the game's colour table ends (2026-12-25): at Peak 4000 / Paper White 203 the ramp's top (scene 46,
 *    past the table's 43.7) is at least 99 % of Peak. CONTROL: lut00 with Musa's clip point, 100, must miss it.
 * --fault <lut00.cso>: a lut00 with a planted fault, which must miss a bar.
 * --before <lut00.cso>: the shader before the fix: SDR and UE Extended bit-near equal (1e-4 of the encoded range), and that
 * shader must fail 1 and 2 (controls).
 * Built and run by test/tw_expeditions_unit/run.ps1 (after the expeditionsrome target); -Tests hue_clip_sky.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

#include "./lut_picture.hpp"
#include "test/tw_changed_shader.hpp"

namespace {

constexpr float PEAK = 1000.f;
constexpr float DEGREES = 57.2957795f;

// Groups: the sky, the red = green line, fire (linear BT.709; each at 2, 4 and 8 times mid grey).
constexpr std::array<int, 9> GROUPS = {0, 0, 0, 0, 1, 1, 1, 2, 2};
constexpr std::array<Float3, 9> PATCHES = {{{0.25f, 0.45f, 1.f}, {0.35f, 0.55f, 1.f}, {0.55f, 0.7f, 1.f}, {0.26f, 0.3f, 1.f},
                                            {0.3f, 0.3f, 1.f}, {0.32f, 0.3f, 1.f}, {0.34f, 0.3f, 1.f},
                                            {1.f, 0.3f, 0.03f}, {1.f, 0.5f, 0.1f}}};

std::vector<Float3> HueScene() {
  std::vector<Float3> scene;
  for (const auto& patch : PATCHES) {
    for (const float stops : {2.f, 4.f, 8.f}) {
      const float scale = 0.18f * stops / Luminance(patch);
      scene.push_back({patch[0] * scale, patch[1] * scale, patch[2] * scale});
    }
  }
  return scene;
}

std::array<float, 3> HueErrors(const std::vector<Float3>& sdr, const std::vector<Float3>& hdr) {
  std::array<float, 3> sums = {};
  std::array<float, 3> counts = {};
  for (size_t pixel = 0; pixel < sdr.size(); ++pixel) {
    const Float3 game = OkLab(sdr[pixel]);
    const Float3 ours = OkLab(hdr[pixel]);
    const float difference = std::remainder((std::atan2(ours[2], ours[1]) - std::atan2(game[2], game[1])) * DEGREES, 360.f);
    const int group = GROUPS[pixel / 3];
    sums[group] += std::abs(difference);
    counts[group] += 1.f;
  }
  return {sums[0] / counts[0], sums[1] / counts[1], sums[2] / counts[2]};
}

// How many of the two parts' bars the current lut00 misses.
int Misses(const char* name) {
  int misses = 0;
  const auto expect = [&](bool passed, const char* what) {
    if (!passed) {
      std::printf("   %s misses: %s\n", name, what);
      ++misses;
    }
  };
  const auto scene = HueScene();
  const auto sdr = Picture(DrawLut(Settings(0.f)), false, scene);
  constexpr std::array<float, 3> CLIPS = {0.5f, 0.7f, 1.f};
  constexpr std::array<Float3, 3> MODEL = {{{4.2f, 0.9f, 7.7f}, {4.2f, 2.3f, 3.8f}, {4.2f, 4.8f, 1.5f}}};
  std::array<std::array<float, 3>, 3> errors = {};
  for (size_t clip = 0; clip < CLIPS.size(); ++clip) {
    Injection si = Settings(3.f);
    si.hue_clip = CLIPS[clip];
    errors[clip] = HueErrors(sdr, Picture(DrawLut(si), true, scene));
    std::printf("   %s, Hue Clip %3.0f: sky %.1f, red = green %.1f, fire %.1f degrees off the game's SDR hue (model %.1f / %.1f / %.1f)\n", name,
                100.f * CLIPS[clip], errors[clip][0], errors[clip][1], errors[clip][2], MODEL[clip][0], MODEL[clip][1], MODEL[clip][2]);
    expect(errors[clip][0] <= MODEL[clip][0] + 1.5f, "the sky's hue");
    expect(errors[clip][0] <= 1.5f, "the sky at the game's hue after the curve");
    expect(errors[clip][1] <= MODEL[clip][1] + 1.5f, "the red = green line's hue");
    expect(errors[clip][2] <= MODEL[clip][2] + 1.5f, "fire's hue");
  }
  expect(std::abs(errors[2][0] - errors[0][0]) <= 1.f, "the sky stops at the game's");
  // Whether the shader itself moves a sky texel past Hue Clip 50 (the bar above also holds the LUT's blend with texels
  // across the red = green line): the blue-most texels whose red is well below green (two texels: 0.45 of a stop each).
  {
    Injection half = Settings(3.f);
    half.hue_clip = 0.5f;
    Injection full = half;
    full.hue_clip = 1.f;
    const auto at_half = DrawLut(half);
    const auto at_full = DrawLut(full);
    float moved = 0.f;
    float across = 0.f;
    for (UINT blue = 12; blue < LUT_SIZE; ++blue) {
      for (UINT green = 8; green <= blue; ++green) {
        for (UINT red = 0; red < LUT_SIZE; ++red) {
          const size_t texel = (((blue * LUT_SIZE) + green) * LUT_SIZE) + red;
          float difference = 0.f;
          for (size_t channel = 0; channel < 3; ++channel) difference = std::max(difference, std::abs(at_half[texel][channel] - at_full[texel][channel]));
          if (red + 2 <= green) moved = std::max(moved, difference);
          if (red > green && red <= green + 1 && red < blue) across = std::max(across, difference);
        }
      }
    }
    std::printf("   %s, Hue Clip 50 -> 100 on the LUT's texels: sky %.2g, one texel across the red = green line %.2g (encoded)\n", name, moved, across);
    const std::array<std::vector<Float3>, 2> pictures = {Picture(at_half, true, scene), Picture(at_full, true, scene)};
    for (size_t patch = 0; patch < 4; ++patch) {
      std::array<float, 2> patch_error = {};
      for (size_t clip = 0; clip < 2; ++clip) {
        for (size_t stop = 0; stop < 3; ++stop) {
          const Float3 game = OkLab(sdr[(patch * 3) + stop]);
          const Float3 ours = OkLab(pictures[clip][(patch * 3) + stop]);
          patch_error[clip] += std::abs(std::remainder((std::atan2(ours[2], ours[1]) - std::atan2(game[2], game[1])) * DEGREES, 360.f)) / 3.f;
        }
      }
      std::printf("   %s, sky patch %zu (red / green %.2f): %.1f at 50, %.1f at 100 degrees\n", name, patch, PATCHES[patch][0] / PATCHES[patch][1],
                  patch_error[0], patch_error[1]);
    }
  }

  std::vector<Float3> ramp;
  for (int step = 0; step <= 160; ++step) {
    const float grey = 0.18f * std::exp2(-8.f + (0.1f * static_cast<float>(step)));
    ramp.push_back({grey, grey, grey});
  }
  const Injection si = Settings(3.f, PEAK);
  const auto as_made = Picture(DrawLut(si), true, ramp);
  const auto bright = Picture(DrawLut(si, 0.88f), true, ramp);
  const auto dark = Picture(DrawLut(si, 2.2f), true, ramp);
  const float top = Luminance(bright.back()) * NITS;
  float worst_gamma = 0.f;
  float flat_from = PEAK;
  for (size_t step = 1; step < ramp.size(); ++step) {
    // The gamma acts before the 2.2 display's emulation (GammaSafe: encoded sRGB shown at 2.2): compared through its inverse.
    const auto linear = [](float shown) {
      const float encoded = std::pow(shown, 1.f / 2.2f);
      return (encoded <= 0.04045f) ? (encoded / 12.92f) : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
    };
    const float made = Luminance(as_made[step]);
    if (made > 0.01f && made < 0.95f) {
      worst_gamma = std::max(worst_gamma, std::abs((linear(Luminance(bright[step])) / std::pow(linear(made), 0.88f)) - 1.f));
    }
    if (Luminance(dark[step]) <= Luminance(dark[step - 1]) * 1.00001f && Luminance(dark[step]) > 0.01f) {
      flat_from = std::min(flat_from, Luminance(dark[step]) * NITS);
    }
  }
  const float dark_top = Luminance(dark.back()) * NITS;
  std::printf("   %s, Brightness 50: grey up to %.0f of %.0f nits, below Paper White the game's gamma within %.2f %%; Brightness 0: up to %.0f, "
              "flat from %.0f\n", name, top, PEAK, 100.f * worst_gamma, dark_top, flat_from);
  // How far 20 stops of grey reach at Brightness 40 is PsychoV35's own: the bar is against it.
  const float made_top = Luminance(as_made.back()) * NITS;
  std::printf("   %s, Brightness 40: grey up to %.0f nits\n", name, made_top);
  expect(top >= 0.98f * PEAK || top >= 0.995f * made_top, "Brightness 50 reaches Peak");
  expect(worst_gamma <= 0.01f, "the game's gamma below Paper White");
  expect(flat_from >= 0.97f * PEAK, "Brightness 0 keeps rising");
  return misses;
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
  if (count < 2) {
    std::printf("hue_clip_sky <src/games/expeditionsrome> [--fault <lut00.cso>] [--before <lut00.cso>]\n");
    return 2;
  }
  if (!CreateDevice()) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  const auto sdr = DrawLut(Settings(0.f));
  const auto extended = DrawLut(Settings(1.f), 0.88f);
  CHECK(Misses("now") == 0, "a bar is missed (above)");
  const auto top_of_peak_4000 = [] {
    return Luminance(Picture(DrawLut(Settings(3.f, 4000.f)), true, {{46.f, 46.f, 46.f}})[0]) * NITS / 4000.f;
  };
  const float top = top_of_peak_4000();
  const std::filesystem::path source = arguments[1];
  const auto clip_code = tw_test::CompileChanged(source / "shaders/lut00_0x61F067B4.ps_5_0.hlsl", source / "lutbuilder.hlsli",
                                                 "max(43.705f * mid_gray / 0.18f, peak)", "100.f");
  ComPtr<ID3D11PixelShader> musa_clip;
  device->CreatePixelShader(clip_code->GetBufferPointer(), clip_code->GetBufferSize(), nullptr, musa_clip.GetAddressOf());
  std::swap(lut00, musa_clip);
  const float musa_top = top_of_peak_4000();
  std::swap(lut00, musa_clip);
  std::printf("   Peak 4000: the ramp's top %.1f %% of Peak; control, Musa's clip point: %.1f %%\n", 100.f * top, 100.f * musa_top);
  CHECK(top >= 0.99f, "PsychoV35 stops at %.1f %% of Peak 4000", 100.f * top);
  CHECK(musa_top < 0.99f, "control: Musa's clip point reaches %.1f %% of Peak 4000", 100.f * musa_top);
  for (int index = 1; index + 1 < count; ++index) {
    const bool fault = std::wstring_view(arguments[index]) == L"--fault";
    if (!fault && std::wstring_view(arguments[index]) != L"--before") continue;
    std::ifstream file(arguments[index + 1], std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    lut00.Reset();
    if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, lut00.GetAddressOf()))) {
      std::printf("%ls: no shader\n", arguments[index]);
      return 2;
    }
    if (fault) {
      std::printf("   %ls:\n", arguments[index + 1]);
      CHECK(Misses("fault") >= 1, "a planted fault passes the bars");
      continue;
    }
    const auto difference = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
      float worst = 0.f;
      for (size_t texel = 0; texel < a.size(); ++texel) {
        for (size_t channel = 0; channel < 4; ++channel) worst = std::max(worst, std::abs(a[texel][channel] - b[texel][channel]));
      }
      return worst;
    };
    const float sdr_difference = difference(sdr, DrawLut(Settings(0.f)));
    const float extended_difference = difference(extended, DrawLut(Settings(1.f), 0.88f));
    std::printf("   now against before: SDR %.2g, UE Extended %.2g at most\n", sdr_difference, extended_difference);
    CHECK(sdr_difference <= 1e-4f, "SDR changed by %g", sdr_difference);
    CHECK(extended_difference <= 1e-4f, "UE Extended changed by %g", extended_difference);
    CHECK(Misses("before") >= 2, "the shader before the fix passes the bars");
  }
  std::printf(failures == 0 ? "PASS hue_clip_sky\n" : "FAIL hue_clip_sky: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
