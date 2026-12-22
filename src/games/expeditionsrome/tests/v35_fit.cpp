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
 * lightness where SDR is 1 - 30 and 30 - 150 nits). The V35 FIT: Contrast 0.8 - 2, Shadows 0.3 - 1.5, Saturation 0.7 -
 * 1.3, Highlight Contrast 0.6 - 1.2, coarse to fine (0.1, 0.05, 0.01), minimax of grey 0.05 - 1 / 1 - 15 nits and chroma
 * 1 - 30 nits; a candidate counts only if it keeps PsychoV35's highlights at 1000 / 203 (grey within 10, 15 or 20 % of
 * Musa's own from 100 nits to 95 % of Peak: three fits; the smallest tolerance up to 15 % whose best is within 5 % is
 * the one, coord 20:5x). Checks: shared.h EXR_V35_* within 5 % and within 0.5 % of that fit's best, the highlight guard at
 * 1000 / 203 within its tolerance, 2500 / 275 reported and within 20 %; with no such fit, shared.h keeps Musa's own and
 * the 20 % fit is reported (numbers for ATN); controls: Musa's own sliders must fail the 5 %, HDR (UE Extended: the film
 * curve below mid grey) must be the game's grey within 0.5 %; the grey ramps rise, SDR reaches 150 nits.
 * Built and run by test/tw_expeditions_unit/run.ps1 (after the expeditionsrome target); -Tests v35_fit.
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "./lut_picture.hpp"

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

