/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Drives NVIDIA's RTXDI-Library b67f61c (NVIDIA RTX SDKs License; the maintainer's local copy, never in this repository).
 */

// The plane bench (R-2545, step A1): which of NVIDIA's four sets of values (dlaa_helper/rt_di_presets.hpp) gives the right
// light with a sun in the direct memory. NVIDIA's passes unmodified (bench.hlsl) over a flat plane of 512 x 256 pixels, the
// light known by formula, on the graphics card.
//
// The bars, written before the first run (R-2545's design, section 6), for Unbiased (the set in use) and Ultra (the one that
// may follow it). The plane is matte: with a shiny part K would differ from pixel to pixel even in the open.
//   A-1   even plane, sun alone, no blocker: K (what the sun's draw gets) = 1 within 1/1024 in every pixel and frame. Deep
//         shadow, 40 pixels from the nearest light: K = 0 exactly.
//   A-1t  normals tilted 5 degrees: K's mean within 0.5 % of 1; its noise is reported.
//   A-2   the mean of each class and light within 0.5 % where lit, 1 % elsewhere (soft edge, leaves, shade).
//   A-3   a soft edge of 10, 40 and 80 pixels: its 10-90 % width within 2 % (5 % in the first runs, whose right builds stayed
//         within 0.4 %: a disk 4 % too large passed), the mean across it within 1 %.
//   A-6   even plane, sun and sky, no blocker: one frame's brightness noise at most 0.02.
//   A-10  a hard shadow 24 pixels wide walking 3 and 8 pixels a frame: the mean light on the ground in the frames 0, 1-2, 3-4,
//         5-8, 9-16 and 17-32 after it left, each within 1 %, with a history of 20 whose ray asks last frame's scene
//         (FullSample's form).
//   A-11  the same walk, a history of 4 with this frame's scene (RTX Remix's form): frames 9-16 not darker than -7 %, frames
//         17-32 within 2 %; frames 0 to 8 are reported. The mix, 20 with this frame's scene, must fail both.
//   The same with a shadow as narrow as its step (a spear's): every pixel is dark for one frame. Mean as A-10.
//   Noise (A-2 and A-10, added after the review of the first runs: two wrong builds have the right mean and sparkle): one frame's
//         noise in each class at most 1.2 times the right build's of the same run, or 0.02 (A-6's), whichever is more. The right
//         build passes it with other seeds.
// At least 4 seeds of 1,024 frames after 64 to settle, up to 32 while a bar is open. SE: the standard error over all blocks
// of 64 frames. 3 SE must be at most the bar, else UNJUDGED = not passed.
// The first run (one seed) also asked for |error| <= 3 SE in every cell ("the old rule"). A right build breaks that by chance in
// about 1 of 100 cells, and there are some 100 here (the design's third check, S4). In its place: an error above 6 SE (chance:
// below 1 in 10 million cells) fails also inside the bar's per cent, so a small steady error can not hide. Both rules are
// printed side by side, and a cell gets seeds until 3 SE is inside its bar, whatever its error is.
// Rounding of 32-bit sums: 1e-5 of the truth is let through beside the SE.
//   The set: Medium takes Unbiased's place if its mean light is within 2 % of the truth in the half shadow, sunlit within 32
//   pixels of it, sunlit beyond 40, and in the openings between leaves, with the sun alone and with the sky.
// Every planted fault must FAIL its bar (UNJUDGED does not count).

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include <Rtxdi/DI/ReSTIRDI.h>

#include "../../src/games/twattila/dlaa_helper/rt_di_presets.hpp"
#include "../tw_rt_neeat/gpu.hpp"

