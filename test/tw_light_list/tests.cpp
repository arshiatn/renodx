// D-16 (d_d16_1205.md 6.1, D16-0's gate W0): the host build of the local lights' CPU path, a transcription of
// src/games/twattila rt_scene.hpp OnPointLightDraw's read block (the full read, read(false): every record), its NaN
// fallback and key sort + unique, rt_core.hpp AddLocalLights and Trace's pick block (score, partial_sort, b9), built with
// the add-on's compiler and flags (run.ps1), x64 and x86. README.md names the dump lines it reads.
//   light_list.exe --w0 <scene>=<run folder> [...]   W0 over rt.lights pass dumps (one folder of frame_* a run), the
//                                                     counts, M14; exit 0 when W0 passes and M14 is killed.
//   light_list.exe --self-test <folder>              synthetic runs of 3 scenes written as pass_dump frames, W0 over them
//                                                     (0 differences), the harness's own mutant (a flipped byte: caught)
//                                                     and M14 (killed).
#include <windows.h>
#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "src/games/twattila/dlaa_bridge.h"

namespace bridge = twattila::dlaa_bridge;
using Json = nlohmann::json;

namespace {

constexpr size_t MAX_LOCAL_LIGHTS = 8192;  // rt_core.hpp's
constexpr size_t LIGHT_BYTES = 34;         // LocalLight's meaningful bytes (2 padding after falloff)
constexpr uint32_t SHADOWS_ONLY = 1u;      // the copies table's flags word (rt_scene.hpp's dump)
constexpr uint32_t STREAMED = 2u;
constexpr size_t B9_ROWS = (bridge::RT_ALL_LIGHTS * 2) + 1;

// rt_core.hpp's LocalLight, the same layout (the dumps' rt.lights.read records).
struct LocalLight {
  std::array<float, 4> light = {};
  std::array<float, 4> colour = {};
  bool shadows_only = false;
  uint8_t falloff = bridge::RT_LIGHT_SMOOTH;
};
static_assert(sizeof(LocalLight) == 36 && offsetof(LocalLight, shadows_only) == 32 && offsetof(LocalLight, falloff) == 33);

// One row of the dump's rt.lights.copies (rt_scene.hpp's PointLightCopy).
struct Copy {
  uint32_t offset = 0;
  uint32_t count = 0;
  uint32_t stride = 0;
  uint32_t slot = 0;
  uint32_t colour = 0;
  uint32_t position = 0;
  uint32_t flags = 0;  // SHADOWS_ONLY | STREAMED
  uint32_t falloff = 0;
};
static_assert(sizeof(Copy) == 32);

struct LightKey {
  std::array<uint32_t, 4> key;
  uint32_t index;
};

uint32_t Ordered(float value) {
  const auto bits = std::bit_cast<uint32_t>(value);
  if ((bits & 0x7FFFFFFFu) == 0u) return 0x80000000u;
  return ((bits & 0x80000000u) != 0u) ? ~bits : (bits | 0x80000000u);
}

LightKey KeyOf(const LocalLight& light, uint32_t index) {
  return {.key = {Ordered(light.light[0]), Ordered(light.light[1]), Ordered(light.light[2]), Ordered(light.light[3])}, .index = index};
}

bool SameBytes(const LocalLight& a, const LocalLight& b) { return std::memcmp(&a, &b, LIGHT_BYTES) == 0; }

bool SameLights(std::span<const LocalLight> a, std::span<const LocalLight> b) {
  return a.size() == b.size() && std::ranges::equal(a, b, SameBytes);
}

// The MXCSR a call ran with (the dump's), set around the host's float work.
class Mxcsr {
 public:
  explicit Mxcsr(uint32_t value) : kept_(_mm_getcsr()) { _mm_setcsr(value & ~0x3Fu); }
  ~Mxcsr() { _mm_setcsr(kept_); }
  Mxcsr(const Mxcsr&) = delete;
  Mxcsr& operator=(const Mxcsr&) = delete;