int wmain() {
  if (!CreateDevice()) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  const auto sdr = Run(Settings(0.f));
  const Injection own = Settings(3.f);
  Report("Expeditions: Rome, Musa's own sliders", sdr, Run(own));

  struct Slider {
    const char* name;
    float low, high;
  };
  constexpr std::array<Slider, 4> SLIDERS = {
      {{"Contrast", 0.8f, 2.f}, {"Shadows", 0.3f, 1.5f}, {"Saturation", 0.7f, 1.3f}, {"Highlight Contrast", 0.6f, 1.2f}}};
  using Values = std::array<float, 4>;
  const auto with = [](Injection si, const Values& values) {
    si.v35_contrast = values[0];
    si.v35_shadows = values[1];
    si.v35_saturation = values[2];
    si.v35_highlight_contrast = values[3];
    return si;
  };
  const auto grey_error = [](const Comparison& c) {
    return std::max({std::abs(c.grey[0].low - 1.f), std::abs(c.grey[0].high - 1.f), std::abs(c.grey[1].low - 1.f),
                     std::abs(c.grey[1].high - 1.f)});
  };
  const auto below_white = [&](const Comparison& c) { return std::max(grey_error(c), std::abs(c.chroma[0] - 1.f)); };
  const auto highlights = [](const std::vector<Float3>& fitted, const std::vector<Float3>& reference, float paper_white, float peak) {
    float worst = 0.f;
    for (UINT y = 0; y < HEIGHT; ++y) {
      const float reference_nits = Luminance(reference[y * WIDTH]) * paper_white;
      if (reference_nits < 100.f || reference_nits > 0.95f * peak) continue;
      worst = std::max(worst, std::abs((Luminance(fitted[y * WIDTH]) / Luminance(reference[y * WIDTH])) - 1.f));
    }
    return worst;
  };

  // V35 FIT (the pilot's search: every 0.1 over the ranges, then 0.05 and 0.01 steps around the best; the guard only for
  // a candidate that beats the best), once per highlight tolerance.
  const auto own_ramp = Run(own);
  std::printf("Expeditions: Rome V35 fit (level B: Unreal 4.23's default film settings), %s %.1f - %.1f, %s %.1f - %.1f, "
              "%s %.1f - %.1f, %s %.1f - %.1f\n",
              SLIDERS[0].name, SLIDERS[0].low, SLIDERS[0].high, SLIDERS[1].name, SLIDERS[1].low, SLIDERS[1].high,
              SLIDERS[2].name, SLIDERS[2].low, SLIDERS[2].high, SLIDERS[3].name, SLIDERS[3].low, SLIDERS[3].high);
  Values best = {1.f, 1.f, 1.f, 1.f};
  float best_score = 1e9f;
  float tolerance = 0.f;
  Values option = {1.f, 1.f, 1.f, 1.f};
  float option_guard = 0.f;
  for (const float guard : {0.1f, 0.15f, 0.2f}) {
    Values fit = {1.f, 1.f, 1.f, 1.f};
    float fit_score = 1e9f;
    int candidates = 0;
    bool first_pass = true;
    const auto start = std::chrono::steady_clock::now();
    for (const auto& [step, reach] : {std::pair{0.1f, 6}, std::pair{0.05f, 2}, std::pair{0.01f, 3}}) {
      const Values centre = (first_pass ? Values{1.4f, 0.9f, 1.f, 0.9f} : fit);
      first_pass = false;
      std::array<std::vector<float>, 4> grid;
      for (size_t d = 0; d < SLIDERS.size(); ++d) {
        for (int k = -reach; k <= reach; ++k) {
          const float value = std::round((centre[d] + (static_cast<float>(k) * step)) * 100.f) / 100.f;
          if (value >= SLIDERS[d].low - 1e-4f && value <= SLIDERS[d].high + 1e-4f) {
            grid[d].push_back(value);
          }
        }
      }
      for (const float contrast : grid[0]) {
        for (const float shadows : grid[1]) {
          for (const float saturation : grid[2]) {
            for (const float highlight_contrast : grid[3]) {
              const Values values = {contrast, shadows, saturation, highlight_contrast};
              const auto ramp = Run(with(own, values));
              ++candidates;
              const float score = below_white(Compare(sdr, ramp));
              if (score < fit_score && highlights(ramp, own_ramp, NITS, 1000.f) <= guard) {
                fit = values;
                fit_score = score;
              }
            }
          }
        }
      }
    }
    std::printf("   guard %.0f %%: %.2f / %.2f / %.2f / %.2f, worst %.1f %%, highlights %.1f %% (%d candidates, %.0f s)\n",
                100.f * guard, fit[0], fit[1], fit[2], fit[3], 100.f * fit_score,
                100.f * highlights(Run(with(own, fit)), own_ramp, NITS, 1000.f), candidates,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    // The shipped rule (coord 20:5x): the guard at 1000 / 203 at most 15 %; a looser fit is printed for ATN only.
    if (guard <= 0.15f + 1e-4f && tolerance == 0.f && fit_score < 0.05f) {
      best = fit;
      best_score = fit_score;
      tolerance = guard;
    }
    if (guard > 0.15f + 1e-4f && tolerance == 0.f && fit_score < 0.05f) {
      option = fit;
      option_guard = guard;
    }
  }

  const Values shipped_values = {EXR_V35_CONTRAST, EXR_V35_SHADOWS, EXR_V35_SATURATION, EXR_V35_HIGHLIGHT_CONTRAST};
  const float own_score = below_white(Compare(sdr, own_ramp));
  const auto shipped_ramp = Run(with(own, shipped_values));
  const float shipped_score = below_white(Compare(sdr, shipped_ramp));
  std::printf("   shared.h EXR_V35_* (%.2f / %.2f / %.2f / %.2f): worst %.1f %%; Musa's own (control, must fail 5 %%): %.1f %%\n",
              shipped_values[0], shipped_values[1], shipped_values[2], shipped_values[3], 100.f * shipped_score, 100.f * own_score);
  CHECK(own_score > 0.05f, "control: Musa's own sliders pass (%.1f %%): the measure sees nothing", 100.f * own_score);
  // The highlights of a candidate against Musa's own at both displays: 1000 / 203 within bound_1000, 2500 / 275 within 20 %
  // (checked for the shipped defaults; an option's only printed).
  const auto check_highlights = [&](const Values& values, float bound_1000, bool enforce) {
    for (const auto& [peak, paper_white, bound] : {std::tuple{1000.f, 203.f, bound_1000}, std::tuple{2500.f, 275.f, 0.2f}}) {
      const float worst = highlights(Run(with(Settings(3.f, peak, paper_white), values)), Run(Settings(3.f, peak, paper_white)),
                                     paper_white, peak);
      std::printf("   highlights, Peak %.0f / Paper White %.0f: grey within %.1f %% of Musa's own (100 nits - 95 %% of Peak)\n", peak,
                  paper_white, 100.f * worst);
      CHECK(!enforce || worst <= bound + 1e-4f, "highlights moved by %.1f %% at %.0f / %.0f (bound %.0f %%)", 100.f * worst, peak, paper_white,
            100.f * bound);
    }
  };
  if (tolerance != 0.f) {
    std::printf("   the fit: guard %.0f %% (the smallest within 5 %%)\n", 100.f * tolerance);
    CHECK(shipped_score < 0.05f, "the V35 defaults miss the game by %.1f %%", 100.f * shipped_score);
    CHECK(shipped_score <= best_score + 0.005f, "the V35 defaults (%.1f %%) are not the fit's best (%.1f %%)", 100.f * shipped_score,
          100.f * best_score);
    Report("Expeditions: Rome V35 defaults (after the fit)", sdr, shipped_ramp);
    check_highlights(shipped_values, tolerance, true);
  } else {
    // No fit within 5 % at a 15 % guard: Musa's own stays (coord 20:5x), the looser fit only reported.
    std::printf("   no fit within 5 %% at a highlight guard of 15 %%: Musa's own kept\n");
    CHECK(shipped_values == (Values{1.f, 1.f, 1.f, 1.f}), "no fit at a 15 %% guard, but shared.h EXR_V35_* is not Musa's own");
    if (option_guard != 0.f) {
      std::printf("   option for ATN (guard %.0f %%: %.2f / %.2f / %.2f / %.2f):\n", 100.f * option_guard, option[0], option[1],
                  option[2], option[3]);
      Report("Expeditions: Rome V35 option", sdr, Run(with(own, option)));
      check_highlights(option, option_guard, false);
    }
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