namespace {

using twattila::dlaa_helper::DiPreset;
using twattila::dlaa_helper::ReuseTest;

constexpr uint32_t WIDTH = 512;
constexpr uint32_t HEIGHT = 256;
constexpr uint32_t PIXELS = WIDTH * HEIGHT;
constexpr uint32_t BLOCK_FRAMES = 64;
constexpr uint32_t SUBMIT_FRAMES = 32;
constexpr uint32_t PLAY_BLOCKS = 16;
constexpr uint32_t FIRST_PLAYS = 4;
constexpr uint32_t MOST_PLAYS = 32;
constexpr uint32_t EDGE_START = 120;  // the shadow ends here, the half shadow begins
constexpr double SKY_SHARE = 0.18;    // of the sun's light on the even plane
constexpr double SUN_ELEVATION = 40.0 * std::numbers::pi / 180.0;
constexpr double ROUNDING = 1e-5;
constexpr uint32_t WALKING_SHADOW = 24;  // pixels wide
constexpr uint32_t FRAMES_BEHIND = 10;
constexpr uint32_t FIRST_SEED = 100;  // the first run's seeds were 0 to 31
constexpr uint32_t OTHER_SEEDS = 1100;

// bench.hlsl's.
struct WorldPixel {
  std::array<float, 3> normal;
  float share;
  uint32_t leaf;
  std::array<uint32_t, 3> pad;
};
struct Sums {
  float sun;
  float sun_squared;
  float light;
  float light_squared;
  float sky;
  float sun_least;
  float sun_most;
  float pad;
};

struct Scene {
  std::string name;
  uint32_t edge = 0;  // the half shadow's width in pixels, 0: no blocker
  bool leaves = false;
  double tilt = 0.0;   // degrees
  uint32_t speed = 0;  // pixels a frame of a hard shadow walking to the right, 0: none
  uint32_t shadow = WALKING_SHADOW;
};

// What the ray at last frame's pixel asks (only a moving scene can tell).
enum class HistoryScene : uint32_t {
  THIS_FRAME = 0,      // RTX Remix
  LAST_FRAME = 1,      // FullSample
  TWO_FRAMES_AGO = 2,  // a planted fault
};

// Frames after the shadow left (A-10, A-11).
struct FrameGroup {
  const char* name;
  uint32_t from;
  uint32_t to;
};
constexpr std::array<FrameGroup, 6> FRAME_GROUPS = {{{"0", 0, 0}, {"1-2", 1, 2}, {"3-4", 3, 4}, {"5-8", 5, 8}, {"9-16", 9, 16}, {"17-32", 17, 32}}};

struct Class {
  std::string name;
  bool lit;
  std::vector<uint32_t> pixels;
};

// A mean against its truth, in shares of the truth (as it is where the truth is 0).
struct Error {
  double error = 0.0;
  double three_se = 0.0;
};

struct Row {
  std::string name;
  bool lit = false;
  double sun_truth = 0.0;
  Error sun;
  Error sky;
  Error light;
  double sun_noise = 0.0;  // of one frame and pixel, over the class's mean
  double light_noise = 0.0;
};

struct Result {
  std::vector<Row> rows;
  uint32_t plays = 0;
  double sun_least = 0.0;  // of every pixel and frame, the settling ones too
  double sun_most = 0.0;
  double deep_shadow_most = 0.0;
  double edge_width = 0.0;  // 10 to 90 %, in pixels
};

enum class Verdict { PASS,
                     FAIL,
                     UNJUDGED };

Verdict Judge(const Error& error, double bar) {
  const double off = std::abs(error.error);
  if (!std::isfinite(off) || off > 2.0 * error.three_se + ROUNDING || (off > bar && off > error.three_se)) return Verdict::FAIL;
  return (error.three_se > bar || off > bar) ? Verdict::UNJUDGED : Verdict::PASS;
}

const char* Name(Verdict verdict) {
  switch (verdict) {
    case Verdict::PASS: return "PASS";
    case Verdict::FAIL: return "FAIL";
    default:            return "UNJUDGED";
  }
}

Verdict Worst(Verdict a, Verdict b) {
  if (a == Verdict::FAIL || b == Verdict::FAIL) return Verdict::FAIL;
  return (a == Verdict::PASS) ? b : a;
}

double SunBar(const Row& row) { return row.lit ? 0.005 : 0.01; }

Error Compare(const std::vector<double>& block_means, double truth) {
  const double count = static_cast<double>(block_means.size());
  double mean = 0.0;
  for (const double value : block_means) mean += value / count;
  double squares = 0.0;
  for (const double value : block_means) squares += (value - mean) * (value - mean);
  const double scale = (truth > 0.0) ? (1.0 / truth) : 1.0;
  return {.error = (mean - truth) * scale, .three_se = 3.0 * std::sqrt(squares / (count - 1.0) / count) * scale};
}

struct Passes {
  gpu::Pass initial;
  gpu::Pass temporal;
  gpu::Pass spatial;
  gpu::Pass shade;
};

class Bench {
 public:
  Bench(gpu::Device* device, std::string shader, std::string library) : device_(device), shader_(std::move(shader)), library_(std::move(library)) {
    std::vector<uint8_t> offsets(2ull * OFFSETS);
    for (const auto mode : {ReSTIRDI_SpatialSamplingMode::LowDiscrepancy, ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy}) {
      rtxdi::FillNeighborOffsetBuffer(offsets.data(), OFFSETS, mode);
      offsets_.push_back(device_->Upload(offsets.data(), offsets.size()));
    }
    sums_ = device_->Buffer(PIXELS * sizeof(Sums));
  }

  // `library`: a folder with a changed copy of a library file, read first.
  Passes Compile(const std::string& define, const std::string& library) const {
    std::vector<std::string> flags;
    if (!library.empty()) flags.insert(flags.end(), {"-I", library});
    flags.insert(flags.end(), {"-I", library_, "-D", "RTXDI_ENABLE_PRESAMPLING=0"});
    if (!define.empty()) flags.insert(flags.end(), {"-D", define});
    return {.initial = device_->Compile(shader_, "Initial", flags), .temporal = device_->Compile(shader_, "Temporal", flags), .spatial = device_->Compile(shader_, "Spatial", flags), .shade = device_->Compile(shader_, "Shade", flags)};
  }

