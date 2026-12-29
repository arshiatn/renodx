/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's adaptive light sampling (NEE-AT) in the helper (R-2536 step N1): its own passes (LightsBaker.hlsl, unmodified)
// run in the order and with the constants of rt_neeat_host.hpp, the picks by rt_neeat.hlsli.
// 1. CPU: the frame's steps, the tiles' moves, when it starts over.
// 2. A first frame of 300 torches: the records, the weights (power, the view's boost), each torch's entries in the list of
//    all torches, the list, every tile's list, the votes the picks write; what the firefly filter cuts, pixel by pixel.
// 3. The next frame, its list shuffled, torches gone and new: given votes follow their torch, count for it, fill the tiles.
//    A moved camera: the votes follow the picture. rt_neeat_inputs.hlsl's depth and motion against the processor's.
// 4. The mean of many frames against the sum over all torches with their shadows, for the picture and for each 8 x 8 tile:
//    29 to 9,576 torches, the list shuffled every frame; near the screen and far from it; every pair of NEEAT_PICKS. The
//    firefly filter is off here, it takes light away; a row a preset says how much, at three middle greys. The noise at one
//    frame of picks a trace.
// 5. rt_neeat_first.hlsl over a ray traced scene with a wall, torches without a size, of 0.25 m (the game's default) and 1 m:
//    each colour's mean, and each tile's light, against every listed torch's own rays. A plant's triangle with every torch behind it: their
//    matt light alone. LightPoint. The floor as cloth that light goes through too,
//    every second torch under it (ours: the mark and the split of the game's light are our wiring).
// Faults (each must fail the part named) in the bridge, the shaders, the host's steps, constants and maps.
// A mean whose error is over its limit is UNJUDGED: the run then ends with 3, never in PASS.
// 6. rt_path.cs_6_5.hlsl's reflections: the weight of their votes with NVIDIA's material on the light, and that no vote changes the light.
// 7. Torch Lists at High and Ultra (rt_neeat_host.hpp NEEAT_LIST_SIZES): 2, 3 and 5 with each, every tile's list at three render sizes, the
//    noise by the number of torches; and at each size the request's form (rt_neeat.hlsli without NEEAT_QUALITY_PRESET) against NVIDIA's
//    names compiled in, bit by bit. NVIDIA room: none, her rooms (RTXPT RegressionTesting, vk_gltf_renderer, Khronos') show the light of a
//    choice, never a list, and the light must be the same whichever is chosen.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <RTXPT root> <Donut include> <scratch folder> [parts, all: 1234567]
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include <DirectXPackedVector.h>

#include "./gpu.hpp"

#include "../../src/games/twattila/dlaa_helper/rt_neeat_host.hpp"
#include "../part_names.hpp"
#include "../tw_ray_scene.hpp"
#include "../tw_drawn_normal.hpp"

using namespace twattila::dlaa_helper;
using twattila::dlaa_bridge::RT_LIGHT_LINEAR;
using twattila::dlaa_bridge::RT_LIGHT_REAL;
using twattila::dlaa_bridge::RT_LIGHT_SMOOTH;

namespace {

int failures = 0;
int unjudged = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  return passed;
}

void Unjudged(const std::string& what) {
  ++unjudged;
  std::printf("UNJUDGED %s\n", what.c_str());
}

struct Torch {
  LightPlace light;
  std::array<float, 3> colour;
  uint32_t kind = 0;  // dlaa_bridge.h RT_LIGHT_*
};

constexpr std::array<float, 3> CAMERA = {32.f, 12.f, -10.f};
constexpr float ZOOM_X = 1.f;
constexpr float ZOOM_Y = 1.5f;
constexpr float NEAR_PLANE = 0.1f;
constexpr NeeatSettings NO_FILTER = {.firefly_filter = false};
constexpr uint32_t BALANCED = 2;  // of NEEAT_PICKS
// Torch Lists' sizes, by hand [NV: NEEATConfig.h:36-50 TILE_SIZE, LOCAL_PROXY_COUNT, WINDOW_SIZE].
constexpr std::array<NeeatListSize, 3> SIZES = {{{8, 128}, {8, 256}, {6, 512}}};
constexpr std::array<uint32_t, 3> WINDOWS = {8, 10, 10};
constexpr std::array<const char*, 3> SIZE_NAMES = {"Low", "High", "Ultra"};
constexpr uint32_t REQUESTED = 3;  // not compiled in: a build asks the request

NeeatView ViewOf(uint64_t trace, uint32_t width, uint32_t height, size_t lights, float middle_grey = 0.18f, uint32_t dlss_mode = BALANCED) {
  // Looking along +z, a reversed depth without a far plane.
  return {.trace = trace, .dlss_mode = dlss_mode, .width = width, .height = height, .torches = static_cast<uint32_t>(lights), .camera = CAMERA, .view_projection = {{{ZOOM_X, 0.f, 0.f, -ZOOM_X * CAMERA[0]}, {0.f, ZOOM_Y, 0.f, -ZOOM_Y * CAMERA[1]}, {0.f, 0.f, 0.f, NEAR_PLANE}, {0.f, 0.f, 1.f, -CAMERA[2]}}}, .reversed_depth = true, .middle_grey = middle_grey};
}

// `count` torches in a square town of `side` metres round the floor's middle, two at every third place.
std::vector<Torch> Town(uint32_t count, float side, std::mt19937* random) {
  const auto number = [random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(*random); };
  std::vector<Torch> town;
  while (town.size() < count) {
    const std::array<float, 3> place = {32.f + side * number(-0.5f, 0.5f), number(2.f, 6.f), 24.f + side * number(-0.5f, 0.5f)};
    for (int at_place = 0; at_place < 1 + ((*random)() % 3 == 0 ? 1 : 0) && town.size() < count; ++at_place) {
      const float strength = number(50.f, 200.f);
      town.push_back({.light = {.place = place, .reach = number(8.f, 16.f)}, .colour = {strength, strength * number(0.4f, 0.8f), strength * number(0.1f, 0.4f)}});
    }
  }
  return town;
}

struct Paths {
  std::string repository;
  std::string dxc;
  std::string rtxdi;
  std::string rtxpt;
  std::string donut;
  std::string scratch;
  std::string Helper(const std::string& file) const { return repository + "\\src\\games\\twattila\\dlaa_helper\\" + file; }
};

bool Asked(const std::string& parts, char part) {
  return parts.find(part) != std::string::npos;
}

std::string ForwardSlashes(std::string path) {
  std::ranges::replace(path, '\\', '/');
  return path;
}

// A helper file's text, its lines ended by \n alone.
std::string SourceOf(const Paths& paths, const std::string& file) {
  std::ifstream stream(paths.Helper(file), std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  std::erase(text, '\r');
  return text;
}

using Changes = std::vector<std::pair<std::string, std::string>>;
// A copy of a helper shader with a fault planted, its own includes still the helper's: the copy's path.
std::string Faulty(const Paths& paths, const std::string& file, const std::string& name, const Changes& changes) {
  std::string text = SourceOf(paths, file);
  const auto replace_all = [&](const std::string& from, const std::string& to) {
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
  };
  for (const auto& [from, to] : changes) {
    if (text.find(from) == std::string::npos) gpu::Fail(std::format("fault {}: its text is not in {}", name, file));
    replace_all(from, to);
  }
  replace_all("#include \"./", "#include \"" + ForwardSlashes(paths.Helper("")));
  const std::string path = paths.scratch + "\\" + name + "_" + file;
  std::ofstream(path, std::ios::binary) << text;
  return ForwardSlashes(path);
}

// The flags of a shader that picks (rt_neeat.hlsli, Build).
std::vector<std::string> PickFlags(const Paths& paths, NeeatPickCounts picks, uint32_t list_size = 0) {
  return {"-D", "TARGET_D3D12", "-I", paths.rtxdi, "-I", paths.rtxpt + "\\Rtxpt\\Shaders", "-D", std::format("RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT={}", picks.candidates), "-D", std::format("RTXPT_NEE_FULL_SAMPLE_COUNT={}", picks.rays), "-D", std::format("NEEAT_QUALITY_PRESET={}", list_size)};
}

// What a fault changes of a frame: its steps and constants, or the maps left as if no torch had moved.
struct HostFault {
  std::function<void(NeeatFrame*)> frame;
  bool maps_by_index = false;
};

// NVIDIA's passes at one render size, over rt_neeat_host.hpp.
class Lists {
 public:
  Lists(gpu::Device* gpu, const Paths& paths, uint32_t width, uint32_t height, uint32_t list_size = 0) : size(list_size), gpu_(gpu), width_(width), height_(height) {
    for (const NeeatResource& resource : NeeatResources(width, height, list_size)) {
      const bool texture = resource.kind == NeeatResource::Kind::TEXTURE;
      made_[resource.name] = texture ? gpu->Texture(resource.width, resource.height, resource.format) : gpu->Buffer(uint64_t{resource.width} * resource.stride);
      views[resource.name] = {made_[resource.name].Get(), resource.format, resource.width, resource.stride};
      slots_[resource.name] = {resource.slot, resource.kind};
    }
    // The floor's depth, no motion.
    const std::vector<float> depth(size_t{width} * height, 10.f);
    gpu->WriteTexture(made_["t_depthBuffer"].Get(), depth.data(), 4);
    const std::vector<uint32_t> motion(size_t{width} * height, 0);
    gpu->WriteTexture(made_["t_motionVectors"].Get(), motion.data(), 4);
    gpu->Execute();
    // Every pass of a frame with votes; three of them have a build for each size of the lists (build.ps1), the rest Low's.
    NeeatState state;
    state.Begin(ViewOf(1, width, height, 1), {.list_size = list_size});
    state.LateRan();
    const NeeatFrame frame = state.Begin(ViewOf(2, width, height, 1), {.list_size = list_size});
    for (const auto* steps : {&frame.early, &frame.late}) {
      for (const NeeatStep& step : *steps) {
        if (step.entry == nullptr) continue;
        gpu::Pass& pass = passes_[step.entry];
        const std::string_view entry = step.entry;
        const bool sized = entry == "ProcessFeedbackHistoryP1b" || entry == "ProcessFeedbackHistoryP2" || entry == "ProcessFeedbackHistoryP3";
        pass = gpu->Compile(paths.rtxpt + "\\Rtxpt\\Shaders\\Libraries\\LightsBaker\\LightsBaker.hlsl", step.entry, {"-Zsb", "-D", "RTXPT_SHADER_DEBUG=0", "-D", std::format("NEEAT_QUALITY_PRESET={}", sized ? list_size : 0), "-D", "TARGET_D3D12", "-I", paths.donut});
        gpu->Bind(&pass, views);
        // P3 has half as many threads as a list has places (LightsBaker.hlsl:2189).
        if (UINT threads = 0; entry == "ProcessFeedbackHistoryP3") {
          pass.reflection->GetThreadGroupSize(&threads, nullptr, nullptr);
          if (threads * 2 != SIZES[list_size].places) Report(false, std::format("NVIDIA's {} has {} places, not {}", SIZE_NAMES[list_size], threads * 2, SIZES[list_size].places));
        }
        // Each binding is one the host names, at its register, or one of the null ones.
        gpu::Device::ForEachBinding(pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
          const std::string name = bind.Name;
          const auto slot = slots_.find(name);
          const bool null_view = bind.BindPoint == 125 || bind.BindPoint == 126 || name == "u_envLightLookupMap" || name == "t_envRadianceAndImportanceMap";
          if ((slot == slots_.end()) ? !null_view : slot->second.first != bind.BindPoint) Report(false, std::format("{}: binding {} at {} is not the host's", step.entry, name, bind.BindPoint));
        });
      }
    }
  }

  // The lists of a trace: the steps as the host orders them.
  void Trace(uint64_t trace, const std::vector<Torch>& torches, const NeeatSettings& settings, const HostFault& fault = {}) {
    std::vector<LightPlace> places;
    std::vector<nvidia::PolymorphicLightInfo> records;
    for (const Torch& torch : torches) {
      places.push_back(torch.light);
      records.push_back(PackTorch(torch.light, torch.colour, torch.kind));
    }
    const std::vector<nvidia::PolymorphicLightInfoEx> records_ex(torches.size(), nvidia::PolymorphicLightInfoEx::empty());
    if (state.StartsOver(trace, width_, height_, size)) last_places_.clear();
    MatchLights(places, last_places_, &maps);
    if (fault.maps_by_index) {
      for (uint32_t light = 0; light < maps.current_to_previous.size(); ++light) maps.current_to_previous[light] = (light < last_places_.size()) ? light : NO_MATCHING_LIGHT;
      for (uint32_t light = 0; light < maps.previous_to_current.size(); ++light) maps.previous_to_current[light] = (light < places.size()) ? light : NO_MATCHING_LIGHT;
    }
    NeeatSettings sized = settings;
    sized.list_size = size;
    frame = state.Begin(ViewOf(trace, width_, height_, torches.size(), middle_grey, dlss_mode), sized);
    if (fault.frame) fault.frame(&frame);
    last_places_ = places;
    gpu_->Write(made_["u_controlBuffer"].Get(), &frame.control, sizeof(frame.control));
    gpu_->Execute();
    for (const NeeatStep& step : frame.early) {
      if (step.entry != nullptr) {
        gpu_->Dispatch(&passes_[step.entry], step.groups[0], step.groups[1], step.groups[2], step.barrier);
        continue;
      }
      gpu_->Execute();
      gpu_->Write(made_["u_lightsBuffer"].Get(), records.data(), records.size() * sizeof(records[0]));
      gpu_->Write(made_["u_lightsExBuffer"].Get(), records_ex.data(), records_ex.size() * sizeof(records_ex[0]));
      gpu_->Write(made_["u_historyRemapCurrentToPast"].Get(), maps.current_to_previous.data(), maps.current_to_previous.size() * 4);
      gpu_->Write(made_["u_historyRemapPastToCurrent"].Get(), maps.previous_to_current.data(), maps.previous_to_current.size() * 4);
      gpu_->Execute();
    }
    for (const NeeatStep& step : frame.late) gpu_->Dispatch(&passes_[step.entry], step.groups[0], step.groups[1], step.groups[2], step.barrier);
    gpu_->Execute();
    state.LateRan();
  }

  // The views of rt_neeat.hlsli.
  gpu::Views BridgeViews() const {
    return {{"neeat_control", views.at("u_controlBuffer")}, {"neeat_lights", views.at("u_lightsBuffer")}, {"neeat_lights_ex", views.at("u_lightsExBuffer")}, {"neeat_proxy_counts", views.at("u_perLightProxyCounters")}, {"neeat_proxies", views.at("u_lightSamplingProxies")}, {"neeat_tiles", views.at("u_localSamplingBuffer")}, {"neeat_boost", views.at("u_lightWeightsBoost")}, {"neeat_vote_weight", views.at("u_feedbackTotalWeight")}, {"neeat_vote_light", views.at("u_feedbackCandidates")}};
  }

  ID3D12Resource* Get(const char* name) { return made_.at(name).Get(); }

  // Every tile's list.
  std::vector<uint32_t> Tiles() {
    const NeeatListSize& own = SIZES[size];
    return gpu_->Read<uint32_t>(Get("u_localSamplingBuffer"), size_t{(width_ + own.tile - 1) / own.tile + 1} * ((height_ + own.tile - 1) / own.tile + 1) * own.places);
  }
  std::string Name() const { return (size == 0) ? "" : std::format("Torch Lists {}: ", SIZE_NAMES[size]); }

  const uint32_t size;  // the row of SIZES
  NeeatState state;
  NeeatFrame frame = {};
  LightMaps maps;
  gpu::Views views;
  float middle_grey = 0.18f;
  uint32_t dlss_mode = BALANCED;

 private:
  gpu::Device* gpu_;
  uint32_t width_;
  uint32_t height_;
  std::map<std::string, gpu::ComPtr<ID3D12Resource>> made_;
  std::map<std::string, std::pair<uint32_t, NeeatResource::Kind>> slots_;
  std::map<std::string, gpu::Pass> passes_;
  std::vector<LightPlace> last_places_;
};

