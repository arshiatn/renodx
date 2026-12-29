// Bar A-0, the filled block: rt_di_settings.hpp's MakeDiParameters read back word by word, as the shader reads b4, for six sets
// x three history forms x the test switches. The expected words stand at their offsets in NVIDIA's block
// (Rtxdi/DI/ReSTIRDIParameters.h), not by its field names, so a value in a wrong field is seen. The torches' set with the form
// in use is written out in numbers: what the passes run today (rt_rtxdi_bridge.hlsli, rt_di_initial.hlsli, rt_di_surface.hlsli).
// Torch Light Quality's sets too (TorchPreset). Must be caught: 20 frames in form R, the torches' boost in Unbiased, a test switch that is
// not looked at, and in Fast and Medium each field that makes them so, taken from the set beside it. No card.
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <string>

#include "../../src/games/twattila/dlaa_helper/rt_di_settings.hpp"

namespace {

using namespace twattila::dlaa_helper;

constexpr size_t WORDS = 60;
static_assert(sizeof(RTXDI_Parameters) == WORDS * sizeof(uint32_t));
using Block = std::array<uint32_t, WORDS>;

// Where each part starts, in words: rows of four.
constexpr size_t INITIAL = 12;
constexpr size_t TEMPORAL = 24;
constexpr size_t FILTER = 36;
constexpr size_t SPATIAL = 40;
constexpr size_t SHADING = 52;

constexpr DiFrame FRAME = {
    .reservoirs = {.reservoirBlockRowPitch = 101, .reservoirArrayPitch = 102},
    .arrays = {.initialSamplingOutputBufferIndex = 103, .temporalResamplingInputBufferIndex = 104, .temporalResamplingOutputBufferIndex = 105, .spatialResamplingInputBufferIndex = 106, .spatialResamplingOutputBufferIndex = 107, .shadingInputBufferIndex = 108},
    .permutation_random = 109,
};

uint32_t Word(float value) { return std::bit_cast<uint32_t>(value); }

Block Expected(const DiPreset& preset, const DiHistoryForm& form, uint32_t test_flags) {
  // RENODX_TW_DI_TEST's two bits -> RTXDI_BIAS_CORRECTION_*; 0: the set's own.
  constexpr std::array<uint32_t, 4> TESTED = {0, 1, 2, 0};
  const uint32_t mode = (test_flags / 2) % 4;
  const bool no_neighbours = (test_flags & 16) != 0;
  const bool filter = (test_flags & 128) == 0 && preset.flicker_filter != 0.f;
  Block words = {101, 102, 0, 0, 103, 104, 105, 106, 107, 108, 0, 0};
  words[INITIAL + 0] = preset.torch_tries;
  words[INITIAL + 1] = preset.sun_tries;
  words[INITIAL + 2] = preset.sky_tries;
  words[INITIAL + 3] = preset.surface_ray_tries;
  words[INITIAL + 4] = Word(preset.surface_ray_cutoff);
  words[INITIAL + 5] = Word(preset.surface_ray_min_distance);
  words[INITIAL + 6] = static_cast<uint32_t>(preset.torch_pick);
  words[INITIAL + 7] = preset.first_pick_ray;
  words[INITIAL + 8] = preset.sky_by_importance;
  words[TEMPORAL + 0] = form.frames;
  words[TEMPORAL + 1] = mode == 0 ? static_cast<uint32_t>(preset.history_test) : TESTED[mode];
  words[TEMPORAL + 2] = Word(form.depth_threshold);
  words[TEMPORAL + 3] = Word(form.normal_threshold);
  words[TEMPORAL + 4] = preset.skip_fresh_history_ray;
  words[TEMPORAL + 5] = preset.permutation;
  words[TEMPORAL + 6] = 109;
  words[TEMPORAL + 7] = Word(preset.permutation_roughness_threshold);
  words[TEMPORAL + 8] = preset.history_fallback;
  words[FILTER + 0] = filter;
  words[FILTER + 1] = filter ? Word(preset.flicker_filter) : 0;
  words[SPATIAL + 0] = no_neighbours ? 0 : preset.neighbours;
  words[SPATIAL + 1] = no_neighbours ? 0 : preset.boost_neighbours;
  words[SPATIAL + 2] = Word(preset.neighbour_radius);
  words[SPATIAL + 3] = mode == 0 ? static_cast<uint32_t>(preset.neighbour_test) : TESTED[mode];
  words[SPATIAL + 4] = Word(preset.neighbour_depth_threshold);
  words[SPATIAL + 5] = Word(preset.neighbour_normal_threshold);
  words[SPATIAL + 6] = preset.boost_below_history == UINT32_MAX ? form.frames : preset.boost_below_history;
  words[SPATIAL + 7] = preset.neighbour_material_test;
  words[SPATIAL + 8] = preset.leave_out_naive_samples;
  words[SPATIAL + 9] = static_cast<uint32_t>(preset.neighbour_table);
  words[SHADING + 0] = preset.final_ray;
  words[SHADING + 1] = preset.reuse_final_ray;
  words[SHADING + 2] = preset.final_ray_max_age;
  words[SHADING + 3] = Word(preset.final_ray_max_distance);
  return words;
}

// The words that differ, by their place in the block.
std::string Differences(const Block& expected, const RTXDI_Parameters& filled, uint32_t* count) {
  const Block words = std::bit_cast<Block>(filled);
  std::string places;
  *count = 0;
  for (size_t word = 0; word < WORDS; ++word) {
    if (words[word] == expected[word]) continue;
    ++*count;
    places += std::format(" word {}: {} not {}", word, words[word], expected[word]);
  }
  return places;
}

struct NamedSet {
  const char* name;
  DiPreset preset;
};
struct NamedForm {
  const char* name;
  DiHistoryForm form;
  uint32_t flags;
};

}  // namespace