 private:
  uint32_t kept_;
};

// The full read (read(false)) in read order. False: a copy reaches past the records.
bool ReadRecords(std::span<const uint8_t> records, std::span<const Copy> copies, float scale, std::vector<LocalLight>* lights) {
  lights->clear();
  for (const Copy& copy : copies) {
    if (uint64_t{copy.offset} + (uint64_t{copy.count} * copy.stride) > records.size()) return false;
    const uint8_t* first = records.data() + copy.offset;
    for (uint32_t index = 0; index < copy.count; ++index) {
      const uint8_t* instance = first + (size_t{index} * copy.stride);
      LocalLight light = {.shadows_only = (copy.flags & SHADOWS_ONLY) != 0, .falloff = static_cast<uint8_t>(copy.falloff)};
      std::memcpy(light.light.data(), instance + copy.position, sizeof(light.light));
      if ((copy.flags & STREAMED) != 0 && !(light.light[3] > 0.f)) continue;
      std::memcpy(light.colour.data(), instance + copy.colour, sizeof(light.colour));
      for (size_t channel = 0; channel < 3; ++channel) light.colour[channel] *= scale;
      lights->push_back(light);
    }
  }
  return true;
}

// The read block's order: NaN frames the float sort and unique of the lights, else the key sort and unique.
std::vector<LocalLight> SortRead(std::vector<LocalLight> lights) {
  if (std::ranges::any_of(lights, [](const LocalLight& light) { return std::ranges::any_of(light.light, [](float value) { return std::isnan(value); }); })) {
    std::ranges::sort(lights, {}, &LocalLight::light);
    const auto repeated = std::ranges::unique(lights, {}, &LocalLight::light);
    lights.erase(repeated.begin(), repeated.end());
    return lights;
  }
  const auto same_place = [](const LightKey& a, const LightKey& b) { return a.key == b.key; };
  std::vector<LightKey> sorted_keys;
  for (const LocalLight& light : lights) sorted_keys.push_back(KeyOf(light, static_cast<uint32_t>(sorted_keys.size())));
  std::ranges::sort(sorted_keys, [](const LightKey& a, const LightKey& b) {
    for (size_t coordinate = 0; coordinate < a.key.size(); ++coordinate) {
      if (a.key[coordinate] != b.key[coordinate]) return a.key[coordinate] < b.key[coordinate];
    }
    return false;
  });
  const auto repeated = std::ranges::unique(sorted_keys, same_place);
  sorted_keys.erase(repeated.begin(), repeated.end());
  std::vector<LocalLight> sorted;
  for (const LightKey& key : sorted_keys) sorted.push_back(lights[key.index]);
  return sorted;
}

// AddLocalLights into an empty lights_drawn.
std::vector<LocalLight> AddLights(std::span<const LocalLight> lights, bool local_lights) {
  std::vector<LocalLight> drawn;
  if (!local_lights) return drawn;
  for (const LocalLight& light : lights) {
    if (drawn.size() >= MAX_LOCAL_LIGHTS) break;
    if (light.light[3] > 0.f) drawn.push_back(light);
  }
  return drawn;
}

struct PickInputs {
  uint32_t mxcsr = 0x1F80;
  std::array<float, 3> camera = {};
  bool local_lights = true;
  float range = 0.f;
  uint32_t light_count = bridge::RT_ALL_LIGHTS;
  float glow = 1.f;
  bool in_bounce = false;
  bool ratio = false;
  uint32_t tile_row = 0;
  bool squared_falloff = false;
};

struct PickOutputs {
  bool picked = false;  // the block ran (b9 written)
  size_t count = 0;
  std::vector<std::array<float, 4>> lights;
  std::vector<std::array<float, 4>> colours;
  std::vector<uint8_t> kinds;
  std::array<std::array<float, 4>, B9_ROWS> b9 = {};
};

struct LightRank {
  float score = 0.f;
  uint32_t index = 0;
};

// Trace's pick block on `candidates` (runtime.lights_last: filtered in place), then its reorder when not traced.
PickOutputs Pick(const PickInputs& inputs, bool traced, std::vector<LocalLight>* candidates) {
  const Mxcsr mxcsr(inputs.mxcsr);
  PickOutputs outputs;
  std::vector<LightRank> ranks;
  if (inputs.local_lights && !candidates->empty()) {
    outputs.picked = true;
    const auto distance_squared = [&](const LocalLight& light) {
      const float x = light.light[0] - inputs.camera[0];
      const float y = light.light[1] - inputs.camera[1];
      const float z = light.light[2] - inputs.camera[2];
      return (x * x) + (y * y) + (z * z);
    };
    if (const float range = inputs.range; range > 0.f) {
      std::erase_if(*candidates, [&](const LocalLight& light) { return distance_squared(light) > range * range; });
    }
    if (inputs.in_bounce) std::erase_if(*candidates, [](const LocalLight& light) { return light.shadows_only; });
    const size_t count = std::min<size_t>({candidates->size(), inputs.light_count, inputs.ratio ? bridge::RT_MAX_LIGHTS : bridge::RT_ALL_LIGHTS});
    ranks.resize(candidates->size());
    for (uint32_t index = 0; index < ranks.size(); ++index) {
      const LocalLight& light = (*candidates)[index];
      ranks[index] = {.score = std::max({light.colour[0], light.colour[1], light.colour[2]}) * light.light[3]
                               * light.light[3] / std::max(distance_squared(light), 1.f),
                      .index = index};
    }
    std::partial_sort(ranks.begin(), ranks.begin() + static_cast<ptrdiff_t>(count), ranks.end(),
                      [](const LightRank& a, const LightRank& b) { return a.score > b.score; });
    for (size_t index = 0; index < count; ++index) {
      const LocalLight& light = (*candidates)[ranks[index].index];
      const std::array<float, 4> colour = (light.shadows_only ? std::array<float, 4>{} : light.colour);
      const uint8_t kind = (inputs.squared_falloff ? bridge::RT_LIGHT_SMOOTH : light.falloff);
      outputs.lights.push_back(light.light);
      outputs.colours.push_back(colour);
      outputs.kinds.push_back(kind);
      outputs.b9[index] = light.light;
      outputs.b9[bridge::RT_ALL_LIGHTS + 1 + index] = {colour[0], colour[1], colour[2], static_cast<float>(kind)};
    }
    outputs.b9[bridge::RT_ALL_LIGHTS] = {std::bit_cast<float>(static_cast<uint32_t>(count)), inputs.glow, std::bit_cast<float>(inputs.tile_row),
                                         std::bit_cast<float>(inputs.ratio ? 1u : 0u)};
    outputs.count = count;
  }
  if (!traced && !outputs.lights.empty()) {
    std::vector<LocalLight> ranked;
    for (const LightRank& rank : ranks) ranked.push_back((*candidates)[rank.index]);
    std::swap(*candidates, ranked);
  }
  return outputs;
}

template <typename T>
std::span<const uint8_t> Bytes(const std::vector<T>& values) {
  return {reinterpret_cast<const uint8_t*>(values.data()), values.size() * sizeof(T)};
}

// ---- The dumps (pass_dump.hpp's frame folders) ----

struct ReadEvent {
  uint64_t frame = 0;
  uint64_t drawn_frames = 0;
  uint32_t ring = 0;
  uint32_t mxcsr = 0;
  uint32_t order = 0;
  uint64_t left_out = 0;
  float scale = 1.f;
  std::vector<uint8_t> records;
  std::vector<Copy> copies;
  std::vector<LocalLight> read;  // the in-game list passed to AddLocalLights
};

struct PickEvent {
  uint64_t frame = 0;
  PickInputs inputs;
  uint64_t candidates = 0;
  bool traced = false;
  bool has_traced = false;
  PickOutputs outputs;
};

struct Frame {
  std::vector<ReadEvent> reads;
  std::vector<PickEvent> picks;  // in call order
};

struct Run {
  std::string scene;
  std::filesystem::path folder;
  uint32_t pointer_bits = 0;
  std::map<uint64_t, Frame> frames;  // by the add-on's frame number
};

std::vector<uint8_t> LoadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

template <typename T>
std::vector<T> AsVector(const std::vector<uint8_t>& bytes) {
  std::vector<T> values(bytes.size() / sizeof(T));
  std::memcpy(values.data(), bytes.data(), values.size() * sizeof(T));
  return values;
}

template <typename T>
T AsValue(const std::vector<uint8_t>& bytes) {
  T value = {};
  std::memcpy(&value, bytes.data(), std::min(bytes.size(), sizeof(T)));
  return value;
}

// Every frame_* folder with done.txt under `folder`: its rt.lights events.
Run LoadRun(const std::string& scene, const std::filesystem::path& folder) {
  Run run = {.scene = scene, .folder = folder};
  for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
    if (!entry.is_regular_file() || entry.path().filename() != "manifest.json") continue;
    const auto frame_folder = entry.path().parent_path();
    if (!std::filesystem::exists(frame_folder / "done.txt")) continue;
    const Json manifest = Json::parse(LoadFile(entry.path()));
    run.pointer_bits = manifest.value("pointer_bits", 0u);
    const auto& copies = manifest["copies"];
    const auto blob = [&](const Json& event, const char* name) {
      const auto& bytes = event["bytes"];
      if (!bytes.contains(name)) return std::vector<uint8_t>();
      const int index = bytes[name].get<int>();
      return LoadFile(frame_folder / "blobs" / copies[index]["subresources"][0]["blob"].get<std::string>());
    };
    const auto value = [](const Json& event, const char* name) { return event["values"].value(name, uint64_t{0}); };
    // rt.lights.trace follows its call's pick event (rt_core.hpp Trace): the pick it answers.
    PickEvent* last_pick = nullptr;
    for (const Json& event : manifest["events"]) {
      const std::string name = event["name"].get<std::string>();
      if (name == "rt.lights.read") {
        ReadEvent read = {.frame = value(event, "rt.lights.frame"), .drawn_frames = value(event, "rt.lights.drawn_frames"),
                          .ring = static_cast<uint32_t>(value(event, "rt.lights.ring")), .mxcsr = static_cast<uint32_t>(value(event, "rt.lights.mxcsr")),
                          .order = static_cast<uint32_t>(value(event, "rt.lights.order")), .left_out = value(event, "rt.lights.left_out"),
                          .scale = AsValue<float>(blob(event, "rt.lights.scale")), .records = blob(event, "rt.lights.records"),
                          .copies = AsVector<Copy>(blob(event, "rt.lights.copies")), .read = AsVector<LocalLight>(blob(event, "rt.lights.read"))};
        run.frames[read.frame].reads.push_back(std::move(read));
      } else if (name == "rt.lights.pick") {
        PickEvent pick = {.frame = value(event, "rt.lights.frame"), .candidates = value(event, "rt.lights.candidates")};
        pick.inputs = {.mxcsr = static_cast<uint32_t>(value(event, "rt.lights.mxcsr")),
                       .camera = AsValue<std::array<float, 3>>(blob(event, "rt.lights.camera")),
                       .local_lights = value(event, "rt.lights.local_lights") != 0,
                       .range = AsValue<float>(blob(event, "rt.lights.range")),
                       .light_count = static_cast<uint32_t>(value(event, "rt.lights.light_count")),
                       .glow = AsValue<float>(blob(event, "rt.lights.glow")),
                       .in_bounce = value(event, "rt.lights.in_bounce") != 0,
                       .ratio = value(event, "rt.lights.ratio") != 0,
                       .tile_row = static_cast<uint32_t>(value(event, "rt.lights.tile_row")),
                       .squared_falloff = value(event, "rt.lights.squared_falloff") != 0};
        pick.outputs.picked = event["bytes"].contains("rt.lights.b9");
        if (pick.outputs.picked) {
          pick.outputs.count = value(event, "rt.lights.count");
          pick.outputs.lights = AsVector<std::array<float, 4>>(blob(event, "rt.lights.picked"));
          pick.outputs.colours = AsVector<std::array<float, 4>>(blob(event, "rt.lights.colours"));
          pick.outputs.kinds = blob(event, "rt.lights.kinds");
          pick.outputs.b9 = AsValue<std::array<std::array<float, 4>, B9_ROWS>>(blob(event, "rt.lights.b9"));
        }
        auto& picks = run.frames[pick.frame].picks;
        picks.push_back(std::move(pick));
        last_pick = &picks.back();
      } else if (name == "rt.lights.trace" && last_pick != nullptr) {
        last_pick->traced = value(event, "rt.lights.traced") != 0;
        last_pick->has_traced = true;
        last_pick = nullptr;
      }
    }
  }
  return run;
}