void PartHost(const Paths& paths) {
  // `moved_by`: the size whose moves the host makes, another one than the lists' for a fault.
  const auto moves = [](uint32_t size, uint32_t moved_by) {
    const uint32_t tile = SIZES[size].tile;
    NeeatState state;
    std::vector<uint32_t> seen(size_t{tile} * tile, 0);
    bool follows = true;
    nvidia::uint2 last = {};
    for (uint64_t trace = 1; trace <= 1024; ++trace) {
      const NeeatFrame frame = state.Begin(ViewOf(trace, 200, 100, 10), {.list_size = moved_by});
      state.LateRan();
      const nvidia::uint2 jitter = frame.control.LocalSamplingTileJitter;
      const bool inside = jitter.x < tile && jitter.y < tile;
      follows = follows && inside && frame.control.LocalSamplingTileJitterPrev.x == last.x && frame.control.LocalSamplingTileJitterPrev.y == last.y;
      if (inside) ++seen[jitter.y * tile + jitter.x];
      last = jitter;
    }
    const auto [fewest, most] = std::ranges::minmax_element(seen);
    const double even = 1024. / seen.size();
    Report((follows && *fewest >= 0.75 * even && *most <= 1.25 * even) == (size == moved_by),
           std::format("1 {}{}: the tiles' {} moves over 1,024 traces: {} to {} times each (even: {:.1f}), each trace naming the last's {}", (size == moved_by) ? "" : "fault moved by Low's tile, ", SIZE_NAMES[size], seen.size(), *fewest, *most, even, follows));
  };
  for (uint32_t size = 0; size < SIZES.size(); ++size) moves(size, size);
  moves(2, 0);

  // By hand: the tiles across and down, one more each way, times the places [NV: LightsBaker.cpp:416-437].
  struct Room {
    uint32_t width;
    uint32_t height;
    std::array<uint32_t, 3> places;
  };
  bool rooms_right = true;
  for (const Room& room : {Room{1920, 1080, {241 * 136 * 128, 241 * 136 * 256, 321 * 181 * 512}}, Room{2227, 1253, {280 * 158 * 128, 280 * 158 * 256, 373 * 210 * 512}}, Room{3840, 2160, {481 * 271 * 128, 481 * 271 * 256, 641 * 361 * 512}}}) {
    for (uint32_t size = 0; size < SIZES.size(); ++size) {
      const std::vector<NeeatResource> resources = NeeatResources(room.width, room.height, size);
      const NeeatResource& list = *std::ranges::find(resources, std::string_view("u_localSamplingBuffer"), &NeeatResource::name);
      const NeeatFrame frame = NeeatState().Begin(ViewOf(1, room.width, room.height, 10), {.list_size = size});
      const nvidia::uint2 tiles = frame.control.LocalSamplingResolution;
      rooms_right = rooms_right && list.width == room.places[size] && tiles.x * tiles.y * SIZES[size].places == room.places[size] && frame.control.TileBufferHeight == tiles.y && frame.late.back().groups == std::array<uint32_t, 3>{tiles.x, tiles.y, 1};
    }
  }
  Report(rooms_right, "1 the lists' buffer, the tiles and P3's groups at 1920 x 1080, 2227 x 1253 and 3840 x 2160, at every size");
  // 5120 x 2160 at Ultra: 855 x 361 tiles, 158 M places, over the 2^27 a view may count; at 3840 x 2160 118 M.
  const auto kept = [](uint32_t asked, uint32_t width, uint32_t height) { return NeeatListSizeFor(asked, width, height); };
  Report(kept(2, 3840, 2160) == 2 && kept(2, 5120, 2160) == 1 && kept(1, 5120, 2160) == 1 && kept(1, 7680, 4320) == 1 && kept(2, 7680, 4320) == 1 && kept(0, 7680, 4320) == 0 && kept(3, 1920, 1080) == 2, "1 Ultra goes to High where its lists are over 2^27 places, a number past Ultra is Ultra");

  const auto names = [](const std::vector<NeeatStep>& steps) {
    std::string list;
    for (const NeeatStep& step : steps) list += std::format("{}{} {}x{}; ", step.barrier ? "| " : "", (step.entry == nullptr) ? "upload" : step.entry, step.groups[0], step.groups[1]);
    return list;
  };
  // Worked out by hand from LightsBaker.cpp for 200 x 100 pixels and 300 torches.
  const std::string first_early =
      "| ResetLightProxyCounters 3x1; ResetPastToCurrentHistory 3x1; | upload 0x0; | ComputeWeights 1x1; | ComputeProxyCounts 3x1; | ComputeProxyBaselineOffsets 1x1; "
      "| CreateProxyJobs 3x1; | ExecuteProxyJobs 771x1; ";
  const std::string next_early =
      "| ProcessFeedbackHistoryPreFilterA 15x8; ResetLightProxyCounters 3x1; ResetPastToCurrentHistory 3x1; | upload 0x0; | ProcessFeedbackHistoryPreFilterB 15x8; | ComputeWeights 1x1; "
      "| ProcessFeedbackHistoryP0 25x13; | ComputeProxyCounts 3x1; | ComputeProxyBaselineOffsets 1x1; | CreateProxyJobs 3x1; | ExecuteProxyJobs 771x1; ";
  const std::string late = "| ProcessFeedbackHistoryP1a 13x7; | ProcessFeedbackHistoryP1b 25x13; | ProcessFeedbackHistoryP2 4x2; ClearFeedbackHistory 25x13; | ProcessFeedbackHistoryP3 26x14; ";
  NeeatState fresh;
  const auto begin = [&fresh](uint64_t trace, uint32_t width, uint32_t lights) { return fresh.Begin(ViewOf(trace, width, 100, lights), {}); };
  const NeeatFrame one = begin(1, 200, 300);
  fresh.LateRan();
  const NeeatFrame two = begin(2, 200, 300);
  fresh.LateRan();
  Report(names(one.early) == first_early && names(one.late) == late && names(two.early) == next_early && names(two.late) == late, "1 the steps of a first and of a second trace");
  // Tiles of 6: 34 + 1 across, 17 + 1 down.
  const std::string late_ultra = "| ProcessFeedbackHistoryP1a 13x7; | ProcessFeedbackHistoryP1b 25x13; | ProcessFeedbackHistoryP2 5x3; ClearFeedbackHistory 25x13; | ProcessFeedbackHistoryP3 35x18; ";
  Report(names(NeeatState().Begin(ViewOf(1, 200, 100, 300), {.list_size = 1}).late) == late && names(NeeatState().Begin(ViewOf(1, 200, 100, 300), {.list_size = 2}).late) == late_ultra, "1 the late steps with Torch Lists at High and at Ultra");
  if (names(two.early) != next_early || names(one.early) != first_early) std::printf("  %s\n  %s\n", names(one.early).c_str(), names(two.early).c_str());
  // [NV: Sample.cpp:2202-2208] the preset's strength x grey x 1,000 / sqrt(0.18).
  const NeeatFrame unfiltered = NeeatState().Begin(ViewOf(1, 200, 100, 1), NO_FILTER);
  const NeeatFrame no_grey = NeeatState().Begin(ViewOf(1, 200, 100, 1, 0.f), {});
  const FireflyThresholds ungreyed = FireflyThresholdsOf(BALANCED, 0.f);
  bool thresholds_right = unfiltered.firefly_threshold == 0.f && unfiltered.firefly_training == 0.f && no_grey.firefly_threshold == 0.f && no_grey.firefly_training == 0.f && ungreyed.paths == 0.f && ungreyed.training == 0.f;
  bool swapped_seen = true;
  std::string thresholds;
  constexpr std::array<double, NEEAT_PICKS.size()> THRESHOLDS = {424.2641, 84.8528, 42.4264, 21.2132, 4.2426, 84.8528};
  for (uint32_t mode = 0; mode < THRESHOLDS.size(); ++mode) {
    const NeeatFrame filtered = NeeatState().Begin(ViewOf(1, 200, 100, 1, 0.18f, mode), {});
    const float threshold = filtered.firefly_threshold;
    // SHaRC's training paths: 0.50 in every mode.
    const auto right = [&](float paths, float training) { return std::abs(paths - THRESHOLDS[mode]) < 1e-3 && std::abs(training - 212.1320) < 1e-3; };
    // What the paths get without NEE-AT's lists.
    const FireflyThresholds alone = FireflyThresholdsOf(mode, 0.18f);
    thresholds_right = thresholds_right && right(threshold, filtered.firefly_training) && right(alone.paths, alone.training);
    swapped_seen = swapped_seen && !right(alone.training, alone.paths);
    thresholds += std::format(" {:.4f}", threshold);
  }
  Report(thresholds_right, "1 the firefly filter is on by default, its threshold at a middle grey of 0.18 by the DLSS mode:" + thresholds + "; SHaRC's training 212.1320 in each; 0 with the filter off or no grey; the same without the lists");
  Report(swapped_seen, "1 fault the_paths_and_the_training_swapped");
  const auto starts_over = [](const NeeatFrame& frame) {
    return frame.control.LastFrameTemporalFeedbackAvailable == 0 && frame.control.HistoricTotalLightCount == 0 && frame.control.BakerConstants.UpdateCounter == 1 && frame.control.GlobalFeedbackUseWeight == 0.f;
  };
  const NeeatFrame three = begin(3, 200, 300);
  fresh.LateRan();
  const bool goes_on = !starts_over(two) && !starts_over(three) && two.control.LastFrameLocalSamplesAvailable == 0 && three.control.LastFrameLocalSamplesAvailable == 1 && three.control.TotalMaxFeedbackCount == 200 * 104;
  const bool gap = fresh.StartsOver(5, 200, 100, 0) && starts_over(begin(5, 200, 300));  // trace 4 is missing, and this one's late part
  const bool no_late = fresh.StartsOver(6, 200, 100, 0) && starts_over(begin(6, 200, 300));
  fresh.LateRan();
  const bool goes_on_after = !fresh.StartsOver(7, 200, 100, 0) && !starts_over(begin(7, 200, 300));
  fresh.LateRan();
  const bool size = fresh.StartsOver(8, 300, 100, 0) && starts_over(begin(8, 300, 300));
  fresh.LateRan();
  const NeeatFrame none = begin(9, 300, 0);
  const NeeatFrame zero = {};
  const bool empty = none.early.empty() && none.late.empty() && std::memcmp(&none.control, &zero.control, sizeof(zero.control)) == 0 && starts_over(begin(10, 300, 300));
  fresh.LateRan();
  const bool unforgotten = !fresh.StartsOver(11, 300, 100, 0);
  fresh.Forget();
  const bool told = unforgotten && fresh.StartsOver(11, 300, 100, 0) && starts_over(begin(11, 300, 300));  // tw_rt_ao_half: who tells it at a cut
  fresh.LateRan();
  // Fires behind the torches (rt_fire_lights.hlsl): 300 torches, 4,096 places for triangles, 128 for clusters.
  NeeatState burning;
  const auto fires = [&burning](uint64_t trace, uint32_t torches, uint32_t triangles, uint32_t clusters) {
    NeeatView view = ViewOf(trace, 200, 100, torches);
    view.fire_triangles = triangles;
    view.fire_clusters = clusters;
    return burning.Begin(view, {.light_room = 65536});
  };
  fires(1, 250, 0, 0);
  burning.LateRan();
  const NeeatFrame alight = fires(2, 300, 4096, 128);
  burning.LateRan();
  const NeeatFrame after = fires(3, 280, 0, 0);
  const auto right = [](const NeeatFrame& frame, uint32_t torches, uint32_t triangles, uint32_t clusters, uint32_t past_torches, uint32_t past_lights) {
    const nvidia::NEEAT::ControlData& control = frame.control;
    const nvidia::NEEAT::LightsBakerConstants& constants = control.BakerConstants;
    const bool on = clusters != 0;
    return control.AnalyticLightCount == torches && control.TriangleLightCount == triangles && control.LightClusterCount == clusters
           && control.TotalLightCount == torches + triangles + clusters && control.HistoricTotalLightCount == past_lights && frame.past_torches == past_torches
           && constants.EnableLightClusters == (on ? 1u : 0u) && constants.LightClusterLODExponent == (on ? 2.f : 0.f) && constants.LightClusterLODMultiplier == (on ? 3000.f : 0.f)
           && constants.LightClusterBrightnessExponent == (on ? 0.5f : 0.f) && std::max(constants.CurrentWeightsBufferOffset, constants.HistoricWeightsBufferOffset) == 65537;
  };
  Report(right(alight, 300, 4096, 128, 250, 250) && right(after, 280, 0, 0, 300, 4524), "1 the fires' triangles and clusters are in the counts, the last list's torches told apart from its other lights");
  Report(!right(alight, 300, 4096, 128, 4524, 250) && !right(after, 280, 0, 0, 4524, 4524), "1 fault all_lights_for_the_last_torches");
  const std::string burning_steps = names(alight.early);
  const std::string after_steps = names(after.early);
  // Groups of 128 lights, 4,524 of them (LightsBaker.hlsl LLB_NUM_COMPUTE_THREADS), then 280.
  Report((burning_steps.find("ComputeWeights 2x1; | ProcessClusters 1x1; | ProcessFeedbackHistoryP0") != std::string::npos) && (burning_steps.find("ResetLightProxyCounters 36x1") != std::string::npos) && (burning_steps.find("ComputeProxyCounts 36x1") != std::string::npos)
             && !(after_steps.find("ProcessClusters") != std::string::npos) && (after_steps.find("ResetPastToCurrentHistory 36x1") != std::string::npos) && (after_steps.find("ComputeProxyCounts 3x1") != std::string::npos),
         "1 the steps with fires: " + burning_steps);
  Report(NeeatLightRoom(32768, 32768) == 32768 && NeeatLightRoom(32768, 32769) == 65536 && NeeatLightRoom(131072, 5) == 131072 && NeeatLightRoom(32768, NEEAT_MAX_LIGHTS) == NEEAT_MAX_LIGHTS, "1 the lights' room doubles and never shrinks");
  const auto sized = [&fresh](uint64_t trace, uint32_t list_size) { return fresh.Begin(ViewOf(trace, 300, 100, 300), {.list_size = list_size}); };
  const bool larger_lists = !fresh.StartsOver(12, 300, 100, 0) && fresh.StartsOver(12, 300, 100, 1) && starts_over(sized(12, 1));
  fresh.LateRan();
  const bool same_lists = !starts_over(sized(13, 1));
  Report(goes_on && gap && no_late && goes_on_after && size && empty && told && larger_lists && same_lists,
         std::format("1 goes on {}, starts over after: a gap {}, no late part {} (else not {}), another size {}, no torches {}, the caller's word {}, another size of the lists {} (else not {})", goes_on, gap, no_late, goes_on_after, size, empty, told, larger_lists, same_lists));
  const nvidia::PolymorphicLightInfo black = PackTorch({.place = {NAN, 0.f, 0.f}, .reach = 5.f}, {1.f, 1.f, 1.f}, RT_LIGHT_SMOOTH);
  const nvidia::PolymorphicLightInfo endless = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = INFINITY}, {1.f, 1.f, 1.f}, RT_LIGHT_SMOOTH);
  const nvidia::PolymorphicLightInfo smooth = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = 5.f}, {1.f, 0.25f, 0.f}, RT_LIGHT_SMOOTH);
  const nvidia::PolymorphicLightInfo linear = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = 5.f}, {1.f, 0.25f, 0.f}, RT_LIGHT_LINEAR);
  const nvidia::PolymorphicLightInfo real = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = 5.f}, {1.f, 0.25f, 0.f}, RT_LIGHT_SMOOTH | RT_LIGHT_REAL);
  // Linear holds 2.5 times the smooth torch's light: 65,534 / 48 x log2(2.5) steps more.
  Report(black.LogRadiance == 0 && std::isfinite(black.Center.x) && endless.LogRadiance == 0 && (smooth.ColorTypeAndFlags >> 24) == 4 && std::abs(int(linear.LogRadiance - smooth.LogRadiance) - 1805) <= 1
             // A real one: 0.0131040977 (tw_torch_real's closed form) over the smooth one's 1 / 30, 65,534 / 48 x log2 of it steps.
             && std::abs(int(real.LogRadiance - smooth.LogRadiance) + 1839) <= 1
             && (smooth.ColorTypeAndFlags & 0xFFFFFF) == 0x0040FF,
         "1 records: a NaN place and an endless reach are black, the kind, the colour, smooth against linear");

  // What no picture shows: the sources' own words, each once, and a fault each of which must be seen.
  struct Rule {
    const char* name;
    const char* file;
    std::string must;
    std::string fault;
  };
  std::vector<Rule> rules = {
      Rule{"the light on a surface the screen shows is picked anew each frame under NEE-AT", "rt_path.hlsli",
           "      const bool by_frame = true;\n#else\n",
           "      const bool by_frame = (reuse_tests & REUSE_TEST_SEEN_LIGHTS_FRAME) != 0u;\n#else\n"},
      Rule{"a build picks the torches at its hits in one way alone", "rt_path.hlsli",
           "#if defined(PATH_NEEAT)\n  if (UnseenLocalLights()) emitted += albedo * NeeatTorchLight(surface, normal, albedo, light_seed, transmittance, behind);\n#else\n",
           "#if defined(PATH_NEEAT)\n  if (UnseenLocalLights()) emitted += albedo * NeeatTorchLight(surface, normal, albedo, light_seed, transmittance, behind);\n#endif\n"},
      Rule{"its votes know the share of a leaf's light, front or back", "rt_path.hlsli",
           "    const float3 side = LitSide(position, normal, transmittance, real ? light_point : torch.place.xyz, share);\n",
           "    const float3 side = normal;\n    share = 1.f;\n"},
      Rule{"a real torch's vote too", "rt_path.hlsli",
           "RealListedLightArriving(torch, position, side, light_point, direction, light_distance) * share;\n",
           "RealListedLightArriving(torch, position, normal, light_point, direction, light_distance);\n"},
      Rule{"its ray leaves a leaf on the light's side", "rt_path.hlsli",
           "LightReaches(LitFrom(surface, behind, normal, transmittance, to_light), to_light / max(light_distance, 1e-6f), light_distance)",
           "LightReaches(surface, to_light / max(light_distance, 1e-6f), light_distance)"},
      Rule{"a request without its lists runs the light grid's builds", "rt_d3d12.hpp",
           "          if (!neeat_paths || found == neeat_twins_.end()) return own;\n",
           "          if (found == neeat_twins_.end()) return own;\n"},
      Rule{"a twin that can not be made gives the light grid's build", "rt_d3d12.hpp",
           "they keep the light grid.\", (slow_report_.empty() ? \"\" : \"\\n\"));\n            }\n            return own;\n",
           "they keep the light grid.\", (slow_report_.empty() ? \"\" : \"\\n\"));\n            }\n"},
      Rule{"a build out of the player's list has its twin too", "rt_d3d12.hpp",
           "          note_neeat_twin();\n          return true;\n", "          return true;\n"},
      Rule{"a swapped stem keeps every hit on the light grid", "rt_d3d12.hpp",
           "&& !neeat_twin_failed_ && neeat_swapped_.empty();", "&& !neeat_twin_failed_;"},
      Rule{"a sorted pass is the twin of the build that would run", "rt_d3d12.hpp",
           "sorted_twins_.find(own); found != sorted_twins_.end()", "sorted_twins_.begin(); found != sorted_twins_.end()"},
      Rule{"its seed takes the frame then", "rt_path.hlsli",
           "asuint(hit_key.z) ^ (by_frame ? frame * 2654435769u : 0u), DIM_SEEN_LIGHTS)",
           "asuint(hit_key.z), DIM_SEEN_LIGHTS)"},
      Rule{"a restored play does not take the last play's lists for its own", "rt_d3d12.hpp",
           "    neeat_.state.Forget();\n    neeat_frame_ = UINT32_MAX;",
           "    neeat_.state.Forget();"},
      Rule{"another size of the lists starts over", "rt_neeat_host.hpp",
           "|| height != height_ || list_size != list_size_;\n", "|| height != height_;\n"},
      Rule{"another size of the lists has new buffers", "rt_neeat_d3d12.hpp",
           "width_ == width && height_ == height && list_size_ == list_size;", "width_ == width && height_ == height;"},
      Rule{"the hits read the lists at the size they stand at", "rt_d3d12.hpp",
           "| (neeat_.ListSize() << LIGHTS_NEEAT_LISTS_SHIFT)\n", "\n"},
      Rule{"the hits know the burning walls in the frame whose list has them alone", "rt_d3d12.hpp",
           "| ((fires_frame_ == frame) ? (LIGHTS_FIRES |", "| ((fires_frame_ != UINT32_MAX) ? (LIGHTS_FIRES |"},
      Rule{"DLAA weighs the walls' light samples exactly, the others by NVIDIA's faster form", "rt_d3d12.hpp",
           "(neeat_picks_.exact_weights ? 0u : LIGHTS_FIRES_APPROXIMATE)", "(neeat_picks_.exact_weights ? LIGHTS_FIRES_APPROXIMATE : 0u)"},
      Rule{"the first surfaces too", "rt_d3d12.hpp",
           "return (size == 0 ? neeat_first_pipelines_[build] : neeat_first_sized_[size - 1][build]).Get();", "return neeat_first_pipelines_[build].Get();"},
      Rule{"the light in two parts too", "rt_d3d12.hpp",
           "      const auto& of_size = (size == 0 ? neeat_first_pipelines_ : neeat_first_sized_[size - 1]);\n      place = 1 + (size * of_size.size()) + ",
           "      const auto& of_size = neeat_first_pipelines_;\n      place = 1 + "},
      Rule{"the torches on what is drawn late too", "rt_d3d12.hpp",
           "| (neeat_.ListSize() << LIGHTS_NEEAT_LISTS_SHIFT);\n", ";\n"},
      Rule{"the list passes too", "rt_neeat_d3d12.hpp",
           "            pipeline = sized_pipelines_[list_size_ - 1][sized - passes.begin()].Get();\n", ""},
      Rule{"the lists' numbers are made for it", "rt_d3d12.hpp",
           "neeat_.state.Begin(view, NeeatSettings{.list_size = neeat_.ListSize(), .light_room = neeat_.LightRoom()});", "neeat_.state.Begin(view, NeeatSettings{.light_room = neeat_.LightRoom()});"},
      Rule{"the weights' halves stand where its buffers have them", "rt_d3d12.hpp",
           "neeat_.state.Begin(view, NeeatSettings{.list_size = neeat_.ListSize(), .light_room = neeat_.LightRoom()});", "neeat_.state.Begin(view, NeeatSettings{.list_size = neeat_.ListSize()});"},
      Rule{"a change of it has no last list", "rt_d3d12.hpp",
           "neeat_.state.StartsOver(frame, shared.rt_width, shared.rt_height, neeat_.ListSize())", "neeat_.state.StartsOver(frame, shared.rt_width, shared.rt_height, 0)"},
      Rule{"NVIDIA's settings before ours can not compile", "rt_neeat.hlsli",
           "#include \"PathTracer/Config.h\"\n#if defined(__NEEAT_CONFIG_HLSL__)", "#include \"PathTracer/Config.h\"\n#if !defined(NEEAT_QUALITY_PRESET)\n#if defined(__NEEAT_CONFIG_HLSL__)"},
      Rule{"lists without memory at Ultra do not refuse Low", "rt_d3d12.hpp",
           "        neeat_refused_pixels_[size] = uint64_t{width} * height;\n", "        neeat_refused_pixels_[0] = uint64_t{width} * height;\n"},
      Rule{"programs that can not be made at Ultra do not refuse Low", "rt_d3d12.hpp",
           "          neeat_refused_pixels_[made.size] = 0;\n", "          neeat_refused_pixels_.fill(0);\n"},
      Rule{"the sorted paths see their own votes", "rt_neeat.hlsli",
           "#define NEEAT_VOTES reordercoherent\n#define NEEAT_VOTE_KEPT Barrier(UAV_MEMORY, REORDER_SCOPE)\n",
           "#define NEEAT_VOTES\n#define NEEAT_VOTE_KEPT\n"},
      Rule{"after a pick's vote", "rt_neeat.hlsli",
           " * path.throughput, NeeatRandom(rng));\n    NEEAT_VOTE_KEPT;\n",
           " * path.throughput, NeeatRandom(rng));\n"},
      Rule{"after a fire's vote", "rt_fire_hits.hlsli",
           " by_ray, NeeatRandom(rng));\n    NEEAT_VOTE_KEPT;\n",
           " by_ray, NeeatRandom(rng));\n"},
  };
  // Every pass that lights a hit asks which of its two builds this request needs.
  for (const auto& [before, build, after] : std::initializer_list<std::array<const char*, 3>>{
           {"SetPipelineState((from_light && !screen_light) ? cache_bases_pipeline_.Get() : ", "cache_fill_pipeline_.Get()", ");"},  // the other build lights no hit
           {"dispatch_hits(", "update_state.Get()", ", sharc_grid.blocks[0], sharc_grid.blocks[1]);"},
           {"SetPipelineState(", "path_probe_pipeline_.Get()", ");"},
           {"set_light_size(shared.rt_light_size);\n          dispatch_hits(", "path_state", ", paths_launch[0], paths_launch[1] + sharc_rows, paths_in_lines);"},
           {"} else if (path_traced) {\n          dispatch_hits(", "path_state", ", paths_launch[0], paths_launch[1], paths_in_lines);"},
           {"SetPipelineState(", "reflect_build(reflect_state)", ");"},
       }) {
    rules.push_back({"a pass that lights a hit takes the request's build of the two", "rt_d3d12.hpp", std::format("{}hits_build({}){}", before, build, after),
                     std::format("{}{}{}", before, build, after)});
  }
  for (const Rule& rule : rules) {
    std::string text = SourceOf(paths, rule.file);
    const auto kept = [&text, &rule] {
      const size_t at = text.find(rule.must);
      return at != std::string::npos && text.find(rule.must, at + 1) == std::string::npos;
    };
    Report(kept(), std::format("1 {}: {}", rule.file, rule.name));
    if (const size_t at = text.find(rule.must); at != std::string::npos) text.replace(at, rule.must.size(), rule.fault);
    Report(!kept(), std::format("1 fault in {} caught: not \"{}\"", rule.file, rule.name));
  }
}

