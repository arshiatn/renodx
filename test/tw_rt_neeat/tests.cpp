/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's adaptive light sampling (NEE-AT) in the helper (R-2536 step N1): its own passes (LightsBaker.hlsl, unmodified)
// run in the order and with the constants of rt_neeat_host.hpp, the picks by rt_neeat.hlsli.
// 1. CPU: the frame's steps, the tiles' moves, when it starts over.
// 2. A first frame of 300 torches: the records, the weights (power, the view's boost), each torch's entries in the list of
//    all torches, the list, every tile's list, the votes the picks write.
// 3. The next frame, its list shuffled, torches gone and new: given votes follow their torch, count for it, fill the tiles.
// 4. The mean of many frames against the sum over all torches with their shadows: 29, 1,000 and 9,576 torches, the list
//    shuffled every frame; near the screen and far from it; every pick count of NEEAT_PICKS.
// 5. rt_neeat_first.hlsl over a ray traced scene with a wall: its mean against every listed torch's own ray. LightPoint.
// Faults (each must fail the part named): in the bridge, part 4 or 2; in the host's steps, constants or maps, part 3.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <RTXPT root> <Donut include> <scratch folder>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include <DirectXPackedVector.h>

#include "./gpu.hpp"

#include "../../src/games/twattila/dlaa_helper/rt_neeat_host.hpp"

using namespace twattila::dlaa_helper;

namespace {

int failures = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  return passed;
}

struct Torch {
  LightPlace light;
  std::array<float, 3> colour;
};

constexpr std::array<float, 3> CAMERA = {32.f, 12.f, -10.f};
constexpr float ZOOM_X = 1.f;
constexpr float ZOOM_Y = 1.5f;
constexpr float NEAR_PLANE = 0.1f;

