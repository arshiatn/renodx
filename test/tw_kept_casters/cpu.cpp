/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Keep Buildings and Trees Out of View (R-2508), the add-on's half on the processor: twattila/rt_core.hpp's own Update,
// KeptFramesForSlices and FreeKeptSlices over a known scene put into its runtime (no device, no helper: a trace is played by
// the helper's own release rule, rt_d3d12.hpp "Meshes unseen for long"), and kept_casters.hpp alone.
// Bars (written before any run) and, with each, the planted fault that must fail it:
//   C5  six leaf masks unseen for 5,000 frames while 256 other textures ask for a slice: each kept leaf's slice still its own.
//       Fault: the row off (today's 3600 frames).
//   C6  3 M alpha-tested triangles placed one after the other: the corners held never pass the helper's STATIC_UVS, and the
//       oldest go first. Fault: Warhammer III's two limits.
//   C7  Warhammer III's four combinations of its two rows, 300 random scenes: the frames sent equal to the old code's (its
//       copy below). Fault: the new limits.
//   C8  the row off, or on while nobody says what moves (no TAA, no upscaler): 0 frames sent, the scene bit's condition false. Fault: the row on.
//   C9  0.5 s without the scene, in front, at 100 presents; and an alt-tab of 0.5 s: everything still known, no scene_gone.
//       Fault: the rule as it was (a host without scene_release).
//   C10 a load behind another window (2 s without the scene): 300 frames after the new scene starts nothing of the old one is
//       known or held by the helper, and what the new one drew is. Fault: frames without SceneReturn.
//   C10 also: a tree's facts of the old battle are gone at the report 3,601 frames into the new one.
//   C12 all 256 slices taken, new leaves come into view: as many are free in the next frame, none of a mesh still held by the
//       helper, none of a drawn one. Fault: only the walk every 64 frames.
//   C16 a tree unseen for 5,000 frames, then seen: its facts, its cluster set and itself still known: the same key, nothing
//       captured again. Fault: the row off.
//   C18 a second battle after a loading screen: nothing known, no slice held, the helper told to drop all. Fault: the loading
//       screen's rule off.
//   C19 a frame that drew the scene was not traced, then a leaf asks for a slice: 5,000 frames later no mesh is known here that the
//       helper let go. Fault: the houses' frame as drawn.
//   C20 the row turned off in mid-battle: no slice stays held. Fault: they stay.
//   C21 houses unseen for 1,000 frames come into view in a frame that is not traced: none known here that the helper let go. Fault: they
//       keep the last traced frame.
//   C22 six standing trees drawn once, then only marked (MarkDrawn: R.U.S.E.'s replay) for 5,000 frames, while 256 other textures ask for a
//       slice: each tree's slice still its own. Fault: the same trees not marked.
//   age every frame of every bar above: no mesh known past its time (the walk is left out while none can be). Fault: that
//       frame found too late.
//   wire Trace's and AtlasSlice's lines that this test copies stand in rt_core.hpp as copied.
//   sky a wall 30 km off is no sky for the bounce's reuse, the sky mark is (rt_gi_bridge.hlsli's and rt_path.hlsli's own
//       numbers). Fault: half the mark's distance.
// tests.exe <repository>
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "src/games/twattila/rt_core.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "kept casters test";  // the add-on's (settings.hpp)
// ReShade's side of the log.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace core = twattila::rt_scene;
namespace kept = twattila::kept_casters;
namespace bridge = twattila::dlaa_bridge;
using Runtime = std::remove_reference_t<decltype(core::internal::runtime)>;

static int failures = 0;
static void Bar(const char* name, bool pass, bool fault_fails, const std::string& note) {
  std::printf("%-4s %s; fault %s. %s\n", name, pass ? "PASS" : "FAIL", fault_fails ? "caught" : "NOT CAUGHT", note.c_str());
  failures += (pass && fault_fails) ? 0 : 1;
}

static bool in_front = true;
static core::Settings settings = {.sun_shadows = true, .keep_seen_casters = true};

// The helper's still meshes by key: the frame each was last drawn in, dropped after a trace as rt_d3d12.hpp does.
static std::map<uint64_t, uint64_t> helper;