double Luminance(const std::array<double, 3>& colour) {
  return 0.2126 * colour[0] + 0.7152 * colour[1] + 0.0722 * colour[2];
}

constexpr uint32_t WIDTH = 64;
constexpr uint32_t HEIGHT = 48;
constexpr uint32_t PIXELS = WIDTH * HEIGHT;
constexpr uint32_t BLOCKS = 16;

// The probe (probe.hlsl) over a bridge file.
struct Probe {
  Probe(gpu::Device* gpu, const Paths& paths, const std::string& bridge, NeeatPickCounts picks, const std::vector<std::string>& more = {}, uint32_t list_size = 0) {
    std::vector<std::string> flags = PickFlags(paths, picks, list_size);
    flags.insert(flags.end(), {"-D", "NEEAT_BRIDGE=\"" + bridge + "\""});
    flags.insert(flags.end(), more.begin(), more.end());
    const std::string file = paths.repository + "\\test\\tw_rt_neeat\\probe.hlsl";
    pick = gpu->Compile(file, "Pick", flags);
    truth = gpu->Compile(file, "Truth", flags);
  }
  gpu::Pass pick;
  gpu::Pass truth;
};

struct ProbeBuffers {
  explicit ProbeBuffers(gpu::Device* gpu)
      : lights(gpu->Buffer(16 * 32768)), colours(gpu->Buffer(16 * 32768)), blocks(gpu->Buffer(4 * PIXELS * BLOCKS)), squares(gpu->Buffer(4 * PIXELS)), last(gpu->Buffer(16 * PIXELS)), colour(gpu->Buffer(16 * PIXELS)) {}
  void Load(gpu::Device* gpu, const std::vector<Torch>& torches) {
    std::vector<std::array<float, 4>> places;
    std::vector<std::array<float, 4>> colour_rows;
    for (const Torch& torch : torches) {
      places.push_back({torch.light.place[0], torch.light.place[1], torch.light.place[2], torch.light.reach});
      colour_rows.push_back({torch.colour[0], torch.colour[1], torch.colour[2], 0.f});
    }
    gpu->Write(lights.Get(), places.data(), places.size() * 16);
    gpu->Write(colours.Get(), colour_rows.data(), colour_rows.size() * 16);
  }
  void Clear(gpu::Device* gpu) {
    const std::vector<float> zeros(size_t{PIXELS} * BLOCKS, 0.f);
    gpu->Write(blocks.Get(), zeros.data(), zeros.size() * 4);
    gpu->Write(squares.Get(), zeros.data(), PIXELS * 4);
  }
  gpu::Views Views() const {
    return {{"probe_lights", {lights.Get(), DXGI_FORMAT_UNKNOWN, 32768, 16}}, {"probe_colours", {colours.Get(), DXGI_FORMAT_UNKNOWN, 32768, 16}}, {"probe_blocks", {blocks.Get(), DXGI_FORMAT_UNKNOWN, PIXELS * BLOCKS, 4}}, {"probe_squares", {squares.Get(), DXGI_FORMAT_UNKNOWN, PIXELS, 4}}, {"probe_last", {last.Get(), DXGI_FORMAT_UNKNOWN, PIXELS, 16}}, {"probe_colour", {colour.Get(), DXGI_FORMAT_UNKNOWN, PIXELS, 16}}};
  }
  gpu::ComPtr<ID3D12Resource> lights, colours, blocks, squares, last, colour;
};

void SetProbe(gpu::Pass* pass, uint32_t count, uint32_t frame, uint32_t block, bool near_screen, float firefly_threshold = 0.f, float firefly_training = 0.f) {
  gpu::Device::Set(pass, "Probe", "probe_width", WIDTH);
  gpu::Device::Set(pass, "Probe", "probe_height", HEIGHT);
  gpu::Device::Set(pass, "Probe", "probe_count", count);
  gpu::Device::Set(pass, "Probe", "probe_frame", frame);
  gpu::Device::Set(pass, "Probe", "probe_block", block);
  gpu::Device::Set(pass, "Probe", "probe_near", uint32_t{near_screen ? 1u : 0u});
  gpu::Device::Set(pass, "Paths", "neeat_firefly_threshold", firefly_threshold);
  gpu::Device::Set(pass, "Paths", "neeat_firefly_training", firefly_training);
}

struct TileCheck {
  uint32_t unsorted = 0;
  uint32_t bad_count = 0;
  uint32_t bad_light = 0;
};
TileCheck CheckTiles(const std::vector<uint32_t>& tiles, uint32_t lights, uint32_t places) {
  TileCheck check;
  for (size_t tile = 0; tile + places <= tiles.size(); tile += places) {
    // Runs of one torch: a torch in two runs is out of order besides.
    for (size_t first = 0, end = 0; first < places; first = end) {
      const uint32_t light = tiles[tile + first] >> 9;
      while (end < places && (tiles[tile + end] >> 9) == light) ++end;
      if (first > 0 && tiles[tile + first] < tiles[tile + first - 1]) ++check.unsorted;
      if (light >= lights) check.bad_light += static_cast<uint32_t>(end - first);
      for (size_t entry = first; entry < end; ++entry) check.bad_count += ((tiles[tile + entry] & 0x1FF) + 1 != end - first) ? 1 : 0;
    }
  }
  return check;
}

// Part 2's and 3's check of the list of all torches: each torch's entries by the rule (LightsBaker.hlsl:1144-1213), from the
// weights the graphics card stored and `votes` (empty: none), and the list itself. Returns what is wrong, empty if nothing.
std::string CheckList(gpu::Device* gpu, Lists* lists, uint32_t count, const std::vector<uint32_t>& votes, uint32_t valid_votes) {
  const auto control = gpu->Read<nvidia::NEEAT::ControlData>(lists->Get("u_controlBuffer"), 1)[0];
  const std::vector<float> all_weights = gpu->Read<float>(lists->Get("u_lightWeights"), size_t{control.BakerConstants.CurrentWeightsBufferOffset} + count);
  const std::vector<uint32_t> counts = gpu->Read<uint32_t>(lists->Get("u_perLightProxyCounters"), count + 1);
  const float sum = std::bit_cast<float>(control.WeightsSumUINT);
  double cpu_sum = 0.;
  uint32_t off = 0;
  uint32_t off_by_one = 0;
  uint32_t total = 0;
  const uint32_t budget = std::min(count * 16u, 3u * 1024u * 1024u - 12288u);
  for (uint32_t light = 0; light < count; ++light) {
    float weight = all_weights[control.BakerConstants.CurrentWeightsBufferOffset + light];
    cpu_sum += weight;
    if (!votes.empty()) weight += (static_cast<float>(votes[light]) * sum / static_cast<float>(std::max(valid_votes, 1u)) - weight) * 0.75f;
    const uint32_t expected = (weight > 0.f) ? static_cast<uint32_t>(std::ceil((static_cast<float>(budget - count) * weight) / sum)) : 0;
    if (counts[light] != expected) ++((std::max(counts[light], expected) - std::min(counts[light], expected) == 1) ? off_by_one : off);
    total += counts[light];
  }
  if (std::abs(cpu_sum - sum) > 1e-4 * cpu_sum) return std::format("the weights' sum {} is not {}", sum, cpu_sum);
  // One apart: a quotient at a whole number, rounded another way.
  if (off != 0 || off_by_one > 1 + count / 100) return std::format("{} torches with other entries, {} one apart", off, off_by_one);
  if (total != control.SamplingProxyCount) return std::format("{} entries, not {}", control.SamplingProxyCount, total);
  const std::vector<uint32_t> list = gpu->Read<uint32_t>(lists->Get("u_lightSamplingProxies"), total);
  uint32_t entry = 0;
  for (uint32_t light = 0; light < count; ++light) {
    for (uint32_t own = 0; own < counts[light]; ++own, ++entry) {
      if (list[entry] != light) return std::format("entry {} holds torch {}, not {}", entry, list[entry], light);
    }
  }
  return "";
}

void PartFirstFrame(gpu::Device* gpu, Lists* lists, Probe* probe, ProbeBuffers* buffers, const std::string& fault = "") {
  std::mt19937 random(1);
  const std::vector<Torch> town = Town(300, 160.f, &random);
  const uint32_t count = 300;
  lists->state.Forget();
  lists->Trace(1, town, {});
  const bool good = fault.empty();
  std::string wrong;
  uint32_t inside = 0;
  uint32_t outside = 0;
  if (good) {
    const auto records = gpu->Read<nvidia::PolymorphicLightInfo>(lists->Get("u_lightsBuffer"), count);
    const std::vector<float> weights = gpu->Read<float>(lists->Get("u_lightWeights"), count);
    double worst_colour = 0.;
    double worst_weight = 0.;
    for (uint32_t light = 0; light < count; ++light) {
      const Torch& torch = town[light];
      std::array<double, 3> flux;
      const double brightest = std::exp2((records[light].LogRadiance - 1) / 65534. * 48. - 8.);
      for (uint32_t channel = 0; channel < 3; ++channel) {
        flux[channel] = ((records[light].ColorTypeAndFlags >> (channel * 8)) & 0xFF) / 255. * brightest;
        const double wanted = 3.14159265358979 / 30. * torch.colour[channel] * torch.light.reach * torch.light.reach;
        worst_colour = std::max(worst_colour, std::abs(flux[channel] - wanted) / brightest);
      }
      // How far outside the view: its side planes' angles from the camera.
      const double x = torch.light.place[0] - CAMERA[0];
      const double y = torch.light.place[1] - CAMERA[1];
      const double z = torch.light.place[2] - CAMERA[2];
      const double across = std::atan(1. / ZOOM_X);
      const double up = std::atan(1. / ZOOM_Y);
      const double nearest = std::min({x * std::cos(across) + z * std::sin(across), -x * std::cos(across) + z * std::sin(across), y * std::cos(up) + z * std::sin(up),
                                       -y * std::cos(up) + z * std::sin(up), z - NEAR_PLANE});
      const double boost = 1. + 8. * std::clamp(1. - std::max(-nearest, 0.) / 5., 0., 1.);
      if (boost == 9.) ++inside;
      if (boost == 1.) ++outside;
      const double wanted = std::pow(4. * 3.14159265358979 * Luminance(flux), 0.8) * boost;
      worst_weight = std::max(worst_weight, std::abs(weights[light] - wanted) / wanted);
    }
    Report(worst_colour <= 0.5 / 255. + 1e-3, std::format("2 {}the records' colours: at most {:.2e} of the brightest channel off (8 bits a channel: 2.0e-03)", lists->Name(), worst_colour));
    Report(worst_weight <= 2e-5 && inside > 10 && outside > 10, std::format("2 the weights (power ^ 0.8 x the view's boost): at most {:.1e} off; {} torches in view, {} far out", worst_weight, inside, outside));
    wrong = CheckList(gpu, lists, count, {}, 0);
    Report(wrong.empty(), "2 the list of all torches: every torch's entries" + (wrong.empty() ? "" : ": " + wrong));
    const std::vector<uint32_t> entries = lists->Tiles();
    const TileCheck tiles = CheckTiles(entries, count, SIZES[lists->size].places);
    Report(tiles.unsorted == 0 && tiles.bad_count == 0 && tiles.bad_light == 0, std::format("2 {}the {} tiles' lists: {} entries out of order, {} counts wrong, {} no torch", lists->Name(), entries.size() / SIZES[lists->size].places, tiles.unsorted, tiles.bad_count, tiles.bad_light));
  }

  // A frame of picks with one ray: the vote each leaves (the reservoir was empty but for the start's tiny weight).
  const std::vector<float> before = gpu->ReadTexture<float>(lists->Get("u_feedbackTotalWeight"));
  buffers->Load(gpu, town);
  buffers->Clear(gpu);
  gpu->Execute();
  gpu::Views views = lists->BridgeViews();
  views.merge(buffers->Views());
  gpu->Bind(&probe->pick, views);
  SetProbe(&probe->pick, count, 3, 0, true);
  gpu->Dispatch(&probe->pick, WIDTH / 8, HEIGHT / 8, 1);
  gpu->Execute();
  const auto last = gpu->Read<std::array<float, 4>>(buffers->last.Get(), PIXELS);
  const std::vector<float> vote_weights = gpu->ReadTexture<float>(lists->Get("u_feedbackTotalWeight"));
  const std::vector<uint32_t> vote_lights = gpu->ReadTexture<uint32_t>(lists->Get("u_feedbackCandidates"));
  const std::vector<uint32_t> counts = gpu->Read<uint32_t>(lists->Get("u_perLightProxyCounters"), count);
  const std::vector<float> boosts = gpu->Read<float>(lists->Get("u_lightWeightsBoost"), count);
  double all = 0.;
  for (const uint32_t entries : counts) all += entries;
  uint32_t voted = 0;
  uint32_t wrong_votes = 0;
  double worst_vote = 0.;
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    if (last[pixel][1] == 0.f || !(last[pixel][2] > 0.f)) {
      if (vote_weights[pixel] != before[pixel]) ++wrong_votes;
      continue;
    }
    ++voted;
    const uint32_t light = static_cast<uint32_t>(last[pixel][0]);
    const double vote = std::clamp(last[pixel][2] / std::pow(counts[light] / all, 0.65) * std::pow(double{boosts[light]}, 0.4), 6.1e-5, 65504.);
    worst_vote = std::max(worst_vote, std::abs(vote_weights[pixel] - before[pixel] - vote) / vote);
    if (vote_lights[pixel] != (light | 0x80000000u) && vote > 100. * before[pixel]) ++wrong_votes;
  }
  const bool votes_good = voted > PIXELS / 20 && wrong_votes == 0 && worst_vote <= 1e-4;
  if (good) {
    Report(votes_good, std::format("2 {}the picks' votes: {} pixels, {} for another torch or without a hit, their weights at most {:.1e} off", lists->Name(), voted, wrong_votes, worst_vote));
  } else {
    Report(!votes_good, std::format("2 fault {}: {} votes wrong, at most {:.1e} off", fault, wrong_votes, worst_vote));
  }
}