NeeatView ViewOf(uint64_t trace, uint32_t width, uint32_t height, size_t lights) {
  // Looking along +z, a reversed depth without a far plane.
  return {.trace = trace, .width = width, .height = height, .lights = static_cast<uint32_t>(lights), .camera = CAMERA, .view_projection = {{{ZOOM_X, 0.f, 0.f, -ZOOM_X * CAMERA[0]}, {0.f, ZOOM_Y, 0.f, -ZOOM_Y * CAMERA[1]}, {0.f, 0.f, 0.f, NEAR_PLANE}, {0.f, 0.f, 1.f, -CAMERA[2]}}}, .reversed_depth = true};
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

// What a fault changes of a frame: its steps and constants, or the maps left as if no torch had moved.
struct HostFault {
  std::function<void(NeeatFrame*)> frame;
  bool maps_by_index = false;
};

// NVIDIA's passes at one render size, over rt_neeat_host.hpp.
class Lists {
 public:
  Lists(gpu::Device* gpu, const Paths& paths, uint32_t width, uint32_t height) : gpu_(gpu), width_(width), height_(height) {
    for (const NeeatResource& resource : NeeatResources(width, height)) {
      const bool texture = resource.kind == NeeatResource::Kind::TEXTURE;
      made_[resource.name] = texture ? gpu->Texture(resource.width, resource.height, resource.format) : gpu->Buffer(uint64_t{resource.width} * resource.stride);
      views[resource.name] = {made_[resource.name].Get(), resource.format, resource.width, resource.stride};
      slots_[resource.name] = {resource.slot, resource.kind};
    }
    // The floor's depth, no motion.
    const std::vector<float> depth(size_t{width} * height, 10.f);
    gpu->WriteTexture(made_["t_depthBuffer"].Get(), depth.data(), 4);
    const std::vector<uint64_t> motion(size_t{width} * height, 0);
    gpu->WriteTexture(made_["t_motionVectors"].Get(), motion.data(), 8);
    gpu->Execute();
    const std::vector<std::string> flags = {"-Zsb", "-D", "RTXPT_SHADER_DEBUG=0", "-D", "NEEAT_QUALITY_PRESET=0", "-D", "TARGET_D3D12", "-I", paths.donut};
    // Every pass of a frame with votes.
    NeeatState state;
    state.Begin(ViewOf(1, width, height, 1), {});
    state.LateRan();
    const NeeatFrame frame = state.Begin(ViewOf(2, width, height, 1), {});
    for (const auto* steps : {&frame.early, &frame.late}) {
      for (const NeeatStep& step : *steps) {
        if (step.entry == nullptr) continue;
        gpu::Pass& pass = passes_[step.entry];
        pass = gpu->Compile(paths.rtxpt + "\\Rtxpt\\Shaders\\Libraries\\LightsBaker\\LightsBaker.hlsl", step.entry, flags);
        gpu->Bind(&pass, views);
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
      records.push_back(PackTorch(torch.light, torch.colour, false));
    }
    const std::vector<nvidia::PolymorphicLightInfoEx> records_ex(torches.size(), nvidia::PolymorphicLightInfoEx::empty());
    if (state.StartsOver(trace, width_, height_)) last_places_.clear();
    MatchLights(places, last_places_, &maps);
    if (fault.maps_by_index) {
      for (uint32_t light = 0; light < maps.current_to_previous.size(); ++light) maps.current_to_previous[light] = (light < last_places_.size()) ? light : NO_MATCHING_LIGHT;
      for (uint32_t light = 0; light < maps.previous_to_current.size(); ++light) maps.previous_to_current[light] = (light < places.size()) ? light : NO_MATCHING_LIGHT;
    }
    frame = state.Begin(ViewOf(trace, width_, height_, torches.size()), settings);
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

  NeeatState state;
  NeeatFrame frame = {};
  LightMaps maps;
  gpu::Views views;

 private:
  gpu::Device* gpu_;
  uint32_t width_;
  uint32_t height_;
  std::map<std::string, gpu::ComPtr<ID3D12Resource>> made_;
  std::map<std::string, std::pair<uint32_t, NeeatResource::Kind>> slots_;
  std::map<std::string, gpu::Pass> passes_;
  std::vector<LightPlace> last_places_;
};

void PartHost() {
  NeeatState state;
  std::array<uint32_t, 64> seen = {};
  bool jitter_follows = true;
  nvidia::uint2 last = {};
  for (uint64_t trace = 1; trace <= 1024; ++trace) {
    const NeeatFrame frame = state.Begin(ViewOf(trace, 200, 100, 10), {});
    state.LateRan();
    const nvidia::uint2 jitter = frame.control.LocalSamplingTileJitter;
    jitter_follows = jitter_follows && jitter.x < 8 && jitter.y < 8 && frame.control.LocalSamplingTileJitterPrev.x == last.x && frame.control.LocalSamplingTileJitterPrev.y == last.y;
    if (jitter.x < 8 && jitter.y < 8) ++seen[jitter.y * 8 + jitter.x];
    last = jitter;
  }
  const auto [fewest, most] = std::ranges::minmax_element(seen);
  Report(jitter_follows && *fewest >= 12 && *most <= 20, std::format("1 the tiles' 64 moves over 1,024 traces: {} to {} times each (even: 16), each trace naming the last's", *fewest, *most));

  const auto names = [](const std::vector<NeeatStep>& steps) {
    std::string list;
    for (const NeeatStep& step : steps) list += std::format("{}{} {}x{}; ", step.barrier ? "| " : "", (step.entry == nullptr) ? "upload" : step.entry, step.groups[0], step.groups[1]);
    return list;
  };
  // Worked out by hand from LightsBaker.cpp for 200 x 100 pixels and 300 torches.
  const std::string first_early =
      "ResetLightProxyCounters 3x1; ResetPastToCurrentHistory 3x1; | upload 0x0; | ComputeWeights 1x1; | ComputeProxyCounts 3x1; | ComputeProxyBaselineOffsets 1x1; "
      "| CreateProxyJobs 3x1; | ExecuteProxyJobs 771x1; ";
  const std::string next_early =
      "ProcessFeedbackHistoryPreFilterA 15x8; ResetLightProxyCounters 3x1; ResetPastToCurrentHistory 3x1; | upload 0x0; | ProcessFeedbackHistoryPreFilterB 15x8; | ComputeWeights 1x1; "
      "| ProcessFeedbackHistoryP0 25x13; | ComputeProxyCounts 3x1; | ComputeProxyBaselineOffsets 1x1; | CreateProxyJobs 3x1; | ExecuteProxyJobs 771x1; ";
  const std::string late = "| ProcessFeedbackHistoryP1a 13x7; | ProcessFeedbackHistoryP1b 25x13; | ProcessFeedbackHistoryP2 4x2; ClearFeedbackHistory 25x13; | ProcessFeedbackHistoryP3 26x14; ";
  NeeatState fresh;
  const auto begin = [&fresh](uint64_t trace, uint32_t width, uint32_t lights) { return fresh.Begin(ViewOf(trace, width, 100, lights), {}); };
  const NeeatFrame one = begin(1, 200, 300);
  fresh.LateRan();
  const NeeatFrame two = begin(2, 200, 300);
  fresh.LateRan();
  Report(names(one.early) == first_early && names(one.late) == late && names(two.early) == next_early && names(two.late) == late, "1 the steps of a first and of a second trace");
  if (names(two.early) != next_early || names(one.early) != first_early) std::printf("  %s\n  %s\n", names(one.early).c_str(), names(two.early).c_str());
  const auto starts_over = [](const NeeatFrame& frame) {
    return frame.control.LastFrameTemporalFeedbackAvailable == 0 && frame.control.HistoricTotalLightCount == 0 && frame.control.BakerConstants.UpdateCounter == 1 && frame.control.GlobalFeedbackUseWeight == 0.f;
  };
  const NeeatFrame three = begin(3, 200, 300);
  fresh.LateRan();
  const bool goes_on = !starts_over(two) && !starts_over(three) && two.control.LastFrameLocalSamplesAvailable == 0 && three.control.LastFrameLocalSamplesAvailable == 1 && three.control.TotalMaxFeedbackCount == 200 * 104;
  const bool gap = fresh.StartsOver(5, 200, 100) && starts_over(begin(5, 200, 300));  // trace 4 is missing, and this one's late part
  const bool no_late = fresh.StartsOver(6, 200, 100) && starts_over(begin(6, 200, 300));
  fresh.LateRan();
  const bool kept = !fresh.StartsOver(7, 200, 100) && !starts_over(begin(7, 200, 300));
  fresh.LateRan();
  const bool size = fresh.StartsOver(8, 300, 100) && starts_over(begin(8, 300, 300));
  fresh.LateRan();
  const NeeatFrame none = begin(9, 300, 0);
  const NeeatFrame zero = {};
  const bool empty = none.early.empty() && none.late.empty() && std::memcmp(&none.control, &zero.control, sizeof(zero.control)) == 0 && starts_over(begin(10, 300, 300));
  Report(goes_on && gap && no_late && kept && size && empty, std::format("1 goes on {}, starts over after: a gap {}, no late part {} (else not {}), another size {}, no torches {}", goes_on, gap, no_late, kept, size, empty));
  const nvidia::PolymorphicLightInfo black = PackTorch({.place = {NAN, 0.f, 0.f}, .reach = 5.f}, {1.f, 1.f, 1.f}, false);
  const nvidia::PolymorphicLightInfo endless = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = INFINITY}, {1.f, 1.f, 1.f}, false);
  const nvidia::PolymorphicLightInfo smooth = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = 5.f}, {1.f, 0.25f, 0.f}, false);
  const nvidia::PolymorphicLightInfo linear = PackTorch({.place = {0.f, 0.f, 0.f}, .reach = 5.f}, {1.f, 0.25f, 0.f}, true);
  // Linear holds 2.5 times the smooth torch's light: 65,534 / 48 x log2(2.5) steps more.
  Report(black.LogRadiance == 0 && std::isfinite(black.Center.x) && endless.LogRadiance == 0 && (smooth.ColorTypeAndFlags >> 24) == 4 && std::abs(int(linear.LogRadiance - smooth.LogRadiance) - 1805) <= 1
             && (smooth.ColorTypeAndFlags & 0xFFFFFF) == 0x0040FF,
         "1 records: a NaN place and an endless reach are black, the kind, the colour, smooth against linear");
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
  Probe(gpu::Device* gpu, const Paths& paths, const std::string& bridge, bool votes = true) {
    std::vector<std::string> flags = {"-D", "TARGET_D3D12", "-I", paths.rtxdi, "-I", paths.rtxpt + "\\Rtxpt\\Shaders", "-D", "NEEAT_BRIDGE=\"" + bridge + "\""};
    if (!votes) flags.insert(flags.end(), {"-D", "RTXPT_SKIP_NEEAT_FEEDBACK=1"});
    const std::string file = paths.repository + "\\test\\tw_rt_neeat\\probe.hlsl";
    pick = gpu->Compile(file, "Pick", flags);
    truth = gpu->Compile(file, "Truth", flags);
  }
  gpu::Pass pick;
  gpu::Pass truth;
};