// ---- W0, the counts, M14 ----

struct SceneCounts {
  uint64_t read_frames = 0, read_judged = 0, read_differences = 0, read_differences_twins = 0, read_bad_copies = 0;
  uint64_t pick_calls = 0, pick_judged = 0, pick_unjudged = 0, pick_differences = 0, candidate_differences = 0;
  uint64_t records = 0, nan_position = 0, nan_reach = 0, reach_not_positive = 0, denormal_records = 0;
  uint64_t equal_key_runs = 0, equal_key_falloff_runs = 0, frames_over_cap = 0, twin_frames = 0;
  uint64_t copies = 0, most_copies = 0;
  std::set<uint32_t> read_mxcsr, pick_mxcsr;
  uint64_t m14_judged = 0, m14_caught = 0;
  uint32_t pointer_bits = 0;
};

bool SamePick(const PickOutputs& host, const PickOutputs& game) {
  if (host.picked != game.picked) return false;
  if (!host.picked) return true;
  return host.count == game.count && std::ranges::equal(Bytes(host.lights), Bytes(game.lights)) && std::ranges::equal(Bytes(host.colours), Bytes(game.colours))
         && host.kinds == game.kinds && std::memcmp(host.b9.data(), game.b9.data(), sizeof(host.b9)) == 0;
}