// Votes given by hand after a first trace; then a trace with the list shuffled, five torches gone and seven new.
void PartVotes(gpu::Device* gpu, Lists* lists, const HostFault& host_fault = {}, const std::string& fault = "") {
  std::mt19937 random(2);
  const std::vector<Torch> town = Town(300, 160.f, &random);
  std::vector<uint32_t> order(town.size() - 5);  // the last five go out
  for (uint32_t light = 0; light < order.size(); ++light) order[light] = light;
  std::shuffle(order.begin(), order.end(), random);
  std::vector<Torch> next;
  for (const uint32_t light : order) next.push_back(town[light]);
  for (const Torch& torch : Town(7, 20.f, &random)) next.push_back(torch);
  const uint32_t count = static_cast<uint32_t>(next.size());
  const uint32_t lit = 17;
  const uint32_t lit_next = static_cast<uint32_t>(std::ranges::find(order, lit) - order.begin());
  const uint32_t gone = 299;
  std::string wrong;
  const auto run = [&](const std::vector<uint32_t>& votes, bool clean) {
    lists->state.Forget();
    lists->Trace(1, town, {});
    std::vector<uint32_t> rows(size_t{PIXELS} * 2, NEEAT_INVALID_LIGHT_INDEX);
    std::vector<float> weights(size_t{PIXELS} * 2, 0.f);
    for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
      rows[pixel] = votes[pixel];
      weights[pixel] = 1.f;
    }
    gpu->WriteTexture(lists->Get("u_feedbackCandidates"), rows.data(), 4);
    gpu->WriteTexture(lists->Get("u_feedbackTotalWeight"), weights.data(), 4);
    gpu->Execute();
    lists->Trace(2, next, {.clean_votes = clean}, host_fault);
  };
  const auto note = [&wrong](const std::string& what) {
    if (!what.empty() && wrong.empty()) wrong = what;
  };

  // Every pixel for one torch, near the screen.
  run(std::vector<uint32_t>(PIXELS, lit | 0x80000000u), true);
  std::vector<uint32_t> votes(count, 0);
  votes[lit_next] = PIXELS;
  note(CheckList(gpu, lists, count, votes, PIXELS));
  const uint32_t places = SIZES[lists->size].places;
  const size_t others = std::ranges::count_if(lists->Tiles(), [&](uint32_t entry) { return entry != ((lit_next << 9) | (places - 1)); });
  if (others != 0) note(std::format("{} tile entries are not the one voted for", others));
  // Its weights: a new torch gets 12 times its own on top, one that was there none.
  const uint32_t offset = lists->frame.control.BakerConstants.CurrentWeightsBufferOffset;
  const std::vector<float> weights = gpu->Read<float>(lists->Get("u_lightWeights"), size_t{offset} + count);
  const std::vector<float> boosts = gpu->Read<float>(lists->Get("u_lightWeightsBoost"), count);
  lists->state.Forget();
  lists->Trace(1, next, {});
  const std::vector<float> alone = gpu->Read<float>(lists->Get("u_lightWeights"), size_t{lists->frame.control.BakerConstants.CurrentWeightsBufferOffset} + count);
  for (uint32_t light = 0; light < count; ++light) {
    const double own = alone[lists->frame.control.BakerConstants.CurrentWeightsBufferOffset + light];
    const double factor = weights[offset + light] / own;
    if (std::abs(factor - ((light >= order.size()) ? 13. : 1.)) > 1e-4) note(std::format("torch {} weighs {:.3f} times its own", light, factor));
    if (boosts[light] < factor * 0.999) note(std::format("torch {} has boost {:.3f}", light, boosts[light]));
  }

  // Left half for a torch, right half (picks far from the screen) for one that is gone: no vote, counted as none.
  std::vector<uint32_t> halves(PIXELS);
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) halves[pixel] = (pixel % WIDTH < WIDTH / 2) ? lit : gone;
  run(halves, false);
  votes[lit_next] = PIXELS / 2;
  note(CheckList(gpu, lists, count, votes, PIXELS / 2));
  if (gpu->Read<uint32_t>(lists->Get("u_perLightProxyCounters"), count + 1)[count] != PIXELS / 2) note("the pixels without a vote are not counted");
  const TileCheck far_tiles = CheckTiles(lists->Tiles(), count, places);
  if (far_tiles.unsorted + far_tiles.bad_count + far_tiles.bad_light != 0) note("the tiles' lists after votes far from the screen");
  if (fault.empty()) {
    Report(wrong.empty(), "3 " + lists->Name() + "votes follow their torch through a shuffled list, count for it, fill the tiles; a new torch is boosted" + (wrong.empty() ? "" : ": " + wrong));
  } else {
    Report(!wrong.empty(), std::format("3 {}fault {}: {}", lists->Name(), fault, wrong.empty() ? "NOT CAUGHT" : "caught: " + wrong));
  }
}

// A frame of picks with the filter off, then the same one with it on: each pixel's light by RTXPT's rule, the votes untouched.
// `training`: a build of SHaRC's training paths (SHARC_UPDATE), whose number is the frame's other one.
void PartFirefly(gpu::Device* gpu, Lists* lists, Probe* probe, ProbeBuffers* buffers, const std::string& fault = "", bool training = false) {
  std::mt19937 random(1);
  const std::vector<Torch> town = Town(300, 160.f, &random);
  buffers->Load(gpu, town);
  gpu->Execute();
  gpu::Views views = lists->BridgeViews();
  views.merge(buffers->Views());
  gpu->Bind(&probe->pick, views);
  struct Picked {
    std::vector<std::array<float, 4>> last;
    std::vector<std::array<float, 4>> colour;
    std::vector<float> votes;
  };
  const auto run = [&](const NeeatSettings& settings) {
    lists->state.Forget();
    lists->Trace(1, town, settings);
    SetProbe(&probe->pick, 300, 3, 0, true, lists->frame.firefly_threshold, lists->frame.firefly_training);
    gpu->Dispatch(&probe->pick, WIDTH / 8, HEIGHT / 8, 1);
    gpu->Execute();
    return Picked{gpu->Read<std::array<float, 4>>(buffers->last.Get(), PIXELS), gpu->Read<std::array<float, 4>>(buffers->colour.Get(), PIXELS), gpu->ReadTexture<float>(lists->Get("u_feedbackTotalWeight"))};
  };
  const Picked off = run(NO_FILTER);
  const auto average = [](const std::array<float, 4>& colour) { return (double{colour[0]} + colour[1] + colour[2]) / 3.; };
  std::vector<double> lit;
  for (const auto& colour : off.colour) {
    if (average(colour) > 0.) lit.push_back(average(colour));
  }
  std::ranges::sort(lit);
  // The grey that puts the threshold at the middle of the lit pixels' light.
  lists->middle_grey = static_cast<float>(lit[lit.size() / 2] / ((training ? 0.5 : NEEAT_PICKS[BALANCED].firefly_filter) * 1000. / std::sqrt(0.18)));
  const Picked on = run({});
  const double threshold = training ? lists->frame.firefly_training : lists->frame.firefly_threshold;
  lists->middle_grey = 0.18f;
  // RTXPT's rule with its quick functions as they are (Utils.hlsli FastSqrt, FastACos): its root of 1 is 0.989.
  const auto quick_root = [](double value) { return double{std::bit_cast<float>(0x1FBD1DF5u + (std::bit_cast<uint32_t>(static_cast<float>(value)) >> 1))}; };
  double worst = 0.;
  uint32_t cut = 0;
  uint32_t other_votes = 0;
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    if (off.votes[pixel] != on.votes[pixel]) ++other_votes;
    const double light = average(off.colour[pixel]);
    if (!(light > 0.)) continue;
    // [NV: PathTracerHelpers.hlsli:182-196] the pick's chance as a cone's angle, 32 / (32 + angle^2).
    const double cosine = std::max(-1., 1. - 1. / off.last[pixel][3] / 6.283185307);
    const double near_angle = (1.570796 - 0.156583 * std::abs(cosine)) * quick_root(1. - std::abs(cosine));
    const double angle = 2. * ((cosine >= 0.) ? near_angle : 3.141593 - near_angle);
    const double limit = threshold * 32. / (32. + angle * angle) * quick_root(1.);
    if (light > limit) ++cut;
    for (uint32_t channel = 0; channel < 3; ++channel) {
      const double wanted = off.colour[pixel][channel] * std::min(limit / light, 1.);
      worst = std::max(worst, std::abs(on.colour[pixel][channel] - wanted) / wanted);
    }
  }
  // 0.1 %: its factor is a 16-bit number.
  const bool right = worst <= 1e-3 && other_votes == 0 && cut > lit.size() / 4 && cut < lit.size();
  const std::string what = std::format("{} of {} lit pixels cut, at most {:.1e} off RTXPT's rule, {} votes changed", cut, lit.size(), worst, other_votes);
  Report(right == fault.empty(), fault.empty() ? std::format("2 the firefly filter{}: ", training ? " of a training build" : "") + what : std::format("2 fault {}: {}", fault, what));
}

// A moved camera (the third trace is the first to follow motion): the left half voted for one torch, the right for another,
// and the picture moved 16 pixels to the right, so their border stands at x = 48. By column of tiles, for any of the tiles'
// moves: `left`, the last whose window lies left of it at every one (it lay right of it before), and `right`, the first that lies right of it.
void PartPan(gpu::Device* gpu, const Paths& paths, const HostFault& host_fault = {}, const std::string& fault = "", uint32_t list_size = 0) {
  Lists lists(gpu, paths, WIDTH, HEIGHT, list_size);
  const auto [tile, places] = SIZES[list_size];
  const uint32_t margin = (WINDOWS[list_size] - tile) / 2;
  const uint32_t left = (48 - margin) / tile - 1;
  const uint32_t right = (48 + margin + tile - 1 + tile - 1) / tile;
  std::mt19937 random(2);
  const std::vector<Torch> town = Town(300, 160.f, &random);
  for (uint64_t trace = 1; trace <= 2; ++trace) lists.Trace(trace, town, {});
  std::vector<uint32_t> rows(size_t{PIXELS} * 2, NEEAT_INVALID_LIGHT_INDEX);
  std::vector<float> weights(size_t{PIXELS} * 2, 0.f);
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    rows[pixel] = ((pixel % WIDTH < WIDTH / 2) ? 17u : 40u) | 0x80000000u;
    weights[pixel] = 1.f;
  }
  gpu->WriteTexture(lists.Get("u_feedbackCandidates"), rows.data(), 4);
  gpu->WriteTexture(lists.Get("u_feedbackTotalWeight"), weights.data(), 4);
  const std::vector<uint32_t> motion(PIXELS, uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(-16.f)});
  gpu->WriteTexture(lists.Get("t_motionVectors"), motion.data(), 4);
  gpu->Execute();
  lists.Trace(3, town, {}, host_fault);
  const std::vector<uint32_t> tiles = lists.Tiles();
  const size_t columns = (WIDTH + tile - 1) / tile + 1;
  std::vector<double> share(columns, 0.);
  for (size_t entry = 0; entry < tiles.size(); ++entry) share[entry / places % columns] += ((tiles[entry] >> 9) == 17u) ? 1. / (tiles.size() / columns) : 0.;
  const bool good = share[left] > 0.5 && share[right] < 0.5;
  std::string what = std::format("the left torch's share by tile column ({} left of the border, {} right of it):", left, right);
  for (const double column : share) what += std::format(" {:.2f}", column);
  Report(good == fault.empty(), fault.empty() ? "3 " + lists.Name() + "the votes follow a moved camera: " + what : std::format("3 fault {}: {}", fault, what));
}

// rt_neeat_inputs.hlsl: a camera that moved and turned over a wall and a sky, against the processor's own.
void PartInputs(gpu::Device* gpu, const Paths& paths, const std::string& file, const std::string& fault = "") {
  constexpr uint32_t W = 128;
  constexpr uint32_t H = 72;
  constexpr double ASPECT = double{W} / H;
  constexpr double YAW = 0.10;
  using Rows = std::array<std::array<float, 4>, 4>;
  const auto camera = [](double yaw, const std::array<double, 3>& eye) {
    const auto row = [&eye](double x, double y, double z) { return std::array<float, 4>{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(-(x * eye[0] + y * eye[1] + z * eye[2]))}; };
    return Rows{row(std::cos(yaw), 0., -std::sin(yaw)), row(0., ASPECT, 0.), {0.f, 0.f, 0.f, NEAR_PLANE}, row(std::sin(yaw), 0., std::cos(yaw))};
  };
  const Rows now = camera(YAW, {0., 2., 0.});
  const Rows before = camera(0.05, {-0.4, 2.1, -0.3});
  // A pixel of `rows`' camera and its view depth.
  const auto see = [](const Rows& rows, const std::array<float, 4>& position) {
    std::array<double, 4> clip;
    for (uint32_t row = 0; row < 4; ++row) clip[row] = double{rows[row][0]} * position[0] + double{rows[row][1]} * position[1] + double{rows[row][2]} * position[2] + rows[row][3];
    return std::array<double, 3>{(clip[0] / clip[3] * 0.5 + 0.5) * W, (0.5 - clip[1] / clip[3] * 0.5) * H, clip[3]};
  };
  std::vector<std::array<float, 4>> positions;
  for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
    const double across = (pixel % W + 0.5) / W * 2. - 1.;
    const double up = (1. - (pixel / W + 0.5) / H * 2.) / ASPECT;
    const std::array<double, 3> ray = {across * std::cos(YAW) + std::sin(YAW), up, std::cos(YAW) - across * std::sin(YAW)};
    const double distance = 20. / ray[2];  // the wall z = 20
    const bool sky = pixel / W < 6;
    positions.push_back(sky ? std::array<float, 4>{} : std::array<float, 4>{static_cast<float>(ray[0] * distance), static_cast<float>(2. + ray[1] * distance), 20.f, static_cast<float>(distance * std::hypot(ray[0], ray[1], ray[2]))});
  }
  const auto place = gpu->Texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto depth = gpu->Texture(W, H, DXGI_FORMAT_R32_FLOAT);
  const auto motion = gpu->Texture(W, H, DXGI_FORMAT_R16G16_FLOAT);
  // The game's motion, 3 to the left and 5 down for every pixel.
  const auto game = gpu->Texture(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const std::vector<std::array<float, 2>> game_motion(size_t{W} * H, {-3.f, 5.f});
  gpu->WriteTexture(game.Get(), game_motion.data(), 8);
  gpu->WriteTexture(place.Get(), positions.data(), 16);
  gpu->Execute();
  gpu::Pass pass = gpu->Compile(file, "main", {});
  gpu->Bind(&pass, {{"positions", {place.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}, {"neeat_depth", {depth.Get(), DXGI_FORMAT_R32_FLOAT}}, {"neeat_motion", {motion.Get(), DXGI_FORMAT_R16G16_FLOAT}}, {"render_motion", {game.Get(), DXGI_FORMAT_R32G32_FLOAT}}});
  gpu::Device::Set(&pass, "Settings", "width", W);
  gpu::Device::Set(&pass, "Settings", "height", H);
  gpu::Device::Set(&pass, "Paths", "view_projection", now);
  gpu::Device::Set(&pass, "Paths", "previous_view_projection", before);
  gpu->Dispatch(&pass, W / 8, H / 8, 1);
  gpu->Execute();
  const std::vector<float> depths = gpu->ReadTexture<float>(depth.Get());
  const std::vector<uint32_t> motions = gpu->ReadTexture<uint32_t>(motion.Get());
  double worst_depth = 0.;
  double worst_motion = 0.;
  double longest = 0.;
  for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
    const double x = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(motions[pixel]));
    const double y = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(motions[pixel] >> 16));
    const bool sky = positions[pixel][3] == 0.f;
    const std::array<double, 3> old = sky ? std::array<double, 3>{pixel % W + 0.5, pixel / W + 0.5, 0.} : see(before, positions[pixel]);
    worst_motion = std::max({worst_motion, std::abs(pixel % W + 0.5 + x - old[0]), std::abs(pixel / W + 0.5 + y - old[1])});
    worst_depth = std::max(worst_depth, std::abs(depths[pixel] - (sky ? 0. : see(now, positions[pixel])[2])));
    longest = std::max(longest, std::hypot(x, y));
  }
  gpu::Device::Set(&pass, "NeeatInputs", "neeat_game_motion", 1u);
  gpu->Dispatch(&pass, W / 8, H / 8, 1);
  gpu->Execute();
  const std::vector<uint32_t> followed = gpu->ReadTexture<uint32_t>(motion.Get());
  const uint32_t moved = DirectX::PackedVector::XMConvertFloatToHalf(-3.f) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(5.f)} << 16);
  bool game_right = true;
  for (uint32_t pixel = 0; pixel < W * H; ++pixel) game_right = game_right && followed[pixel] == ((positions[pixel][3] == 0.f) ? 0 : moved);
  const bool right = worst_motion < 0.01 && worst_depth < 1e-4 && longest > 3. && game_right;
  const std::string what = std::format("at most {:.1e} pixels off the last camera's (up to {:.1f} long), the view depth {:.1e} m; the game's motion {}", worst_motion, longest, worst_depth, game_right ? "taken as sent" : "WRONG");
  Report(right == fault.empty(), fault.empty() ? "3 rt_neeat_inputs' motion and depth: " + what : std::format("3 fault {}: {}", fault, what));
}