static Runtime& Fresh(bool scene_release, bool row) {
  Runtime& runtime = core::internal::runtime;
  core::internal::ForgetScene();
  runtime.atlas_slices.clear();
  runtime.free_slices.clear();
  runtime.slice_used = {};
  runtime.slices_wanted.clear();
  runtime.scene_return = {};
  runtime.scene_gone = false;
  runtime.kept_frames = 0;
  runtime.oldest_placed = 0;
  runtime.oldest_other = 0;
  runtime.traced_frame = UINT64_MAX;
  runtime.sceneless_presents = 0;
  runtime.frame = 10000;
  runtime.scene_frame = runtime.frame;
  runtime.scene_tick = GetTickCount64();
  runtime.new_static_time = runtime.scene_tick;
  helper.clear();
  core::internal::host = {.moving_indexed = [](ID3D11Buffer*, UINT, const renodx::utils::command_action::DrawIndexedArguments&) { return false; },
                          .keep_placed = true, .scene_release = scene_release};
  core::internal::game_in_front = [] { return in_front; };
  settings.keep_seen_casters = row;
  in_front = true;
  return runtime;
}

static void Draw(Runtime& runtime, uint64_t key, uint32_t triangles = 100, uint32_t slice = kept::NO_SLICE, bool grass = false) {
  auto& seen = runtime.known[key];
  seen.Drawn(runtime.frame);
  seen.triangles = triangles;
  seen.placed_mesh = true;
  seen.corners = (slice == kept::NO_SLICE ? 0u : triangles * 3);
  seen.slice = slice;
  seen.grass = grass;
  if (slice != kept::NO_SLICE) runtime.slice_used[slice] = runtime.frame;
  helper[key] = runtime.frame;
}

// The meshes known past their time, by the plain rule over all of them.
static size_t PastTheirTime(const Runtime& runtime) {
  const uint64_t release = core::internal::RELEASE_FRAMES;
  const uint64_t kept_release = (runtime.kept_frames != 0 ? runtime.kept_frames : release);
  return static_cast<size_t>(std::ranges::count_if(runtime.known, [&](const auto& entry) {
    return entry.second.frame + (entry.second.placed_mesh ? kept_release : release) < runtime.frame;
  }));
}
static size_t past_their_time = 0;

// A frame with the scene: its trace, then its present. The number of frames the trace was sent.
static uint32_t Frame(Runtime& runtime) {
  runtime.scene_frame = runtime.frame;
  const uint32_t asked = core::internal::KeptFramesForSlices();
  const uint32_t sent = (runtime.scene_gone ? 1u : asked);
  std::erase_if(helper, [&](const auto& entry) { return entry.second + (sent != 0 ? sent : core::internal::RELEASE_FRAMES) < runtime.frame; });
  runtime.scene_gone = false;
  core::internal::FreeKeptSlices(asked);
  runtime.traced_frame = runtime.frame;
  core::Update(settings);
  past_their_time += PastTheirTime(runtime);
  return sent;
}

static uint64_t Texture(size_t number) { return core::internal::AtlasKey(reinterpret_cast<ID3D11Resource*>((number + 1) * 0x1000), 3); }

// AtlasSlice's choice of a slice for `texture` without its copy (it needs the card): the same free list, the same reuse rule.
static bool TakeSlice(Runtime& runtime, uint64_t texture, uint32_t* slice) {
  if (runtime.free_slices.empty()) {
    const auto last_used = [&](const auto& entry) {
      return runtime.kept_slices.test(entry.second.second) ? runtime.frame : runtime.slice_used[entry.second.second];
    };
    const auto oldest = std::ranges::min_element(runtime.atlas_slices, {}, last_used);
    if (oldest == runtime.atlas_slices.end() || last_used(*oldest) + core::internal::RELEASE_FRAMES >= runtime.frame) {
      if (runtime.keep_seen) runtime.slices_wanted.insert(texture);
      return false;
    }
    runtime.free_slices.push_back(oldest->second.second);
    runtime.atlas_slices.erase(oldest);
  }
  *slice = runtime.free_slices.back();
  runtime.free_slices.pop_back();
  runtime.atlas_slices.emplace(texture, std::pair{Microsoft::WRL::ComPtr<ID3D11Resource>(), *slice});
  runtime.slice_used[*slice] = runtime.frame;
  return true;
}