bool Denormal(float value) { return std::fpclassify(value) == FP_SUBNORMAL; }

// The host's lights_drawn of a frame's read (none: no read event, nothing added).
std::vector<LocalLight> HostDrawn(const Frame* frame, bool local_lights) {
  if (frame == nullptr || frame->reads.empty()) return {};
  const ReadEvent& read = frame->reads.front();
  const Mxcsr mxcsr(read.mxcsr);
  std::vector<LocalLight> lights;
  if (!ReadRecords(read.records, read.copies, read.scale, &lights)) return {};
  return AddLights(SortRead(std::move(lights)), local_lights);
}

// A frame's pick calls in order from `drawn` (the frame before's lights): whether every call matches the dump.
bool PickFrame(const Frame& frame, std::vector<LocalLight> drawn, SceneCounts* counts, bool count_rows) {
  bool same = true;
  for (const PickEvent& pick : frame.picks) {
    if (count_rows && pick.candidates != drawn.size()) ++counts->candidate_differences;
    const PickOutputs host = Pick(pick.inputs, pick.traced, &drawn);
    same = same && SamePick(host, pick.outputs);
    if (count_rows) {
      ++counts->pick_judged;
      if (!SamePick(host, pick.outputs)) {
        ++counts->pick_differences;
        if (counts->pick_differences <= 3) std::printf("  pick difference: frame %llu\n", static_cast<unsigned long long>(pick.frame));
      }
    }
  }
  return same;
}