// Whether light lies where it belongs: over the 8 x 8 tiles with light, each alone, the mean of (sum of the picks - truth)^2 /
// its variance. 1 for noise alone, a little more as the variance is a guess from BLOCKS blocks. A tile whose light is hardly
// ever picked is loud with too few frames (128 torches: 54.6 at 8,192 frames, 1.1 at 65,536): such a row needs more frames,
// not a softer bar.
struct TileError {
  double mean = 0.;
  uint32_t tiles = 0;
  double worst = 0.;
  double worst_light = 0.;  // that tile's mean light in the truth
  double never_found = 0.;  // the part of the truth's light in tiles where no pick found any
  // 49: 7 standard errors with 16 blocks, by chance in 4e-6 of the tiles.
  bool Wrong() const { return mean > 2. || worst > 49. || never_found > 1e-5; }
};
constexpr uint32_t LEAST_TILES = 20;  // with light, for a verdict
// `blocks`: BLOCKS pictures of `width`, each the mean of its own frames.
TileError TileErrors(const std::vector<double>& blocks, const std::vector<double>& truth, uint32_t width) {
  const uint32_t columns = width / 8;
  const size_t pixels = truth.size();
  std::vector<std::array<double, BLOCKS>> sums(pixels / 64);
  std::vector<double> wanted(pixels / 64, 0.);
  double all = 0.;
  for (size_t pixel = 0; pixel < pixels; ++pixel) {
    const size_t tile = pixel / width / 8 * columns + pixel % width / 8;
    wanted[tile] += truth[pixel];
    all += truth[pixel];
    for (uint32_t block = 0; block < BLOCKS; ++block) sums[tile][block] += blocks[block * pixels + pixel];
  }
  TileError error;
  for (size_t tile = 0; tile < wanted.size(); ++tile) {
    double mean = 0.;
    for (const double block : sums[tile]) mean += block / BLOCKS;
    double variance = 0.;
    for (const double block : sums[tile]) variance += (block - mean) * (block - mean) / (BLOCKS - 1);
    if (!(variance > 0.)) {
      if (mean == 0.) {
        error.never_found += wanted[tile] / all;
      } else if (std::abs(mean - wanted[tile]) > 1e-3 * wanted[tile]) {
        error.worst = std::numeric_limits<double>::infinity();  // the same wrong light in every block: no noise excuses it
      }
      continue;
    }
    ++error.tiles;
    const double own = (mean - wanted[tile]) * (mean - wanted[tile]) / (variance / BLOCKS);
    error.mean += own;
    if (own > error.worst) {
      error.worst = own;
      error.worst_light = wanted[tile] / 64.;
    }
  }
  error.mean /= std::max(error.tiles, 1u);
  return error;
}

struct Mean {
  double ratio;  // the picks' mean light over the truth's
  double error;  // three standard errors of it
  double noise;  // a pixel's variance over the frames, over the truth's mean squared
  TileError tiles;
  double automatic_grey;  // the middle grey of RTXPT's automatic exposure, over the truth's mean light
  bool Off() const { return std::abs(ratio - 1.) > error; }
  bool Moved() const { return tiles.Wrong(); }
};
struct Run {
  uint32_t traces;
  uint32_t frames_a_trace = 16;  // frames of picks over one trace's lists
  bool near_screen = true;
  bool maps_by_index = false;
  bool firefly = false;  // the filter
  double grey = 1.;      // its middle grey over the picture's mean light
  uint32_t dlss_mode = BALANCED;
  bool dark_tiles_black = false;  // a fault put into the numbers: no light in the tiles under 1 % of the mean tile's
};
// Part 4: the list in another order in each trace.
Mean Converge(gpu::Device* gpu, Lists* lists, Probe* probe, ProbeBuffers* buffers, std::vector<Torch> town, const Run& run) {
  const uint32_t frames = run.traces * run.frames_a_trace;
  std::mt19937 random(4);
  gpu::Views views = lists->BridgeViews();
  views.merge(buffers->Views());
  gpu->Bind(&probe->pick, views);
  gpu->Bind(&probe->truth, views);
  const uint32_t count = static_cast<uint32_t>(town.size());
  buffers->Load(gpu, town);
  gpu->Execute();
  SetProbe(&probe->truth, count, 0, 0, run.near_screen);
  gpu->Dispatch(&probe->truth, WIDTH / 8, HEIGHT / 8, 1);
  gpu->Execute();
  const std::vector<float> truth_pixels = gpu->Read<float>(buffers->blocks.Get(), PIXELS);
  const std::vector<double> truths(truth_pixels.begin(), truth_pixels.end());
  double truth = 0.;
  for (const double light : truths) truth += light;
  lists->middle_grey = static_cast<float>(run.grey * truth / PIXELS);
  lists->dlss_mode = run.dlss_mode;
  const NeeatSettings settings = run.firefly ? NeeatSettings{} : NO_FILTER;
  buffers->Clear(gpu);
  gpu->Execute();
  lists->state.Forget();
  for (uint32_t trace = 0; trace < run.traces; ++trace) {
    std::shuffle(town.begin(), town.end(), random);
    lists->Trace(trace + 1, town, settings, {.maps_by_index = run.maps_by_index});
    buffers->Load(gpu, town);
    gpu->Execute();
    for (uint32_t pick = 0; pick < run.frames_a_trace; ++pick) {
      SetProbe(&probe->pick, count, trace * run.frames_a_trace + pick, trace * BLOCKS / run.traces, run.near_screen, lists->frame.firefly_threshold);
      gpu->Dispatch(&probe->pick, WIDTH / 8, HEIGHT / 8, 1, pick != 0);
    }
    gpu->Execute();
  }
  lists->middle_grey = 0.18f;
  lists->dlss_mode = BALANCED;
  const std::vector<float> sums = gpu->Read<float>(buffers->blocks.Get(), size_t{PIXELS} * BLOCKS);
  const std::vector<float> squares = gpu->Read<float>(buffers->squares.Get(), PIXELS);
  std::vector<double> blocks(sums.begin(), sums.end());
  for (double& light : blocks) light /= static_cast<double>(frames) / BLOCKS;
  if (run.dark_tiles_black) {
    const auto tile_of = [](uint32_t pixel) { return pixel / WIDTH / 8 * (WIDTH / 8) + pixel % WIDTH / 8; };
    std::vector<double> tile_light(PIXELS / 64, 0.);
    for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) tile_light[tile_of(pixel)] += truths[pixel];
    for (size_t at = 0; at < blocks.size(); ++at) {
      if (tile_light[tile_of(at % PIXELS)] < 0.01 * truth / tile_light.size()) blocks[at] = 0.;
    }
  }
  std::array<double, BLOCKS> ratios = {};
  double noise = 0.;
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    double mean = 0.;
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      ratios[block] += blocks[size_t{block} * PIXELS + pixel] / truth;
      mean += blocks[size_t{block} * PIXELS + pixel] / BLOCKS;
    }
    noise += (squares[pixel] / frames - mean * mean) / PIXELS;
  }
  double ratio = 0.;
  for (const double block : ratios) ratio += block / BLOCKS;
  double variance = 0.;
  for (const double block : ratios) variance += (block - ratio) * (block - ratio) / (BLOCKS - 1);
  // [NV: 0.18 / the exposure, 0.042 / the mean of the light's logarithm: ToneMapping_cb.h:15, ToneMappingPasses.cpp:430 and :459,
  // luminance_ps.hlsl:28]
  double logarithms = 0.;
  for (const double light : truths) logarithms += std::log2(std::max(1e-4, light)) / PIXELS;
  return {.ratio = ratio, .error = 3. * std::sqrt(variance / BLOCKS), .noise = noise / std::pow(truth / PIXELS, 2.), .tiles = TileErrors(blocks, truths, WIDTH), .automatic_grey = 0.18 / 0.042 * std::exp2(logarithms) / (truth / PIXELS)};
}
std::string Say(const Mean& mean) {
  return std::format("mean {:.4f} +- {:.4f} of the truth, noise {:.2f}, {} tiles' error {:.2f} (1: noise alone; worst {:.1f} at light {:.1e}; never found {:.1e})", mean.ratio, mean.error, mean.noise, mean.tiles.tiles, mean.tiles.mean, mean.tiles.worst, mean.tiles.worst_light, mean.tiles.never_found);
}

std::vector<Torch> TownOf(uint32_t count, float side) {
  std::mt19937 random(count);
  return Town(count, side, &random);
}

void JudgeMean(const Mean& mean, const std::string& what) {
  if ((mean.error > 0.005 || mean.tiles.tiles < LEAST_TILES) && !mean.Off() && !mean.Moved()) {
    Unjudged(what + " (over 0.5 %, or too few tiles)");
  } else {
    Report(!mean.Off() && !mean.Moved(), what);
  }
}

// `probes`: by candidates and rays, 51, 32, 31.
void PartMean(gpu::Device* gpu, const Paths& paths, Lists* lists, std::map<uint32_t, Probe>* probes, ProbeBuffers* buffers) {
  struct Row {
    uint32_t count;
    float side;
    uint32_t picks;
    Run run;
  };
  const std::vector<Row> rows = {{29, 80.f, 51, {256}}, {29, 80.f, 31, {256}}, {29, 80.f, 32, {256}}, {29, 80.f, 51, {.traces = 256, .near_screen = false}}, {128, 160.f, 31, {4096}}, {1000, 450.f, 51, {.traces = 512, .frames_a_trace = 64}}, {1000, 450.f, 51, {.traces = 512, .frames_a_trace = 64, .near_screen = false}}, {9576, 1400.f, 51, {.traces = 512, .frames_a_trace = 64}}, {9576, 1400.f, 32, {.traces = 512, .frames_a_trace = 192}}};
  for (const Row& row : rows) {
    const Mean mean = Converge(gpu, lists, &probes->at(row.picks), buffers, TownOf(row.count, row.side), row.run);
    const std::string what = std::format("4 {} torches, {} the screen, {} looked at, {} ray(s): {}", row.count, row.run.near_screen ? "near" : "far from", row.picks / 10, row.picks % 10, Say(mean));
    JudgeMean(mean, what);
  }
  const std::vector<Torch> town = TownOf(1000, 450.f);
  // One frame of picks a trace, as the game's first surface gives: how much noise the votes take away. The votes given to
  // whatever torch has the old number now, and no votes at all (the lists by power alone), must be noisier.
  const Run one = {.traces = 2048, .frames_a_trace = 1};
  const Mean voted = Converge(gpu, lists, &probes->at(51), buffers, town, one);
  const Mean by_index = Converge(gpu, lists, &probes->at(51), buffers, town, {.traces = 2048, .frames_a_trace = 1, .maps_by_index = true});
  Probe silent(gpu, paths, ForwardSlashes(paths.Helper("rt_neeat.hlsli")), {5, 1}, {"-D", "RTXPT_SKIP_NEEAT_FEEDBACK=1"});
  const Mean by_power = Converge(gpu, lists, &silent, buffers, town, one);
  Report(by_index.noise > 2. * voted.noise && by_power.noise > 2. * voted.noise,
         std::format("4 noise at one frame of picks a trace, 1000 torches, 5 looked at, 1 ray: {:.0f} with the votes, {:.0f} without ({:.1f} times), {:.0f} with the votes for the wrong torch (their means {:.3f}, {:.3f}, {:.3f} are not judged here)", voted.noise, by_power.noise, by_power.noise / voted.noise, by_index.noise, voted.ratio, by_power.ratio, by_index.ratio));
  // What RTXPT's firefly filter takes away at each preset, one frame of picks a trace, with a middle grey of ten times the
  // picture's mean light, of that light, and of RTXPT's automatic exposure. No bar but that it never adds light and takes
  // more the lower the grey is.
  std::map<uint32_t, Mean> open;
  for (uint32_t mode = 0; mode < 5; ++mode) {  // the sixth is Quality's again
    const NeeatPickCounts& preset = NEEAT_PICKS[mode];
    const uint32_t picks = preset.candidates * 10 + preset.rays;
    if (!open.contains(picks)) open.emplace(picks, Converge(gpu, lists, &probes->at(picks), buffers, town, {.traces = 8192, .frames_a_trace = 1}));
    const Mean& whole = open.at(picks);
    std::string losses;
    double last_ratio = whole.ratio;
    bool right = true;
    for (const double grey : {10., 1., whole.automatic_grey}) {
      const Mean filtered = Converge(gpu, lists, &probes->at(picks), buffers, town, {.traces = 8192, .frames_a_trace = 1, .firefly = true, .grey = grey, .dlss_mode = mode});
      right = right && filtered.ratio <= last_ratio && filtered.noise < whole.noise;
      last_ratio = filtered.ratio;
      losses += std::format("{:.2f} % at {:.3f} (noise {:.2f}), ", 100. * (1. - filtered.ratio / whole.ratio), grey, filtered.noise);
    }
    Report(right && whole.automatic_grey < 1.,
           std::format("4 the firefly filter of DLSS mode {} ({}), 1000 torches, {} looked at, {} ray(s), one frame of picks a trace: of the light it takes, by the middle grey over the picture's mean light (the last: RTXPT's automatic exposure), {}noise without it {:.2f}", mode, preset.firefly_filter, preset.candidates, preset.rays, losses, whole.noise));
  }
}

void PartFaults(gpu::Device* gpu, const Paths& paths, Lists* lists, ProbeBuffers* buffers, const std::string& parts) {
  const auto faulty = [&](const std::string& name, const Changes& changes, NeeatPickCounts picks) { return Probe(gpu, paths, Faulty(paths, "rt_neeat.hlsli", name, changes), picks); };
  if (Asked(parts, '4')) {
    const std::vector<Torch> town = TownOf(1000, 450.f);
    const std::string count_line = "light_sampler.IsScreenSpaceCoherent ? NEEAT_TILE_CANDIDATES : 0u;";
    const std::vector<std::pair<std::string, Changes>> faults = {
        {"chance_halved", {{"light_sample.SelectionPdf = pick.chance;", "light_sample.SelectionPdf = 0.5f * pick.chance;"}}},
        {"tile_list_only", {{count_line, "NEEAT_CANDIDATES;"}}},
        {"wrong_tile", {{"  LightSample light_sample = LightSample::make();", "  light_sampler.LocalSamplingTilePos ^= 128u * 5u;\n  LightSample light_sample = LightSample::make();"}}},
        {"lists_not_weighed", {{"pick.share * (float)NEEAT_RAYS", "pick.share * balance * (float)NEEAT_RAYS"}}},
        {"counts_swapped", {{"other_chance, own_count, other_count);", "other_chance, other_count, own_count);"}}},
        {"share_left_out", {{"own_chance * pick.share * ", "own_chance * "}}},
        {"rays_added_up", {{" * (float)NEEAT_RAYS)", ")"}}},
        {"one_random_number_twice", {{"SampleLocal(NeeatRandom(rng), chance)", "SampleLocal(one, chance)"}, {"SampleGlobal(NeeatRandom(rng), chance)", "SampleGlobal(one, chance)"}, {"    uint light;\n", "    uint light;\n    const float one = NeeatRandom(rng);\n"}, {"if (NeeatRandom(rng) * all_weights >= weight)", "if (one * all_weights >= weight)"}}},
    };
    for (const auto& [name, changes] : faults) {
      Probe probe = faulty(name, changes, {3, 2});
      const Mean mean = Converge(gpu, lists, &probe, buffers, town, {.traces = 128});
      Report(mean.Off(), std::format("4 fault {}: mean {:.4f} +- {:.4f}", name, mean.ratio, mean.error));
    }
    Probe dropping = faulty("small_candidates_dropped", {{"if (!(weight > 0.f)) continue;", "if (!(weight > 0.02f * all_weights)) continue;"}}, {5, 1});
    const Mean dropped = Converge(gpu, lists, &dropping, buffers, TownOf(29, 80.f), {.traces = 256});
    Report(dropped.Off(), std::format("4 fault small_candidates_dropped (under 2 % of the sum), 29 torches: mean {:.4f} +- {:.4f}", dropped.ratio, dropped.error));
    Probe faint_lost = faulty("faint_torches_never_picked", {{"if (!(weight > 0.f)) continue;", "if (!(weight > 0.1f)) continue;"}}, {3, 1});
    const Mean lost = Converge(gpu, lists, &faint_lost, buffers, TownOf(29, 80.f), {.traces = 512});
    Report(!lost.Off() && lost.Moved(), "4 fault torches under 0.1 a pixel are never picked, right on average, 29 torches: " + Say(lost));
    Probe healthy(gpu, paths, ForwardSlashes(paths.Helper("rt_neeat.hlsli")), {5, 1});
    const std::vector<double> even(64, 1.);
    Report(TileErrors(std::vector<double>(64 * BLOCKS, 1.1), even, 8).Wrong() && !TileErrors(std::vector<double>(64 * BLOCKS, 1.), even, 8).Wrong(), "4 fault a tile with the same light, a tenth too much, in every block: caught");
    const Mean black = Converge(gpu, lists, &healthy, buffers, TownOf(29, 80.f), {.traces = 256, .dark_tiles_black = true});
    Report(!black.Off() && black.Moved(), "4 fault no light at all in the dark tiles, right on average, 29 torches: " + Say(black));
    Probe shifted(gpu, paths, ForwardSlashes(paths.Helper("rt_neeat.hlsli")), {5, 1}, {"-D", "PROBE_SHIFT=8u"});
    const Mean moved = Converge(gpu, lists, &shifted, buffers, TownOf(29, 80.f), {.traces = 256});
    Report(!moved.Off() && moved.Moved(), "4 fault the light in the next tile, right on average: " + Say(moved));
  }
  if (Asked(parts, '2')) {
    const std::vector<std::pair<std::string, Changes>> vote_faults = {
        {"vote_own_chance", {{"pick.from_tile ? other_chance : own_chance, ", "own_chance, "}}},
        {"vote_without_throughput", {{"NeeatNvidiaLuminance(light) * path.throughput", "NeeatNvidiaLuminance(light)"}}},
        {"vote_without_the_hits_colour", {{"NeeatNvidiaLuminance(light) * path.throughput", "NeeatNvidiaLuminance(light / path.reflected) * path.throughput"}}},
        {"vote_of_the_other_pixel", {{"neeat_sky_lights, neeat_vote_weight, neeat_vote_light, pixel, near_screen);", "neeat_sky_lights, neeat_vote_weight, neeat_vote_light, pixel ^ uint2(1u, 0u), near_screen);"}}},
    };
    for (const auto& [name, changes] : vote_faults) {
      Probe probe = faulty(name, changes, {5, 1});
      PartFirstFrame(gpu, lists, &probe, buffers, name);
    }
    const std::string cut = "FireflyFilterShort(Average(light), neeat_firefly, firefly_k)";
    const std::vector<std::pair<std::string, Changes>> firefly_faults = {
        {"firefly_before_the_vote", {{"NeeatNvidiaLuminance(light) * path.throughput", "NeeatNvidiaLuminance(light * FireflyFilterShort(Average(light), max(neeat_firefly, 1e-9f), 1.f)) * path.throughput"}}},
        {"firefly_without_the_chance", {{cut, "FireflyFilterShort(Average(light), neeat_firefly, 1.f)"}}},
        {"firefly_by_luminance", {{cut, "FireflyFilterShort(NeeatNvidiaLuminance(light), neeat_firefly, firefly_k)"}}},
    };
    for (const auto& [name, changes] : firefly_faults) {
      Probe probe = faulty(name, changes, {5, 1});
      PartFirefly(gpu, lists, &probe, buffers, name);
    }
    Probe wrong_number(gpu, paths, Faulty(paths, "rt_neeat.hlsli", "training_with_the_modes_number", {{"neeat_firefly = neeat_firefly_training;", "neeat_firefly = neeat_firefly_threshold;"}}), {5, 1}, {"-D", "SHARC_UPDATE=1"});
    PartFirefly(gpu, lists, &wrong_number, buffers, "training_with_the_modes_number", true);
  }
  if (!Asked(parts, '3')) return;
  const auto without = [](const char* entry) {
    return HostFault{.frame = [entry](NeeatFrame* frame) {
      for (auto* steps : {&frame->early, &frame->late}) std::erase_if(*steps, [entry](const NeeatStep& step) { return step.entry != nullptr && std::string_view(step.entry) == entry; });
    }};
  };
  const std::vector<std::pair<std::string, HostFault>> host_faults = {
      {"maps by index", {.maps_by_index = true}},
      {"no ResetLightProxyCounters", without("ResetLightProxyCounters")},
      {"no P0", without("ProcessFeedbackHistoryP0")},
      {"no P1a", without("ProcessFeedbackHistoryP1a")},
      {"no P1b", without("ProcessFeedbackHistoryP1b")},
      {"no P3", without("ProcessFeedbackHistoryP3")},
      {"one half of the weights for both traces", {.frame = [](NeeatFrame* frame) { frame->control.BakerConstants.HistoricWeightsBufferOffset = frame->control.BakerConstants.CurrentWeightsBufferOffset; }}},
      {"last trace's number of torches 0", {.frame = [](NeeatFrame* frame) { frame->control.HistoricTotalLightCount = 0; }}},
      {"a group of torches too few", {.frame = [](NeeatFrame* frame) {
         for (NeeatStep& step : frame->early) {
           if (step.entry != nullptr && std::string_view(step.entry) == "CreateProxyJobs") --step.groups[0];
         }
       }}},
  };
  for (const auto& [name, host_fault] : host_faults) PartVotes(gpu, lists, host_fault, name);
  PartPan(gpu, paths, {.frame = [](NeeatFrame* frame) { frame->control.BakerConstants.EnableMotionReprojection = 0; }}, "the votes stay where they were");
  PartInputs(gpu, paths, Faulty(paths, "rt_neeat_inputs.hlsl", "motion_turned", {{"neeat_motion[id.xy] = motion;", "neeat_motion[id.xy] = -motion;"}}), "the motion's sign turned");
  PartInputs(gpu, paths, Faulty(paths, "rt_neeat_inputs.hlsl", "game_motion_dropped", {{"neeat_game_motion != 0u", "false"}}), "the game's motion not read");
}