  // `enough`: whether the result so far decides its bars; without it FIRST_PLAYS are run.
  Result Run(Passes* passes, const DiPreset& preset, bool one_ray_kind, const Scene& scene, bool has_sky, const std::function<bool(const Result&)>& enough = {}, HistoryScene history_scene = HistoryScene::LAST_FRAME, uint32_t first_seed = FIRST_SEED) {
    std::vector<WorldPixel> world(PIXELS);
    std::vector<double> sun_truth(PIXELS);
    std::vector<double> sun_light(PIXELS);
    std::vector<double> sky_truth(PIXELS);
    const std::array<double, 3> sun_direction = {std::cos(SUN_ELEVATION), 0.0, std::sin(SUN_ELEVATION)};
    std::mt19937 generator(7);
    std::normal_distribution<double> tilt(0.0, scene.tilt * std::numbers::pi / 180.0 + 1e-30);
    for (uint32_t index = 0; index < PIXELS; ++index) {
      const uint32_t x = index % WIDTH;
      const uint32_t y = index / WIDTH;
      // Not cut to 0..1: a disk of a wrong size is then a wrong width, not less light everywhere.
      const double share = (scene.edge != 0) ? ((double(x) - EDGE_START) / scene.edge) : 1.0;
      const bool in_walking_shadow = scene.speed != 0 && x < scene.shadow;  // the sums' columns are the shadow's
      const double tilt_x = (scene.tilt > 0.0) ? tilt(generator) : 0.0;
      const double tilt_y = (scene.tilt > 0.0) ? tilt(generator) : 0.0;
      const double length = std::sqrt(tilt_x * tilt_x + tilt_y * tilt_y + 1.0);
      const bool leaf = scene.leaves && ((x / 8 + y / 8) % 2) != 0;
      world[index] = {.normal = {float(tilt_x / length), float(tilt_y / length), float(1.0 / length)}, .share = float(share), .leaf = leaf ? 1u : 0u};
      // The memory keeps uv in 16 bits, rounded down: the places below the share, counted.
      sun_truth[index] = (leaf || in_walking_shadow) ? 0.0 : std::clamp(std::ceil(double(float(share)) * 65535.0) / 65535.0, 0.0, 1.0);
      sun_light[index] = std::max((tilt_x * sun_direction[0] + sun_direction[2]) / length, 0.0) / sun_direction[2];
      sky_truth[index] = has_sky ? (SKY_SHARE * (1.0 + 1.0 / length) / 2.0) : 0.0;  // the part of an even dome above the plane
    }

    const std::vector<Class> classes = Classes(scene);
    rtxdi::ReSTIRDIContext context({.NeighborOffsetCount = OFFSETS, .RenderWidth = WIDTH, .RenderHeight = HEIGHT});
    SetValues(&context, preset);
    const RTXDI_ReservoirBufferParameters layout = context.GetReservoirBufferParameters();
    const uint32_t reservoir_count = layout.reservoirArrayPitch * rtxdi::c_NumReSTIRDIReservoirBuffers;
    const auto world_buffer = device_->Upload(world.data(), world.size() * sizeof(WorldPixel));
    gpu::Views views = {
        {"sums", {.resource = sums_.Get(), .elements = PIXELS, .stride = sizeof(Sums)}},
        {"world", {.resource = world_buffer.Get(), .elements = PIXELS, .stride = sizeof(WorldPixel)}},
        {"neighbour_offsets", {.resource = offsets_[static_cast<size_t>(preset.neighbour_table)].Get(), .format = DXGI_FORMAT_R8G8_SNORM, .elements = OFFSETS}},
    };
    const std::array<gpu::Pass*, 4> order = {&passes->initial, &passes->temporal, &passes->spatial, &passes->shade};
    for (gpu::Pass* pass : order) {
      const auto set = [pass](const char* name, const auto& value) { gpu::Device::Set(pass, "Bench", name, value); };
      set("reservoirs", layout);
      set("initial", context.GetInitialSamplingParameters());
      set("boiling", context.GetBoilingFilterParameters());
      set("spatial", context.GetSpatialResamplingParameters());
      set("shading", context.GetShadingParameters());
      set("sun_direction", std::array<float, 3>{float(sun_direction[0]), float(sun_direction[1]), float(sun_direction[2])});
      set("sun_light", float(1.0 / sun_direction[2]));
      set("sky_radiance", has_sky ? float(SKY_SHARE / std::numbers::pi) : 0.f);
      set("one_ray_kind", one_ray_kind ? 1u : 0u);
      set("drop_blocked", preset.drop_blocked_light ? 1u : 0u);
      set("band_width", (scene.speed != 0) ? scene.shadow : 0u);
      set("last_scene", (history_scene == HistoryScene::THIS_FRAME) ? 0u : 1u);
    }

    Result result = {.sun_least = std::numeric_limits<double>::infinity()};
    // [class][sun, sky, light][block]
    std::vector<std::array<std::vector<double>, 3>> means(classes.size());
    std::vector<std::array<double, 4>> totals(PIXELS);  // sun, sun squared, light, light squared
    for (uint32_t play = 0; play < MOST_PLAYS; ++play) {
      // A play: a seed of its own, an empty memory, a block to settle, PLAY_BLOCKS that count.
      const auto reservoirs = device_->Buffer(uint64_t{reservoir_count} * sizeof(RTXDI_PackedDIReservoir));
      views["reservoir_buffer"] = {.resource = reservoirs.Get(), .elements = reservoir_count, .stride = sizeof(RTXDI_PackedDIReservoir)};
      for (gpu::Pass* pass : order) device_->Bind(pass, views);
      for (uint32_t frame = 0; frame < (PLAY_BLOCKS + 1) * BLOCK_FRAMES; ++frame) {
        const uint32_t in_block = frame % BLOCK_FRAMES;
        context.SetFrameIndex((first_seed + play) * 1'000'000 + frame);
        for (gpu::Pass* pass : order) {
          const auto set = [pass](const char* name, const auto& value) { gpu::Device::Set(pass, "Bench", name, value); };
          set("runtime", context.GetRuntimeParams());
          set("arrays", context.GetBufferIndices());
          set("temporal", context.GetTemporalResamplingParameters());
          set("first_of_block", (in_block == 0) ? 1u : 0u);
          set("band_place", (frame * scene.speed) % WIDTH);
          set("band_place_last", ((frame + WIDTH - ((history_scene == HistoryScene::TWO_FRAMES_AGO) ? 2u : 1u)) * scene.speed) % WIDTH);
          device_->Dispatch(pass, WIDTH / 8, HEIGHT / 8, 1);
        }
        if ((frame + 1) % SUBMIT_FRAMES == 0) device_->Execute();
        if (in_block + 1 != BLOCK_FRAMES) continue;
        const std::vector<Sums> sums = device_->Read<Sums>(sums_.Get(), PIXELS);
        for (uint32_t index = 0; index < PIXELS; ++index) {
          result.sun_least = std::min(result.sun_least, double(sums[index].sun_least));
          result.sun_most = std::max(result.sun_most, double(sums[index].sun_most));
          if (scene.edge != 0 && index % WIDTH < EDGE_START - 40) result.deep_shadow_most = std::max(result.deep_shadow_most, double(sums[index].sun_most));
        }
        if (frame < BLOCK_FRAMES) continue;  // the settling frames
        for (uint32_t index = 0; index < PIXELS; ++index) {
          totals[index][0] += sums[index].sun;
          totals[index][1] += sums[index].sun_squared;
          totals[index][2] += sums[index].light;
          totals[index][3] += sums[index].light_squared;
        }
        const auto mean = [&sums](const std::vector<uint32_t>& pixels, float Sums::* member) {
          double sum = 0.0;
          for (const uint32_t index : pixels) sum += sums[index].*member;
          return sum / double(pixels.size()) / BLOCK_FRAMES;
        };
        for (size_t index = 0; index < classes.size(); ++index) {
          means[index][0].push_back(mean(classes[index].pixels, &Sums::sun));
          means[index][1].push_back(mean(classes[index].pixels, &Sums::sky));
          means[index][2].push_back(mean(classes[index].pixels, &Sums::light));
        }
      }
      if (play + 1 < FIRST_PLAYS) continue;

      result.plays = play + 1;
      const double frames = double(result.plays) * PLAY_BLOCKS * BLOCK_FRAMES;
      result.rows.clear();
      for (size_t index = 0; index < classes.size(); ++index) {
        const std::vector<uint32_t>& pixels = classes[index].pixels;
        const double share = 1.0 / double(pixels.size());
        double sun = 0.0;
        double sky = 0.0;
        double light = 0.0;
        double sun_noise = 0.0;
        double light_noise = 0.0;
        for (const uint32_t pixel : pixels) {
          sun += sun_truth[pixel] * share;
          sky += sky_truth[pixel] * share;
          light += (sun_truth[pixel] * sun_light[pixel] + sky_truth[pixel]) * share;
          const auto deviation = [frames](double sum, double squares) { return std::sqrt(std::max(squares / frames - (sum / frames) * (sum / frames), 0.0)); };
          sun_noise += deviation(totals[pixel][0], totals[pixel][1]) * share;
          light_noise += deviation(totals[pixel][2], totals[pixel][3]) * share;
        }
        result.rows.push_back({.name = classes[index].name,
                               .lit = classes[index].lit,
                               .sun_truth = sun,
                               .sun = Compare(means[index][0], sun),
                               .sky = Compare(means[index][1], sky),
                               .light = Compare(means[index][2], light),
                               .sun_noise = (sun > 0.0) ? (sun_noise / sun) : 0.0,
                               .light_noise = (light > 0.0) ? (light_noise / light) : 0.0});
      }
      if (scene.edge != 0) {
        std::array<double, WIDTH> profile = {};
        for (uint32_t index = 0; index < PIXELS; ++index) profile[index % WIDTH] += totals[index][0] / frames / HEIGHT;
        const auto crossing = [&profile](double level) {
          uint32_t x = 0;
          while (x + 2 < WIDTH && profile[x + 1] < level) ++x;
          return x + (level - profile[x]) / (profile[x + 1] - profile[x]);
        };
        result.edge_width = crossing(0.9) - crossing(0.1);
      }
      if (!enough || enough(result)) return result;
    }
    return result;
  }