// A run's rows added into its scene's `counts`.
void Judge(const Run& run, SceneCounts* scene) {
  SceneCounts& counts = *scene;
  counts.pointer_bits = run.pointer_bits;
  for (const auto& [frame_number, frame] : run.frames) {
    for (const ReadEvent& read : frame.reads) {
      ++counts.read_frames;
      counts.read_mxcsr.insert(read.mxcsr);
      counts.copies += read.copies.size();
      counts.most_copies = std::max<uint64_t>(counts.most_copies, read.copies.size());
      if (read.left_out != 0) ++counts.twin_frames;
      const Mxcsr mxcsr(read.mxcsr);
      std::vector<LocalLight> lights;
      if (!ReadRecords(read.records, read.copies, read.scale, &lights)) {
        ++counts.read_bad_copies;
        continue;
      }
      counts.records += lights.size();
      for (const LocalLight& light : lights) {
        const auto nan_bits = [](float value) { return (std::bit_cast<uint32_t>(value) & 0x7FFFFFFFu) > 0x7F800000u; };
        if (nan_bits(light.light[0]) || nan_bits(light.light[1]) || nan_bits(light.light[2])) ++counts.nan_position;
        if (nan_bits(light.light[3])) {
          ++counts.nan_reach;
        } else if (!(light.light[3] > 0.f)) {
          ++counts.reach_not_positive;
        }
        if (std::ranges::any_of(light.light, Denormal) || std::ranges::any_of(light.colour, Denormal)) ++counts.denormal_records;
      }
      // Equal-key runs whose other bytes differ (the GPU list keeps the lowest record index; ATN question 3).
      std::vector<LightKey> keys;
      for (const LocalLight& light : lights) keys.push_back(KeyOf(light, static_cast<uint32_t>(keys.size())));
      std::ranges::stable_sort(keys, {}, &LightKey::key);
      for (size_t start = 0; start < keys.size();) {
        size_t end = start + 1;
        while (end < keys.size() && keys[end].key == keys[start].key) ++end;
        const auto& first = lights[keys[start].index];
        if (std::any_of(keys.begin() + start + 1, keys.begin() + end, [&](const LightKey& key) { return !SameBytes(lights[key.index], first); })) {
          ++counts.equal_key_runs;
          if (std::any_of(keys.begin() + start + 1, keys.begin() + end, [&](const LightKey& key) { return lights[key.index].falloff != first.falloff; })) {
            ++counts.equal_key_falloff_runs;
          }
        }
        start = end;
      }
      const auto sorted = SortRead(lights);
      if (sorted.size() > MAX_LOCAL_LIGHTS) ++counts.frames_over_cap;
      ++counts.read_judged;
      if (!SameLights(sorted, read.read)) {
        ++counts.read_differences;
        if (read.left_out != 0) ++counts.read_differences_twins;
        if (counts.read_differences <= 3) {
          std::printf("  read difference: frame %llu (%zu host, %zu game, %llu twins left out)\n", static_cast<unsigned long long>(frame_number),
                      sorted.size(), read.read.size(), static_cast<unsigned long long>(read.left_out));
        }
      }
    }
    for (const PickEvent& pick : frame.picks) {
      ++counts.pick_calls;
      counts.pick_mxcsr.insert(pick.inputs.mxcsr);
    }
    if (frame.picks.empty()) continue;
    const auto before = run.frames.find(frame_number - 1);
    const bool candidates = std::ranges::any_of(frame.picks, [](const PickEvent& pick) { return pick.candidates != 0; });
    if ((before == run.frames.end() && candidates) || !std::ranges::all_of(frame.picks, &PickEvent::has_traced)) {
      counts.pick_unjudged += frame.picks.size();
      continue;
    }
    const Frame* previous = (before == run.frames.end() ? nullptr : &before->second);
    const bool local_lights = frame.picks.front().inputs.local_lights;
    PickFrame(frame, HostDrawn(previous, local_lights), &counts, true);
    // M14 (the host's control, a dump fed one frame late): the frame's calls from the read two frames before, judged
    // only where that input differs from the right one.
    const auto late = run.frames.find(frame_number - 2);
    if (previous != nullptr && late != run.frames.end() && !previous->reads.empty() && !late->second.reads.empty()) {
      const auto right = HostDrawn(previous, local_lights);
      const auto wrong = HostDrawn(&late->second, local_lights);
      if (!SameLights(right, wrong)) {
        ++counts.m14_judged;
        if (!PickFrame(frame, wrong, &counts, false)) ++counts.m14_caught;
      }
    }
  }
}