// Part 5: rt_neeat_first.hlsl over a floor and a wall, 40 torches, each 8 x 8 tile listing 1 to 32 of them; then the wall as a cloth that a
// path meets (leaf.hlsl), all 40 on its two sides.
// `list_size`: over Low its own rows alone, and the faults of what tells a build the lists' size.
void PartFirstSurface(gpu::Device* gpu, const Paths& paths, uint32_t list_size = 0) {
  constexpr uint32_t W = 128;
  constexpr uint32_t H = 96;
  constexpr uint32_t TILES = (W / 8) * (H / 8);
  const std::vector<std::array<float, 3>> vertices = {{-50.f, 0.f, -50.f}, {50.f, 0.f, -50.f}, {50.f, 0.f, 50.f}, {-50.f, 0.f, -50.f}, {50.f, 0.f, 50.f}, {-50.f, 0.f, 50.f}, {6.f, 0.f, 1.f}, {6.f, 4.f, 1.f}, {6.f, 4.f, 7.f}, {6.f, 0.f, 1.f}, {6.f, 4.f, 7.f}, {6.f, 0.f, 7.f}};
  const gpu::ComPtr<ID3D12Resource> vertex_buffer = gpu->Upload(vertices.data(), vertices.size() * 12);
  const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE, .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(vertices.size()), .VertexBuffer = {.StartAddress = vertex_buffer->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
  std::vector<gpu::ComPtr<ID3D12Resource>> kept;
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    gpu->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    gpu::ComPtr<ID3D12Resource> structure;
    gpu->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&structure));
    const gpu::ComPtr<ID3D12Resource> scratch = gpu->Buffer(sizes.ScratchDataSizeInBytes);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build_desc = {.DestAccelerationStructureData = structure->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu->list->BuildRaytracingAccelerationStructure(&build_desc, 0, nullptr);
    gpu->Finish();
    kept.push_back(structure);
    return structure->GetGPUVirtualAddress();
  };
  D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01};
  instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
  instance.AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  const gpu::ComPtr<ID3D12Resource> instances = gpu->Upload(&instance, sizeof(instance));
  const D3D12_GPU_VIRTUAL_ADDRESS scene = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()});

  // The floor's pixels 10 cm apart, a grey, half glossy surface facing up (tw_rt_di's); the camera's place and the game's HDR scale.
  std::mt19937 random(9);
  std::vector<std::array<float, 4>> positions;
  std::vector<std::array<uint32_t, 4>> surface(W * H, {128u | (255u << 8) | (128u << 16) | (128u << 24), 180u | (180u << 8) | (180u << 16) | (10u << 24), 0x00FFFFFFu, 1u});
  for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
    const float x = (pixel % W + 0.5f) * 0.1f;
    const float z = (pixel / W + 0.5f) * 0.1f;
    positions.push_back({x, 0.f, z, std::sqrt((x - 6.4f) * (x - 6.4f) + 64.f + (z - 4.8f) * (z - 4.8f))});
  }
  std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
  sun[1] = {6.4f, 8.f, 4.8f, 1.f};
  sun[2] = {1.f, 1.f, 1.f, 0.004f};
  std::vector<Torch> torches;
  // The helper's list (rt_scene.hlsli ListedLight): place and reach, then colour and falloff (0 smooth).
  std::array<std::array<float, 4>, 80> listed_torches = {};
  for (uint32_t light = 0; light < 40; ++light) {
    const auto number = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    torches.push_back({.light = {.place = {number(-2.f, 15.f), number(1.5f, 4.f), number(-2.f, 12.f)}, .reach = number(4.f, 12.f)}, .colour = {number(100.f, 400.f), number(50.f, 200.f), number(10.f, 80.f)}});
    listed_torches[light * 2] = {torches[light].light.place[0], torches[light].light.place[1], torches[light].light.place[2], torches[light].light.reach};
    listed_torches[(light * 2) + 1] = {torches[light].colour[0], torches[light].colour[1], torches[light].colour[2], 0.f};
  }
  std::vector<std::array<uint32_t, 4>> members(TILES, {0u, 0u, 0u, 0u});
  for (auto& tile : members) {
    const uint32_t listed = 1 + random() % 32;
    for (uint32_t slot = 0; slot < listed; ++slot) {
      const uint32_t light = random() % 40;
      tile[light / 32] |= 1u << (light % 32);
    }
  }
  const std::vector<uint32_t> zeros(W * H, 0u);
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format, const void* data, uint32_t texel_size) {
    const gpu::ComPtr<ID3D12Resource> made = gpu->Texture(width, height, format);
    if (data != nullptr) gpu->WriteTexture(made.Get(), data, texel_size);
    kept.push_back(made);
    return gpu::View{made.Get(), format};
  };
  gpu::Views views = {{"positions", texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, positions.data(), 16)}, {"sun", texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, sun.data(), 16)}, {"light_surface", texture(W, H, DXGI_FORMAT_R32G32B32A32_UINT, surface.data(), 16)}, {"light_history[0]", texture(W, H, DXGI_FORMAT_R32_UINT, zeros.data(), 4)}, {"light_history[1]", texture(W, H, DXGI_FORMAT_R32_UINT, zeros.data(), 4)}, {"di_members", texture(W / 8, H / 8, DXGI_FORMAT_R32G32B32A32_UINT, members.data(), 16)}, {"di_light[0]", texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 8)}, {"di_light[1]", texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 8)}};
  gpu->Execute();
  Lists lists(gpu, paths, W, H, list_size);
  views.merge(lists.BridgeViews());
  const gpu::ComPtr<ID3D12Resource> points = gpu->Buffer(64 * 64 * 16);
  views["light_points"] = {points.Get(), DXGI_FORMAT_UNKNOWN, 64 * 64, 16};
  const gpu::ComPtr<ID3D12Resource> list_buffer = gpu->Buffer(sizeof(listed_torches));
  gpu->Write(list_buffer.Get(), listed_torches.data(), sizeof(listed_torches));
  gpu->Execute();
  views["lights_all"] = {list_buffer.Get(), DXGI_FORMAT_UNKNOWN, 40, 32};
  uint32_t compiled_size = list_size;  // what the first surfaces' builds are told
  const auto flags_of = [&](NeeatPickCounts picks) {
    std::vector<std::string> flags = PickFlags(paths, picks, compiled_size);
    flags.insert(flags.end(), {"-D", "PATH_DI", "-D", "PATH_REGIR"});
    return flags;
  };
  const std::string truth_file = paths.repository + "\\test\\tw_rt_neeat\\first_truth.hlsl";
  const auto set_up = [&](gpu::Pass pass) {
    gpu->Bind(&pass, views, scene);
    gpu::Device::Set(&pass, "Settings", "width", W);
    gpu::Device::Set(&pass, "Settings", "height", H);
    gpu::Device::Set(&pass, "Lights", "listed_lights", 40u);
    return pass;
  };
  gpu::Pass usual_truth = set_up(gpu->Compile(truth_file, "Truth", flags_of({5, 1})));
  gpu::Pass point_pass = set_up(gpu->Compile(truth_file, "Points", flags_of({5, 1})));
  // The light in di_light, a plane for each colour.
  using Picture = std::array<std::vector<double>, 3>;
  const auto picture = [&](const std::string& name = "di_light[0]") {
    Picture planes;
    for (const uint64_t texel : gpu->ReadTexture<uint64_t>(views[name].resource)) {
      for (uint32_t channel = 0; channel < 3; ++channel) planes[channel].push_back(DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(texel >> (channel * 16))));
    }
    return planes;
  };
  std::string surface_name = lists.Name() + "the first surface, ";
  // `truths`: pictures of the truth, each with other rays, whose mean it is.
  const auto run = [&](gpu::Pass first, float size, uint32_t frames, uint32_t truths, const std::string& what, const std::string& fault = "", uint32_t kind = RT_LIGHT_SMOOTH, gpu::Pass* other_truth = nullptr) {
    gpu::Pass& truth = (other_truth != nullptr) ? *other_truth : usual_truth;
    for (uint32_t light = 0; light < torches.size(); ++light) {
      torches[light].kind = kind;
      listed_torches[(light * 2) + 1][3] = std::bit_cast<float>(kind);
    }
    gpu->Write(list_buffer.Get(), listed_torches.data(), sizeof(listed_torches));
    gpu->Execute();
    gpu::Device::Set(&first, "Settings", "light_size", size);
    gpu::Device::Set(&truth, "Settings", "light_size", size);
    Picture wanted;
    wanted.fill(std::vector<double>(size_t{W} * H, 0.));
    for (uint32_t one = 0; one < truths; ++one) {
      gpu::Device::Set(&truth, "Settings", "frame", one);
      gpu->Dispatch(&truth, W / 8, H / 8, 1);
      gpu->Execute();
      const Picture part = picture();
      for (uint32_t channel = 0; channel < 3; ++channel) {
        for (uint32_t pixel = 0; pixel < W * H; ++pixel) wanted[channel][pixel] += part[channel][pixel] / truths;
      }
    }
    std::array<std::vector<double>, 3> blocks;
    blocks.fill(std::vector<double>(size_t{BLOCKS} * W * H, 0.));
    lists.state.Forget();
    for (uint32_t frame = 0; frame < frames; ++frame) {
      lists.Trace(frame + 1, torches, NO_FILTER);
      gpu::Device::Set(&first, "Settings", "frame", frame);
      gpu::Device::Set(&first, "Paths", "neeat_firefly_threshold", lists.frame.firefly_threshold);
      gpu->Dispatch(&first, W / 8, H / 8, 1);
      gpu->Execute();
      const Picture light = picture();
      const size_t block = size_t{frame} * BLOCKS / frames * W * H;
      for (uint32_t channel = 0; channel < 3; ++channel) {
        for (uint32_t pixel = 0; pixel < W * H; ++pixel) blocks[channel][block + pixel] += light[channel][pixel] * BLOCKS / frames;
      }
    }
    bool right = true;
    bool judged = true;
    std::string numbers;
    std::vector<bool> lit(size_t{W} * H, false);
    std::vector<bool> dark(size_t{W} * H, true);
    for (uint32_t channel = 0; channel < 3; ++channel) {
      double all = 0.;
      for (const double light : wanted[channel]) all += light;
      std::array<double, BLOCKS> ratios = {};
      for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
        double sum = 0.;
        for (uint32_t block = 0; block < BLOCKS; ++block) {
          sum += blocks[channel][size_t{block} * W * H + pixel];
          ratios[block] += blocks[channel][size_t{block} * W * H + pixel] / all;
        }
        lit[pixel] = lit[pixel] || sum != 0.;
        dark[pixel] = dark[pixel] && wanted[channel][pixel] == 0.;
      }
      double ratio = 0.;
      for (const double block : ratios) ratio += block / BLOCKS;
      double variance = 0.;
      for (const double block : ratios) variance += (block - ratio) * (block - ratio) / (BLOCKS - 1);
      const double error = 3. * std::sqrt(variance / BLOCKS);
      const TileError tiles = TileErrors(blocks[channel], wanted[channel], W);
      right = right && std::abs(ratio - 1.) <= error && !tiles.Wrong();
      judged = judged && error <= 0.005 && tiles.tiles >= LEAST_TILES;
      numbers += std::format("{} {:.4f} +- {:.4f}, {} tiles' error {:.2f} (worst {:.1f} at light {:.1e}; never found {:.1e})", (channel == 0) ? "red" : (channel == 1) ? "; green"
                                                                                                                                                   : "; blue",
                             ratio, error, tiles.tiles, tiles.mean, tiles.worst, tiles.worst_light, tiles.never_found);
    }
    uint32_t dark_lit = 0;
    for (uint32_t pixel = 0; pixel < W * H; ++pixel) dark_lit += (dark[pixel] && lit[pixel]) ? 1 : 0;
    right = right && dark_lit == 0;
    const std::string row = std::format("5 {}{}, torches of {} m: {}; {} dark pixels lit", fault.empty() ? surface_name : "fault ", what, size, numbers, dark_lit);
    if (fault.empty() && right && !judged) {
      Unjudged(row + " (over 0.5 %, or too few tiles)");
    } else {
      Report(right == fault.empty(), row);
    }
  };
  const auto first_pass = [&](const std::string& file, NeeatPickCounts picks) { return set_up(gpu->Compile(file, "main", flags_of(picks))); };
  const std::string own_file = paths.Helper("rt_neeat_first.hlsl");
  // NEE-AT at a path's hit on a cloth (below). `size`: what the build is told of the lists, in the request or, compiled in, by NVIDIA's names.
  const auto leaf_pass = [&](const std::string& entry, const std::string& path_file, const std::string& fault, uint32_t requested, uint32_t compiled = REQUESTED) {
    std::vector<std::string> flags = {"-D", "TARGET_D3D12", "-D", "PATH_NEEAT", "-D", "PATH_REGIR", "-I", paths.rtxdi, "-I", paths.rtxpt + "\\Rtxpt\\Shaders", "-D", "LEAF_PATHS=\"" + path_file + "\""};
    if (!fault.empty()) flags.insert(flags.end(), {"-D", fault});
    if (compiled != REQUESTED) flags.insert(flags.end(), {"-D", std::format("NEEAT_QUALITY_PRESET={}", compiled)});
    gpu::Pass pass = set_up(gpu->Compile(paths.repository + "\\test\\tw_rt_neeat\\leaf.hlsl", entry, flags));
    gpu::Device::Set(&pass, "Paths", "path_flags", 8192u);                                                  // PATH_LOCAL_LIGHTS
    gpu::Device::Set(&pass, "Paths", "lights_in_bounce", 128u | (5u << 16) | (1u << 19) | (requested << 2));  // LIGHTS_IN_PATHS, 5 looked at, 1 ray, the lists
    return pass;
  };
  const std::string path_file = ForwardSlashes(paths.Helper("rt_path.hlsli"));
  // A copy of rt_path.hlsli with a fault, or over a faulty rt_neeat.hlsli.
  const auto faulty_paths = [&](const std::string& name, Changes changes) {
    changes.insert(changes.end(), {{"\"../rt_leg_fog.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\rt_leg_fog.hlsli")) + "\""}, {"\"../material_id.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\material_id.hlsli")) + "\""}});
    return Faulty(paths, "rt_path.hlsli", name, changes);
  };
  // The second frame's lists, from the first one's votes; then a frame of picks twice, each from the same votes: with the request's form and
  // with NVIDIA's names compiled in. Every pixel's light and vote must be the same bits.
  const auto same_bits = [&](const std::string& request_paths, const std::string& fault = "") {
    views["leaf_light"] = views["di_light[0]"];
    for (uint32_t light = 0; light < torches.size(); ++light) listed_torches[(light * 2) + 1][3] = std::bit_cast<float>(uint32_t{RT_LIGHT_SMOOTH});
    gpu->Write(list_buffer.Get(), listed_torches.data(), sizeof(listed_torches));
    gpu->Execute();
    std::array<gpu::Pass, 2> forms = {leaf_pass("LeafPick", path_file, "", 0, list_size), leaf_pass("LeafPick", request_paths, "", list_size)};
    const auto pick = [&](gpu::Pass* pass, uint32_t frame) {
      gpu::Device::Set(pass, "Settings", "light_size", 0.25f);
      gpu::Device::Set(pass, "Settings", "frame", frame);
      gpu->Dispatch(pass, W / 8, H / 8, 1);
      gpu->Execute();
    };
    lists.state.Forget();
    lists.Trace(1, torches, NO_FILTER);
    pick(&forms[0], 1);
    lists.Trace(2, torches, NO_FILTER);
    const std::vector<float> weights = gpu->ReadTexture<float>(lists.Get("u_feedbackTotalWeight"));
    const std::vector<uint32_t> lights = gpu->ReadTexture<uint32_t>(lists.Get("u_feedbackCandidates"));
    std::array<std::tuple<std::vector<uint64_t>, std::vector<uint32_t>, std::vector<uint32_t>>, 2> made;
    uint32_t lit = 0;
    for (uint32_t form = 0; form < forms.size(); ++form) {
      gpu->WriteTexture(lists.Get("u_feedbackTotalWeight"), weights.data(), 4);
      gpu->WriteTexture(lists.Get("u_feedbackCandidates"), lights.data(), 4);
      gpu->Execute();
      pick(&forms[form], 2);
      made[form] = {gpu->ReadTexture<uint64_t>(views["di_light[0]"].resource), gpu->ReadTexture<uint32_t>(lists.Get("u_feedbackTotalWeight")), gpu->ReadTexture<uint32_t>(lists.Get("u_feedbackCandidates"))};
    }
    uint32_t other = 0;
    for (size_t pixel = 0; pixel < std::get<0>(made[0]).size(); ++pixel) {
      lit += ((std::get<0>(made[0])[pixel] & 0xFFFFFFFFFFFFu) != 0) ? 1 : 0;
      other += (std::get<0>(made[0])[pixel] == std::get<0>(made[1])[pixel] && std::get<1>(made[0])[pixel] == std::get<1>(made[1])[pixel] && std::get<2>(made[0])[pixel] == std::get<2>(made[1])[pixel]) ? 0 : 1;
    }
    Report((other == 0) == fault.empty() && lit > W * H / 10, std::format("7 {}{}: a path's hits asked by the request against NVIDIA's names compiled in: {} of {} pixels ({} lit) have other light or another vote", fault.empty() ? "" : "fault " + fault + ", ", SIZE_NAMES[list_size], other, W * H, lit));
  };
  const auto searching = [&](const std::string& steps) {
    const std::string bridge = Faulty(paths, "rt_neeat.hlsli", "search_" + steps, {{"RTXPT_LIGHTING_LOCAL_PROXY_BINARY_SEARCH_STEPS (10)", "RTXPT_LIGHTING_LOCAL_PROXY_BINARY_SEARCH_STEPS (" + steps + ")"}});
    return faulty_paths("search_" + steps, {{"\"./rt_neeat.hlsli\"", "\"" + bridge + "\""}});
  };
  if (list_size != 0) {
    same_bits(path_file);
    same_bits(searching(list_size == 1 ? "7" : "8"), list_size == 1 ? "search ends after 7 steps" : "search ends after 8 steps");
    run(first_pass(own_file, {5, 1}), 0.25f, 384, 1, "5 looked at, 1 ray");
    run(first_pass(own_file, {3, 2}), 0.25f, 384, 1, "3 looked at, 2 rays");
    compiled_size = 0;
    run(first_pass(own_file, {3, 2}), 0.25f, 128, 1, lists.Name() + "the first surfaces' build is Low's", "first surfaces at Low");
    surface_name = lists.Name() + "a cloth a path meets, ";
    usual_truth = leaf_pass("LeafTruth", path_file, "", list_size);
    run(leaf_pass("LeafPick", path_file, "", list_size), 0.25f, 768, 1, "5 looked at, 1 ray");
    run(leaf_pass("LeafPick", path_file, "", 0), 0.25f, 128, 1, lists.Name() + "the paths' request says Low", "hits at Low");
    return;
  }
  run(first_pass(own_file, {5, 1}), 0.f, 384, 1, "5 looked at, 1 ray");
  run(first_pass(own_file, {3, 2}), 0.25f, 384, 1, "3 looked at, 2 rays");
  run(first_pass(own_file, {3, 1}), 0.25f, 384, 1, "3 looked at, 1 ray");
  run(first_pass(own_file, {5, 1}), 1.f, 3072, 256, "5 looked at, 1 ray");
  // 64 truths: a real torch has no reach, so more pixels see a sliver of one, which 256 points can miss.
  run(first_pass(own_file, {3, 2}), 0.25f, 384, 64, "real torches, 3 looked at, 2 rays", "", RT_LIGHT_REAL);
  // The light in two parts (DI_PARTS, rt_neeat_first_*_parts): of the same picks, matte x the floor's colour + shine is the sum's light.
  const auto parts = [&](const std::string& file, const std::string& fault = "") {
    std::vector<std::string> flags = flags_of({3, 2});
    flags.insert(flags.end(), {"-D", "DI_PARTS"});
    std::array<gpu::Pass, 2> passes = {first_pass(own_file, {3, 2}), set_up(gpu->Compile(file, "main", flags))};
    constexpr double COLOUR = (180. / 255.) * (180. / 255.) * (1. - (10. / 255.));
    uint32_t lit = 0;
    uint32_t apart = 0;
    lists.state.Forget();
    for (uint32_t frame = 0; frame < 4; ++frame) {
      lists.Trace(frame + 1, torches, NO_FILTER);
      std::array<Picture, 3> light;  // the sum, the matte light, the shine
      for (gpu::Pass& pass : passes) {
        gpu::Device::Set(&pass, "Settings", "light_size", 0.25f);
        gpu::Device::Set(&pass, "Settings", "frame", frame);
        gpu::Device::Set(&pass, "Paths", "neeat_firefly_threshold", lists.frame.firefly_threshold);
        gpu->Dispatch(&pass, W / 8, H / 8, 1);
        gpu->Execute();
        if (&pass == passes.data()) light[0] = picture();
      }
      light[1] = picture();
      light[2] = picture("di_light[1]");
      for (uint32_t channel = 0; channel < 3; ++channel) {
        for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
          const double whole = light[0][channel][pixel];
          lit += (whole > 0.) ? 1 : 0;
          const double sum = (light[1][channel][pixel] * COLOUR) + light[2][channel][pixel];
          apart += (std::abs(sum - whole) <= 3. * std::exp2(std::floor(std::log2(std::max(whole, std::exp2(-14.)))) - 10.)) ? 0 : 1;
        }
      }
    }
    Report((lit > W * H && apart == 0) == fault.empty(), std::format("5 {}: {} of {} lit values off by over 3 half steps", fault.empty() ? "the light in two parts" : "fault " + fault, apart, lit));
  };
  parts(own_file);
  parts(Faulty(paths, "rt_neeat_first.hlsl", "shine_unweighted", {{"shine_light += shine * weight;", "shine_light += shine * reaching;"}}), "shine_unweighted");
  // b3's end (rt_camera.hlsli) as this build sees it: where the host writes (rt_d3d12.hpp PathConstants), behind the SHaRC
  // block, whether or not the build reads that.
  const auto last_two = [&](const std::string& file) {
    const gpu::Pass pass = gpu->Compile(file, "main", flags_of({3, 2}));
    ID3D12ShaderReflectionConstantBuffer* const camera = pass.reflection->GetConstantBufferByName("Paths");
    const auto offset = [&](const char* name) {
      D3D12_SHADER_VARIABLE_DESC variable = {};
      return FAILED(camera->GetVariableByName(name)->GetDesc(&variable)) ? 0u : variable.StartOffset;
    };
    const uint32_t behind = offset("sharc_jitter") + 8;
    D3D12_SHADER_INPUT_BIND_DESC bind = {};
    pass.reflection->GetResourceBindingDescByName("Paths", &bind);
    return std::tuple(bind.BindPoint == 3 && bind.Space == 0 && offset("neeat_firefly_threshold") == 232 && offset("neeat_firefly_training") == 236,
                      std::format("b{} space {}, bytes {} and {}, SHaRC's end at {}", bind.BindPoint, bind.Space, offset("neeat_firefly_threshold"), offset("neeat_firefly_training"), behind));
  };
  const auto [placed, places] = last_two(own_file);
  Report(placed, "5 the filter's two numbers: " + places);
  const std::string short_camera = Faulty(paths, "rt_camera.hlsli", "no_room", {{"  float2 sharc_jitter; ", "  // float2 sharc_jitter; "}, {"\"../rr_specular.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\rr_specular.hlsli")) + "\""}, {"\"../rt_battle_fog.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\rt_battle_fog.hlsli")) + "\""}});
  const std::string short_shade = Faulty(paths, "rt_di_shade.hlsl", "no_room", {{"\"./rt_camera.hlsli\"", "\"" + short_camera + "\""}});
  const auto [misplaced, wrong_places] = last_two(Faulty(paths, "rt_neeat_first.hlsl", "no_room", {{"\"./rt_di_shade.hlsl\"", "\"" + short_shade + "\""}}));
  Report(!misplaced, "5 fault no_room_for_sharcs_numbers: " + wrong_places);
  const std::string grey_bridge = Faulty(paths, "rt_neeat.hlsli", "grey", {{"    pick.arriving = arriving;", "    pick.arriving = NeeatNvidiaLuminance(arriving);"}});
  const std::vector<std::tuple<std::string, Changes, float>> faults = {
      {"every_ray_to_the_centre", {{"torch.place.xyz, light_size, random", "torch.place.xyz, 0.f, random"}}, 1.f},
      {"torches_the_tile_does_not_list", {{"(light >= 128u || SetBit(surface.members, light) == 0u)", "light >= 128u"}}, 0.25f},
      {"grey_light", {{"\"./rt_neeat.hlsli\"", "\"" + grey_bridge + "\""}}, 0.25f},
  };
  for (const auto& [name, changes, size] : faults) {
    run(first_pass(Faulty(paths, "rt_neeat_first.hlsl", name, changes), {3, 2}), size, 128, 1, name, name);
  }
  // The drawn triangle is a plant's and looks down, every torch is behind it. A shinier surface (60 / 255), or the shine is lost in the noise.
  {
    std::vector<std::array<uint32_t, 4>> shiny = surface;
    for (auto& texel : shiny) texel[1] = (texel[1] & 0x00FFFFFFu) | (60u << 24);
    gpu->WriteTexture(views["light_surface"].resource, shiny.data(), 16);
    std::vector<std::string> matt_alone = flags_of({5, 1});
    matt_alone.insert(matt_alone.end(), {"-D", "TRUTH_MATT_ALONE"});
    gpu::Pass matt_truth = set_up(gpu->Compile(truth_file, "Truth", matt_alone));  // its own start: the floor's
    const std::vector<uint32_t> plant_below(size_t{W} * H, tw_test::DrawnNormal({0.0, -1.0, 0.0}, true));
    views["geo_normals"] = texture(W, H, DXGI_FORMAT_R32_UINT, plant_below.data(), 4);
    gpu->Execute();
    run(first_pass(own_file, {3, 2}), 0.25f, 384, 1, "a plant's triangle before every torch, 3 looked at, 2 rays", "", RT_LIGHT_SMOOTH, &matt_truth);
    const Changes shine_kept = {{"surface.face.plant && UnderTriangle(surface.face, light_point - surface.position)", "false"}};
    run(first_pass(Faulty(paths, "rt_neeat_first.hlsl", "the_shine_from_behind", shine_kept), {3, 2}), 0.25f, 128, 1, "the_shine_from_behind", "the_shine_from_behind", RT_LIGHT_SMOOTH, &matt_truth);
    views.erase("geo_normals");
    gpu->WriteTexture(views["light_surface"].resource, surface.data(), 16);
    gpu->Execute();
  }

  // The floor as cloth that light goes through (material_id.hlsli LIGHT_SURFACE_SHEET), every second torch as far under it.
  {
    const std::vector<Torch> above = torches;
    const std::array<std::array<float, 4>, 80> listed_above = listed_torches;
    std::vector<std::array<uint32_t, 4>> cloth = surface;
    for (std::array<uint32_t, 4>& texel : cloth) texel[3] |= 0x100u;
    gpu->WriteTexture(views["light_surface"].resource, cloth.data(), 16);
    for (uint32_t light = 1; light < 40; light += 2) torches[light].light.place[1] = listed_torches[light * 2][1] = -torches[light].light.place[1];
    surface_name = "cloth the camera sees, ";
    run(first_pass(own_file, {3, 2}), 0.25f, 384, 1, "3 looked at, 2 rays");
    run(first_pass(Faulty(paths, "rt_neeat_first.hlsl", "cloths_rays_start_in_front", {{"const float3 start = DiStart(first.surface, picked);", "const float3 start = first.surface.origin;"}}), {3, 2}), 0.25f, 128, 1,
        "cloths_rays_start_in_front", "cloths_rays_start_in_front");
    gpu->WriteTexture(views["light_surface"].resource, surface.data(), 16);
    torches = above;
    listed_torches = listed_above;
  }

  // NEE-AT at a path's hit on a cloth. The way there is not the first surface's: UnseenLight, NeeatTorchLight, HitTorches::LightAt.
  // By the sum over the 40 torches (smooth; red / green / blue) nothing from behind, or its ray started in front, gives 0.50 / 0.66 / 0.45 of
  // the light, the whole front 1.27 / 1.35 / 1.24, the cloth taken as a wall 0.77 / 1.01 / 0.69.
  surface_name = "a cloth a path meets, ";
  views["leaf_light"] = views["di_light[0]"];
  usual_truth = leaf_pass("LeafTruth", path_file, "", 0);
  run(leaf_pass("LeafPick", path_file, "", 0), 0.25f, 768, 1, "5 looked at, 1 ray");
  // More frames: a real torch stands 0.13 m from the cloth.
  run(leaf_pass("LeafPick", path_file, "", 0), 0.25f, 1536, 16, "real torches, 5 looked at, 1 ray", "", RT_LIGHT_REAL);
  for (const std::string fault : {"MUTANT_LEAF_BACK_DARK", "MUTANT_LEAF_TORCH_START", "MUTANT_LEAF_WHOLE_FRONT"}) {
    run(leaf_pass("LeafPick", path_file, fault, 0), 0.25f, 128, 1, "at a cloth, " + fault, fault);
  }
  // The wiring's: UnseenLight does not tell NEE-AT of the cloth.
  const std::string not_told = faulty_paths("leaf_not_told", {{"NeeatTorchLight(surface, normal, albedo, light_seed, transmittance, behind);", "NeeatTorchLight(surface, normal, albedo, light_seed);"}});
  run(leaf_pass("LeafPick", not_told, "", 0), 0.25f, 128, 1, "at a cloth, not told of it", "leaf_not_told");
  // Low by the request is what the builds were before the request had a say. For 128 places NVIDIA's search has 8 steps.
  same_bits(path_file);
  same_bits(searching("7"), "search ends after 7 steps");

  // A torch of 25 cm 3 m away: each point on its sphere, on this side, the mean direction (1 + cos of its edge) / 2 along the axis.
  listed_torches[0] = {1.f + 2.f, 1.f, 2.f + 2.f, 5.f};
  gpu->Write(list_buffer.Get(), listed_torches.data(), sizeof(listed_torches));
  const auto aim = [&](float radius) {
    gpu::Device::Set(&point_pass, "Settings", "light_size", radius);
    gpu->Dispatch(&point_pass, 8, 8, 1);
    gpu->Execute();
    return gpu->Read<std::array<float, 4>>(points.Get(), 64 * 64);
  };
  double worst = 0.;
  double along = 0.;
  std::array<double, 3> mean = {};
  bool chances = true;
  for (const std::array<float, 4>& point : aim(0.25f)) {
    chances = chances && std::abs(point[3] * 6.283185307179586 * (1. - std::sqrt(1. - 0.0625 / 9.)) - 1.) < 1e-5;
    const std::array<double, 3> from_center = {point[0] - 3., point[1] - 1., point[2] - 4.};
    const std::array<double, 3> from_origin = {point[0] - 1., double{point[1]}, point[2] - 2.};
    worst = std::max(worst, std::abs(std::hypot(from_center[0], from_center[1], from_center[2]) - 0.25));
    const double length = std::hypot(from_origin[0], from_origin[1], from_origin[2]);
    if (length > std::sqrt(9. - 0.0625) + 1e-5) worst = 1.;  // the far side
    for (uint32_t axis = 0; axis < 3; ++axis) mean[axis] += from_origin[axis] / length / 4096.;
  }
  along = (2. * mean[0] + 1. * mean[1] + 2. * mean[2]) / 3.;
  const double even = (1. + std::sqrt(1. - 0.0625 / 9.)) / 2.;
  const double aside = std::hypot(mean[0] - along * 2. / 3., mean[1] - along / 3., mean[2] - along * 2. / 3.);
  bool centers = true;
  for (const float radius : {0.f, 4.f}) {  // no size; the surface inside the sphere
    for (const std::array<float, 4>& point : aim(radius)) centers = centers && point == std::array<float, 4>{3.f, 1.f, 4.f, 1.f};
  }
  Report(worst <= 1e-5 && std::abs(along - even) < 1e-6 && aside < 1e-6 && centers && chances, std::format("5 LightPoint: at most {:.1e} m off the sphere's near side, mean direction {:.6f} along (even over the cone: {:.6f}), {:.1e} aside; its chance RTXPT's {}; size 0 and from inside: the centre, chance 1 {}", worst, along, even, aside, chances, centers));
}