struct ProbeBuffers {
  explicit ProbeBuffers(gpu::Device* gpu)
      : lights(gpu->Buffer(16 * 32768)), colours(gpu->Buffer(16 * 32768)), blocks(gpu->Buffer(4 * PIXELS * BLOCKS)), squares(gpu->Buffer(4 * PIXELS)), last(gpu->Buffer(16 * PIXELS)) {}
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
    return {{"probe_lights", {lights.Get(), DXGI_FORMAT_UNKNOWN, 32768, 16}}, {"probe_colours", {colours.Get(), DXGI_FORMAT_UNKNOWN, 32768, 16}}, {"probe_blocks", {blocks.Get(), DXGI_FORMAT_UNKNOWN, PIXELS * BLOCKS, 4}}, {"probe_squares", {squares.Get(), DXGI_FORMAT_UNKNOWN, PIXELS, 4}}, {"probe_last", {last.Get(), DXGI_FORMAT_UNKNOWN, PIXELS, 16}}};
  }
  gpu::ComPtr<ID3D12Resource> lights, colours, blocks, squares, last;
};

void SetProbe(gpu::Pass* pass, uint32_t count, uint32_t frame, uint32_t block, bool near_screen, NeeatPickCounts picks) {
  gpu::Device::Set(pass, "Probe", "probe_width", WIDTH);
  gpu::Device::Set(pass, "Probe", "probe_height", HEIGHT);
  gpu::Device::Set(pass, "Probe", "probe_count", count);
  gpu::Device::Set(pass, "Probe", "probe_frame", frame);
  gpu::Device::Set(pass, "Probe", "probe_block", block);
  gpu::Device::Set(pass, "Probe", "probe_near", uint32_t{near_screen ? 1u : 0u});
  gpu::Device::Set(pass, "NeeatPicks", "neeat_candidates", picks.candidates);
  gpu::Device::Set(pass, "NeeatPicks", "neeat_rays", picks.rays);
}