// W0 over the runs, by scene; true: W0 passes (every row judged, 0 differences) and M14 is killed.
bool W0(const std::vector<Run>& runs) {
  std::map<std::string, SceneCounts> scenes;
  for (const Run& run : runs) {
    if (run.pointer_bits != sizeof(void*) * 8) {
      std::printf("%s %s: %u-bit dumps, this host is %zu-bit: UNJUDGED (run the other build)\n", run.scene.c_str(), run.folder.string().c_str(),
                  run.pointer_bits, sizeof(void*) * 8);
      continue;
    }
    Judge(run, &scenes[run.scene]);
  }
  bool pass = !scenes.empty();
  uint32_t m14_scenes = 0;
  uint64_t m14_caught = 0;
  const auto mxcsr_text = [](const std::set<uint32_t>& values) {
    std::string text;
    for (const uint32_t value : values) {
      // RNE without FTZ / DAZ (the 0x1F80 class: rounding 00, bit 15 FTZ 0, bit 6 DAZ 0; the flag bits 0-5 sticky).
      text += std::format("{}{:#06x}{}", (text.empty() ? "" : " "), value, ((value & 0xFFC0u) == 0x1F80u ? "" : " (NOT RNE / FTZ / DAZ: D16-B stop line)"));
    }
    return text.empty() ? std::string("none") : text;
  };
  for (const auto& [name, counts] : scenes) {
    const bool reads_ok = counts.read_judged != 0 && counts.read_differences == 0 && counts.read_bad_copies == 0;
    const bool picks_ok = counts.pick_judged != 0 && counts.pick_differences == 0 && counts.candidate_differences == 0;
    pass = pass && reads_ok && picks_ok;
    m14_scenes += (counts.m14_judged != 0 ? 1u : 0u);
    m14_caught += counts.m14_caught;
    std::printf("%s (%u-bit):\n", name.c_str(), counts.pointer_bits);
    std::printf("  W0 read: %s, judged %llu frames of %llu, %llu differences (%llu on frames with twins left out: the twin read's finding), "
                "%llu bad copies tables\n",
                counts.read_judged == 0 ? "UNJUDGED" : (reads_ok ? "PASS" : "FAIL"), static_cast<unsigned long long>(counts.read_judged),
                static_cast<unsigned long long>(counts.read_frames), static_cast<unsigned long long>(counts.read_differences),
                static_cast<unsigned long long>(counts.read_differences_twins), static_cast<unsigned long long>(counts.read_bad_copies));
    std::printf("  W0 pick: %s, judged %llu Trace calls of %llu (%llu unjudged: no frame before or no traced line), %llu differences, "
                "%llu candidate count differences\n",
                counts.pick_judged == 0 ? "UNJUDGED" : (picks_ok ? "PASS" : "FAIL"), static_cast<unsigned long long>(counts.pick_judged),
                static_cast<unsigned long long>(counts.pick_calls), static_cast<unsigned long long>(counts.pick_unjudged),
                static_cast<unsigned long long>(counts.pick_differences), static_cast<unsigned long long>(counts.candidate_differences));
    std::printf("  counts: %llu records; NaN position %llu, NaN reach %llu, reach not > 0 %llu; denormal records %llu; equal-key runs with "
                "other bytes %llu (falloff differs %llu); frames > %zu unique %llu; frames with twins left out %llu; light copies %.1f a "
                "read (most %llu)\n",
                static_cast<unsigned long long>(counts.records), static_cast<unsigned long long>(counts.nan_position),
                static_cast<unsigned long long>(counts.nan_reach), static_cast<unsigned long long>(counts.reach_not_positive),
                static_cast<unsigned long long>(counts.denormal_records), static_cast<unsigned long long>(counts.equal_key_runs),
                static_cast<unsigned long long>(counts.equal_key_falloff_runs), MAX_LOCAL_LIGHTS, static_cast<unsigned long long>(counts.frames_over_cap),
                static_cast<unsigned long long>(counts.twin_frames),
                counts.read_frames != 0 ? static_cast<double>(counts.copies) / static_cast<double>(counts.read_frames) : 0.0,
                static_cast<unsigned long long>(counts.most_copies));
    std::printf("  MXCSR at reads: %s; at picks: %s\n", mxcsr_text(counts.read_mxcsr).c_str(), mxcsr_text(counts.pick_mxcsr).c_str());
    std::printf("  M14 (one frame late): judged %llu frames, caught on %llu\n", static_cast<unsigned long long>(counts.m14_judged),
                static_cast<unsigned long long>(counts.m14_caught));
  }
  const char* m14 = (m14_scenes < 3 ? "UNJUDGED" : (m14_caught != 0 ? "KILLED" : "SURVIVED (W0 INVALID)"));
  std::printf("M14: %s (%u scenes with judged frames, caught on %llu)\n", m14, m14_scenes, static_cast<unsigned long long>(m14_caught));
  std::printf("W0: %s\n", pass ? "PASS" : "FAIL or UNJUDGED");
  return pass && m14_scenes >= 3 && m14_caught != 0;
}