 private:
  static constexpr uint32_t OFFSETS = 8192;  // FullSample's and RTXPT's

  static std::vector<Class> Classes(const Scene& scene) {
    std::vector<Class> classes;
    const auto add = [&classes](const char* name, bool lit, const std::function<bool(uint32_t, uint32_t)>& inside) {
      Class added = {.name = name, .lit = lit};
      for (uint32_t index = 0; index < PIXELS; ++index) {
        if (inside(index % WIDTH, index / WIDTH)) added.pixels.push_back(index);
      }
      classes.push_back(std::move(added));
    };
    if (scene.edge != 0) {
      const uint32_t end = EDGE_START + scene.edge;
      add("half shadow", false, [end](uint32_t x, uint32_t) { return x > EDGE_START && x < end; });
      add("umbra", false, [](uint32_t x, uint32_t) { return x <= EDGE_START; });
      add("lit < 32 px", true, [end](uint32_t x, uint32_t) { return x >= end && x < end + 32; });
      add("lit > 40 px", true, [end](uint32_t x, uint32_t) { return x >= end + 40; });
    } else if (scene.leaves) {
      add("leaf light", false, [](uint32_t x, uint32_t y) { return (x / 8 + y / 8) % 2 == 0; });
      add("leaf shade", false, [](uint32_t x, uint32_t y) { return (x / 8 + y / 8) % 2 != 0; });
    } else if (scene.speed != 0) {
      const auto behind = [&add](const char* name, uint32_t from, uint32_t to) {
        add(name, true, [from, to](uint32_t x, uint32_t) { return x >= WIDTH - to && x < WIDTH - from; });
      };
      for (const auto& [name, from, to] : FRAME_GROUPS) behind(name, from * scene.speed, (to + 1) * scene.speed);
      static constexpr std::array<const char*, FRAMES_BEHIND> NAMES = {"frame 1", "frame 2", "frame 3", "frame 4", "frame 5", "frame 6", "frame 7", "frame 8", "frame 9", "frame 10"};
      for (uint32_t frame = 0; frame < FRAMES_BEHIND; ++frame) behind(NAMES[frame], frame * scene.speed, (frame + 1) * scene.speed);
    } else {
      add("open", true, [](uint32_t, uint32_t) { return true; });
    }
    return classes;
  }