int main() {
  const std::array<NamedSet, 6> sets = {{{"TORCHES_ONLY", TORCHES_ONLY},
                                         {"FULLSAMPLE_FAST", FULLSAMPLE_FAST},
                                         {"FULLSAMPLE_UNBIASED", FULLSAMPLE_UNBIASED},
                                         {"FULLSAMPLE_MEDIUM", FULLSAMPLE_MEDIUM},
                                         {"FULLSAMPLE_ULTRA", FULLSAMPLE_ULTRA},
                                         {"INTRO_STEP_8", INTRO_STEP_8}}};
  const std::array<NamedForm, 3> forms = {{{"F20", HISTORY_F20, 512}, {"F4", HISTORY_F4, 512 + 1024}, {"R", HISTORY_R, 1024}}};
  // The bias correction's four, no neighbours, no filter, and bits that are not the block's (8: no temporal pass, 32: a format).
  const std::array<uint32_t, 8> tests = {0, 2, 4, 6, 16, 128, 2 + 16 + 128, 1 + 8 + 32 + 64};
  uint32_t failures = 0;
  uint32_t count = 0;
  const auto judge = [&](bool passed, const std::string& what) {
    std::printf("%s A-0 %s\n", passed ? "PASS" : "FAIL", what.c_str());
    failures += passed ? 0 : 1;
  };

  for (const NamedSet& set : sets) {
    for (const NamedForm& form : forms) {
      uint32_t wrong = 0;
      std::string first;
      for (const uint32_t test : tests) {
        const std::string places = Differences(Expected(set.preset, form.form, test), MakeDiParameters(set.preset, form.form, test, FRAME), &count);
        if (count != 0 && wrong == 0) first = std::format(", first with switches {}:{}", test, places);
        wrong += count;
      }
      judge(wrong == 0, std::format("{} with {}: {} of {} words differ{}", set.name, form.name, wrong, WORDS * tests.size(), first));
    }
  }
  for (const NamedForm& form : forms) {
    judge(DiHistoryFlags(form.form) == form.flags, std::format("{}: the shader's bits {}", form.name, DiHistoryFlags(form.form)));
  }

  // What the torches run today, in numbers.
  const Block today = {101, 102, 0, 0, 103, 104, 105, 106, 107, 108, 0, 0,
                       8, 0, 0, 0, Word(0.0001f), Word(0.001f), 0, 1, 1, 0, 0, 0,
                       4, 3, Word(0.01f), Word(0.8f), 0, 1, 109, 0, 1, 0, 0, 0,
                       1, Word(0.2f), 0, 0,
                       2, 8, Word(32.f), 3, Word(0.1f), Word(0.5f), 4, 1, 0, 1, 0, 0,
                       1, 0, 4, Word(16.f), 0, 0, 0, 0};
  const std::string places = Differences(today, MakeDiParameters(TORCHES_ONLY, HISTORY_R, 0, FRAME), &count);
  judge(count == 0, std::format("TORCHES_ONLY with R is what the passes run today: {} words differ{}", count, places));

  // Torch Light Quality's sets, in numbers: what differs from today's words. A number that is no set's is the torches' own. pick: RTXDI's
  // 0 even, 1 the power tiles, 2 the cells (Unbiased never takes them). Tests: 0 none, 1 surfaces, 3 a ray. keeps: blocked light thrown
  // out and the final ray's answer kept.
  struct Quality {
    uint32_t number;
    bool from_cells;
    uint32_t tries;
    uint32_t pick;
    uint32_t history_test;
    uint32_t neighbours;
    uint32_t boost;
    uint32_t neighbour_test;
    float filter;
    bool keeps;
    bool own;
  };
  const auto told = [&](const Quality& quality) {
    Block words = today;
    words[INITIAL + 0] = quality.tries;
    words[INITIAL + 6] = quality.pick;
    words[TEMPORAL + 1] = quality.history_test;
    words[TEMPORAL + 4] = words[SHADING + 1] = quality.keeps;
    words[FILTER + 0] = quality.filter != 0.f;
    words[FILTER + 1] = Word(quality.filter);
    words[SPATIAL + 0] = quality.neighbours;
    words[SPATIAL + 1] = quality.boost;
    words[SPATIAL + 3] = quality.neighbour_test;
    if (!quality.own) words[SPATIAL + 6] = 0;
    return words;
  };
  constexpr Quality FAST = {1, true, 4, 1, 0, 2, 2, 0, 0.2f, true, false};
  constexpr Quality MEDIUM = {2, true, 8, 2, 3, 2, 8, 1, 0.2f, true, false};
  for (const Quality& quality : {Quality{0, false, 8, 0, 3, 2, 8, 3, 0.2f, false, true}, Quality{0, true, 8, 2, 3, 2, 8, 3, 0.2f, false, true},
                                 Quality{7, false, 8, 0, 3, 2, 8, 3, 0.2f, false, true}, Quality{1, false, 4, 0, 0, 2, 2, 0, 0.2f, true, false}, FAST,
                                 Quality{2, false, 8, 0, 3, 2, 8, 1, 0.2f, true, false}, MEDIUM, Quality{3, false, 8, 0, 3, 2, 8, 3, 0.f, false, false},
                                 Quality{3, true, 8, 0, 3, 2, 8, 3, 0.f, false, false}, Quality{4, false, 16, 0, 3, 4, 16, 3, 0.f, false, false},
                                 Quality{4, true, 16, 2, 3, 4, 16, 3, 0.f, false, false}}) {
    const Block words = told(quality);
    DiPreset preset = TorchPreset(static_cast<TorchQuality>(quality.number), quality.from_cells);
    const std::string differ = Differences(words, MakeDiParameters(preset, HISTORY_R, 0, FRAME), &count);
    judge(count == 0, std::format("Torch Light Quality {} from {}: {} words differ{}", quality.number, quality.from_cells ? "the whole list" : "a tile's list", count, differ));
    judge(preset.drop_blocked_light == quality.keeps && preset.change_for_denoiser == (quality.number != 1),
          std::format("Torch Light Quality {}: blocked light thrown out {}, its changes told to NRD {}", quality.number, preset.drop_blocked_light, preset.change_for_denoiser));
    if (!quality.own) {
      preset.flicker_filter = quality.filter == 0.f ? TORCHES_ONLY.flicker_filter : 0.f;
      Differences(words, MakeDiParameters(preset, HISTORY_R, 0, FRAME), &count);
      judge(count == 2, std::format("planted, its flicker filter the other way: {} words", count));
    }
  }
  struct Fault {
    const char* what;
    const Quality& quality;
    void (*plant)(DiPreset*);
  };
  for (const Fault& fault : {Fault{"Medium with a new final ray always", MEDIUM, [](DiPreset* preset) { preset->reuse_final_ray = false; }},
                             Fault{"Medium that keeps blocked light", MEDIUM, [](DiPreset* preset) { preset->skip_fresh_history_ray = false; }},
                             Fault{"Medium's neighbours with a ray", MEDIUM, [](DiPreset* preset) { preset->neighbour_test = ReuseTest::RAY; }},
                             Fault{"Fast's last frame with a ray", FAST, [](DiPreset* preset) { preset->history_test = ReuseTest::RAY; }},
                             Fault{"Fast's neighbours with Medium's test", FAST, [](DiPreset* preset) { preset->neighbour_test = ReuseTest::SURFACE; }},
                             Fault{"Fast with 8 tries", FAST, [](DiPreset* preset) { preset->torch_tries = 8; }},
                             Fault{"Fast from the cells", FAST, [](DiPreset* preset) { preset->torch_pick = TorchPick::CELLS; }},
                             Fault{"Fast with Medium's boost", FAST, [](DiPreset* preset) { preset->boost_neighbours = 8; }}}) {
    DiPreset preset = TorchPreset(static_cast<TorchQuality>(fault.quality.number), true);
    fault.plant(&preset);
    Differences(told(fault.quality), MakeDiParameters(preset, HISTORY_R, 0, FRAME), &count);
    judge(count == 1, std::format("planted, {}: {} word", fault.what, count));
  }

  // The sky by the surface's own ray (SurfaceRayAlone): the set without its try of the sky's map, all else NVIDIA's. Not FULLSAMPLE_FAST: her fastest
  // takes no surface ray (UI:204), and the sun's memory never takes that set.
  for (const NamedSet& set : {sets[2], sets[3], sets[4]}) {
    Block words = Expected(set.preset, HISTORY_R, 0);
    words[INITIAL + 2] = 0;
    words[INITIAL + 8] = 0;
    const std::string differ = Differences(words, MakeDiParameters(SurfaceRayAlone(set.preset), HISTORY_R, 0, FRAME), &count);
    judge(count == 0 && words[INITIAL + 3] == 1, std::format("{} with the sky by the surface ray alone: {} words differ{}", set.name, count, differ));
    Differences(words, MakeDiParameters(WithoutSky(set.preset), HISTORY_R, 0, FRAME), &count);
    judge(count >= 1, std::format("planted, that ray left out: {} words", count));
  }

  // Planted, each in one word (the torches' boost follows the frames: two).
  DiHistoryForm long_r = HISTORY_R;
  long_r.frames = HISTORY_F20.frames;
  Differences(Expected(FULLSAMPLE_UNBIASED, HISTORY_R, 0), MakeDiParameters(FULLSAMPLE_UNBIASED, long_r, 0, FRAME), &count);
  const uint32_t frames_seen = count;
  Differences(today, MakeDiParameters(TORCHES_ONLY, long_r, 0, FRAME), &count);
  judge(frames_seen == 1 && count == 2, std::format("planted, 20 frames in form R: {} word in Unbiased, {} in the torches' set", frames_seen, count));
  DiPreset boosted = FULLSAMPLE_UNBIASED;
  boosted.boost_below_history = TORCHES_ONLY.boost_below_history;
  for (const NamedForm& form : forms) {
    Differences(Expected(FULLSAMPLE_UNBIASED, form.form, 0), MakeDiParameters(boosted, form.form, 0, FRAME), &count);
    judge(count == 1, std::format("planted, the torches' boost in Unbiased with {}: {} word", form.name, count));
  }
  for (const uint32_t test : {2u, 4u, 6u, 16u, 128u}) {
    Differences(Expected(TORCHES_ONLY, HISTORY_F4, test), MakeDiParameters(TORCHES_ONLY, HISTORY_F4, 0, FRAME), &count);
    judge(count == 2, std::format("planted, switch {} not looked at: {} words", test, count));
  }
  std::printf(failures == 0 ? "ALL PASSED\n" : "%u FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
