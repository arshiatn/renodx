/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Keep Buildings and Trees Out of View (R-2508), the add-on's half on the processor: twattila/rt_core.hpp's own Update
// over a known scene put into its runtime (no device, no helper: a trace is played by the helper's own release rule, rt_d3d12.hpp "Meshes unseen for long"), and kept_casters.hpp alone.
// Bars (written before any run) and, with each, the planted fault that must fail it:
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
//   C16 a tree unseen for 5,000 frames, then seen: its facts, its cluster set and itself still known: the same key, nothing
//       captured again. Fault: the row off.
//   C18 a second battle after a loading screen: nothing known, the helper told to drop all. Fault: the loading
//       screen's rule off.
//   C19 houses drawn up to a load behind another window and in the first frame after it, which is not traced: 1,000 frames later no mesh
//       is known here that the helper let go. Fault: the houses' frame as drawn.
//   C21 houses out of view for 100 frames before such a load come into view in the second frame after it, which is not traced: none known
//       here that the helper let go. Fault: they keep the last traced frame.
//   age every frame of every bar above: no mesh known past its time (the walk is left out while none can be). Fault: that
//       frame found too late.
//   wire Trace's lines that this test copies stand in rt_core.hpp as copied.
//   sky a wall 30 km off is no sky for the bounce's reuse, the sky mark is (rt_gi_bridge.hlsli's and rt_path.hlsli's own
//       numbers). Fault: half the mark's distance.
// tests.exe <repository>
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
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