static void FillAtlas(Runtime& runtime) {
  for (uint32_t slice = bridge::RT_ATLAS_SLICES; slice > 0; --slice) runtime.free_slices.push_back(slice - 1);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  bridge::bridge.ray_tracing = true;

  // C5.
  const auto kept_slices_hold = [](bool row) {
    Runtime& runtime = Fresh(true, row);
    FillAtlas(runtime);
    std::array<uint32_t, 6> slices = {};
    for (size_t leaf = 0; leaf < slices.size(); ++leaf) {
      TakeSlice(runtime, Texture(leaf), &slices[leaf]);
      Draw(runtime, 1 + leaf, 100, slices[leaf]);
    }
    for (int frame = 0; frame < 5000; ++frame) {
      if (frame % 1000 == 0) runtime.new_static_time = 0;  // the report's walks
      Frame(runtime);
    }
    for (size_t other = 0; other < 256; ++other) {
      uint32_t slice = 0;
      TakeSlice(runtime, Texture(100 + other), &slice);
    }
    size_t held = 0;
    for (size_t leaf = 0; leaf < slices.size(); ++leaf) {
      const auto found = runtime.atlas_slices.find(Texture(leaf));
      held += (found != runtime.atlas_slices.end() && found->second.second == slices[leaf] && runtime.known.contains(1 + leaf) && helper.contains(1 + leaf)) ? 1 : 0;
    }
    return held;
  };
  const size_t held = kept_slices_hold(true);
  const size_t held_off = kept_slices_hold(false);
  Bar("C5", held == 6, held_off != 6, std::format("{} of 6 slices their own, {} with the row off", held, held_off));

  // C22.
  const auto marked_slices_hold = [](bool mark) {
    Runtime& runtime = Fresh(false, false);
    FillAtlas(runtime);
    std::array<uint32_t, 6> slices = {};
    for (size_t tree = 0; tree < slices.size(); ++tree) {
      TakeSlice(runtime, Texture(tree), &slices[tree]);
      Draw(runtime, 1 + tree, 100, slices[tree]);
      runtime.known[1 + tree].placed_mesh = false;
    }
    for (int frame = 0; frame < 5000; ++frame) {
      if (frame % 1000 == 0) runtime.new_static_time = 0;  // the report's walks
      Frame(runtime);
      for (size_t tree = 0; mark && tree < slices.size(); ++tree) core::MarkDrawn(1 + tree);
    }
    for (size_t other = 0; other < 256; ++other) {
      uint32_t slice = 0;
      TakeSlice(runtime, Texture(100 + other), &slice);
    }
    return static_cast<size_t>(std::ranges::count_if(slices, [&](const uint32_t& slice) {
      const auto found = runtime.atlas_slices.find(Texture(static_cast<size_t>(&slice - slices.data())));
      return found != runtime.atlas_slices.end() && found->second.second == slice;
    }));
  };
  const size_t marked = marked_slices_hold(true);
  const size_t unmarked = marked_slices_hold(false);
  Bar("C22", marked == 6, unmarked != 6, std::format("{} of 6 standing trees' slices their own, {} of those nobody marks", marked, unmarked));

  // C6: the walk's limits, 1500 meshes of 2000 triangles, one a frame.
  const auto most_corners = [](const kept::Limits& limits, bool* oldest_first) {
    std::map<uint64_t, uint64_t> placed;  // last drawn -> corners
    uint64_t most = 0;
    uint32_t frames = kept::KEPT_FOREVER;
    *oldest_first = true;
    for (uint64_t frame = 1; frame <= 1500; ++frame) {
      placed[frame] = 6000;
      if (frame % 64 == 0) {
        std::vector<kept::Mesh> meshes;
        for (const auto& [drawn, corners] : placed) meshes.push_back({.frame = drawn, .triangles = 2000, .corners = static_cast<uint32_t>(corners), .slice = static_cast<uint32_t>(drawn % 40)});
        frames = kept::Fit(&meshes, frame, limits).frames;
      }
      std::erase_if(placed, [&](const auto& entry) { return entry.first + frames < frame; });
      *oldest_first = *oldest_first && placed.begin()->first == frame + 1 - placed.size();
      uint64_t corners = 0;
      for (const auto& [drawn, count] : placed) corners += count;
      most = std::max(most, corners);
    }
    return most;
  };
  bool oldest_first = false;
  bool unused = false;
  constexpr uint64_t STATIC_UVS = 8u << 20;  // rt_d3d12.hpp
  const uint64_t new_most = most_corners(kept::SEEN_LIMITS, &oldest_first);
  const uint64_t old_most = most_corners(kept::OLD_LIMITS, &unused);
  Bar("C6", new_most <= STATIC_UVS && oldest_first, old_most > STATIC_UVS,
      std::format("{:.2f} M corners at most of {:.2f} M, {:.2f} M under the two old limits", new_most / 1e6, STATIC_UVS / 1e6, old_most / 1e6));

  // C7: rt_core.hpp's walk before this step.
  const auto old_frames = [](const Runtime& runtime) {
    std::vector<std::pair<uint64_t, uint32_t>> meshes;
    for (const auto& [key, seen] : runtime.known) {
      if (seen.placed_mesh) meshes.emplace_back(seen.frame, seen.triangles);
    }
    std::ranges::sort(meshes, std::ranges::greater{});
    uint64_t triangles = 0;
    for (size_t mesh = 0; mesh < meshes.size(); ++mesh) {
      triangles += meshes[mesh].second;
      if (triangles > (6u << 20) || mesh >= 12288) return static_cast<uint32_t>(std::max<uint64_t>(runtime.frame - meshes[mesh].first, 8));
    }
    return 0xFFFFFFu;
  };
  size_t unequal = 0;
  size_t cut = 0;
  size_t new_limits_unequal = 0;
  std::mt19937 random(2508);
  static float placed_row = 1.f;
  for (int scene = 0; scene < 300; ++scene) {
    for (int rows = 0; rows < 4; ++rows) {
      Runtime& runtime = Fresh(false, false);
      placed_row = ((rows & 1) != 0 ? 1.f : 0.f);
      core::internal::host.placed_row = &placed_row;
      settings.casters_out_of_view = (rows & 2) != 0;
      runtime.frame = (64 * 200) - 1;  // the next Update walks
      runtime.scene_frame = runtime.frame;
      const uint32_t most = (scene % 2 == 0 ? 20000u : 2000u);
      const uint32_t count = std::uniform_int_distribution<uint32_t>(1, scene % 10 == 9 ? 14000 : 1500)(random);
      for (uint32_t mesh = 0; mesh < count; ++mesh) {
        auto& seen = runtime.known[mesh];
        seen.frame = runtime.frame - std::uniform_int_distribution<uint32_t>(0, 9000)(random);
        seen.triangles = std::uniform_int_distribution<uint32_t>(1, most)(random);
        seen.placed_mesh = mesh % 7 != 0;
        seen.slice = mesh % 256;
        seen.corners = seen.triangles * 3;
        seen.grass = mesh % 5 == 0;
      }
      std::vector<kept::Mesh> meshes;
      for (const auto& [key, seen] : runtime.known) {
        if (seen.placed_mesh) meshes.push_back({.frame = seen.frame, .triangles = seen.triangles, .corners = seen.corners, .slice = seen.slice, .grass = seen.grass});
      }
      ++runtime.frame;
      const uint32_t expected = (rows == 3 ? old_frames(runtime) : 0u);
      const uint32_t with_new_limits = (rows == 3 ? kept::Fit(&meshes, runtime.frame, kept::SEEN_LIMITS).frames : 0u);
      --runtime.frame;
      core::Update(settings);
      unequal += (runtime.kept_frames != expected || runtime.keep_seen || runtime.kept_slices.any() || runtime.kept.unseen_slices != 0) ? 1 : 0;
      cut += (expected != 0 && expected != 0xFFFFFFu) ? 1 : 0;
      new_limits_unequal += (with_new_limits != expected) ? 1 : 0;
    }
  }
  settings.casters_out_of_view = false;
  Bar("C7", unequal == 0 && cut > 50, new_limits_unequal > 0, std::format("{} of 1200 unequal ({} with a cut), {} under the new limits", unequal, cut, new_limits_unequal));

  // C8.
  {
    Runtime& runtime = Fresh(true, false);
    uint32_t sent = 0;
    for (int frame = 0; frame < 200; ++frame) {
      if (frame < 100) Draw(runtime, 7);
      sent |= Frame(runtime);
    }
    const bool off = sent == 0 && !runtime.keep_seen;
    settings.keep_seen_casters = true;
    core::internal::host.moving_known = [] { return false; };
    uint32_t untold = 0;
    bool untold_bit = false;
    for (int frame = 0; frame < 200; ++frame) {
      Draw(runtime, 7);
      untold |= Frame(runtime);
      untold_bit = untold_bit || runtime.keep_seen;
    }
    core::internal::host.moving_known = [] { return true; };
    core::Update(settings);
    Bar("C8", off && untold == 0 && !untold_bit, runtime.kept_frames != 0 && runtime.keep_seen,
        std::format("sent {} with the row off, {} with nobody telling what moves, {} on", sent, untold, runtime.kept_frames));
  }

  // C9.
  const auto gap_keeps = [](bool scene_release, bool front) {
    Runtime& runtime = Fresh(scene_release, true);
    for (uint64_t key = 0; key < 200; ++key) Draw(runtime, key);
    for (int frame = 0; frame < 400; ++frame) Frame(runtime);
    in_front = front;
    bool gone = false;
    for (int present = 0; present < 100; ++present) {
      runtime.scene_tick -= 5;  // 5 ms a present
      core::Update(settings);
      gone = gone || runtime.scene_gone;
    }
    in_front = true;
    for (int frame = 0; frame < 400; ++frame) Frame(runtime);
    return !gone && runtime.known.size() == 200 && helper.size() == 200;
  };
  const bool gap = gap_keeps(true, true);
  const bool tab = gap_keeps(true, false);
  Bar("C9", gap && tab, !gap_keeps(false, true) && !gap_keeps(false, false), std::format("0.5 s in front {}, alt-tab {}", gap ? "kept" : "LOST", tab ? "kept" : "LOST"));

  // C10.
  const auto old_left = [](bool with_return, size_t* fresh, bool* facts_gone) {
    Runtime& runtime = Fresh(true, true);
    runtime.plants[1] = {.used_frame = runtime.frame};
    for (uint64_t key = 0; key < 200; ++key) Draw(runtime, key);
    for (int frame = 0; frame < 100; ++frame) Frame(runtime);
    in_front = false;
    for (int present = 0; present < 40; ++present) core::Update(settings);
    runtime.scene_tick -= 2000;  // 2 s ago
    in_front = true;
    for (uint64_t key = 1000; key < 1050; ++key) Draw(runtime, key);
    for (int frame = 0; frame < 301; ++frame) {
      if (!with_return) runtime.scene_return = {};
      Frame(runtime);
    }
    for (int frame = 0; frame < 500; ++frame) Frame(runtime);  // and they do not come back, the new ones stay
    *fresh = static_cast<size_t>(std::ranges::count_if(helper, [](const auto& entry) { return entry.first >= 1000; }));
    const size_t old = static_cast<size_t>(std::ranges::count_if(helper, [](const auto& entry) { return entry.first < 1000; }))
                       + static_cast<size_t>(std::ranges::count_if(runtime.known, [](const auto& entry) { return entry.first < 1000; }));
    for (int frame = 0; frame < 2801; ++frame) {
      if (!with_return) runtime.scene_return = {};
      Frame(runtime);
    }
    runtime.new_static_time = 0;  // the report's walk
    if (!with_return) runtime.scene_return = {};
    Frame(runtime);
    *facts_gone = runtime.plants.empty();
    return old;
  };
  size_t fresh = 0;
  size_t fresh_fault = 0;
  bool facts_gone = false;
  bool facts_gone_fault = false;
  const size_t left = old_left(true, &fresh, &facts_gone);
  const size_t left_fault = old_left(false, &fresh_fault, &facts_gone_fault);
  Bar("C10", left == 0 && fresh == 50 && facts_gone, left_fault != 0 && !facts_gone_fault,
      std::format("{} old left, {} of 50 new kept, the old tree's facts {}; {} old left with the fault", left, fresh, facts_gone ? "gone" : "LEFT", left_fault));

  // C12: 256 leaves, one more of them out of view each frame until `unseen` are; two share the oldest one's mask. Past 64 unseen the
  // limit has let the oldest go before the new ones come: their slices are free without a mesh more leaving.
  {
    const auto run = [](bool asked, size_t unseen, size_t wanted, std::string* note) {
      Runtime& runtime = Fresh(true, true);
      FillAtlas(runtime);
      std::array<uint32_t, 256> slices = {};
      for (size_t leaf = 0; leaf < 256; ++leaf) TakeSlice(runtime, Texture(leaf), &slices[leaf]);
      for (size_t frame = 0; frame < unseen; ++frame) {
        for (size_t leaf = frame; leaf < 256; ++leaf) Draw(runtime, leaf, 100, slices[leaf]);
        if (frame < 60) Draw(runtime, 900, 100, slices[0]);  // the oldest slice's second mesh, seen longer
        Frame(runtime);
      }
      const auto draw_all = [&] {
        for (size_t leaf = unseen; leaf < 256; ++leaf) Draw(runtime, leaf, 100, slices[leaf]);
      };
      for (int frame = 0; frame < 20; ++frame) {
        draw_all();
        Frame(runtime);
      }
      while (runtime.frame % 64 != 5) {
        draw_all();
        Frame(runtime);
      }
      const size_t before = runtime.known.size();
      std::bitset<bridge::RT_ATLAS_SLICES> held_slices;
      for (const auto& [key, seen] : runtime.known) held_slices.set(seen.slice);
      const size_t spare = bridge::RT_ATLAS_SLICES - held_slices.count();
      const size_t needed = wanted - std::min(wanted, spare);
      draw_all();
      uint32_t slice = 0;
      for (size_t leaf = 0; leaf < wanted; ++leaf) TakeSlice(runtime, Texture(1000 + leaf), &slice);
      if (!asked) runtime.slices_wanted.clear();
      const uint32_t sent = Frame(runtime);
      draw_all();
      size_t taken = 0;
      bool clean = true;
      for (size_t leaf = 0; leaf < wanted; ++leaf) {
        if (!TakeSlice(runtime, Texture(1000 + leaf), &slice)) continue;
        ++taken;
        for (const auto& [key, drawn] : helper) {
          clean = clean && slices[key == 900 ? 0 : key] != slice;
        }
      }
      const size_t gone = before - runtime.known.size();
      *note += std::format("{} unseen, {} held by none, {} wanted: {} taken, {} meshes gone, sent {}{}; ", unseen, spare, wanted, taken, gone, sent, clean ? "" : ", A HELD SLICE GIVEN");
      bool same = runtime.known.size() == helper.size();
      for (const auto& [key, seen] : runtime.known) same = same && helper.contains(key);
      // The rest stays: the next frames send the whole time again.
      const uint32_t after = Frame(runtime);
      return taken == wanted && clean && same && gone >= needed && gone <= needed + (needed != 0 ? 1 : 0) && after == kept::KEPT_FOREVER;
    };
    std::string note;
    const bool one = run(true, 56, 1, &note);
    const bool five = run(true, 56, 5, &note);
    const bool many = run(true, 56, 40, &note);
    const bool spare = run(true, 156, 70, &note);
    const bool past_spare = run(true, 156, 120, &note);
    std::string fault_note;
    const bool fault = !run(false, 56, 1, &fault_note);
    Bar("C12", one && five && many && spare && past_spare, fault, note + "without the ask: " + fault_note);
  }

  // C16.
  const auto tree_known = [](bool row) {
    Runtime& runtime = Fresh(true, row);
    constexpr uint64_t TREE = 42;
    constexpr uint64_t SET = 4242;
    runtime.plants[77] = {.used_frame = runtime.frame, .read = true, .upright = false};
    runtime.cluster_meshes[SET].used_frame = runtime.frame;
    Draw(runtime, TREE);
    runtime.known[TREE].set_key = SET;
    for (int frame = 0; frame < 5000; ++frame) {
      if (frame % 500 == 0) runtime.new_static_time = 0;  // the 10 s report, whose walks erase
      Frame(runtime);
    }
    runtime.new_static_time = 0;
    Frame(runtime);
    const auto plant = runtime.plants.find(77);
    return plant != runtime.plants.end() && plant->second.read && !plant->second.upright && runtime.cluster_meshes.contains(SET) && runtime.known.contains(TREE)
           && helper.contains(TREE);
  };
  const bool tree = tree_known(true);
  Bar("C16", tree, !tree_known(false), tree ? "facts, set and mesh known after 5000 frames" : "forgotten");

  // C18.
  const auto second_battle = [](bool scene_release) {
    Runtime& runtime = Fresh(scene_release, true);
    if (!scene_release) core::internal::host.moving_indexed = nullptr;
    FillAtlas(runtime);
    for (uint64_t key = 0; key < 50; ++key) {
      uint32_t slice = 0;
      TakeSlice(runtime, Texture(key), &slice);
      Draw(runtime, key, 100, slice);
    }
    for (int frame = 0; frame < 200; ++frame) Frame(runtime);
    runtime.plants[1] = {};
    if (!scene_release) in_front = false;  // the loading screen's rule cannot see it
    for (int present = 0; present < 28; ++present) core::Update(settings);
    runtime.scene_tick -= 2000;
    core::Update(settings);
    core::Update(settings);
    if (!scene_release) runtime.scene_gone = false;
    const bool empty = runtime.known.empty() && runtime.atlas_slices.empty() && !runtime.kept_slices.any() && runtime.plants.empty() && runtime.kept.unseen == 0
                       && runtime.free_slices.size() == bridge::RT_ATLAS_SLICES;
    in_front = true;
    const uint32_t sent = Frame(runtime);
    return empty && sent == 1 && helper.empty();
  };
  Bar("C18", second_battle(true), !second_battle(false), "a loading screen between two battles");

  // C19: leaves 0 to 9 leave the view, then 20 solid houses, whose last frame is not traced; then a new leaf wants a slice.
  const auto lost_here = [](bool fault) {
    Runtime& runtime = Fresh(true, true);
    FillAtlas(runtime);
    std::array<uint32_t, 256> slices = {};
    for (size_t leaf = 0; leaf < 256; ++leaf) TakeSlice(runtime, Texture(leaf), &slices[leaf]);
    const auto draw_leaves = [&](size_t first) {
      for (size_t leaf = first; leaf < 256; ++leaf) Draw(runtime, leaf, 100, slices[leaf]);
    };
    const auto draw_houses = [&] {
      for (uint64_t house = 1000; house < 1020; ++house) Draw(runtime, house);
    };
    draw_leaves(0);
    draw_houses();
    Frame(runtime);
    const std::map<uint64_t, uint64_t> told = helper;
    draw_leaves(10);
    draw_houses();
    helper = told;
    runtime.scene_frame = runtime.frame;
    const uint64_t drawn = runtime.frame;
    core::Update(settings);  // no trace
    if (fault) {
      for (uint64_t house = 1000; house < 1020; ++house) runtime.known.at(house).frame = drawn;
    }
    for (int frame = 0; frame < 30; ++frame) {
      draw_leaves(10);
      Frame(runtime);
    }
    draw_leaves(10);
    uint32_t slice = 0;
    TakeSlice(runtime, Texture(5000), &slice);
    for (int frame = 0; frame < 5000; ++frame) {
      if (frame != 0) draw_leaves(10);
      Frame(runtime);
    }
    return static_cast<size_t>(std::ranges::count_if(runtime.known, [](const auto& entry) { return !helper.contains(entry.first); }));
  };
  const size_t lost = lost_here(false);
  const size_t lost_fault = lost_here(true);
  Bar("C19", lost == 0, lost_fault != 0, std::format("{} known here alone, {} with the fault", lost, lost_fault));

  // C21: 20 solid houses unseen for 1,000 frames come into view for one frame, which is not traced; leaves 0 to 9 are out of view since
  // 100 frames. Then a new leaf wants a slice: what is unseen for longer than one of those leaves goes. Fault: the houses keep the last traced frame.
  const auto seen_untraced = [](bool fault) {
    Runtime& runtime = Fresh(true, true);
    FillAtlas(runtime);
    std::array<uint32_t, 256> slices = {};
    for (size_t leaf = 0; leaf < 256; ++leaf) TakeSlice(runtime, Texture(leaf), &slices[leaf]);
    const auto draw_leaves = [&](size_t first) {
      for (size_t leaf = first; leaf < 256; ++leaf) Draw(runtime, leaf, 100, slices[leaf]);
    };
    const auto draw_houses = [&] {
      for (uint64_t house = 1000; house < 1020; ++house) Draw(runtime, house);
    };
    draw_houses();
    for (int frame = 0; frame < 1000; ++frame) {
      draw_leaves(frame < 900 ? 0 : 10);
      Frame(runtime);
    }
    const std::map<uint64_t, uint64_t> told = helper;
    draw_leaves(10);
    draw_houses();
    helper = told;
    runtime.scene_frame = runtime.frame;
    core::Update(settings);  // no trace
    if (fault) {
      for (uint64_t house = 1000; house < 1020; ++house) runtime.known.at(house).frame = runtime.traced_frame;
    }
    for (int frame = 0; frame < 30; ++frame) {
      draw_leaves(10);
      Frame(runtime);
    }
    draw_leaves(10);
    uint32_t slice = 0;
    TakeSlice(runtime, Texture(5000), &slice);
    for (int frame = 0; frame < 5000; ++frame) {
      if (frame != 0) draw_leaves(10);
      Frame(runtime);
    }
    return static_cast<size_t>(std::ranges::count_if(runtime.known, [](const auto& entry) { return !helper.contains(entry.first); }));
  };
  const size_t alone = seen_untraced(false);
  const size_t alone_fault = seen_untraced(true);
  Bar("C21", alone == 0, alone_fault != 0, std::format("{} known here alone, {} with the fault", alone, alone_fault));

  // C20: the row turned off in mid-battle: no slice is held any more, and the next report's walk gives them back.
  const auto turned_off = [](bool fault) {
    Runtime& runtime = Fresh(true, true);
    FillAtlas(runtime);
    uint32_t slice = 0;
    TakeSlice(runtime, Texture(1), &slice);
    Draw(runtime, 1, 100, slice);
    for (int frame = 0; frame < 4000; ++frame) Frame(runtime);
    const auto held = runtime.kept_slices;
    settings.keep_seen_casters = false;
    Frame(runtime);
    if (fault) runtime.kept_slices = held;
    runtime.new_static_time = 0;
    Frame(runtime);
    return held.any() && !runtime.kept_slices.any() && runtime.atlas_slices.empty();
  };
  Bar("C20", turned_off(false), !turned_off(true), "the row off in mid-battle: its slices free");

  // age.
  {
    const size_t past = past_their_time;
    Runtime& runtime = Fresh(true, false);
    Draw(runtime, 1);
    Frame(runtime);
    runtime.oldest_placed = uint64_t{1} << 62;
    runtime.oldest_other = uint64_t{1} << 62;
    for (int frame = 0; frame < 3700; ++frame) Frame(runtime);
    Bar("age", past == 0, past_their_time != past, std::format("{} meshes known past their time in all the frames above", past));
  }

  // wire: the lines of Trace and AtlasSlice that this test copies (they need the card), by the source itself.
  {
    std::ifstream stream(std::string(argv[1]) + "\\src\\games\\twattila\\rt_core.hpp");
    const std::string text((std::istreambuf_iterator<char>(stream)), {});
    const auto once = [&](const char* line) { return text.find(line) != std::string::npos && text.find(line) == text.rfind(line); };
    constexpr std::array WIRES = {
        "const uint32_t kept_frames = KeptFramesForSlices();", ".kept_frames = (runtime.scene_gone ? 1u : kept_frames),", "    FreeKeptSlices(kept_frames);",
        "((runtime.keep_seen && (host.moving_indexed != nullptr || host.unreal != nullptr || host.object_engine != nullptr)) ? dlaa_bridge::RT_SCENE_OWN_MOTION : 0u)",
        "seen.slice = (alpha_tested ? runtime.slices[index] : kept_casters::NO_SLICE);",
        "return runtime.kept_slices.test(used_slice) ? runtime.frame : runtime.slice_used[used_slice];",
        "        seen.set_key = set_key;", "seen.corners = (alpha_tested ? capture.vertex_count : 0u);", "seen.grass = (capture.flags & dlaa_bridge::RT_GRASS) != 0;",
    };
    // And the helper's, which card.cpp plays: the table's bits 64 and 128, the row's bit, the boxes' slot.
    std::ifstream helper_stream(std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp");
    const std::string helper_text((std::istreambuf_iterator<char>(helper_stream)), {});
    const auto helper_once = [&](const char* line) { return helper_text.find(line) != std::string::npos && helper_text.find(line) == helper_text.rfind(line); };
    constexpr std::array HELPER_WIRES = {
        "mesh->second.rested_frame = scene_frame;", "mesh->second.drawn_again = mesh->second.drawn_again || mesh->second.drawn_frame != scene_frame;",
        "(mesh.drawn_again ? 0u : 64u) | (mesh.rested_frame == scene_frame ? 128u : 0u);", "          mesh.drawn_again = true;", "record_blas_[mesh.record] &= ~uint64_t{64};",
        "(((shared.rt_scene_flags & dlaa_bridge::RT_SCENE_OWN_MOTION) != 0) ? 8u : 0u)",
        "const bool too_many = (shared.rt_scene_flags & dlaa_bridge::RT_SCENE_OWN_MOTION) != 0 && placed_written_ > placed_capacity_ / 2;",
        "camera_cut ? 0u : (too_many ? std::min(kept_frames, RECENT_FRAMES) : kept_frames),",
        "SetComputeRootShaderResourceView(ROOT_POSITIONS, kept_boxes_->GetGPUVirtualAddress());",
        "SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DESCS, kept_boxes_->GetGPUVirtualAddress());",
    };
    Bar("wire", std::ranges::all_of(WIRES, once) && std::ranges::all_of(HELPER_WIRES, helper_once),
        !once(".kept_frames = (runtime.scene_gone ? 1u : runtime.kept_frames),") && !helper_once("(mesh.rested_frame == scene_frame ? 0u : 128u)"),
        "Trace's, Capture's, AtlasSlice's and the helper's own lines");
  }

  // sky.
  const auto number_before = [&](const char* file, const std::string& start, const std::string& end) {
    std::ifstream stream(std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper\\" + file);
    const std::string text((std::istreambuf_iterator<char>(stream)), {});
    const size_t at = text.find(start);
    if (at == std::string::npos || text.find(end, at) == std::string::npos) return -1.0;
    return std::atof(text.c_str() + at + start.size());
  };
  const double mark = number_before("rt_path.hlsli", "static const float GI_SKY_DISTANCE = ", ";");
  const double share = number_before("rt_gi_bridge.hlsli", "return sample_distance > ", "f * GI_SKY_DISTANCE;");
  Bar("sky", share > 0.0 && 30000.0 <= share * mark && mark > share * mark, 30000.0 > 0.5 * mark, std::format("sky past {:.0f} m of {:.0f} m", share * mark, mark));

  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