struct TileCheck {
  uint32_t unsorted = 0;
  uint32_t bad_count = 0;
  uint32_t bad_light = 0;
};
TileCheck CheckTiles(const std::vector<uint32_t>& tiles, uint32_t lights) {
  TileCheck check;
  for (size_t tile = 0; tile + 128 <= tiles.size(); tile += 128) {
    std::map<uint32_t, uint32_t> entries;
    for (size_t entry = 0; entry < 128; ++entry) {
      if (entry > 0 && tiles[tile + entry] < tiles[tile + entry - 1]) ++check.unsorted;
      if ((tiles[tile + entry] >> 9) >= lights) ++check.bad_light;
      ++entries[tiles[tile + entry] >> 9];
    }
    for (size_t entry = 0; entry < 128; ++entry) {
      if ((tiles[tile + entry] & 0x1FF) + 1 != entries[tiles[tile + entry] >> 9]) ++check.bad_count;
    }
  }
  return check;
}
uint32_t TileWords() { return (WIDTH / 8 + 1) * (HEIGHT / 8 + 1) * 128; }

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
    Report(worst_colour <= 0.5 / 255. + 1e-3, std::format("2 the records' colours: at most {:.2e} of the brightest channel off (8 bits a channel: 2.0e-03)", worst_colour));
    Report(worst_weight <= 2e-5 && inside > 10 && outside > 10, std::format("2 the weights (power ^ 0.8 x the view's boost): at most {:.1e} off; {} torches in view, {} far out", worst_weight, inside, outside));
    wrong = CheckList(gpu, lists, count, {}, 0);
    Report(wrong.empty(), "2 the list of all torches: every torch's entries" + (wrong.empty() ? "" : ": " + wrong));
    const TileCheck tiles = CheckTiles(gpu->Read<uint32_t>(lists->Get("u_localSamplingBuffer"), TileWords()), count);
    Report(tiles.unsorted == 0 && tiles.bad_count == 0 && tiles.bad_light == 0, std::format("2 the {} tiles' lists: {} entries out of order, {} counts wrong, {} no torch", TileWords() / 128, tiles.unsorted, tiles.bad_count, tiles.bad_light));
  }

  // A frame of picks with one ray: the vote each leaves (the reservoir was empty but for the start's tiny weight).
  const std::vector<float> before = gpu->ReadTexture<float>(lists->Get("u_feedbackTotalWeight"));
  buffers->Load(gpu, town);
  buffers->Clear(gpu);
  gpu->Execute();
  gpu::Views views = lists->BridgeViews();
  views.merge(buffers->Views());
  gpu->Bind(&probe->pick, views);
  SetProbe(&probe->pick, count, 3, 0, true, {5, 1});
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
    Report(votes_good, std::format("2 the picks' votes: {} pixels, {} for another torch or without a hit, their weights at most {:.1e} off", voted, wrong_votes, worst_vote));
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
  const std::vector<uint32_t> tiles = gpu->Read<uint32_t>(lists->Get("u_localSamplingBuffer"), TileWords());
  const size_t others = std::ranges::count_if(tiles, [&](uint32_t entry) { return entry != ((lit_next << 9) | 127); });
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
  const TileCheck far_tiles = CheckTiles(gpu->Read<uint32_t>(lists->Get("u_localSamplingBuffer"), TileWords()), count);
  if (far_tiles.unsorted + far_tiles.bad_count + far_tiles.bad_light != 0) note("the tiles' lists after votes far from the screen");
  if (fault.empty()) {
    Report(wrong.empty(), "3 votes follow their torch through a shuffled list, count for it, fill the tiles; a new torch is boosted" + (wrong.empty() ? "" : ": " + wrong));
  } else {
    Report(!wrong.empty(), std::format("3 fault {}: {}", fault, wrong.empty() ? "NOT CAUGHT" : "caught: " + wrong));
  }
}

