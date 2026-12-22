// The upscalers' shared rules (design d4_upscale 3.5, 3.7), CPU only: frame_history.hpp's Halton and JitterPhases,
// upscaler_feed.hpp's SquareRootFeed and NvidiaPreset. Bars, set before any run (the design's B10 and 3.5):
// J1 phases at NVIDIA's own render sizes (the SDK's scaling ratios 3, 2, 1.724, 1.5, 1: DLSS Programming Guide 310.9.16
//    3.7.1.1's table, the sizes rounded up, down or to the nearest) for six displays: 72 / 32 / 24 / 18 / 8; with Ray
//    Reconstruction 72 / 32 / 32 / 32 / 32 (DLSS-RR Integration Guide 3.6: at least 32).
//    CONTROL 1: 8 / scale^2 rounded up (the rule before) misses a row. CONTROL 2: rounded down misses a row.
// J2 each phase's Halton value equals the rule's before (the radical inverse written out here) bit for bit, (0, 1).
// J3 Custom 1 - 100 % at 3840 x 2160: at least 8 (32), never 0, growing as the size shrinks; 1 %: its count printed.
// F1 the feed's table: before the tone mapper linear for every preset; after it, with DLSS Input at Square Root, the root for
//    L, M and Ray Reconstruction, K linear; at Linear (R-2387) nothing; FSR and XeSS linear everywhere.
// F2 NVIDIA's preset per mode (3.12): DLAA, Quality, Balanced K, Performance M, Ultra Performance L; 77 % K; Custom the
//    closest mode's, at both sides of each half-way scale. NGX's Default (0) is judged as that one, a named preset as itself.
// F3 Auto's mode (R-2382; the RTX UI guide's default modes): 3840 x 2160 Performance, 2560 x 1440 and 1920 x 1080 Quality, larger
//    Ultra Performance, smaller 100 %; the wide displays by their pixels.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "src/games/twattila/frame_history.hpp"
#include "src/games/twattila/upscaler_feed.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Upscaler feed test";

namespace {

namespace feed = twattila::upscaler_feed;
using twattila::frame_history::Halton;
using twattila::frame_history::JitterPhases;
using Size = std::array<uint32_t, 2>;

int failures = 0;

void Check(bool good, const char* bar, const char* what) {
  if (good) return;
  std::printf("FAIL %s: %s\n", bar, what);
  ++failures;
}

constexpr std::array<Size, 6> DISPLAYS = {{{3840, 2160}, {2560, 1440}, {3440, 1440}, {3840, 1600}, {5120, 1440}, {1920, 1080}}};
struct Mode {
  const char* name;
  double ratio;  // display / render width
  uint32_t phases;
  uint32_t reconstruct_phases;
};
constexpr std::array<Mode, 5> MODES = {{{"DLAA", 1., 8, 32}, {"Quality", 1.5, 18, 32}, {"Balanced", 1.724, 24, 32},
                                        {"Performance", 2., 32, 32}, {"Ultra Performance", 3., 72, 72}}};

// The six displays' rows of `phases_of`(display, render, reconstruct) that miss the table.
template <typename Rule>
int Misses(Rule phases_of, bool print) {
  int misses = 0;
  for (const Size& display : DISPLAYS) {
    for (const Mode& mode : MODES) {
      for (const double rounding : {0., 0.5, 0.9999}) {  // down, nearest, up
        const Size render = {static_cast<uint32_t>(display[0] / mode.ratio + rounding), static_cast<uint32_t>(display[1] / mode.ratio + rounding)};
        const uint32_t plain = phases_of(display, render, false);
        const uint32_t reconstruct = phases_of(display, render, true);
        if (plain == mode.phases && reconstruct == mode.reconstruct_phases) continue;
        ++misses;
        if (print) {
          std::printf("  %u x %u %s (%u x %u): %u / %u, want %u / %u\n", display[0], display[1], mode.name, render[0], render[1], plain,
                      reconstruct, mode.phases, mode.reconstruct_phases);
        }
      }
    }
  }
  return misses;
}

// The rule before: 8 / scale^2 by `round`, the scale the render width's share.
template <typename Round>
uint32_t ScaleRule(const Size& display, const Size& render, bool reconstruct, Round round) {
  const float scale = static_cast<float>(render[0]) / static_cast<float>(display[0]);
  return std::max(reconstruct ? 32u : 8u, static_cast<uint32_t>(round(8.f / (scale * scale))));
}

}  // namespace