// ---- Self test: synthetic runs written as pass_dump frames ----

struct Writer {
  std::filesystem::path folder;
  Json copies = Json::array();
  Json events = Json::array();
  int Blob(std::span<const uint8_t> bytes) {
    const std::string name = std::format("{}_{}.bin", copies.size(), bytes.size());
    std::ofstream(folder / "blobs" / name, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    copies.push_back({{"kind", "bytes"}, {"subresources", Json::array({{{"blob", name}}})}});
    return static_cast<int>(copies.size() - 1);
  }
  template <typename T>
  int Of(const T& value) {
    return Blob({reinterpret_cast<const uint8_t*>(&value), sizeof(T)});
  }
  void Done(uint64_t present) {
    const Json manifest = {{"version", 1}, {"present", present}, {"pointer_bits", sizeof(void*) * 8}, {"copies", copies}, {"events", events}};
    std::ofstream(folder / "manifest.json") << manifest.dump();
    std::ofstream(folder / "done.txt") << "done\n";
  }
};

// A synthetic scene's run: `frames` frames whose lights move, with twin draws, equal keys with other colours, a streamed
// copy with reach-0 records and two Trace calls in some frames (the first not taken).
void WriteRun(const std::filesystem::path& folder, uint32_t seed, uint32_t frames) {
  std::mt19937 random(seed);
  std::uniform_real_distribution<float> place(-40.f, 40.f);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::vector<LocalLight> drawn;  // the frame before's
  for (uint32_t frame = 1; frame <= frames; ++frame) {
    Writer writer = {.folder = folder / std::format("frame_{}", frame)};
    std::filesystem::create_directories(writer.folder / "blobs");
    // Two Trace calls in every third frame (the first not taken), from the frame before's lights.
    const uint32_t calls = (frame % 3 == 0 ? 2u : 1u);
    std::vector<LocalLight> candidates = drawn;
    for (uint32_t call = 0; call < calls; ++call) {
      const PickInputs inputs = {.mxcsr = 0x1F80, .camera = {place(random), 2.f, place(random)}, .local_lights = true,
                                 .range = (frame % 4 == 0 ? 30.f : 0.f), .light_count = (frame % 5 == 0 ? 64u : 128u), .glow = 1.f,
                                 .in_bounce = (frame % 6 == 0), .ratio = (frame % 12 == 0), .tile_row = 540, .squared_falloff = false};
      const bool traced = (call + 1 == calls);
      const uint64_t candidate_count = candidates.size();
      const PickOutputs outputs = Pick(inputs, traced, &candidates);
      Json values = {{"rt.lights.frame", frame}, {"rt.lights.mxcsr", inputs.mxcsr}, {"rt.lights.local_lights", 1}, {"rt.lights.candidates", candidate_count},
                     {"rt.lights.light_count", inputs.light_count}, {"rt.lights.in_bounce", inputs.in_bounce ? 1 : 0}, {"rt.lights.ratio", inputs.ratio ? 1 : 0},
                     {"rt.lights.tile_row", inputs.tile_row}};
      Json bytes = {{"rt.lights.camera", writer.Of(inputs.camera)}, {"rt.lights.range", writer.Of(inputs.range)}, {"rt.lights.glow", writer.Of(inputs.glow)}};
      if (outputs.picked) {
        values["rt.lights.squared_falloff"] = 0;
        values["rt.lights.count"] = outputs.count;
        bytes["rt.lights.picked"] = writer.Blob(Bytes(outputs.lights));
        bytes["rt.lights.colours"] = writer.Blob(Bytes(outputs.colours));
        bytes["rt.lights.kinds"] = writer.Blob(outputs.kinds);
        bytes["rt.lights.b9"] = writer.Of(outputs.b9);
      }
      writer.events.push_back({{"name", "rt.lights.pick"}, {"host", nullptr}, {"values", values}, {"bytes", bytes}});
      writer.events.push_back({{"name", "rt.lights.trace"}, {"host", nullptr}, {"values", {{"rt.lights.traced", traced ? 1 : 0}}}, {"bytes", Json::object()}});
    }
    // The frame's light draws: instances at 32 B (position at 0, colour at 16), each drawn twice (a twin copy), a run of
    // equal places with other colours, and a streamed copy whose odd records have reach 0. The lights drift each frame.
    std::vector<uint8_t> records;
    std::vector<Copy> copies;
    const auto add_copy = [&](std::span<const LocalLight> lights, uint32_t flags, uint32_t falloff) {
      copies.push_back({.offset = static_cast<uint32_t>(records.size()), .count = static_cast<uint32_t>(lights.size()), .stride = 32, .slot = 1,
                        .colour = 16, .position = 0, .flags = flags, .falloff = falloff});
      for (const LocalLight& light : lights) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&light);
        records.insert(records.end(), bytes, bytes + 32);
      }
    };
    std::vector<LocalLight> torches;
    for (uint32_t index = 0; index < 300; ++index) {
      const float drift = 0.01f * static_cast<float>(frame);
      torches.push_back({.light = {std::round(place(random)) + drift, 1.f, std::round(place(random)), 3.f + unit(random)},
                         .colour = {unit(random), unit(random), unit(random), 0.f}});
    }
    torches[1].light = torches[0].light;  // equal place, other colour
    torches[2].light = {-0.f, 1.f, 5.f, 4.f};
    torches[3].light = {0.f, 1.f, 5.f, 4.f};  // -0 / +0: one key
    add_copy(torches, 0, bridge::RT_LIGHT_SMOOTH);
    add_copy(torches, 0, bridge::RT_LIGHT_SMOOTH);  // the twin
    std::vector<LocalLight> streamed(40);
    for (uint32_t index = 0; index < streamed.size(); ++index) {
      streamed[index] = {.light = {place(random), 3.f, place(random), (index % 2 == 0) ? 2.f : 0.f}, .colour = {1.f, 0.5f, 0.2f, 0.f}};
    }
    add_copy(streamed, STREAMED, bridge::RT_LIGHT_LINEAR);
    constexpr float SCALE = 7.615242e-05f;
    std::vector<LocalLight> lights;
    ReadRecords(records, copies, SCALE, &lights);
    const auto read = SortRead(std::move(lights));
    drawn = AddLights(read, true);
    Json read_values = {{"rt.lights.frame", frame}, {"rt.lights.drawn_frames", frame}, {"rt.lights.ring", frame % 3}, {"rt.lights.mxcsr", 0x1F80},
                        {"rt.lights.full_reads", 0}, {"rt.lights.order", 2}, {"rt.lights.left_out", 0}};
    Json read_bytes = {{"rt.lights.scale", writer.Of(SCALE)}, {"rt.lights.records", writer.Blob(records)}, {"rt.lights.copies", writer.Blob(Bytes(copies))},
                       {"rt.lights.read", writer.Blob(Bytes(read))}};
    writer.events.push_back({{"name", "rt.lights.read"}, {"host", nullptr}, {"values", read_values}, {"bytes", read_bytes}});
    writer.Done(frame);
  }
}