  static void SetValues(rtxdi::ReSTIRDIContext* context, const DiPreset& preset) {
    context->SetResamplingMode(rtxdi::ReSTIRDI_ResamplingMode::TemporalAndSpatial);
    context->SetInitialSamplingParameters({
        .numLocalLightSamples = preset.torch_tries,
        .numInfiniteLightSamples = preset.sun_tries,
        // One sky try and one surface ray in every set, RTXPT's too: the scenes with a sky ask how a set reuses it.
        .numEnvironmentSamples = 1,
        .numBrdfSamples = 1,
        .brdfCutoff = preset.surface_ray_cutoff,
        .brdfRayMinT = preset.surface_ray_min_distance,
        .localLightSamplingMode = static_cast<ReSTIRDI_LocalLightSamplingMode>(preset.torch_pick),
        .enableInitialVisibility = preset.first_pick_ray ? 1u : 0u,
        .environmentMapImportanceSampling = 1,  // the bench's sky is even: its chance is 1 either way
    });
    context->SetTemporalResamplingParameters({
        .maxHistoryLength = preset.history_frames,
        .biasCorrectionMode = static_cast<ReSTIRDI_TemporalBiasCorrectionMode>(preset.history_test),
        .depthThreshold = preset.history_depth_threshold,
        .normalThreshold = preset.history_normal_threshold,
        .enableVisibilityShortcut = preset.skip_fresh_history_ray ? 1u : 0u,
        .enablePermutationSampling = preset.permutation ? 1u : 0u,
        .permutationSamplingThreshold = preset.permutation_roughness_threshold,
        .enableFallbackSampling = preset.history_fallback ? 1u : 0u,
    });
    context->SetBoilingFilterParameters({
        .enableBoilingFilter = (preset.flicker_filter > 0.f) ? 1u : 0u,
        .boilingFilterStrength = preset.flicker_filter,
    });
    context->SetSpatialResamplingParameters({
        .numSamples = preset.neighbours,
        .numDisocclusionBoostSamples = preset.boost_neighbours,
        .samplingRadius = preset.neighbour_radius,
        .biasCorrectionMode = static_cast<ReSTIRDI_SpatialBiasCorrectionMode>(preset.neighbour_test),
        .depthThreshold = preset.neighbour_depth_threshold,
        .normalThreshold = preset.neighbour_normal_threshold,
        .targetHistoryLength = preset.boost_below_history,
        .enableMaterialSimilarityTest = preset.neighbour_material_test ? 1u : 0u,
        .discountNaiveSamples = preset.leave_out_naive_samples ? 1u : 0u,
        .neighborOffsetSamplingMode = static_cast<ReSTIRDI_SpatialSamplingMode>(preset.neighbour_table),
    });
    context->SetShadingParameters({
        .enableFinalVisibility = preset.final_ray ? 1u : 0u,
        .reuseFinalVisibility = preset.reuse_final_ray ? 1u : 0u,
        .finalVisibilityMaxAge = preset.final_ray_max_age,
        .finalVisibilityMaxDistance = preset.final_ray_max_distance,
    });
  }