int main() {
  Check(Misses(JitterPhases, true) == 0, "J1", "NVIDIA's phase table");
  const int rounded_up = Misses([](const Size& display, const Size& render, bool reconstruct) {
    return ScaleRule(display, render, reconstruct, [](float value) { return std::ceil(value); });
  }, false);
  const int rounded_down = Misses([](const Size& display, const Size& render, bool reconstruct) {
    return ScaleRule(display, render, reconstruct, [](float value) { return std::floor(value); });
  }, false);
  std::printf("J1 controls: 8 / scale^2 rounded up misses %d rows, rounded down %d\n", rounded_up, rounded_down);
  Check(rounded_up > 0, "J1", "CONTROL rounded up must miss a row");
  Check(rounded_down > 0, "J1", "CONTROL rounded down must miss a row");

  for (const uint32_t base : {2u, 3u}) {
    for (uint32_t index = 1; index <= 80000; ++index) {
      float expected = 0.f;
      float fraction = 1.f / static_cast<float>(base);
      for (uint32_t rest = index; rest > 0; rest /= base) {
        expected += fraction * static_cast<float>(rest % base);
        fraction /= static_cast<float>(base);
      }
      const float value = Halton(index, base);
      if (value != expected || !(value > 0.f && value < 1.f)) {
        Check(false, "J2", "a phase's Halton value");
        break;
      }
    }
  }
  Check(Halton(1, 2) == 0.5f && Halton(2, 2) == 0.25f && Halton(3, 2) == 0.75f, "J2", "base 2 starts 1/2, 1/4, 3/4");

  uint32_t before = UINT32_MAX;
  for (int percent = 1; percent <= 100; ++percent) {
    const Size render = twattila::frame_history::AspectSize(3840, 2160, static_cast<float>(percent) / 100.f);
    const uint32_t phases = JitterPhases({3840, 2160}, render, false);
    Check(phases >= 8 && phases <= before && JitterPhases({3840, 2160}, render, true) == std::max(phases, 32u), "J3", "Custom's phases");
    if (percent == 1) std::printf("J3: 1 %% (%u x %u) has %u phases\n", render[0], render[1], phases);
    before = phases;
  }
  Check(before == 8, "J3", "100 % has 8 phases");

  for (const uint32_t preset : {0u, feed::PRESET_K, feed::PRESET_L, feed::PRESET_M}) {
    for (const bool reconstruct : {false, true}) {
      const bool dark = reconstruct || preset == feed::PRESET_L || preset == feed::PRESET_M;
      Check(!feed::SquareRootFeed(feed::ColorStage::SCENE_LINEAR, preset, reconstruct, true, true), "F1", "DLSS before the tone mapper: linear");
      Check(feed::SquareRootFeed(feed::ColorStage::TONE_MAPPED, preset, reconstruct, true, true) == dark, "F1", "DLSS after the tone mapper");
      Check(!feed::SquareRootFeed(feed::ColorStage::TONE_MAPPED, preset, reconstruct, true, false)
                && !feed::SquareRootFeed(feed::ColorStage::SCENE_LINEAR, preset, reconstruct, true, false),
            "F1", "DLSS Input at Linear");
      Check(!feed::SquareRootFeed(feed::ColorStage::TONE_MAPPED, preset, reconstruct, false, true)
                && !feed::SquareRootFeed(feed::ColorStage::SCENE_LINEAR, preset, reconstruct, false, true),
            "F1", "FSR and XeSS: linear");
    }
  }

  struct PresetRow {
    float scale;
    uint32_t preset;
  };
  for (const auto& [scale, preset] : {PresetRow{1.f, feed::PRESET_K}, PresetRow{0.77f, feed::PRESET_K}, PresetRow{2.f / 3.f, feed::PRESET_K},
                                      PresetRow{0.58f, feed::PRESET_K}, PresetRow{0.5f, feed::PRESET_M}, PresetRow{1.f / 3.f, feed::PRESET_L},
                                      PresetRow{0.55f, feed::PRESET_K}, PresetRow{0.53f, feed::PRESET_M}, PresetRow{0.42f, feed::PRESET_M},
                                      PresetRow{0.41f, feed::PRESET_L}, PresetRow{0.01f, feed::PRESET_L}}) {
    Check(feed::NamedPreset(feed::PRESET_DEFAULT, scale) == preset, "F2", "NGX's Default judged as the mode's named preset");
    for (const uint32_t named : {feed::PRESET_K, feed::PRESET_L, feed::PRESET_M}) {
      Check(feed::NamedPreset(named, scale) == named, "F2", "a named preset stays itself");
    }
    if (feed::NvidiaPreset(scale) == preset) continue;
    std::printf("  scale %.4f: preset %u, want %u\n", scale, feed::NvidiaPreset(scale), preset);
    Check(false, "F2", "NVIDIA's preset");
  }

  namespace bridge = twattila::dlaa_bridge;
  struct AutoRow {
    Size output;
    bridge::RenderSizesMode mode;
  };
  for (const auto& [output, mode] : {AutoRow{{3840, 2160}, bridge::RENDER_SIZES_PERFORMANCE}, AutoRow{{2560, 1440}, bridge::RENDER_SIZES_QUALITY},
                                     AutoRow{{1920, 1080}, bridge::RENDER_SIZES_QUALITY}, AutoRow{{1920, 1200}, bridge::RENDER_SIZES_QUALITY},
                                     AutoRow{{2560, 1441}, bridge::RENDER_SIZES_PERFORMANCE}, AutoRow{{3440, 1440}, bridge::RENDER_SIZES_PERFORMANCE},
                                     AutoRow{{5120, 1440}, bridge::RENDER_SIZES_PERFORMANCE}, AutoRow{{5120, 2160}, bridge::RENDER_SIZES_ULTRA_PERFORMANCE},
                                     AutoRow{{5120, 2880}, bridge::RENDER_SIZES_ULTRA_PERFORMANCE}, AutoRow{{7680, 4320}, bridge::RENDER_SIZES_ULTRA_PERFORMANCE},
                                     AutoRow{{1600, 900}, bridge::RENDER_SIZES_DLAA}}) {
    if (feed::AutoMode(output[0], output[1]) == mode) continue;
    std::printf("  %u x %u: mode %u, want %u\n", output[0], output[1], feed::AutoMode(output[0], output[1]), mode);
    Check(false, "F3", "Auto's mode");
  }

  std::printf("UPSCALER FEED: %s\n", (failures == 0 ? "ALL PASSED" : "FAILED"));
  return failures;
}