#define CHECK(x)                                                    \
  do {                                                              \
    if (!(x)) {                                                     \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);              \
      return 1;                                                     \
    }                                                               \
  } while (false)

int SelfTest(const std::filesystem::path& folder) {
  std::filesystem::remove_all(folder);
  std::vector<Run> runs;
  for (uint32_t scene = 0; scene < 3; ++scene) {
    const auto run_folder = folder / std::format("scene{}", scene);
    WriteRun(run_folder, 17 + scene, 24);
    runs.push_back(LoadRun(std::format("scene{}", scene), run_folder));
    CHECK(runs.back().frames.size() == 24);
  }
  std::printf("== self test: W0 on the synthetic dumps (expect PASS, M14 KILLED)\n");
  CHECK(W0(runs));
  // The harness's own mutant: one pick's b9 byte flipped in the dump must be a W0 difference.
  std::printf("== self test: a flipped b9 byte (expect FAIL)\n");
  auto& pick = runs[1].frames.at(7).picks.back();
  CHECK(pick.outputs.picked);
  pick.outputs.b9[0][0] = std::bit_cast<float>(std::bit_cast<uint32_t>(pick.outputs.b9[0][0]) ^ 1u);
  CHECK(!W0(runs));
  std::printf("== self test: a read list one record short (expect FAIL)\n");
  runs = {LoadRun("scene0", folder / "scene0"), LoadRun("scene1", folder / "scene1"), LoadRun("scene2", folder / "scene2")};
  runs[2].frames.at(5).reads.front().read.pop_back();
  CHECK(!W0(runs));
  std::printf("SELF TEST PASS\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string_view> arguments(argv + 1, argv + argc);
  if (arguments.size() == 2 && arguments[0] == "--self-test") return SelfTest(std::filesystem::path(arguments[1]));
  if (arguments.size() >= 2 && arguments[0] == "--w0") {
    std::vector<Run> runs;
    for (const std::string_view argument : std::span(arguments).subspan(1)) {
      const size_t equals = argument.find('=');
      if (equals == std::string_view::npos) {
        std::printf("bad argument %.*s (scene=folder)\n", static_cast<int>(argument.size()), argument.data());
        return 2;
      }
      runs.push_back(LoadRun(std::string(argument.substr(0, equals)), std::filesystem::path(argument.substr(equals + 1))));
    }
    return W0(runs) ? 0 : 1;
  }
  std::printf("light_list.exe --self-test <folder> | --w0 <scene>=<run folder> [...]\n");
  return 2;
}