struct Mean {
  double ratio;  // the picks' mean light over the truth's
  double error;  // three standard errors of it
  double noise;  // a pixel's variance over the frames, over the truth's mean squared
  bool Off() const { return std::abs(ratio - 1.) > error; }
};
// Part 4: `traces` traces, the list in another order in each, PICKS_A_TRACE picks a pixel over each trace's lists.
constexpr uint32_t PICKS_A_TRACE = 16;
Mean Converge(gpu::Device* gpu, Lists* lists, Probe* probe, ProbeBuffers* buffers, std::vector<Torch> town, bool near_screen, NeeatPickCounts picks, uint32_t traces, bool maps_by_index = false) {
  const uint32_t frames = traces * PICKS_A_TRACE;
  std::mt19937 random(4);
  gpu::Views views = lists->BridgeViews();
  views.merge(buffers->Views());
  gpu->Bind(&probe->pick, views);
  gpu->Bind(&probe->truth, views);
  const uint32_t count = static_cast<uint32_t>(town.size());
  buffers->Load(gpu, town);
  gpu->Execute();
  SetProbe(&probe->truth, count, 0, 0, near_screen, picks);
  gpu->Dispatch(&probe->truth, WIDTH / 8, HEIGHT / 8, 1);
  gpu->Execute();
  double truth = 0.;
  for (const float light : gpu->Read<float>(buffers->blocks.Get(), PIXELS)) truth += light;
  buffers->Clear(gpu);
  gpu->Execute();
  lists->state.Forget();
  for (uint32_t trace = 0; trace < traces; ++trace) {
    std::shuffle(town.begin(), town.end(), random);
    lists->Trace(trace + 1, town, {}, {.maps_by_index = maps_by_index});
    buffers->Load(gpu, town);
    gpu->Execute();
    for (uint32_t pick = 0; pick < PICKS_A_TRACE; ++pick) {
      SetProbe(&probe->pick, count, trace * PICKS_A_TRACE + pick, trace * BLOCKS / traces, near_screen, picks);
      gpu->Dispatch(&probe->pick, WIDTH / 8, HEIGHT / 8, 1, pick != 0);
    }
    gpu->Execute();
  }
  const std::vector<float> blocks = gpu->Read<float>(buffers->blocks.Get(), size_t{PIXELS} * BLOCKS);
  const std::vector<float> squares = gpu->Read<float>(buffers->squares.Get(), PIXELS);
  std::array<double, BLOCKS> ratios = {};
  double noise = 0.;
  for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
    double mean = 0.;
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      ratios[block] += blocks[size_t{block} * PIXELS + pixel] / (truth * frames / BLOCKS);
      mean += blocks[size_t{block} * PIXELS + pixel] / frames;
    }
    noise += (squares[pixel] / frames - mean * mean) / PIXELS;
  }
  double ratio = 0.;
  for (const double block : ratios) ratio += block / BLOCKS;
  double variance = 0.;
  for (const double block : ratios) variance += (block - ratio) * (block - ratio) / (BLOCKS - 1);
  return {.ratio = ratio, .error = 3. * std::sqrt(variance / BLOCKS), .noise = noise / std::pow(truth / PIXELS, 2.)};
}