// Part 7: High and Ultra.
void PartSizes(gpu::Device* gpu, const Paths& paths) {
  const std::string bridge = ForwardSlashes(paths.Helper("rt_neeat.hlsli"));
  ProbeBuffers buffers(gpu);
  std::array<std::string, 4> noises;
  for (uint32_t size = 0; size < SIZES.size(); ++size) {
    Lists lists(gpu, paths, WIDTH, HEIGHT, size);
    Probe probe(gpu, paths, bridge, {5, 1}, {}, size);
    if (size != 0) {
      PartFirstFrame(gpu, &lists, &probe, &buffers);
      PartVotes(gpu, &lists);
      PartPan(gpu, paths, {}, "", size);
    }
    // The light with part 4's bars and runs (Low's is part 4; the largest town longer); then the noise at one frame of picks a trace, reported: what a larger list is
    // worth. The mean of so few picks says nothing in a large town, where a rare one holds much of the light.
    struct SizedTown {
      uint32_t count;
      float side;
      Run run;
    };
    const std::array<SizedTown, 4> towns = {{{29, 80.f, {256}}, {128, 160.f, {4096}}, {1000, 450.f, {.traces = 512, .frames_a_trace = 64}}, {9576, 1400.f, {.traces = 1024, .frames_a_trace = 192}}}};
    for (size_t at = 0; at < towns.size(); ++at) {
      const std::vector<Torch> town = TownOf(towns[at].count, towns[at].side);
      if (size != 0) {
        const Mean mean = Converge(gpu, &lists, &probe, &buffers, town, towns[at].run);
        JudgeMean(mean, std::format("7 {}, {} torches, 5 looked at, 1 ray: {}", SIZE_NAMES[size], towns[at].count, Say(mean)));
      }
      noises[at] += std::format(" {} {:.2f}", SIZE_NAMES[size], Converge(gpu, &lists, &probe, &buffers, town, {.traces = 2048, .frames_a_trace = 1}).noise);
    }
    if (size == 2) {
      const HostFault low_tiles = {.frame = [](NeeatFrame* frame) { frame->late.back().groups = {WIDTH / 8 + 1, HEIGHT / 8 + 1, 1}; }};
      PartVotes(gpu, &lists, low_tiles, "P3 sent out by Low's tiles");
      Probe low_probe(gpu, paths, bridge, {5, 1});
      const Mean mean = Converge(gpu, &lists, &low_probe, &buffers, TownOf(1000, 450.f), {.traces = 128});
      Report(mean.Off(), std::format("7 fault the picks read Ultra's lists as Low's: mean {:.4f} +- {:.4f}", mean.ratio, mean.error));
    }
  }
  std::printf("7 noise by torches, 29:%s; 128:%s; 1,000:%s; 9,576:%s\n", noises[0].c_str(), noises[1].c_str(), noises[2].c_str(), noises[3].c_str());
  // Every tile of real render sizes, after a second trace.
  std::mt19937 random(7);
  const std::vector<Torch> town = Town(1000, 450.f, &random);
  for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{2227u, 1253u}, std::pair{3840u, 2160u}}) {
    for (uint32_t size = 0; size < SIZES.size(); ++size) {
      Lists lists(gpu, paths, width, height, size);
      for (uint64_t trace = 1; trace <= 2; ++trace) lists.Trace(trace, town, {});
      const std::vector<uint32_t> entries = lists.Tiles();
      const TileCheck tiles = CheckTiles(entries, 1000, SIZES[size].places);
      Report(tiles.unsorted + tiles.bad_count + tiles.bad_light == 0, std::format("7 {} at {} x {}: {} tiles' lists, {} entries out of order, {} counts wrong, {} no torch", SIZE_NAMES[size], width, height, entries.size() / SIZES[size].places, tiles.unsorted, tiles.bad_count, tiles.bad_light));
    }
  }
  for (const uint32_t size : {1u, 2u}) PartFirstSurface(gpu, paths, size);
}