static void Draw(Runtime& runtime, uint64_t key, uint32_t triangles = 100) {
  auto& seen = runtime.known[key];
  seen.Drawn(runtime.frame);
  seen.triangles = triangles;
  seen.placed_mesh = true;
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
  const uint32_t sent = (runtime.scene_gone ? 1u : runtime.kept_frames);
  std::erase_if(helper, [&](const auto& entry) { return entry.second + (sent != 0 ? sent : core::internal::RELEASE_FRAMES) < runtime.frame; });
  runtime.scene_gone = false;
  runtime.traced_frame = runtime.frame;
  core::Update(settings);
  past_their_time += PastTheirTime(runtime);
  return sent;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  bridge::bridge.ray_tracing = true;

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
        for (const auto& [drawn, corners] : placed) meshes.push_back({.frame = drawn, .triangles = 2000, .corners = static_cast<uint32_t>(corners)});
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
        seen.corners = seen.triangles * 3;
        seen.grass = mesh % 5 == 0;
      }
      std::vector<kept::Mesh> meshes;
      for (const auto& [key, seen] : runtime.known) {
        if (seen.placed_mesh) meshes.push_back({.frame = seen.frame, .triangles = seen.triangles, .corners = seen.corners, .grass = seen.grass});
      }
      ++runtime.frame;
      const uint32_t expected = (rows == 3 ? old_frames(runtime) : 0u);
      const uint32_t with_new_limits = (rows == 3 ? kept::Fit(&meshes, runtime.frame, kept::SEEN_LIMITS).frames : 0u);
      --runtime.frame;
      core::Update(settings);
      unequal += (runtime.kept_frames != expected || runtime.keep_seen) ? 1 : 0;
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
    for (uint64_t key = 0; key < 50; ++key) Draw(runtime, key);
    for (int frame = 0; frame < 200; ++frame) Frame(runtime);
    runtime.plants[1] = {};
    if (!scene_release) in_front = false;  // the loading screen's rule cannot see it
    for (int present = 0; present < 28; ++present) core::Update(settings);
    runtime.scene_tick -= 2000;
    core::Update(settings);
    core::Update(settings);
    if (!scene_release) runtime.scene_gone = false;
    const bool empty = runtime.known.empty() && runtime.plants.empty() && runtime.kept.unseen == 0;
    in_front = true;
    const uint32_t sent = Frame(runtime);
    return empty && sent == 1 && helper.empty();
  };
  Bar("C18", second_battle(true), !second_battle(false), "a loading screen between two battles");

  // C19, C21: ten trees always in view, 20 houses, a load behind another window (2 s without the scene).
  const auto draw_all = [](Runtime& runtime, bool houses) {
    for (uint64_t tree = 0; tree < 10; ++tree) Draw(runtime, tree);
    for (uint64_t house = 1000; houses && house < 1020; ++house) Draw(runtime, house);
  };
  const auto frames = [&](Runtime& runtime, int count, bool houses) {
    for (int frame = 0; frame < count; ++frame) {
      draw_all(runtime, houses);
      Frame(runtime);
    }
  };
  const auto load = [](Runtime& runtime) {
    in_front = false;
    for (int present = 0; present < 40; ++present) core::Update(settings);
    runtime.scene_tick -= 2000;
    in_front = true;
  };
  // A frame with everything in view that the helper never hears of.
  const auto untraced = [&](Runtime& runtime) {
    const std::map<uint64_t, uint64_t> told = helper;
    draw_all(runtime, true);
    helper = told;
    runtime.scene_frame = runtime.frame;
    core::Update(settings);
  };
  const auto known_here_alone = [](const Runtime& runtime) {
    return static_cast<size_t>(std::ranges::count_if(runtime.known, [](const auto& entry) { return !helper.contains(entry.first); }));
  };
  const auto lost_here = [&](bool fault) {
    Runtime& runtime = Fresh(true, true);
    frames(runtime, 100, true);
    load(runtime);
    const uint64_t drawn = runtime.frame;
    untraced(runtime);
    if (fault) {
      for (uint64_t house = 1000; house < 1020; ++house) runtime.known.at(house).frame = drawn;
    }
    frames(runtime, 1000, false);
    return known_here_alone(runtime);
  };
  const size_t lost = lost_here(false);
  const size_t lost_fault = lost_here(true);
  Bar("C19", lost == 0, lost_fault != 0, std::format("{} known here alone, {} with the fault", lost, lost_fault));

  const auto seen_untraced = [&](bool fault) {
    Runtime& runtime = Fresh(true, true);
    frames(runtime, 1, true);
    frames(runtime, 100, false);
    load(runtime);
    frames(runtime, 1, false);
    untraced(runtime);
    if (fault) {
      for (uint64_t house = 1000; house < 1020; ++house) runtime.known.at(house).frame = runtime.traced_frame;
    }
    frames(runtime, 1000, false);
    return known_here_alone(runtime);
  };
  const size_t alone = seen_untraced(false);
  const size_t alone_fault = seen_untraced(true);
  Bar("C21", alone == 0, alone_fault != 0, std::format("{} known here alone, {} with the fault", alone, alone_fault));

  // room (R-3017): what goes for the meshes that wait: the oldest, no more than is missing, nothing seen within UNSEEN_FRAMES.
  {
    constexpr uint64_t NOW = 1000;
    // Twenty, the newest first, each last drawn eight frames after the next one; the two newest are seen.
    const auto gone = [](const kept::Missing& missing, uint64_t* before) {
      std::vector<kept::Mesh> meshes;
      for (uint64_t index = 0; index < 20; ++index) meshes.push_back({.frame = NOW - (index * 8), .triangles = 100, .corners = (index % 2 == 0 ? 300u : 0u), .grass = index == 19});
      *before = kept::DrawnBeforeForRoom(&meshes, missing, NOW);
      return static_cast<uint64_t>(std::ranges::count_if(meshes, [&](const kept::Mesh& mesh) { return mesh.frame < *before; }));
    };
    struct Case {
      const char* what;
      kept::Missing missing;
      uint64_t gone;
    };
    std::string note;
    bool pass = true;
    // Of the eighteen unseen the oldest (index 19) has no corners, the next one 300.
    for (const Case& each : {Case{"nothing", {}, 0}, Case{"meshes", {.meshes = 3}, 3}, Case{"triangles", {.triangles = 450}, 5}, Case{"corners", {.corners = 301}, 4},
                             Case{"all three", {.meshes = 2, .triangles = 100, .corners = 900}, 6}, Case{"more than is unseen", {.meshes = 500}, 18}}) {
      uint64_t before = 0;
      const uint64_t went = gone(each.missing, &before);
      pass = pass && went == each.gone && (each.gone == 0) == (before == 0) && before <= NOW - kept::UNSEEN_FRAMES;
      note += std::format("{}{}: {}", note.empty() ? "" : ", ", each.what, went);
    }
    uint64_t before = 0;
    Bar("room", pass, gone({.meshes = 4}, &before) != 3, "gone for " + note);
  }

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

  // wire: the lines of Trace that this test copies (they need the card), by the source itself.
  {
    std::ifstream stream(std::string(argv[1]) + "\\src\\games\\twattila\\rt_core.hpp");
    const std::string text((std::istreambuf_iterator<char>(stream)), {});
    const auto once = [&](const char* line) { return text.find(line) != std::string::npos && text.find(line) == text.rfind(line); };
    constexpr std::array WIRES = {
        ".kept_frames = (runtime.scene_gone ? 1u : runtime.kept_frames),",
        "((runtime.keep_seen && (host.moving_indexed != nullptr || host.unreal != nullptr || host.object_engine != nullptr)) ? dlaa_bridge::RT_SCENE_OWN_MOTION : 0u)",
        "seen.mask = (masked ? runtime.masks[index] : Mask{});",
        "        seen.set_key = set_key;", "seen.corners = (masked ? capture.vertex_count : 0u);", "seen.grass = (capture.flags & dlaa_bridge::RT_GRASS) != 0;",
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
        "const uint32_t frames_unseen = camera_cut ? 0u : (too_many ? std::min(kept_frames, RECENT_FRAMES) : kept_frames);",
        "SetComputeRootShaderResourceView(ROOT_POSITIONS, kept_boxes_->GetGPUVirtualAddress());",
        "SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DESCS, kept_boxes_->GetGPUVirtualAddress());",
    };
    Bar("wire", std::ranges::all_of(WIRES, once) && std::ranges::all_of(HELPER_WIRES, helper_once),
        !once(".kept_frames = (runtime.scene_gone ? 1u : kept_frames),") && !helper_once("(mesh.rested_frame == scene_frame ? 0u : 128u)"),
        "Trace's, Capture's and the helper's own lines");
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