void PartMean(gpu::Device* gpu, Lists* lists, Probe* probe, ProbeBuffers* buffers) {
  std::mt19937 random(5);
  struct Row {
    uint32_t count;
    float side;
    bool near_screen;
    NeeatPickCounts picks;
    uint32_t traces;
  };
  const std::vector<Row> rows = {{29, 80.f, true, {5, 1}, 256}, {29, 80.f, true, {3, 1}, 256}, {29, 80.f, true, {3, 2}, 256}, {29, 80.f, false, {5, 1}, 256}, {1000, 450.f, true, {5, 1}, 2048}, {1000, 450.f, false, {5, 1}, 2048}, {9576, 1400.f, true, {5, 1}, 2048}, {9576, 1400.f, true, {3, 2}, 6144}};
  for (const Row& row : rows) {
    random.seed(row.count);
    const Mean mean = Converge(gpu, lists, probe, buffers, Town(row.count, row.side, &random), row.near_screen, row.picks, row.traces);
    const std::string what = std::format("4 {} torches, {} the screen, {} looked at, {} ray(s): mean {:.4f} of the truth, 3 standard errors {:.4f}, noise {:.2f}", row.count, row.near_screen ? "near" : "far from",
                                         row.picks.candidates, row.picks.rays, mean.ratio, mean.error, mean.noise);
    if (mean.error > 0.005 && !mean.Off()) {
      std::printf("UNJUDGED %s (over 0.5 %%)\n", what.c_str());
    } else {
      Report(!mean.Off(), what);
    }
  }
}

void PartFaults(gpu::Device* gpu, const Paths& paths, Lists* lists, Probe* good, ProbeBuffers* buffers) {
  std::ifstream file(paths.Helper("rt_neeat.hlsli"), std::ios::binary);
  std::string bridge((std::istreambuf_iterator<char>(file)), {});
  std::erase(bridge, '\r');
  const auto faulty = [&](const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) {
    std::string text = bridge;
    for (const auto& [from, to] : changes) {
      const size_t at = text.find(from);
      if (at == std::string::npos) gpu::Fail(std::format("fault {}: its text is not in the bridge", name));
      for (size_t each = at; each != std::string::npos; each = text.find(from, each + to.size())) text.replace(each, from.size(), to);
    }
    const std::string path = paths.scratch + "\\rt_neeat_" + name + ".hlsli";
    std::ofstream(path, std::ios::binary) << text;
    std::string escaped;
    for (const char letter : path) escaped += (letter == '\\') ? '/' : letter;
    return Probe(gpu, paths, escaped);
  };
  std::mt19937 random(1000);
  const std::vector<Torch> town = Town(1000, 450.f, &random);
  const uint32_t traces = 256;
  const std::string light_line = "const float3 light = pick.arriving * (balance / (own_count * own_chance * pick.share * (float)rays));";
  const std::string count_line = "light_sampler.IsScreenSpaceCoherent ? NEEAT::ComputeCandidateSampleLocalCount(NEEAT_TILE_SHARE, candidates) : 0u;";
  const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> faults = {
      {"chance_halved", {{"light_sample.SelectionPdf = pick.chance;", "light_sample.SelectionPdf = 0.5f * pick.chance;"}}},
      {"tile_list_only", {{count_line, "candidates;"}}},
      {"wrong_tile", {{"  LightSample light_sample = LightSample::make();", "  light_sampler.LocalSamplingTilePos ^= 128u * 5u;\n  LightSample light_sample = LightSample::make();"}}},
      {"lists_not_weighed", {{"pick.share * (float)rays", "pick.share * balance * (float)rays"}}},
      {"counts_swapped", {{"other_chance, own_count, other_count);", "other_chance, other_count, own_count);"}}},
      {"share_left_out", {{"own_chance * pick.share * ", "own_chance * "}}},
      {"rays_added_up", {{" * (float)rays)", ")"}}},
  };
  for (const auto& [name, changes] : faults) {
    Probe probe = faulty(name, changes);
    const Mean mean = Converge(gpu, lists, &probe, buffers, town, true, {3, 2}, traces);
    Report(mean.Off(), std::format("4 fault {}: mean {:.4f}, 3 standard errors {:.4f}", name, mean.ratio, mean.error));
  }
  const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> vote_faults = {
      {"vote_own_chance", {{"pick.from_tile ? other_chance : own_chance, ", "own_chance, "}}},
      {"vote_without_throughput", {{"NeeatNvidiaLuminance(light) * throughput", "NeeatNvidiaLuminance(light)"}}},
      {"vote_of_the_other_pixel", {{"neeat_sky_lights, neeat_vote_weight, neeat_vote_light, pixel, near_screen);", "neeat_sky_lights, neeat_vote_weight, neeat_vote_light, pixel ^ uint2(1u, 0u), near_screen);"}}},
  };
  for (const auto& [name, changes] : vote_faults) {
    Probe probe = faulty(name, changes);
    PartFirstFrame(gpu, lists, &probe, buffers, name);
  }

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

  // Two arms that must stay right on average and be noisier: the votes given to whatever torch has the old number now, and
  // no votes at all (the lists by power alone).
  const Mean voted = Converge(gpu, lists, good, buffers, town, true, {5, 1}, traces);
  const Mean by_index = Converge(gpu, lists, good, buffers, town, true, {5, 1}, traces, true);
  Probe silent(gpu, paths, paths.Helper("rt_neeat.hlsli"), false);
  const Mean by_power = Converge(gpu, lists, &silent, buffers, town, true, {5, 1}, traces);
  Report(!by_index.Off() && by_index.noise > 2. * voted.noise, std::format("4 maps by index: mean {:.4f} +- {:.4f} (right), noise {:.2f} against {:.2f}", by_index.ratio, by_index.error, by_index.noise, voted.noise));
  Report(!by_power.Off() && by_power.noise > 2. * voted.noise, std::format("4 no votes: mean {:.4f} +- {:.4f} (right), noise {:.2f} against {:.2f}", by_power.ratio, by_power.error, by_power.noise, voted.noise));
}