// Part 6: what a reflection's path tells the lists. A floor whose rays meet a ceiling lit by 40 torches, one ray and one vote a pixel, with
// NVIDIA's material on the light (PATH_REFLECT_MATERIAL) and without it, the same draws and lists. At F0 1 the Fresnel is 1 at every angle:
// the vote's weight is the plain one x her many bounces, a mirror's the plain one. And the light is no matter of the votes: a fault in them
// leaves every texel's bytes. NVIDIA room: none, her rooms show light and never a vote (RTXPT RegressionTesting, vk_gltf_renderer, Khronos').
void PartReflectionVotes(gpu::Device* gpu, const Paths& paths) {
  constexpr uint32_t W = 128;
  constexpr uint32_t H = 96;
  constexpr uint32_t PATH_REFLECT_MATERIAL = 134217728u;
  // PATH_REFLECTIONS, _GUIDES, _REFLECT_WHOLE, _LOCAL_LIGHTS, _REFLECT_ENVIRONMENT, _SQUARED_LOBE (rt_path.hlsli, rt_camera.hlsli).
  constexpr uint32_t REFLECTIONS = 2u | 64u | 2048u | 8192u | 65536u | 536870912u;
  constexpr std::array<float, 4> ROUGHNESSES = {0.f, 0.3f, 0.6f, 1.f};  // by the columns in turn, the first a mirror
  constexpr std::array<float, 3> EYE = {6.4f, 2.f, 4.8f};
  const tw_ray_scene::Scene ceiling = tw_ray_scene::BuildScene(gpu, {{{{-50.f, 5.f, -50.f}, {50.f, 5.f, -50.f}, {50.f, 5.f, 50.f}}}, {{{-50.f, 5.f, -50.f}, {50.f, 5.f, 50.f}, {-50.f, 5.f, 50.f}}}});
  std::vector<std::array<float, 4>> positions;
  std::vector<float> roughness;
  std::vector<double> known;  // the many bounces at F0 1 [NV: RTXPT BxDF.hlsli:251-271]
  for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
    const float x = (pixel % W + 0.5f) * 0.1f;
    const float z = (pixel / W + 0.5f) * 0.1f;
    const double way = std::hypot(double{x} - EYE[0], double{EYE[1]}, double{z} - EYE[2]);
    positions.push_back({x, 0.f, z, static_cast<float>(way)});
    roughness.push_back(ROUGHNESSES[pixel % ROUGHNESSES.size()]);
    const double alpha = double{roughness.back()} * roughness.back();
    known.push_back(1. + std::lerp(0.2 * alpha, (0.32 * alpha) + (1.94 * alpha * alpha), EYE[1] / way));
  }
  std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
  sun[1] = {EYE[0], EYE[1], EYE[2], 1.f};
  std::mt19937 random(6);
  const auto number = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  std::vector<Torch> torches;  // over all of the ceiling that a mirror shows here
  std::vector<std::array<float, 4>> listed;  // rt_scene.hlsli ListedLight: place and reach, colour and falloff (0 smooth)
  for (uint32_t light = 0; light < 40; ++light) {
    const Torch& torch = torches.emplace_back(Torch{.light = {.place = {number(-10.f, 23.f), number(1.5f, 4.f), number(-8.f, 18.f)}, .reach = number(8.f, 16.f)}, .colour = {number(10.f, 40.f), number(5.f, 20.f), number(1.f, 8.f)}});
    listed.push_back({torch.light.place[0], torch.light.place[1], torch.light.place[2], torch.light.reach});
    listed.push_back({torch.colour[0], torch.colour[1], torch.colour[2], 0.f});
  }
  std::vector<gpu::ComPtr<ID3D12Resource>> kept;
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format, const void* data, uint32_t texel_size) {
    kept.push_back(gpu->Texture(width, height, format));
    if (data != nullptr) gpu->WriteTexture(kept.back().Get(), data, texel_size);
    return gpu::View{kept.back().Get(), format};
  };
  const auto buffer = [&](const void* data, size_t size, DXGI_FORMAT format, UINT elements, UINT stride) {
    kept.push_back(gpu->Buffer(size));
    gpu->Write(kept.back().Get(), data, size);
    return gpu::View{kept.back().Get(), format, elements, stride};
  };
  const std::array<uint32_t, 4> no_record = {};
  gpu::Views views = {{"positions", texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, positions.data(), 16)},
                      {"guide_normals", texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<std::array<float, 4>>(size_t{W} * H, {0.f, 1.f, 0.f, 0.f}).data(), 16)},
                      {"guide_roughness", texture(W, H, DXGI_FORMAT_R32_FLOAT, roughness.data(), 4)},
                      {"specular_f0_guide", texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, std::vector<uint32_t>(size_t{W} * H, 0x00FFFFFFu).data(), 4)},
                      {"sun", texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, sun.data(), 16)},
                      {"reflection", texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 8)},
                      {"lights_all", buffer(listed.data(), listed.size() * sizeof(listed[0]), DXGI_FORMAT_UNKNOWN, 40, 32)},
                      {"records", buffer(no_record.data(), sizeof(no_record), DXGI_FORMAT_R32G32B32A32_UINT, 1, 0)},
                      {"position_pool", {ceiling.positions.Get(), DXGI_FORMAT_UNKNOWN, ceiling.words}}};
  gpu->Execute();
  Lists lists(gpu, paths, W, H);
  views.merge(lists.BridgeViews());
  struct Told {
    std::vector<float> weights;
    std::vector<uint32_t> torches;
    std::vector<uint64_t> light;
  };
  // build.ps1's rt_reflect_whole_neeat over a file of rt_path.cs_6_5.hlsl's, after a first frame's lists.
  const auto tell = [&](const std::string& file, bool material, const std::vector<std::string>& more = {}) {
    std::vector<std::string> flags = {"-D", "TARGET_D3D12", "-D", "PATH_FIREFLY", "-D", "PATH_NEEAT", "-D", "PATH_REGIR", "-D", "REFLECT", "-D", "REFLECT_WHOLE_FORM", "-I", paths.rtxdi, "-I", paths.rtxpt + "\\Rtxpt\\Shaders"};
    flags.insert(flags.end(), more.begin(), more.end());
    gpu::Pass pass = gpu->Compile(file, "main", flags);
    gpu->Bind(&pass, views, ceiling.tlas->GetGPUVirtualAddress());
    gpu::Device::Set(&pass, "Settings", "width", W);
    gpu::Device::Set(&pass, "Settings", "height", H);
    gpu::Device::Set(&pass, "Settings", "frame", 1u);
    gpu::Device::Set(&pass, "Settings", "light_size", 0.25f);
    gpu::Device::Set(&pass, "Lights", "listed_lights", 40u);
    gpu::Device::Set(&pass, "Paths", "path_flags", REFLECTIONS | (material ? PATH_REFLECT_MATERIAL : 0u));
    gpu::Device::Set(&pass, "Paths", "path_samples", 1u);
    gpu::Device::Set(&pass, "Paths", "lights_in_bounce", 128u | (5u << 16) | (1u << 19));  // LIGHTS_IN_PATHS, 5 looked at, 1 ray
    lists.state.Forget();
    lists.Trace(1, torches, NO_FILTER);
    gpu->Dispatch(&pass, W / 8, H / 8, 1);
    gpu->Execute();
    return Told{.weights = gpu->ReadTexture<float>(lists.Get("u_feedbackTotalWeight")), .torches = gpu->ReadTexture<uint32_t>(lists.Get("u_feedbackCandidates")), .light = gpu->ReadTexture<uint64_t>(views["reflection"].resource)};
  };
  const std::string own_file = paths.Helper("rt_path.cs_6_5.hlsl");
  const auto planted = [&](const std::string& name, const std::string& from, const std::string& to) {
    const std::string path_file = Faulty(paths, "rt_path.hlsli", name, {{from, to}, {"\"../rt_leg_fog.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\rt_leg_fog.hlsli")) + "\""}, {"\"../material_id.hlsli\"", "\"" + ForwardSlashes(paths.Helper("..\\material_id.hlsli")) + "\""}});
    return Faulty(paths, "rt_path.cs_6_5.hlsl", name, {{"\"./rt_path.hlsli\"", "\"" + path_file + "\""}});
  };
  const std::string many_bounces = "(mirror ? 1.f : MaterialShineBounces(alpha, n_dot_v, f0))";
  const Told plain = tell(own_file, false);
  const Told shipped = tell(own_file, true);
  const auto judge = [&](const Told& told, const std::string& fault) {
    std::array<uint32_t, ROUGHNESSES.size()> votes = {};
    std::array<double, ROUGHNESSES.size()> worst = {};
    uint32_t none = 0;
    uint32_t near_an_end = 0;  // of those NVIDIA cuts a vote's weight to
    uint32_t other_torch = 0;
    uint32_t lit = 0;
    uint32_t other_light = 0;
    for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
      other_torch += (told.torches[pixel] == plain.torches[pixel] && (told.weights[pixel] > 0.f) == (plain.weights[pixel] > 0.f)) ? 0 : 1;
      lit += ((told.light[pixel] & 0xFFFFFFFFFFFFu) != 0) ? 1 : 0;  // its red, green and blue
      other_light += (told.light[pixel] == shipped.light[pixel]) ? 0 : 1;
      if (plain.weights[pixel] < 1e-3f || plain.weights[pixel] > 1e4f) {
        ++((plain.weights[pixel] == 0.f) ? none : near_an_end);
        continue;
      }
      const size_t band = pixel % ROUGHNESSES.size();
      ++votes[band];
      worst[band] = std::max(worst[band], std::abs((told.weights[pixel] / plain.weights[pixel] / known[pixel]) - 1.));
    }
    const bool holds = std::ranges::max(worst) <= 1e-4;
    Report(holds == fault.empty() && std::ranges::min(votes) >= 1000 && lit >= 4000 && other_torch == 0 && other_light == 0,
           std::format("6 {}a reflection's votes with NVIDIA's material: x her many bounces but for {:.4f} % (a mirror), {:.4f}, {:.4f}, {:.4f} % at worst (roughness 0.3, 0.6, 1); {} to {} votes each, {} pixels without one, {} left out, {} for another torch; {} of {} lit texels of other light", fault.empty() ? "" : "fault " + fault + ": ", 100. * worst[0], 100. * worst[1], 100. * worst[2], 100. * worst[3], std::ranges::min(votes), std::ranges::max(votes), none, near_an_end, other_torch, other_light, lit));
  };
  judge(shipped, "");
  // Low by the request is what the build was before the request had a say (NVIDIA's names compiled in).
  const Told compiled = tell(own_file, true, {"-D", "NEEAT_QUALITY_PRESET=0"});
  Report(compiled.light == shipped.light && compiled.torches == shipped.torches && std::memcmp(compiled.weights.data(), shipped.weights.data(), shipped.weights.size() * 4) == 0, "6 a reflection's light and votes with Torch Lists at Low are those of the build without them, bit by bit");
  judge(tell(planted("votes_without_many_bounces", " * " + many_bounces, ""), true), "votes_without_many_bounces");
  judge(tell(planted("a_mirrors_votes_too", many_bounces, "MaterialShineBounces(alpha, n_dot_v, f0)"), true), "a_mirrors_votes_too");
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 7) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <RTXPT root> <Donut include> <scratch folder>\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[2], argv[3], argv[4], argv[5], argv[6]};
  const std::string parts = (argc > 7) ? argv[7] : "1234567";
  renodx_test::PartNames(parts, {"1", "2", "3", "4", "5", "6", "7"});
  const auto start = std::chrono::steady_clock::now();
  const auto done = [&start](const char* part) { std::printf("-- %s done at %.1f s\n", part, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()); };
  if (Asked(parts, '1')) PartHost(paths);
  gpu::Device gpu(paths.dxc);
  if (parts.find_first_of("234") != std::string::npos) {
    Lists lists(&gpu, paths, WIDTH, HEIGHT);
    ProbeBuffers buffers(&gpu);
    std::map<uint32_t, Probe> probes;
    const std::string bridge = ForwardSlashes(paths.Helper("rt_neeat.hlsli"));
    for (const NeeatPickCounts& picks : NEEAT_PICKS) {
      if (!probes.contains(picks.candidates * 10 + picks.rays)) probes.emplace(picks.candidates * 10 + picks.rays, Probe(&gpu, paths, bridge, picks));
    }
    done("compiling NVIDIA's passes, unmodified, and the picks");
    if (Asked(parts, '2')) {
      PartFirstFrame(&gpu, &lists, &probes.at(51), &buffers);
      PartFirefly(&gpu, &lists, &probes.at(51), &buffers);
      Probe training(&gpu, paths, bridge, {5, 1}, {"-D", "SHARC_UPDATE=1"});
      PartFirefly(&gpu, &lists, &training, &buffers, "", true);
      done("part 2");
    }
    if (Asked(parts, '3')) {
      PartVotes(&gpu, &lists);
      PartPan(&gpu, paths);
      PartInputs(&gpu, paths, paths.Helper("rt_neeat_inputs.hlsl"));
      done("part 3");
    }
    if (Asked(parts, '4')) {
      PartMean(&gpu, paths, &lists, &probes, &buffers);
      done("part 4");
    }
    PartFaults(&gpu, paths, &lists, &buffers, parts);
    done("the faults of 2, 3 and 4");
  }
  if (Asked(parts, '5')) {
    PartFirstSurface(&gpu, paths);
    done("part 5");
  }
  if (Asked(parts, '6')) {
    PartReflectionVotes(&gpu, paths);
    done("part 6");
  }
  if (Asked(parts, '7')) {
    PartSizes(&gpu, paths);
    done("part 7");
  }
  if (failures != 0) {
    std::printf("FAILED: %d\n", failures);
    return 1;
  }
  if (unjudged != 0) {
    std::printf("UNJUDGED: %d rows, no PASS\n", unjudged);
    return 3;
  }
  std::printf("PASS%s\n", (parts == "1234567") ? "" : " (not every part)");
  return 0;
}