  gpu::Device* device_;
  std::string shader_;
  std::string library_;
  std::vector<gpu::ComPtr<ID3D12Resource>> offsets_;
  gpu::ComPtr<ID3D12Resource> sums_;
};

// The first run's rule, printed beside the verdict: 3 SE inside the bar and the error inside 3 SE.
bool OldRule(const Error& error, double bar) { return error.three_se <= bar && std::abs(error.error) <= error.three_se + ROUNDING; }

// Whether every row's 3 SE is inside its bar: a cell's seeds end here, never on its error.
bool Sharp(const Result& result, bool has_sky) {
  return std::ranges::all_of(result.rows, [has_sky](const Row& row) { return row.sun.three_se <= SunBar(row) && (!has_sky || row.sky.three_se <= SunBar(row)); });
}

// A-1t and A-2: every class and light of a result.
Verdict JudgeMeans(const Result& result, bool has_sky) {
  Verdict verdict = Verdict::PASS;
  for (const Row& row : result.rows) {
    verdict = Worst(verdict, Judge(row.sun, SunBar(row)));
    if (has_sky) verdict = Worst(verdict, Judge(row.sky, SunBar(row)));
  }
  return verdict;
}

Verdict JudgeOpen(const Result& result) {
  return (std::max(std::abs(result.sun_least - 1.0), std::abs(result.sun_most - 1.0)) <= 1.0 / 1024.0) ? Verdict::PASS : Verdict::FAIL;
}

Verdict JudgeEdge(const Result& result, uint32_t edge) {
  const double width = 0.8 * edge;
  const Verdict by_width = (std::abs(result.edge_width / width - 1.0) <= 0.02) ? Verdict::PASS : Verdict::FAIL;
  return Worst(by_width, Judge(result.rows[0].sun, 0.01));
}

Verdict JudgeNoise(const Result& result) { return (result.rows[0].light_noise <= 0.02) ? Verdict::PASS : Verdict::FAIL; }

// The noise bar: `result` against the right build's `right`, in the first `rows` classes.
struct NoiseCheck {
  Verdict verdict = Verdict::PASS;
  std::string numbers;
};
NoiseCheck JudgeNoiseBeside(const Result& result, const Result& right, size_t rows) {
  NoiseCheck check = {.numbers = "noise (right build's):"};
  const auto judge = [&check](const std::string& name, double noise, double allowed_from) {
    if (noise > std::max(1.2 * allowed_from, 0.02)) check.verdict = Verdict::FAIL;
    check.numbers += std::format(" {} {:.3f} ({:.3f})", name, noise, allowed_from);
  };
  for (size_t index = 0; index < rows; ++index) {
    judge(result.rows[index].name, result.rows[index].sun_noise, right.rows[index].sun_noise);
    judge("light", result.rows[index].light_noise, right.rows[index].light_noise);
  }
  return check;
}

// A-10: the light behind a walking shadow against the truth.
Verdict JudgeTrail(const Result& result) {
  Verdict verdict = Verdict::PASS;
  for (size_t index = 0; index < FRAME_GROUPS.size(); ++index) verdict = Worst(verdict, Judge(result.rows[index].sun, 0.01));
  return verdict;
}

bool TrailSharp(const Result& result) {
  return std::all_of(result.rows.begin(), result.rows.begin() + FRAME_GROUPS.size(), [](const Row& row) { return row.sun.three_se <= 0.01; });
}

std::string TrailNumbers(const Result& result) {
  std::string numbers;
  for (size_t index = 0; index < FRAME_GROUPS.size(); ++index) numbers += std::format("{}{:+.2f} +- {:.2f}", (index == 0) ? "" : " | ", 100 * result.rows[index].sun.error, 100 * result.rows[index].sun.three_se);
  return numbers;
}

// A copy of one library file with `from` replaced by `to`, for a planted fault.
std::string Plant(const std::string& library, const std::string& out, const std::string& name, const std::string& file, const std::string& from, const std::string& to) {
  std::ifstream source(library + "/" + file, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
  const size_t place = text.find(from);
  if (place == std::string::npos || text.find(from, place + 1) != std::string::npos) gpu::Fail(name + ": its line is not in the library once");
  text.replace(place, from.size(), to);
  const std::filesystem::path target = std::filesystem::path(out) / "planted" / name / file;
  std::filesystem::create_directories(target.parent_path());
  std::ofstream(target, std::ios::binary) << text;
  return (std::filesystem::path(out) / "planted" / name).string();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) gpu::Fail("usage: <bench.hlsl> <dxc folder> <RTXDI-Library/Include> <out folder>");
  const std::string library = argv[3];
  const std::string out = argv[4];
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [start] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
  gpu::Device device(argv[2]);
  Bench bench(&device, argv[1], library);
  Passes passes = bench.Compile("", "");

  const std::vector<Scene> scenes = {
      {.name = "open"},
      {.name = "edge 40", .edge = 40},
      {.name = "edge 10", .edge = 10},
      {.name = "edge 80", .edge = 80},
      {.name = "leaves", .leaves = true},
      {.name = "normals", .tilt = 5.0},
  };
  struct Set {
    const char* name;
    DiPreset preset;
    bool one_ray_kind;
  };
  const std::array<Set, 4> sets = {{
      {"Unbiased", twattila::dlaa_helper::FULLSAMPLE_UNBIASED, false},
      {"Medium", twattila::dlaa_helper::FULLSAMPLE_MEDIUM, false},
      {"Ultra", twattila::dlaa_helper::FULLSAMPLE_ULTRA, false},
      {"Intro 8", twattila::dlaa_helper::INTRO_STEP_8, true},
  }};

  const double first_cell = seconds();
  bench.Run(&passes, sets[0].preset, false, scenes[1], true);
  std::printf("one cell of 4 seeds x 1,024 frames: %.2f s; expected for the %zu cells of the table and the faults: %.1f minutes at least\n", seconds() - first_cell, 2 * sets.size() * scenes.size(), (seconds() - first_cell) * double(2 * sets.size() * scenes.size() + 6) / 60.0);

  bool all_passed = true;
  const auto report = [&all_passed](const std::string& bar, Verdict verdict, const std::string& numbers) {
    all_passed = all_passed && verdict == Verdict::PASS;
    std::printf("%-8s %-38s %s\n", Name(verdict), bar.c_str(), numbers.c_str());
  };
  std::map<std::string, Result> right;  // by set, scene and sky
  double medium_worst = 0.0;
  std::string medium_place;
  std::printf("\nset      scene          class        | sun's K: error %%, 3 SE, noise | sky: error %%, 3 SE | light: error %%, 3 SE, noise | seeds\n");
  for (const Set& set : sets) {
    const bool judged = &set == &sets[0] || &set == &sets[2];
    const std::string set_name = std::string(set.name) + ": ";
    for (const bool has_sky : {false, true}) {
      for (const Scene& scene : scenes) {
        const Result result = bench.Run(&passes, set.preset, set.one_ray_kind, scene, has_sky, judged ? std::function<bool(const Result&)>([has_sky](const Result& so_far) { return Sharp(so_far, has_sky); }) : std::function<bool(const Result&)>());
        const std::string place = scene.name + (has_sky ? " + sky" : "");
        for (const Row& row : result.rows) {
          std::printf("%-8s %-14s %-12s | %+8.3f %7.3f %6.3f | %+8.3f %7.3f | %+8.3f %7.3f %6.3f | %u\n", set.name, place.c_str(), row.name.c_str(), 100 * row.sun.error, 100 * row.sun.three_se, row.sun_noise, 100 * row.sky.error, 100 * row.sky.three_se, 100 * row.light.error, 100 * row.light.three_se, row.light_noise, result.plays);
          const bool in_rule = (scene.edge == 40 && row.name != "umbra") || row.name == "leaf light";
          if (&set == &sets[1] && in_rule && std::abs(row.light.error) >= medium_worst) {
            medium_worst = std::abs(row.light.error);
            medium_place = std::format("{}, {}: {:+.1f} %", place, row.name, 100 * row.light.error);
          }
        }
        if (!judged) continue;
        right[set_name + place] = result;
        if (scene.name == "open" && !has_sky) report(set_name + "A-1 open", JudgeOpen(result), std::format("K from {:.7f} to {:.7f} in every pixel and frame", result.sun_least, result.sun_most));
        if (scene.edge != 0) report(set_name + "A-1 deep shadow, " + place, (result.deep_shadow_most == 0.0) ? Verdict::PASS : Verdict::FAIL, std::format("most K {:.7f}", result.deep_shadow_most));
        if (scene.edge != 0 && !has_sky) report(set_name + "A-3 " + place, JudgeEdge(result, scene.edge), std::format("10-90 % width {:.2f} of {:.0f} px, mean across it {:+.3f} % +- {:.3f}", result.edge_width, 0.8 * scene.edge, 100 * result.rows[0].sun.error, 100 * result.rows[0].sun.three_se));
        if (scene.name == "open" && has_sky) report(set_name + "A-6", JudgeNoise(result), std::format("brightness noise of one frame {:.4f}", result.rows[0].light_noise));
        report(set_name + ((scene.tilt > 0.0 && !has_sky) ? "A-1t" : ("A-2 " + place)), JudgeMeans(result, has_sky), std::format("{} seeds, noise of K {:.3f}, old rule: {}", result.plays, result.rows[0].sun_noise, std::ranges::all_of(result.rows, [has_sky](const Row& row) { return OldRule(row.sun, SunBar(row)) && (!has_sky || OldRule(row.sky, SunBar(row))); }) ? "PASS" : "FAIL"));
      }
    }
  }
  std::printf("\nTHE SET: Medium's worst class of the rule: %s -> %s\n\n", medium_place.c_str(), (medium_worst <= 0.02) ? "MEDIUM TAKES UNBIASED'S PLACE" : "Unbiased stands");

  // RTX Remix's whole set (rtx_options.cpp:283-311, rtx_rtxdi_rayquery.h:60-100) as far as this plane can show it: 3 tries for
  // all kinds, here all on the sun; one ray function, so the blocked light is thrown out and a fresh history asks no ray.
  DiPreset remix = twattila::dlaa_helper::INTRO_STEP_8;
  remix.sun_tries = 3;
  remix.history_frames = 4;
  remix.skip_fresh_history_ray = true;
  remix.boost_below_history = 0;
  struct Form {
    const char* name;
    DiPreset preset;
    bool one_ray_kind;
    uint32_t history;
    HistoryScene scene;
  };
  std::vector<Form> forms;
  for (const Set* set : {&sets[0], &sets[2]}) {
    forms.push_back({set->name, set->preset, false, 20, HistoryScene::LAST_FRAME});
    forms.push_back({set->name, set->preset, false, 4, HistoryScene::THIS_FRAME});
    forms.push_back({set->name, set->preset, false, 20, HistoryScene::THIS_FRAME});
  }
  forms.push_back({"RTX Remix whole", remix, true, 4, HistoryScene::THIS_FRAME});
  std::printf("light behind a walking shadow, sun alone: error %% +- 3 SE in the frames 0 | 1-2 | 3-4 | 5-8 | 9-16 | 17-32 after it left; error %% in each of the first 10 frames\n");
  for (Form& form : forms) {
    form.preset.history_frames = form.history;
    for (const uint32_t speed : {3u, 8u}) {
      const Result result = bench.Run(&passes, form.preset, form.one_ray_kind, {.name = "walking", .speed = speed}, false, TrailSharp, form.scene);
      std::string numbers = TrailNumbers(result);
      for (size_t index = FRAME_GROUPS.size(); index < result.rows.size(); ++index) numbers += std::format("{}{:+.1f}", (index == FRAME_GROUPS.size()) ? "; " : " ", 100 * result.rows[index].sun.error);
      numbers += std::format(" ({} seeds)", result.plays);
      const Verdict last_scene = JudgeTrail(result);
      // The trail of a short history is known and allowed: only its length has a bar.
      const Error& late = result.rows[4].sun;
      const Error& end = result.rows[5].sun;
      const Verdict this_scene = (late.error < -0.07 || std::abs(end.error) > 0.02) ? Verdict::FAIL : ((late.three_se > 0.01 || end.three_se > 0.01) ? Verdict::UNJUDGED : Verdict::PASS);
      const std::string name = std::format("{}, history {}, {} frame's scene, {} px a frame", form.name, form.history, (form.scene == HistoryScene::LAST_FRAME) ? "last" : "this", speed);
      if (form.scene == HistoryScene::LAST_FRAME) {
        report("A-10 " + name, last_scene, numbers);
      } else if (form.history == 4) {
        report("A-11 " + name, this_scene, numbers);
      } else {
        const bool caught = last_scene == Verdict::FAIL && this_scene == Verdict::FAIL;
        all_passed = all_passed && caught;
        std::printf("%-8s planted: A-10 %s, A-11 %s: %s %s\n", caught ? "caught" : "MISSED", Name(last_scene), Name(this_scene), name.c_str(), numbers.c_str());
      }
    }
  }
  std::printf("\n");

  // The noise bar's right builds, other seeds; mean and noise judged.
  for (const Set* set : {&sets[0], &sets[2]}) {
    const std::string set_name = std::string(set->name) + ": ";
    for (const bool has_sky : {false, true}) {
      const auto sharp = [has_sky](const Result& so_far) { return Sharp(so_far, has_sky); };
      for (const size_t scene : {size_t{1}, size_t{4}, size_t{5}}) {
        const std::string place = scenes[scene].name + (has_sky ? " + sky" : "");
        const Result result = bench.Run(&passes, set->preset, false, scenes[scene], has_sky, sharp, HistoryScene::LAST_FRAME, OTHER_SEEDS);
        const NoiseCheck noise = JudgeNoiseBeside(result, right.at(set_name + place), result.rows.size());
        report(set_name + "A-2 " + place + ", other seeds", Worst(JudgeMeans(result, has_sky), noise.verdict), noise.numbers);
      }
    }
  }

  const DiPreset unbiased = twattila::dlaa_helper::FULLSAMPLE_UNBIASED;
  const auto planted = [&all_passed](const char* name, Verdict verdict, const std::string& numbers) {
    all_passed = all_passed && verdict == Verdict::FAIL;
    std::printf("%-8s planted: %-52s %s\n", (verdict == Verdict::FAIL) ? "caught" : "MISSED", name, numbers.c_str());
  };
  {
    Passes faulty = bench.Compile("", Plant(library, out, "no_m", "Rtxdi/DI/SpatialResampling.hlsli", "RTXDI_CombineDIReservoirs(state, neighborSample, RTXDI_GetNextRandom(rng), neighborWeight)", "RTXDI_InternalSimpleResample(state, neighborSample, RTXDI_GetNextRandom(rng), neighborWeight, neighborSample.weightSum, neighborSample.M)"));
    const Result result = bench.Run(&faulty, unbiased, false, scenes[0], false);
    planted("A-1, a neighbour's weight without its M", JudgeOpen(result), std::format("K from {:.4f} to {:.4f}", result.sun_least, result.sun_most));
  }
  {
    Passes faulty = bench.Compile("", Plant(library, out, "no_own_light", "Rtxdi/DI/SpatialResampling.hlsli", "piSum += ps * neighborSample.M;", ""));
    const Result result = bench.Run(&faulty, unbiased, false, scenes[5], false);
    planted("A-1t, the neighbour's own light left out of the sum", JudgeMeans(result, false), std::format("K {:+.1f} %", 100 * result.rows[0].sun.error));
  }
  for (const char* size : {"1.3f", "1.04f"}) {
    Passes faulty = bench.Compile(std::string("DISK_SIZE=") + size, "");
    const Result result = bench.Run(&faulty, unbiased, false, scenes[1], false, [](const Result& so_far) { return Sharp(so_far, false); });
    planted((std::string("A-3, the disk's size x ") + size).c_str(), JudgeEdge(result, scenes[1].edge), std::format("10-90 % width {:.2f} of 32 px; A-2 alone: {}", result.edge_width, Name(JudgeMeans(result, false))));
  }
  // One ray of the wrong kind or from the wrong place: A-2 with its noise.
  struct RayFault {
    const char* define;
    const char* name;
    size_t scene;
  };
  for (const RayFault& fault : {RayFault{"FIRST_PICK_EXACT", "A-2, the first pick by the exact ray, leaves", 4},
                                RayFault{"HISTORY_RAY_EXACT", "A-2, last frame's light by the exact ray, leaves", 4},
                                RayFault{"HISTORY_RAY_FROM_THIS_SURFACE", "A-2, last frame's ray from this pixel, edge 40", 1},
                                RayFault{"NEIGHBOUR_RAY_FROM_CENTRE", "A-2, the neighbours' rays from this pixel, edge 40", 1}}) {
    Passes faulty = bench.Compile(fault.define, "");
    const Result result = bench.Run(&faulty, unbiased, false, scenes[fault.scene], false);
    const NoiseCheck noise = JudgeNoiseBeside(result, right.at("Unbiased: " + scenes[fault.scene].name), result.rows.size());
    planted(fault.name, Worst(JudgeMeans(result, false), noise.verdict), std::format("mean {} ({:+.2f} %), noise {}: {}", Name(JudgeMeans(result, false)), 100 * result.rows[0].sun.error, Name(noise.verdict), noise.numbers));
  }
  // Last frame's scene kept one frame too long, behind the wide shadow and behind one as narrow as its step.
  for (const uint32_t speed : {3u, 8u}) {
    for (const uint32_t shadow : {WALKING_SHADOW, speed}) {
      const Scene scene = {.name = "walking", .speed = speed, .shadow = shadow};
      const std::string place = std::format("{} px a frame, shadow {} px", speed, shadow);
      const Result first = bench.Run(&passes, unbiased, false, scene, false, TrailSharp);
      const Result other = bench.Run(&passes, unbiased, false, scene, false, TrailSharp, HistoryScene::LAST_FRAME, OTHER_SEEDS);
      const NoiseCheck same = JudgeNoiseBeside(other, first, FRAME_GROUPS.size());
      report("Unbiased: A-10 " + place, Worst(JudgeTrail(first), Worst(JudgeTrail(other), same.verdict)), TrailNumbers(other) + "; " + same.numbers);
      const Result old = bench.Run(&passes, unbiased, false, scene, false, TrailSharp, HistoryScene::TWO_FRAMES_AGO);
      const NoiseCheck noise = JudgeNoiseBeside(old, first, FRAME_GROUPS.size());
      planted(("A-10, a scene two frames old, " + place).c_str(), Worst(JudgeTrail(old), noise.verdict), std::format("mean {} ({}), noise {}: {}; most K {:.0f} ({:.0f})", Name(JudgeTrail(old)), TrailNumbers(old), Name(noise.verdict), noise.numbers, old.sun_most, first.sun_most));
    }
  }
  {
    DiPreset faulty = unbiased;
    faulty.drop_blocked_light = true;
    for (const bool has_sky : {false, true}) {
      const Result result = bench.Run(&passes, faulty, false, scenes[4], has_sky);
      planted(has_sky ? "A-2, blocked light thrown out, leaves + sky" : "A-2, blocked light thrown out, leaves", JudgeMeans(result, has_sky), std::format("leaf light {:+.1f} % (light)", 100 * result.rows[0].light.error));
    }
  }
  {
    DiPreset faulty = unbiased;
    faulty.neighbour_test = ReuseTest::SURFACE;
    const Result result = bench.Run(&passes, faulty, false, scenes[1], true);
    planted("A-2, Medium's neighbour test, edge 40 + sky", JudgeMeans(result, true), std::format("half shadow {:+.1f} %, lit < 32 px {:+.1f} % (light)", 100 * result.rows[0].light.error, 100 * result.rows[2].light.error));
  }
  {
    // This bench's own first mistake; FullSample's DI pass over time as it ships (bench.hlsl).
    Passes faulty = bench.Compile("TEMPORAL_PLAIN_COUNT", "");
    const Result edge = bench.Run(&faulty, unbiased, false, scenes[2], false, [](const Result& so_far) { return Sharp(so_far, false); });
    planted("A-2, last frame's light without balance and ray, edge 10", JudgeMeans(edge, false), std::format("half shadow {:+.2f} % +- {:.2f}", 100 * edge.rows[0].sun.error, 100 * edge.rows[0].sun.three_se));
    const Result normals = bench.Run(&faulty, unbiased, false, scenes[5], true);
    planted("A-2, the same, normals + sky", JudgeMeans(normals, true), std::format("sky {:+.2f} % +- {:.2f}", 100 * normals.rows[0].sky.error, 100 * normals.rows[0].sky.three_se));
  }
  {
    Passes faulty = bench.Compile("SUN_TARGET_HALF", "");
    const Result result = bench.Run(&faulty, unbiased, false, scenes[0], true);
    planted("A-6, the sun's weight x 0.5", JudgeNoise(result), std::format("noise {:.4f}", result.rows[0].light_noise));
  }
  std::printf("\n%s (%.0f s)\n", all_passed ? "PASSED" : "NOT PASSED", seconds());
  return all_passed ? 0 : 1;
}