// Part 5: rt_neeat_first.hlsl over a floor and a wall, 40 torches, each 8 x 8 tile listing 1 to 32 of them.
void PartFirstSurface(gpu::Device* gpu, const Paths& paths) {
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
  std::array<std::array<float, 4>, 128> lights = {};
  std::array<std::array<float, 4>, 128> colours = {};
  for (uint32_t light = 0; light < 40; ++light) {
    const auto number = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    torches.push_back({.light = {.place = {number(-2.f, 15.f), number(1.5f, 4.f), number(-2.f, 12.f)}, .reach = number(4.f, 12.f)}, .colour = {number(100.f, 400.f), number(50.f, 200.f), number(10.f, 80.f)}});
    lights[light] = {torches[light].light.place[0], torches[light].light.place[1], torches[light].light.place[2], torches[light].light.reach};
    colours[light] = {torches[light].colour[0], torches[light].colour[1], torches[light].colour[2], 1.f};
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
  Lists lists(gpu, paths, W, H);
  views.merge(lists.BridgeViews());
  const gpu::ComPtr<ID3D12Resource> points = gpu->Buffer(64 * 64 * 16);
  views["light_points"] = {points.Get(), DXGI_FORMAT_UNKNOWN, 64 * 64, 16};
  const std::vector<std::string> flags = {"-D", "PATH_DI", "-D", "PATH_REGIR", "-D", "TARGET_D3D12", "-I", paths.rtxdi, "-I", paths.rtxpt + "\\Rtxpt\\Shaders"};
  const std::string truth_file = paths.repository + "\\test\\tw_rt_neeat\\first_truth.hlsl";
  gpu::Pass first = gpu->Compile(paths.Helper("rt_neeat_first.hlsl"), "main", flags);
  gpu::Pass truth = gpu->Compile(truth_file, "Truth", flags);
  gpu::Pass point_pass = gpu->Compile(truth_file, "Points", flags);
  for (gpu::Pass* pass : {&first, &truth, &point_pass}) {
    gpu->Bind(pass, views, scene);
    gpu::Device::Set(pass, "Settings", "width", W);
    gpu::Device::Set(pass, "Settings", "height", H);
    gpu::Device::Set(pass, "Lights", "lights", lights);
    gpu::Device::Set(pass, "Lights", "light_colours", colours);
    gpu::Device::Set(pass, "Lights", "light_count", 40u);
  }
  const auto luminances = [&]() {
    std::vector<double> values;
    for (const uint64_t texel : gpu->ReadTexture<uint64_t>(views["di_light[0]"].resource)) {
      std::array<double, 3> colour;
      for (uint32_t channel = 0; channel < 3; ++channel) colour[channel] = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(texel >> (channel * 16)));
      values.push_back(Luminance(colour));
    }
    return values;
  };
  gpu->Dispatch(&truth, W / 8, H / 8, 1);
  gpu->Execute();
  const std::vector<double> wanted = luminances();
  for (const NeeatPickCounts picks : {NeeatPickCounts{5, 1}, NeeatPickCounts{3, 2}}) {
    gpu::Device::Set(&first, "NeeatPicks", "neeat_candidates", picks.candidates);
    gpu::Device::Set(&first, "NeeatPicks", "neeat_rays", picks.rays);
    constexpr uint32_t FRAMES = 512;
    std::array<double, BLOCKS> blocks = {};
    std::vector<double> sums(W * H, 0.);
    double all = 0.;
    for (const double light : wanted) all += light;
    lists.state.Forget();
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      lists.Trace(frame + 1, torches, {});
      gpu::Device::Set(&first, "Settings", "frame", frame);
      gpu->Dispatch(&first, W / 8, H / 8, 1);
      gpu->Execute();
      const std::vector<double> light = luminances();
      for (uint32_t pixel = 0; pixel < W * H; ++pixel) {
        blocks[frame * BLOCKS / FRAMES] += light[pixel] / (all * FRAMES / BLOCKS);
        sums[pixel] += light[pixel] / FRAMES;
      }
    }
    double ratio = 0.;
    for (const double block : blocks) ratio += block / BLOCKS;
    double variance = 0.;
    for (const double block : blocks) variance += (block - ratio) * (block - ratio) / (BLOCKS - 1);
    const double error = 3. * std::sqrt(variance / BLOCKS);
    uint32_t dark_lit = 0;
    for (uint32_t pixel = 0; pixel < W * H; ++pixel) dark_lit += (wanted[pixel] == 0. && sums[pixel] != 0.) ? 1 : 0;
    Report(std::abs(ratio - 1.) <= error && error <= 0.005 && dark_lit == 0,
           std::format("5 the first surface, {} looked at, {} ray(s): mean {:.4f} of every listed torch's own ray, 3 standard errors {:.4f}; {} dark pixels lit", picks.candidates, picks.rays, ratio, error, dark_lit));
  }

  // A torch of 25 cm 3 m away: each point on its sphere, on this side, the mean direction (1 + cos of its edge) / 2 along the axis.
  lights[0] = {1.f + 2.f, 1.f, 2.f + 2.f, 5.f};
  gpu::Device::Set(&point_pass, "Lights", "lights", lights);
  const auto aim = [&](float radius) {
    gpu::Device::Set(&point_pass, "Settings", "light_size", radius);
    gpu->Dispatch(&point_pass, 8, 8, 1);
    gpu->Execute();
    return gpu->Read<std::array<float, 4>>(points.Get(), 64 * 64);
  };
  double worst = 0.;
  double along = 0.;
  std::array<double, 3> mean = {};
  for (const std::array<float, 4>& point : aim(0.25f)) {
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
    for (const std::array<float, 4>& point : aim(radius)) centers = centers && point[0] == 3.f && point[1] == 1.f && point[2] == 4.f;
  }
  Report(worst <= 1e-5 && std::abs(along - even) < 1e-6 && aside < 1e-6 && centers, std::format("5 LightPoint: at most {:.1e} m off the sphere's near side, mean direction {:.6f} along (even over the cone: {:.6f}), {:.1e} aside; size 0 and from inside: the centre {}", worst, along, even, aside, centers));
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 7) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <RTXPT root> <Donut include> <scratch folder>\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[2], argv[3], argv[4], argv[5], argv[6]};
  PartHost();
  gpu::Device gpu(paths.dxc);
  Lists lists(&gpu, paths, WIDTH, HEIGHT);
  std::printf("compiled: NVIDIA's passes, unmodified\n");
  std::string bridge = paths.Helper("rt_neeat.hlsli");
  std::ranges::replace(bridge, '\\', '/');
  Probe probe(&gpu, paths, bridge);
  ProbeBuffers buffers(&gpu);
  PartFirstFrame(&gpu, &lists, &probe, &buffers);
  PartVotes(&gpu, &lists);
  PartMean(&gpu, &lists, &probe, &buffers);
  PartFaults(&gpu, paths, &lists, &probe, &buffers);
  PartFirstSurface(&gpu, paths);
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
