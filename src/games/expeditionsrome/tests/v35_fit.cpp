/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * PsychoV35's defaults against the game's own SDR picture (handle-sdr-tonemap-lut: the defaults match the vanilla look;
 * the recipe every game copies: tools\tw\testbin\scratch\g04_\v35_pilot.md) on the graphics card, through the add-on's built LUT
 * builder lut00 (0x61F067B4, CombineLUTs without SDR LUTs; embed/0x61F067B4.h) as the game draws it: its 32^3 LUT (one
 * slice a layer), then sampled as the tone mapper samples it (tonemap.hlsli: LinToLog, the half-texel scale, x 1.05;
 * SDR clipped at 1), both as a 2.2 display shows them, Paper White = UI = 203 nits, Peak 1000. Level B: the CombineLUTs
 * constants are Unreal 4.23's defaults (no trace has them): the film tonemapper (slope 0.88, toe 0.55, shoulder 0.26,
 * black clip 0, white clip 0.04), blue correction 0.6, expand gamut 1, white balance 6500 K, the grading neutral, the
 * in-game Brightness 40 (InverseGamma.y 1).
 * Scene: 64 columns (grey, 21 hues x saturation 0.4 / 0.8 / 0.95) x 64 rows, a quarter stop a row from 2^-8 of mid grey.
 * Report: Musa's own sliders against SDR (grey where SDR is 0.05 - 1, 1 - 15, 15 - 100 nits; OkLab chroma at equal
 * lightness where SDR is 1 - 30 and 30 - 150 nits). Since 2026-12-25 PsychoV35 sits behind the game's own curve
 * (lutbuilder.hlsli GameShadows) and no slider imitates it. Bars, set before the card's run: grey where SDR shows 0.05 -
 * 15 nits within 1 % of SDR's, 15 - 100 nits not under 0.99 of it (Warhammer III's, tw_psychov35 8b), colour where SDR shows
 * 1 - 30 nits within 5 % (the old fit's), highlights as the old fit's: grey within 15 % of Musa's own at 1000 / 203 and
 * within 20 % at 2500 / 275, from 100 nits to 95 % of Peak. Musa's own: PsychoV35 on the scene's light alone (lut00 compiled
 * from this tree without the game's curve; it has the new clip point too: against PsychoV35 as it was before, the highlights move
 * up to 4.6 % at 1000 / 203 and 10.8 % at 2500 / 275, by sums). CONTROLS that must miss the first: Contrast 1.2, Musa's own;
 * HDR (UE Extended: the film curve below mid grey) must be the game's grey within 0.5 %; the grey ramps rise, SDR reaches 150 nits.
 * Pale colours (test/tw_hdr_colour.hpp PaleColourFall): never more than 0.010 of OkLab chroma under their highest so far;
 * CONTROL: lut00 without the scene's colour (RestoreSceneColour) must miss it.
 * Built and run by test/tw_expeditions_unit/run.ps1 (after the expeditionsrome target); -Tests v35_fit.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "./lut_picture.hpp"
#include "test/tw_changed_shader.hpp"
#include "test/tw_hdr_colour.hpp"

namespace {

struct Range {
  float low = 1e9f, high = 0.f;
};

// PsychoV35 over SDR: grey where SDR is 0.05 - 1, 1 - 15 and 15 - 100 nits; colour (OkLab chroma at equal lightness,
// the geometric mean over the 63 colours and each colour's own) where SDR is 1 - 30 and 30 - 150 nits.
struct Comparison {
  std::array<Range, 3> grey;
  std::array<float, 2> chroma = {};
  std::array<Range, 2> per_colour;
};

Comparison Compare(const std::vector<Float3>& sdr, const std::vector<Float3>& v35) {
  Comparison comparison;
  auto& grey = comparison.grey;
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float sdr_nits = Luminance(sdr[y * WIDTH]) * NITS;
    const float ratio = Luminance(v35[y * WIDTH]) / std::max(Luminance(sdr[y * WIDTH]), 1e-9f);
    const int band = (sdr_nits >= 0.05f && sdr_nits <= 1.f) ? 0 : ((sdr_nits > 1.f && sdr_nits <= 15.f) ? 1 : ((sdr_nits > 15.f && sdr_nits <= 100.f) ? 2 : -1));
    if (band < 0) continue;
    grey[band].low = std::min(grey[band].low, ratio);
    grey[band].high = std::max(grey[band].high, ratio);
  }
  // Chroma at equal lightness: PsychoV35's chroma interpolated where its lightness is SDR's.
  std::array<double, 2> log_sums = {};
  std::array<int, 2> counts = {};
  auto& per_colour = comparison.per_colour;
  for (UINT column = 1; column < WIDTH; ++column) {
    std::array<double, 2> column_sums = {};
    std::array<int, 2> column_counts = {};
    for (UINT y = 0; y < HEIGHT; ++y) {
      const Float3& game_colour = sdr[y * WIDTH + column];
      const float sdr_nits = Luminance(game_colour) * NITS;
      const int band = (sdr_nits >= 1.f && sdr_nits <= 30.f) ? 0 : ((sdr_nits > 30.f && sdr_nits <= 150.f) ? 1 : -1);
      if (band < 0) continue;
      const Float3 game_lab = OkLab(game_colour);
      const float game_chroma = std::hypot(game_lab[1], game_lab[2]);
      if (game_chroma < 0.01f) continue;
      for (UINT j = 0; j + 1 < HEIGHT; ++j) {
        const Float3 below = OkLab(v35[j * WIDTH + column]);
        const Float3 above = OkLab(v35[(j + 1) * WIDTH + column]);
        if (game_lab[0] < below[0] || game_lab[0] > above[0]) continue;
        const float t = (above[0] > below[0]) ? (game_lab[0] - below[0]) / (above[0] - below[0]) : 0.f;
        const float chroma = std::lerp(std::hypot(below[1], below[2]), std::hypot(above[1], above[2]), t);
        column_sums[band] += std::log(chroma / game_chroma);
        ++column_counts[band];
        break;
      }
    }
    for (int band = 0; band < 2; ++band) {
      if (column_counts[band] == 0) continue;
      const float column_ratio = static_cast<float>(std::exp(column_sums[band] / column_counts[band]));
      per_colour[band].low = std::min(per_colour[band].low, column_ratio);
      per_colour[band].high = std::max(per_colour[band].high, column_ratio);
      log_sums[band] += column_sums[band];
      counts[band] += column_counts[band];
    }
  }
  for (int band = 0; band < 2; ++band) {
    comparison.chroma[band] = static_cast<float>(std::exp(log_sums[band] / std::max(counts[band], 1)));
  }
  return comparison;
}

void Report(const char* name, const std::vector<Float3>& sdr, const std::vector<Float3>& v35) {
  bool sdr_rises = true, v35_rises = true;
  for (UINT y = 1; y < HEIGHT; ++y) {
    sdr_rises = sdr_rises && Luminance(sdr[y * WIDTH]) >= Luminance(sdr[(y - 1) * WIDTH]) - 1e-7f;
    v35_rises = v35_rises && Luminance(v35[y * WIDTH]) >= Luminance(v35[(y - 1) * WIDTH]) - 1e-7f;
  }
  const float sdr_top = Luminance(sdr[(HEIGHT - 1) * WIDTH]) * NITS;
  CHECK(sdr_rises && v35_rises, "%s: the grey ramp falls somewhere (SDR %d, PsychoV35 %d)", name, sdr_rises, v35_rises);
  CHECK(sdr_top > 150.f, "%s: SDR's top %g nits (the ramp misses the bands)", name, sdr_top);
  const float sdr_bottom = Luminance(sdr[0]) * NITS;
  CHECK(sdr_bottom < 0.05f, "%s: SDR's bottom %g nits (the 0.05 - 1 nits band is not fully sampled)", name, sdr_bottom);
  const Comparison c = Compare(sdr, v35);
  std::printf("%s: PsychoV35 over Rendering Mode SDR below white, 1000 / 203 nits\n"
              "   grey where SDR is 0.05 - 1 nits x%.3f..x%.3f, 1 - 15 nits x%.3f..x%.3f, 15 - 100 nits x%.3f..x%.3f\n"
              "   colour at equal lightness, SDR 1 - 30 nits x%.3f (per colour x%.2f..x%.2f), 30 - 150 nits x%.3f (x%.2f..x%.2f)\n",
              name, c.grey[0].low, c.grey[0].high, c.grey[1].low, c.grey[1].high, c.grey[2].low, c.grey[2].high, c.chroma[0],
              c.per_colour[0].low, c.per_colour[0].high, c.chroma[1], c.per_colour[1].low, c.per_colour[1].high);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) {
    std::printf("v35_fit <src/games/expeditionsrome>\n");
    return 2;
  }
  if (!CreateDevice()) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  const auto sdr = Run(Settings(0.f));
  const Injection own = Settings(3.f);
  const auto v35 = Run(own);
  Report("Expeditions: Rome, PsychoV35 at its defaults", sdr, v35);

  const auto grey_error = [](const Comparison& c) {
    return std::max({std::abs(c.grey[0].low - 1.f), std::abs(c.grey[0].high - 1.f), std::abs(c.grey[1].low - 1.f),
                     std::abs(c.grey[1].high - 1.f)});
  };
  const Comparison comparison = Compare(sdr, v35);
  CHECK(grey_error(comparison) <= 0.01f, "PsychoV35's shadows %.2f %% off the game's", 100.f * grey_error(comparison));
  CHECK(comparison.grey[2].low >= 0.99f, "PsychoV35 x%.3f of the game's between 15 and 100 nits", comparison.grey[2].low);
  CHECK(std::abs(comparison.chroma[0] - 1.f) <= 0.05f, "PsychoV35's colour x%.3f the game's", comparison.chroma[0]);
  Injection steeper = own;
  steeper.v35_contrast = 1.2f;
  const float control = grey_error(Compare(sdr, Run(steeper)));
  std::printf("   control, Contrast 1.2: shadows %.1f %% off (must be over 1 %%)\n", 100.f * control);
  CHECK(control > 0.01f, "control: Contrast 1.2 passes: the measure sees nothing");
  // lut00 with one text of ue_extended.hlsli changed, drawn in the built one's place.
  const std::filesystem::path source = argv[1];
  const auto changed = [&source](const std::string& from, const std::string& to) {
    const auto code = tw_test::CompileChanged(source / "shaders/lut00_0x61F067B4.ps_5_0.hlsl", source / "../talesofarise/ue_extended.hlsli", from, to);
    ComPtr<ID3D11PixelShader> shader;
    device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf());
    return [shader](const Injection& si) mutable {
      std::swap(lut00, shader);
      const auto picture = Run(si);
      std::swap(lut00, shader);
      return picture;
    };
  };
  auto run_curve_colour = changed("saturate(y / 0.36f)", "0.f");
  const float fall = tw_test::PaleColourFall(sdr, v35, WIDTH, OkLab);
  const float curve_fall = tw_test::PaleColourFall(sdr, run_curve_colour(own), WIDTH, OkLab);
  std::printf("   pale colours: chroma %.4f at most under its highest so far; control, the curve's own colour: %.4f\n", fall, curve_fall);
  CHECK(fall <= 0.01f, "a pale colour turns grey and back: chroma falls by %.4f", fall);
  CHECK(curve_fall > 0.01f, "control: the curve's own colour passes (%.4f)", curve_fall);
  auto run_musa = changed("return (x < 0.18f) ? game : max(x * (ApplyFilmCurve(0.18f.xxx, c).x / 0.18f), game);",
                          "return x * (ApplyFilmCurve(0.18f.xxx, c).x / 0.18f);");
  const float musa_grey = grey_error(Compare(sdr, run_musa(own)));
  std::printf("   control, Musa's own: shadows %.1f %% off (must be over 1 %%)\n", 100.f * musa_grey);
  CHECK(musa_grey > 0.01f, "control: Musa's own passes: the measure sees nothing");
  for (const auto& [peak, paper_white, bound] : {std::tuple{1000.f, 203.f, 0.15f}, std::tuple{2500.f, 275.f, 0.2f}}) {
    const auto picture = Run(Settings(3.f, peak, paper_white));
    const auto reference = run_musa(Settings(3.f, peak, paper_white));
    float worst = 0.f;
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float reference_nits = Luminance(reference[y * WIDTH]) * paper_white;
      if (reference_nits < 100.f || reference_nits > 0.95f * peak) continue;
      worst = std::max(worst, std::abs((Luminance(picture[y * WIDTH]) / Luminance(reference[y * WIDTH])) - 1.f));
    }
    std::printf("   highlights, Peak %.0f / Paper White %.0f: grey within %.1f %% of Musa's own (100 nits - 95 %% of Peak)\n", peak,
                paper_white, 100.f * worst);
    CHECK(worst <= bound, "highlights moved by %.1f %% at %.0f / %.0f (bound %.0f %%)", 100.f * worst, peak, paper_white, 100.f * bound);
  }
  // The measure's own check: HDR (UE Extended) is the game's film curve below mid grey (every grey band here), so a
  // wrong decode, white or binding would show.
  const Comparison extended = Compare(sdr, Run(Settings(1.f)));
  const float extended_grey = grey_error(extended);
  std::printf("   control, HDR (UE Extended): grey %.2f %% off, chroma x%.3f (must be the game's grey)\n", 100.f * extended_grey,
              extended.chroma[0]);
  CHECK(extended_grey < 0.005f, "HDR (UE Extended) is %.2f %% off the game's grey below mid grey", 100.f * extended_grey);
  std::printf(failures == 0 ? "PASS v35_fit\n" : "FAIL v35_fit: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
