/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Keep Buildings and Trees Out of View (R-2508), the helper's half on the card: rt_kept_boxes.cs_6_5.hlsl and
// rt_place.cs_6_5.hlsl themselves over synthetic frames (recordings have one still camera), bound as rt_d3d12.hpp binds them.
// The test plays the game and the helper: which meshes a frame draws (their exact box against the view), the records' table,
// the jobs. Ray structures are built and traced for the bars scratch, rays and ordr alone (scratch.hpp; `kept_card scratch`: these three alone).
// Bars (written before any run) and, with each, the planted fault that must fail it:
//   box  200 meshes with left-out triangles in them: the smallest and largest corner in the mesh's own space equal the processor's,
//        bit for bit where its first instance stands at the world's origin, within 2 mm where it is turned and stands up to 4 km
//        off; a dynamic capture writes none. Faults: the left-out triangles counted; the box round the turned instance.
//   view 20,000 random boxes in 100 views against an exact processor answer (the box's faces clipped by the view, in doubles):
//        none different, but those whose answer changes with the box 0.1 % larger or smaller. Fault: the view's five normals alone.
//   C1   a street of 200 meshes, each turned its own way and captured where it stands, ten turned houses of one more mesh and 100
//        equal stakes 1 m apart leaves the view as the camera turns; 5,000 frames away: the
//        instance list equals the whole street's (count and rows). Faults: 300 frames; the neighbours' "moved" rule; the boxes round the turned first instances.
//   C2   in view and not drawn for more than 8 frames, its mesh drawn elsewhere and its turn come: 0. Fault: the in-view rule off.
//   back a house 5,000 frames out of view comes back while its mesh rests its turn: one instance in every frame; of two of one mesh
//        the fallen one goes at the turn. Fault: the rest not told.
//   C3   an object moves while drawn: its old place gone in that frame. Fault: it rests its turn (PLACE_TURNS).
//   C11  two meshes at one origin, one of them alone in the picture: both stay. Fault: one_at_a_place sent.
//   C13  a long wall removed in view, its origin 20 m outside the picture: gone. Fault: the origin test.
//   C14  the same wall wholly outside the view: stays. Fault: the box test turned round.
//   A6   Unreal's view, which has no far plane: a tree drawn 600 frames behind a wall stays; out of view 1,200 frames it stays; taken
//        away in view it is gone in the next frame; another level of detail drawn in its place while its foot is outside the picture
//        and its crown inside: that level alone; at a camera cut (recent frames 0) what is unseen is gone. Faults: no far plane
//        known; the foot in place of the box; the cut not told.
//   C15  an engine that moves, then leaves the view: nothing on its way, gone after 300 frames. Fault: its mark not sent.
//   C17  a mesh drawn in one frame alone: gone after 300 frames. Fault: not told.
//   C18  a new battle (kept frames 1): nothing of the old one. Fault: the old number.
//   nobox a mesh without a box (every mesh of a recording): gone in view by its origin, kept behind the camera. Fault: never in view.
//   key  two meshes at two places whose keys have the same first 32 bits (record 333 at 971.24, 83.54, 90.41 m, 2988 at 363.85,
//        91.32, -368.84 m): both are placed, in the frame that draws them and kept after it. Faults: the first half alone asked;
//        rt_place as it was with one half.
//   sway Swaying Shadows Range 50 m, Off-Screen Sway off, a tree and a grass draw with swaying copies at 30 and 90 m (the tree also 30 m
//        deep, 39 m outside the picture): the tree's and the grass's placed copies hidden at 30 m alone; with the trees' bit every tree
//        hidden, the grass as before. Fault: the bit not heard.
//   cloth an awning (cloth in one place by a picture), a sail, a house and a tree behind the camera, in the frame that draws them and
//        5,000 frames later: masks 03, 01, 01 and 04, both times. Faults: 02 left out where it is drawn, where it is kept; 02 without 01.
//   off  2,400 random frames without the row: the same list, byte for byte, as rt_place made before the row (shaders.py BASE),
//        with the key's first half alone; with the whole key too, but for the objects BASE lost to that half: none of their mesh
//        drawn within a cell of them, and one drawn elsewhere whose cell has the same first half, in the frame that lost them. (The whole key came after this
//        bar was written; BASE has the half.) Faults: the table's bit 64 or 128 heard without the row; the neighbours' "moved" rule
//        deaf to six of its nine cells.
//   scratch  the placing's scratch is the top level's build's (rt_place_scratch.hpp). 12 frames, their scratch full of noise before each: the instance
//        list and the top level's own bytes (D3D12 writes the structure out) are those of a placing and a build with a scratch each, which two runs of
//        that give alike; the placing alone leaves every byte behind PlaceScratchBytes as it was; the buffer is never smaller than the placing's
//        part, whatever a driver answers. Faults: the keys' second halves not cleared (the noise is read); half the bytes given to the placing.
//        D3D12 does not promise equal bytes of two such structures (Raytracing.md:2064-2066), so a control goes first: one list built twice over the
//        same scratch. Only when those two are byte for byte the same are the top levels judged by their bytes; else the bar says "not judged"
//        of them, and `rays` and `ordr` judge the structures alone.
//   rays  all that `scratch` asks, but for the bytes: in their place what rays find in both top levels, frame by frame, three rays an
//        instance and 8,192 over the whole ground: the nearest hit by the instance's group and flags, and every hit, instance, ID, frame, side, distance
//        and barycentrics, bit for bit; and each instance is hit where the list has it, in every run, so that two structures with the same mistake in a
//        listed instance do not pass. Faults, with those of `scratch`: one instance moved by 1 mm; one left out (its own three rays, and no others, miss
//        it); two exchanged; one that is in no list; one in another group; one without CULL_DISABLE; one without FORCE_OPAQUE. The unchanged list built
//        the faults' way: no ray differs.
//   ordr  each ray's hits come in the same order in both (Raytracing.md:2070-2073). Fault: every ray's first two hits exchanged.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "test/tw_device.hpp"
#include "test/tw_kept_casters/place_card.hpp"
#include "test/tw_kept_casters/scratch.hpp"

#include "kept_boxes.h"
#include "kept_boxes_all.h"
#include "kept_boxes_next.h"
#include "kept_boxes_world.h"
#include "place.h"
#include "place_before.h"
#include "place_cloth_alone.h"
#include "place_cloth_drawn.h"
#include "place_cloth_kept.h"
#include "place_five_axes.h"
#include "place_half_key.h"
#include "place_moved_missed.h"
#include "place_no_box.h"
#include "place_no_far.h"
#include "place_old_checks.h"
#include "place_once_without.h"
#include "place_rest_without.h"
#include "place_sway_unheard.h"
#include "place_turned.h"
#include "place_world.h"
#include "top_rays.h"

using Microsoft::WRL::ComPtr;
using namespace place_card;

static int failures = 0;
static void Bar(const char* name, bool pass, bool fault_fails, const std::string& note) {
  std::printf("%-4s %s; fault %s. %s\n", name, pass ? "PASS" : "FAIL", fault_fails ? "caught" : "NOT CAUGHT", note.c_str());
  failures += (pass && fault_fails) ? 0 : 1;
}

// scratch, rays, ordr.
static void ScratchBars() {
  using twattila::dlaa_helper::PlaceScratchBytes;
  using twattila::dlaa_helper::TopScratchBytes;
  ScratchCard shared(TOP_RAYS);
  const auto shared_boxes = shared.Pipeline(KEPT_BOXES);
  const auto shared_place = shared.Pipeline(PLACE);
  const ScratchRun apart = RunScratch(&shared, shared_boxes.Get(), shared_place.Get(), false, ScratchTop::APART);
  const size_t of_the_driver = shared.BytesOfTheDriver();
  // The last frame's list, once as it is and once with each fault; the instance in its middle.
  const size_t listed = apart.scenes.back().size();
  const size_t middle = listed / 2;
  const auto apart_from_last = [&](const std::vector<RayFinds>& finds, bool in_turn) { return RaysApart(finds, apart.finds.back(), in_turn); };
  const std::vector<RayFinds> as_it_is = shared.FindsAfter([](std::span<Desc>) {});
  const size_t unchanged = apart_from_last(as_it_is, false);
  const size_t unchanged_in_turn = apart_from_last(as_it_is, true);
  const std::vector<RayFinds> exchanged_hits = shared.Finds(true);
  const size_t moved = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) { descs[middle].rows[3] += 0.001f; }), false);
  const std::vector<RayFinds> without_middle = shared.FindsAfter([&](std::span<Desc> descs) { descs[middle].blas = 0; });
  const size_t left_out = apart_from_last(without_middle, false);
  const auto own_missed = std::ranges::count_if(std::span(without_middle).first(listed * 3), [](const RayFinds& ray) { return ray.own == 0; });
  const size_t exchanged = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) { std::swap(descs[middle], descs[middle + 1]); }), false);
  const size_t unlisted = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) {
                                            descs[listed] = descs[middle];
                                            descs[listed].rows[3] += (descs[middle].rows[3] < 0.f ? 7.f : -7.f);
                                          }),
                                          false);
  const size_t other_group = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) { descs[middle].id_and_mask ^= 0x05000000u; }), false);
  const size_t culled = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) { descs[middle].frame_and_flags &= ~0x01000000u; }), false);
  const size_t not_opaque = apart_from_last(shared.FindsAfter([&](std::span<Desc> descs) { descs[middle].frame_and_flags &= ~0x04000000u; }), false);
  const ScratchRun apart_again = RunScratch(&shared, shared_boxes.Get(), shared_place.Get(), true, ScratchTop::APART);
  const ScratchRun together = RunScratch(&shared, shared_boxes.Get(), shared_place.Get(), true, ScratchTop::SHARED);
  const ScratchRun old_checks = RunScratch(&shared, shared_boxes.Get(), shared.Pipeline(PLACE_OLD_CHECKS).Get(), true, ScratchTop::NONE);
  RunScratch(&shared, shared_boxes.Get(), shared_place.Get(), true, ScratchTop::NONE);
  const bool behind_stands = shared.StandsFrom(PlaceScratchBytes(CAPACITY));
  const bool half_stands = shared.StandsFrom(PlaceScratchBytes(CAPACITY) / 2);
  std::string answers;
  bool large_enough = true;
  for (const uint32_t capacity : {1024u, 32768u, 524288u, 8388608u}) {
    const uint64_t answer = shared.DriversAnswer(capacity);
    large_enough = large_enough && TopScratchBytes(answer, capacity) >= std::max(answer, PlaceScratchBytes(capacity)) && TopScratchBytes(0, capacity) >= PlaceScratchBytes(capacity);
    answers += std::format("{}{}: build {:.2f}, placing {:.2f}", answers.empty() ? "" : "; ", capacity, static_cast<double>(answer) / (1 << 20), static_cast<double>(PlaceScratchBytes(capacity)) / (1 << 20));
  }
  std::printf("scratch, told beside the bar: the instance lists alike: apart twice %s, together %s; bytes of the top levels that differ, a frame each: apart twice %s; together %s; "
              "one list built twice over the same scratch: %zu of %zu\n",
              apart.SameScenes(apart_again) ? "true" : "false", apart.SameScenes(together) ? "true" : "false", apart.TopsAgainst(apart_again).c_str(),
              apart.TopsAgainst(together).c_str(), of_the_driver, apart.tops.back().size());
  const bool bytes_judged = of_the_driver == 0;
  Bar("scratch", apart.SameScenes(apart_again) && apart.SameScenes(together) && (!bytes_judged || (apart == apart_again && together == apart)) && behind_stands && large_enough
                     && apart.Instances() > 50000 && apart.tops[10] != apart.tops[11],
      !old_checks.SameScenes(apart) && !half_stands,
      std::format("{}{} instances and {} bytes of the last top level alike: apart twice {}, together {}; behind the placing's bytes {}; old keys read: {} instances; half the bytes: {}. MB by capacity: {}",
                  bytes_judged ? "" : "bytes not judged: one list twice differs. ", apart.Instances(), apart.tops.back().size(), apart == apart_again, together == apart, behind_stands ? "untouched" : "WRITTEN", old_checks.Instances(),
                  half_stands ? "enough" : "written past", answers));

  const size_t rays_twice = apart.RaysAgainst(apart_again, false);
  const size_t rays_together = apart.RaysAgainst(together, false);
  const bool lists_alike = apart.SameScenes(apart_again) && apart.SameScenes(together);
  const bool as_listed = apart.FindsItsList() && apart_again.FindsItsList() && together.FindsItsList();
  size_t rays = 0;
  for (const auto& finds : apart.finds) rays += finds.size();
  Bar("rays", lists_alike && rays_twice == 0 && rays_together == 0 && as_listed && unchanged == 0 && behind_stands && large_enough && apart.Instances() > 50000 && listed + 1 < CAPACITY
                  && RaysApart(apart.finds[10], apart.finds[11], false) != 0,
      moved != 0 && left_out != 0 && own_missed == 3 && exchanged != 0 && unlisted != 0 && other_group != 0 && culled != 0 && not_opaque != 0 && !old_checks.SameScenes(apart) && !half_stands,
      std::format("lists alike: {}; of {} rays differ: apart twice {}, together {}; each instance hit where its list has it: {}; the last list built once more: {}. Of {} rays differ with one "
                  "instance moved by 1 mm {}, left out {} (aimed rays that miss their own: {}), two exchanged {}, one in no list {}, one in another group {}, without CULL_DISABLE {}, without FORCE_OPAQUE {}",
                  lists_alike, rays, rays_twice, rays_together, as_listed, unchanged, apart.finds.back().size(), moved, left_out, own_missed, exchanged, unlisted, other_group, culled, not_opaque));
  const size_t turn_twice = apart.RaysAgainst(apart_again, true);
  const size_t turn_together = apart.RaysAgainst(together, true);
  Bar("ordr", turn_twice == 0 && turn_together == 0 && unchanged_in_turn == 0, apart_from_last(exchanged_hits, false) == 0 && apart_from_last(exchanged_hits, true) != 0,
      std::format("of {} rays whose hits come in another order: apart twice {}, together {}; the last list built once more: {} of {}; {} with the first two hits exchanged", rays,
                  turn_twice, turn_together, unchanged_in_turn, apart.finds.back().size(), apart_from_last(exchanged_hits, true)));
#if defined(KEPT_DEBUG_LAYER)
  const size_t errors = shared.LayerErrors();
  std::printf("debug layer: %zu errors\n", errors);
  failures += (errors == 0) ? 0 : 1;
#endif
}

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "scratch") == 0) {
    ScratchBars();
    std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
  }
  Card card;
  const auto boxes_kernel = card.Pipeline(KEPT_BOXES);
  const auto boxes_all = card.Pipeline(KEPT_BOXES_ALL);
  const auto boxes_next = card.Pipeline(KEPT_BOXES_NEXT);
  const auto boxes_world = card.Pipeline(KEPT_BOXES_WORLD);
  const auto place = card.Pipeline(PLACE);
  const auto turned = card.Pipeline(PLACE_TURNED);
  const auto place_world = card.Pipeline(PLACE_WORLD);
  const auto five_axes = card.Pipeline(PLACE_FIVE_AXES);
  const auto no_far = card.Pipeline(PLACE_NO_FAR);
  std::mt19937 random(2508);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };

  // box.
  {
    std::vector<Mesh> meshes(200);
    std::vector<std::vector<std::array<float, 4>>> corners(meshes.size());
    std::vector<std::array<float, 8>> expected(meshes.size());
    for (uint32_t index = 0; index < meshes.size(); ++index) {
      meshes[index].record = index;
      const bool stands_off = index % 2 != 0;
      if (stands_off) meshes[index].build = Place(uniform(-4000.0, 4000.0), uniform(0.0, 200.0), uniform(-4000.0, 4000.0), uniform(-3.1, 3.1), uniform(0.5, 2.0));
      const Vector middle = {uniform(-30.0, 30.0), uniform(-5.0, 30.0), uniform(-30.0, 30.0)};
      const size_t triangles = 1 + (random() % (index % 10 == 0 ? 3000 : 90));
      std::array<float, 3> low = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
      std::array<float, 3> high = {-low[0], -low[1], -low[2]};
      bool any = false;
      for (size_t triangle = 0; triangle < triangles; ++triangle) {
        const bool left_out = random() % 5 == 0;
        for (size_t corner = 0; corner < 3; ++corner) {
          std::array<float, 4> position = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            position[axis] = left_out ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(middle[axis] + uniform(-20.0, 20.0));
            if (!left_out) {
              low[axis] = std::min(low[axis], position[axis]);
              high[axis] = std::max(high[axis], position[axis]);
            }
          }
          any = any || !left_out;
          corners[index].push_back(position);
        }
      }
      corners[index] = Captured(std::move(corners[index]), meshes[index].build);
      if (any) expected[index] = {low[0], low[1], low[2], 1.f, high[0], high[1], high[2], static_cast<float>(triangles)};  // all of the mesh's, the left-out ones too (rt_fire_inputs.hlsli)
    }
    const auto wrong = [&](ID3D12PipelineState* kernel) {
      card.Clear();
      card.Build(meshes, corners, kernel);
      const std::vector<uint8_t> made = card.Boxes(static_cast<uint32_t>(meshes.size()));
      size_t count = 0;
      for (size_t index = 0; index < meshes.size(); ++index) {
        std::array<float, 8> box = {};
        std::memcpy(box.data(), made.data() + (index * 32), 32);
        const bool same = (index % 2 == 0) ? std::memcmp(box.data(), expected[index].data(), 32) == 0
                                           : std::ranges::equal(box, expected[index], [](float a, float b) { return std::abs(a - b) <= 0.002f; });
        count += same ? 0 : 1;
      }
      return count;
    };
    const size_t own = wrong(boxes_kernel.Get());
    const size_t all = wrong(boxes_all.Get());
    const size_t next = wrong(boxes_next.Get());
    const size_t world = wrong(boxes_world.Get());
    card.Clear();
    card.Build(meshes, corners, boxes_kernel.Get(), 8 | 2);
    const std::vector<uint8_t> dynamic = card.Boxes(200);
    const bool none = std::ranges::all_of(dynamic, [](uint8_t byte) { return byte == 0; });
    Bar("box", own == 0 && none, all != 0 && next != 0 && world != 0, std::format("{} of 200 wrong, {} with the left-out triangles, {} by the next corners, {} round the turned instance; dynamic captures: {}", own, all, next, world, none ? "none" : "WRITTEN"));
  }

  // view.
  {
    std::vector<Mesh> meshes(200);
    std::vector<std::vector<std::array<float, 4>>> corners;
    for (uint32_t index = 0; index < meshes.size(); ++index) {
      meshes[index].record = index;
      for (size_t axis = 0; axis < 3; ++axis) {
        // A third of the meshes flat or long: walls, planks.
        const double half = std::exp(uniform(std::log(0.02), std::log(40.0)));
        const double middle = uniform(-30.0, 30.0);
        meshes[index].box.low[axis] = static_cast<float>(middle - half);
        meshes[index].box.high[axis] = static_cast<float>(middle + half);
      }
      corners.push_back(Corners(meshes[index].box));
    }
    card.Clear();
    card.Build(meshes, corners, boxes_kernel.Get());
    size_t asked = 0;
    size_t in_view = 0;
    size_t edge = 0;
    std::array<size_t, 2> wrong = {};
    uint32_t frame = 100;
    for (size_t round = 0; round < 100; ++round) {
      const Vector at = {uniform(-4000.0, 4000.0), uniform(2.0, 200.0), uniform(-4000.0, 4000.0)};
      const double yaw = uniform(-3.1, 3.1);
      const double pitch = uniform(-1.2, 0.6);
      const double tan_half_up = uniform(0.2, 0.6);
      const double near_plane = (round % 2 == 0 ? 1.0 : 0.3);
      const View view = MakeView(at, yaw, pitch, tan_half_up, 16.0 / 9.0, near_plane, round % 3 == 0 ? 600.0 : 8000.0, round % 4 == 3);
      const Vector forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
      const Vector right = {std::cos(yaw), 0.0, -std::sin(yaw)};
      const Vector up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]), (forward[0] * right[1]) - (forward[1] * right[0])};
      std::vector<Draw> draws(meshes.size());
      for (size_t index = 0; index < meshes.size(); ++index) {
        draws[index].mesh = &meshes[index];
        for (size_t instance = 0; instance < 1; ++instance) {
          const double depth = (random() % 4 == 0 ? uniform(-60.0, 30.0) : uniform(1.0, 900.0));
          const double wide = (std::abs(depth) * tan_half_up * 16.0 / 9.0 * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
          const double high = (std::abs(depth) * tan_half_up * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
          const Vector p = Along(Along(Along(at, forward, depth), right, wide), up, high);
          draws[index].places.push_back(Place(p[0], p[1], p[2], uniform(-3.1, 3.1), uniform(0.5, 2.0)));
        }
      }
      for (size_t arm = 0; arm < 2; ++arm) {
        card.Frame(place.Get(), frame, draws, nullptr, 1, OWN_MOTION);  // these alone: whatever was before is too old
        const std::vector<Desc> before = card.Scene();
        card.Frame(arm == 0 ? place.Get() : five_axes.Get(), frame + 5, {}, &view, FOREVER, OWN_MOTION);
        std::map<std::pair<uint32_t, std::array<uint32_t, 12>>, size_t> stayed;
        for (const Desc& desc : card.Scene()) ++stayed[{desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows)}];
        for (const Desc& desc : before) {
          const Box& box = meshes[desc.Record()].box;
          const bool meets = Meets(box, desc.rows, view, 1.0);
          if (meets != Meets(box, desc.rows, view, 1.001) || meets != Meets(box, desc.rows, view, 0.999)) {
            edge += (arm == 0 ? 1 : 0);
            continue;
          }
          const bool gone = !stayed.contains({desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows)});
          asked += (arm == 0 ? 1 : 0);
          in_view += (arm == 0 && meets) ? 1 : 0;
          wrong[arm] += (gone != meets) ? 1 : 0;
        }
        frame += 10;
      }
    }
    Bar("view", wrong[0] == 0 && asked > 19000 && in_view > 2000 && asked - in_view > 2000, wrong[1] != 0,
        std::format("{} of {} wrong ({} in view, {} on the edge), {} with five axes", wrong[0], asked, in_view, edge, wrong[1]));
  }

  // The street: C1, C2, C18.
  const Box house = {.low = {-4.f, 0.f, -4.f}, .high = {4.f, 7.f, 4.f}};
  const Box stake = {.low = {-0.1f, 0.f, -0.1f}, .high = {0.1f, 2.f, 0.1f}};
  std::vector<Mesh> street(202);
  std::vector<std::vector<Rows>> street_places(street.size());
  std::vector<std::vector<std::array<float, 4>>> street_corners;
  for (uint32_t index = 0; index < street.size(); ++index) {
    street[index].record = index + 1;
    street[index].box = (index == 200 ? stake : house);
    if (index < 200) street_places[index].push_back(Place((index % 2 == 0) ? -12.0 : 12.0, 0.0, 10.0 + (index * 5.0), index * 0.1));
  }
  for (int number = 0; number < 10; ++number) street_places[201].push_back(Place((number % 2 == 0) ? -26.0 : 26.0, 0.0, 60.0 + (number * 20.0), 0.4 + (number * 0.7)));
  for (int number = 0; number < 100; ++number) street_places[200].push_back(Place(-5.0, 0.0, 5.0 + number));
  // Captured where the first instance of each stands.
  for (size_t index = 0; index < street.size(); ++index) {
    street[index].build = street_places[index][0];
    street_corners.push_back(Captured(Corners(street[index].box), street[index].build));
  }
  const auto camera = [](double degrees) { return MakeView({0.0, 2.0, -15.0}, degrees * 3.14159265358979 / 180.0, 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0); };
  // What the game draws: a hundredth more than what the view meets (its culling volumes are larger than the boxes).
  const auto drawn_in = [&](const View& view) {
    std::vector<Draw> draws;
    for (size_t index = 0; index < street.size(); ++index) {
      Draw draw = {.mesh = &street[index]};
      for (const Rows& at : street_places[index]) {
        if (Meets(street[index].box, at, view, 1.01)) draw.places.push_back(at);
      }
      if (!draw.places.empty()) draws.push_back(std::move(draw));
    }
    return draws;
  };
  using Listed = std::vector<std::pair<uint32_t, std::array<uint32_t, 12>>>;
  const auto listed = [](const std::vector<Desc>& scene) {
    Listed list;
    for (const Desc& desc : scene) list.emplace_back(desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows));
    std::ranges::sort(list);
    return list;
  };
  const auto away = [&](uint32_t recent_frames, uint32_t flags, Listed* whole, bool world_boxes = false) {
    ID3D12PipelineState* kernel = (world_boxes ? place_world.Get() : place.Get());
    card.Clear();
    card.Build(street, street_corners, world_boxes ? boxes_world.Get() : boxes_kernel.Get());
    uint32_t frame = 1000;
    View view = camera(0.0);
    card.Frame(kernel, frame, drawn_in(view), &view, recent_frames, flags);
    *whole = listed(card.Scene());
    for (double degrees = 0.0; degrees <= 180.0; degrees += 0.5) {
      view = camera(degrees);
      card.Frame(kernel, ++frame, drawn_in(view), &view, recent_frames, flags);
    }
    for (int step = 0; step < 100; ++step) {
      frame += 50;
      card.Frame(kernel, frame, {}, &view, recent_frames, flags);
    }
    return listed(card.Scene());
  };
  Listed whole;
  const Listed kept_street = away(FOREVER, OWN_MOTION, &whole);
  const size_t all_count = whole.size();
  const Listed short_street = away(300, OWN_MOTION, &whole);
  const Listed neighbour_street = away(FOREVER, 0, &whole);
  const Listed world_street = away(FOREVER, OWN_MOTION, &whole, true);
  Bar("C1", all_count == 310 && kept_street == whole, short_street != whole && neighbour_street != whole && world_street != whole,
      std::format("{} of {} after 5000 frames away; {} with 300 frames, {} with the neighbours' rule, {} with boxes round the turned houses", kept_street.size(), all_count,
                  short_street.size(), neighbour_street.size(), world_street.size()));

  const auto in_view_undrawn = [&](bool rule) {
    card.Clear();
    card.Build(street, street_corners, boxes_kernel.Get());
    const View view = camera(0.0);
    std::vector<Draw> draws = drawn_in(view);
    uint32_t frame = 1000;
    card.Frame(place.Get(), frame, draws, &view, FOREVER, OWN_MOTION);
    // Drawn, but placed in turns: they stay until their mesh's turn.
    for (Draw& draw : draws) {
      draw.places.clear();
      draw.bits = DRAWN | RESTED;
    }
    card.Frame(place.Get(), frame + 3, draws, &view, FOREVER, OWN_MOTION);
    const size_t resting = card.Scene().size();
    // The turn: each mesh stands behind the camera alone.
    for (Draw& draw : draws) {
      draw.places.push_back(Place(0.0, 0.0, -200.0));
      draw.bits = DRAWN;
    }
    card.Frame(place.Get(), frame + 9, draws, rule ? &view : nullptr, FOREVER, OWN_MOTION);
    return std::pair{resting, card.Scene().size() - draws.size()};
  };
  const auto [resting, undrawn] = in_view_undrawn(true);
  const size_t undrawn_fault = in_view_undrawn(false).second;
  Bar("C2", resting == 310 && undrawn == 0, undrawn_fault != 0, std::format("{} while their turn rests, {} after 9 frames; {} without the rule", resting, undrawn, undrawn_fault));

  const auto new_battle = [&](uint32_t frames) {
    card.Clear();
    card.Build(street, street_corners, boxes_kernel.Get());
    View view = camera(0.0);
    card.Frame(place.Get(), 1000, drawn_in(view), &view, FOREVER, OWN_MOTION);
    view = camera(180.0);
    const Mesh other = {.record = 900, .box = house};
    card.Build(std::span(&other, 1), {Corners(house)}, boxes_kernel.Get());
    const std::vector<Draw> draws = {{.mesh = &other, .places = {Place(0.0, 0.0, -60.0)}}};
    card.Frame(place.Get(), 1200, draws, &view, frames, OWN_MOTION);
    return card.Scene().size();
  };
  const size_t fresh = new_battle(1);
  const size_t stale = new_battle(FOREVER);
  Bar("C18", fresh == 1, stale != 1, std::format("{} instance in the new battle (its own), {} without the reset", fresh, stale));

  // One or two meshes: C3, C11, C13, C14, C15, C17.
  const auto count_of = [&](uint32_t record) {
    const std::vector<Desc> scene = card.Scene();
    return static_cast<size_t>(std::ranges::count(scene, record, &Desc::Record));
  };
  const Mesh engine = {.record = 5, .box = {.low = {-1.f, 0.f, -2.f}, .high = {1.f, 3.f, 2.f}}};
  const View ahead = camera(0.0);
  const auto start = [&](std::vector<Mesh> meshes) {
    card.Clear();
    std::vector<std::vector<std::array<float, 4>>> corners;
    for (const Mesh& mesh : meshes) corners.push_back(Corners(mesh.box));
    card.Build(meshes, corners, boxes_kernel.Get());
  };

  const auto comes_back = [&](bool told) {
    std::array<std::vector<size_t>, 2> counts;
    for (const size_t houses : {size_t{1}, size_t{2}}) {
      start({engine});
      const std::array<Rows, 2> places = {Place(0.0, 0.0, 30.0), Place(6.0, 0.0, 30.0)};
      const std::vector<Draw> first = {{.mesh = &engine, .places = {places.begin(), places.begin() + houses}}};
      card.Frame(place.Get(), 1000, first, &ahead, FOREVER, OWN_MOTION);
      const View behind = camera(180.0);
      card.Frame(place.Get(), 1001, {}, &behind, FOREVER, OWN_MOTION);
      card.Frame(place.Get(), 5999, {}, &behind, FOREVER, OWN_MOTION);
      // Back in view: three frames at rest, then its turn; the second house fell meanwhile.
      for (uint32_t frame = 6000; frame < 6004; ++frame) {
        std::vector<Draw> draws = {{.mesh = &engine, .bits = DRAWN | (told ? RESTED : 0u)}};
        if (frame == 6003) draws = {{.mesh = &engine, .places = {places[0]}}};
        card.Frame(place.Get(), frame, draws, &ahead, FOREVER, OWN_MOTION);
        counts[houses - 1].push_back(count_of(5));
      }
    }
    return counts;
  };
  const auto back = comes_back(true);
  const auto back_untold = comes_back(false);
  const std::array<std::vector<size_t>, 2> back_right = {{{1, 1, 1, 1}, {2, 2, 2, 1}}};
  Bar("back", back == back_right, back_untold != back_right,
      std::format("one house {} {} {} {}, two with one fallen {} {} {} {}; untold {} {} {} {}", back[0][0], back[0][1], back[0][2], back[0][3], back[1][0], back[1][1], back[1][2],
                  back[1][3], back_untold[0][0], back_untold[0][1], back_untold[0][2], back_untold[0][3]));

  const auto moves = [&](bool rests) {
    start({engine});
    const std::vector<Draw> first = {{.mesh = &engine, .places = {Place(0.0, 0.0, 30.0)}, .bits = DRAWN}};
    card.Frame(place.Get(), 1000, first, &ahead, FOREVER, OWN_MOTION);
    std::vector<Draw> second = {{.mesh = &engine, .places = {Place(3.0, 0.0, 30.0)}, .bits = DRAWN | MOVED | MOVING_NOW}};
    if (rests) second = {{.mesh = &engine, .bits = DRAWN}};
    card.Frame(place.Get(), 1001, second, &ahead, FOREVER, OWN_MOTION);
    const std::vector<Desc> scene = card.Scene();
    return scene.size() == 1 && scene[0].rows[3] == 3.f;
  };
  Bar("C3", moves(false), !moves(true), "one copy, at its new place");

  const auto shared_origin = [&](uint32_t flags) {
    // The wing outside the picture, the hall beside it inside, one origin between them (outside).
    const Mesh wing = {.record = 5, .box = {.low = {-30.f, 0.f, -4.f}, .high = {-4.f, 8.f, 4.f}}};
    const Mesh hall = {.record = 6, .box = {.low = {4.f, 0.f, -4.f}, .high = {40.f, 8.f, 4.f}}};
    start({wing, hall});
    const Rows at = Place(-30.0, 0.0, 15.0);
    const std::vector<Draw> both = {{.mesh = &wing, .places = {at}}, {.mesh = &hall, .places = {at}}};
    card.Frame(place.Get(), 1000, both, nullptr, FOREVER, flags);
    const std::vector<Draw> one = {{.mesh = &hall, .places = {at}}};
    for (uint32_t frame = 1001; frame < 1400; frame += 7) card.Frame(place.Get(), frame, one, &ahead, FOREVER, flags);
    const bool scene_right = !Meets(wing.box, at, ahead, 1.0) && Meets(hall.box, at, ahead, 1.0);
    return scene_right ? count_of(5) + count_of(6) : size_t{99};
  };
  const size_t both = shared_origin(OWN_MOTION);
  const size_t one = shared_origin(OWN_MOTION | ONE_AT_A_PLACE);
  Bar("C11", both == 2, one != 2 && one != 99, std::format("{} of 2, {} with one at a place", both, one));

  // The wall's shape as captured: its first instance's, turned and moved away from the mesh's own origin.
  Mesh wall = {.record = 5, .box = {.low = {-0.5f, 0.f, 0.f}, .high = {0.5f, 6.f, 60.f}}};
  const auto wall_left = [&](ID3D12PipelineState* kernel, uint32_t flags, bool outside) {
    // At 30 m the picture ends 21 m to the side (0.4 x 16 / 9 x 30): the origin at 41 m, the wall along x toward the middle.
    const Rows at = Place(outside ? -41.0 : 41.0, 0.0, 15.0, -3.14159265358979 / 2.0);
    wall.build = Place(300.0, 5.0, -200.0, 0.7);
    card.Clear();
    card.Build(std::span(&wall, 1), {Captured(Corners(wall.box), wall.build)}, boxes_kernel.Get());
    const std::vector<Draw> drawn = {{.mesh = &wall, .places = {at}}};
    card.Frame(place.Get(), 1000, drawn, nullptr, FOREVER, flags);
    const std::vector<Desc> scene = card.Scene();
    if (scene.size() != 1 || Meets(wall.box, at, ahead, 1.0) == outside) return size_t{99};
    for (uint32_t frame = 1001; frame < 1020; ++frame) card.Frame(kernel, frame, {}, &ahead, FOREVER, flags);
    return count_of(5);
  };
  const size_t fallen = wall_left(place.Get(), OWN_MOTION, false);
  const size_t fallen_origin = wall_left(place.Get(), 0, false);
  Bar("C13", fallen == 0, fallen_origin == 1, std::format("{} left of the fallen wall, {} by its origin", fallen, fallen_origin));
  const size_t outside = wall_left(place.Get(), OWN_MOTION, true);
  const size_t outside_turned = wall_left(turned.Get(), OWN_MOTION, true);
  Bar("C14", outside == 1, outside_turned == 0, std::format("{} of 1 outside the view, {} with the test turned", outside, outside_turned));

  // Its clip depth is the near plane's distance everywhere: 0 at no distance.
  const auto endless = [&](double yaw) {
    View view = camera(yaw);
    view.rows[8] = view.rows[9] = view.rows[10] = 0.f;
    view.rows[11] = 0.1f;
    return view;
  };
  const View endless_ahead = endless(0.0);
  const View endless_behind = endless(180.0);
  const Mesh fine = {.record = 5, .box = {.low = {-7.f, 0.f, -7.f}, .high = {7.f, 14.f, 7.f}}};
  const Mesh coarse = {.record = 6, .box = fine.box};
  const Rows in_picture = Place(0.0, 0.0, 30.0);
  const auto tree_left = [&](ID3D12PipelineState* kernel, const Rows& at, bool drawn, uint32_t frames, const View& view, uint32_t recent_frames) {
    start({fine, coarse});
    const std::vector<Draw> tree = {{.mesh = &fine, .places = {at}}};
    card.Frame(kernel, 1000, tree, &endless_ahead, FOREVER, OWN_MOTION);
    for (uint32_t frame = 1; frame <= frames; ++frame) {
      card.Frame(kernel, 1000 + frame, drawn ? std::span<const Draw>(tree) : std::span<const Draw>(), &view, recent_frames, OWN_MOTION);
    }
    return count_of(5);
  };
  // 30 m deep the picture ends 21 m to the side: the foot at 24 m is outside, the crown reaches in to 17 m.
  const Rows at_edge = Place(-24.0, 0.0, 15.0);
  const auto levels = [&](uint32_t flags) {
    start({fine, coarse});
    const std::vector<Draw> first = {{.mesh = &fine, .places = {at_edge}}};
    const std::vector<Draw> second = {{.mesh = &coarse, .places = {at_edge}}};
    card.Frame(place.Get(), 1000, first, &endless_ahead, FOREVER, flags);
    card.Frame(place.Get(), 1001, second, &endless_ahead, FOREVER, flags);
    return std::array<size_t, 2>{count_of(5), count_of(6)};
  };
  const auto foot = ahead.Clip({at_edge[3], at_edge[7], at_edge[11]});
  const bool foot_outside = std::abs(foot[0]) > foot[3] && Meets(fine.box, at_edge, ahead, 1.0);
  const size_t walled = tree_left(place.Get(), in_picture, true, 600, endless_ahead, FOREVER);
  const size_t unseen = tree_left(place.Get(), in_picture, false, 1200, endless_behind, FOREVER);
  const size_t taken = tree_left(place.Get(), in_picture, false, 1, endless_ahead, FOREVER);
  const size_t taken_no_far = tree_left(no_far.Get(), in_picture, false, 1, endless_ahead, FOREVER);
  const std::array<size_t, 2> level = levels(OWN_MOTION);
  const std::array<size_t, 2> level_by_foot = levels(0);
  const size_t cut = tree_left(place.Get(), in_picture, false, 1, endless_behind, 0);
  Bar("A6", foot_outside && walled == 1 && unseen == 1 && taken == 0 && level == std::array<size_t, 2>{0, 1} && cut == 0,
      taken_no_far == 1 && level_by_foot != std::array<size_t, 2>{0, 1} && unseen != cut,
      std::format("behind a wall {} of 1, unseen {} of 1, taken away {} ({} without the far plane's text), levels {} + {} ({} + {} by the foot), after a cut {}{}", walled, unseen,
                  taken, taken_no_far, level[0], level[1], level_by_foot[0], level_by_foot[1], cut, foot_outside ? "" : "; the foot is not outside"));

  const auto engine_leaves = [&](bool told) {
    start({engine});
    const uint32_t moving_bits = DRAWN | WHOLE | (told ? (MOVED | MOVING_NOW) : 0u);
    const std::map<uint32_t, uint32_t> later = {{5u, told ? MOVED : 0u}};
    uint32_t frame = 1000;
    size_t most = 0;
    double x = 0.0;
    for (; Meets(engine.box, Place(x, 0.0, 30.0), ahead, 1.01); x += 1.0) {
      const std::vector<Draw> draws = {{.mesh = &engine, .places = {Place(x, 0.0, 30.0)}, .bits = moving_bits}};
      card.Frame(place.Get(), ++frame, draws, &ahead, FOREVER, OWN_MOTION);
      most = std::max(most, count_of(5));
    }
    // It drives on, unseen; the camera turns after it a little later and sees the empty road.
    const View away_view = camera(180.0);
    card.Frame(place.Get(), frame + 100, {}, &away_view, FOREVER, OWN_MOTION, later);
    most = std::max(most, count_of(5));
    card.Frame(place.Get(), frame + 301, {}, &away_view, FOREVER, OWN_MOTION, later);
    return std::pair{most, count_of(5)};
  };
  const auto [most, after] = engine_leaves(true);
  const auto [most_untold, after_untold] = engine_leaves(false);
  Bar("C15", most == 1 && after == 0, after_untold != 0 || most_untold > 1, std::format("{} copy at most, {} after 300 frames; untold {} and {}", most, after, most_untold, after_untold));

  const auto once = [&](bool told) {
    start({engine});
    const std::vector<Draw> draws = {{.mesh = &engine, .places = {Place(0.0, 0.0, 30.0)}, .bits = DRAWN | WHOLE | DRAWN_ONCE}};
    card.Frame(place.Get(), 1000, draws, &ahead, FOREVER, OWN_MOTION);
    const View behind = camera(180.0);
    const std::map<uint32_t, uint32_t> later = {{5u, told ? DRAWN_ONCE : 0u}};
    card.Frame(place.Get(), 1300, {}, &behind, FOREVER, OWN_MOTION, later);
    const size_t until = count_of(5);
    card.Frame(place.Get(), 1301, {}, &behind, FOREVER, OWN_MOTION, later);
    return std::pair{until, count_of(5)};
  };
  const auto [until, gone] = once(true);
  const size_t untold = once(false).second;
  Bar("C17", until == 1 && gone == 0, untold == 1, std::format("{} until 300 frames, {} after; {} untold", until, gone, untold));

  // key: the middle of the two cells of 1 cm (rt_place.cs_6_5.hlsl PlaceKey), the camera turned away in the second frame.
  const auto same_half = [&](ID3D12PipelineState* kernel) {
    const Mesh first = {.record = 333, .box = engine.box};
    const Mesh second = {.record = 2988, .box = engine.box};
    start({first, second});
    const std::vector<Draw> draws = {{.mesh = &first, .places = {Place(971.245, 83.545, 90.415)}}, {.mesh = &second, .places = {Place(363.855, 91.325, -368.835)}}};
    card.Frame(kernel, 1000, draws, nullptr, FOREVER, OWN_MOTION);
    const size_t drawn = count_of(333) + count_of(2988);
    card.Frame(kernel, 1001, {}, nullptr, FOREVER, OWN_MOTION);
    return std::array<size_t, 2>{drawn, count_of(333) + count_of(2988)};
  };
  const std::array<size_t, 2> whole_key = same_half(place.Get());
  const std::array<size_t, 2> half_key = same_half(card.Pipeline(PLACE_HALF_KEY).Get());
  const std::array<size_t, 2> one_half = same_half(card.Pipeline(PLACE_BEFORE).Get());
  Bar("key", whole_key == std::array<size_t, 2>{2, 2}, half_key[0] == 1 && one_half[0] == 1,
      std::format("{} of 2 drawn, {} of 2 kept; the first half alone {} and {}, as it was {} and {}", whole_key[0], whole_key[1], half_key[0], half_key[1], one_half[0], one_half[1]));

  // nobox: a dynamic capture's flags leave the box out.
  Mesh boxless = {.record = 5, .box = engine.box, .build = Place(300.0, 5.0, -200.0, 0.7)};
  const auto without_box = [&](ID3D12PipelineState* kernel, double z) {
    card.Clear();
    card.Build(std::span(&boxless, 1), {Captured(Corners(boxless.box), boxless.build)}, boxes_kernel.Get(), 8 | 2);
    const std::vector<Draw> drawn = {{.mesh = &boxless, .places = {Place(0.0, 0.0, z, 1.0)}}};
    card.Frame(kernel, 1000, drawn, &ahead, FOREVER, OWN_MOTION);
    if (count_of(5) != 1) return size_t{99};
    card.Frame(kernel, 1001, {}, &ahead, FOREVER, OWN_MOTION);
    card.Frame(kernel, 6001, {}, &ahead, FOREVER, OWN_MOTION);
    return count_of(5);
  };
  const size_t boxless_seen = without_box(place.Get(), 30.0);
  const size_t boxless_behind = without_box(place.Get(), -60.0);
  const size_t boxless_fault = without_box(card.Pipeline(PLACE_NO_BOX).Get(), 30.0);
  Bar("nobox", boxless_seen == 0 && boxless_behind == 1, boxless_fault == 1, std::format("{} left in view, {} of 1 behind the camera; {} in view when never in view", boxless_seen, boxless_behind, boxless_fault));

  // cloth: the masks of what lets light through and of what does not, drawn, then kept.
  const auto cloth_masks = [&](ID3D12PipelineState* kernel) {
    constexpr uint32_t FOLIAGE = 1;
    constexpr uint32_t THIN = 16;
    constexpr uint32_t TABLE_CLOTH = 1024;
    std::vector<Mesh> meshes(4);
    std::vector<Draw> draws(4);
    for (uint32_t index = 0; index < 4; ++index) {
      meshes[index] = {.record = 5 + index, .box = engine.box};
      draws[index] = {.mesh = &meshes[index], .places = {Place(-15.0 + (10.0 * index), 0.0, -60.0)}, .job_flags = std::array{THIN | TABLE_CLOTH, THIN, 0u, FOLIAGE}[index]};
    }
    start(meshes);
    std::array<std::array<uint32_t, 4>, 2> masks = {};
    const auto read = [&](size_t when) {
      for (const Desc& desc : card.Scene()) masks[when][desc.Record() - 5] = desc.id_and_mask >> 24;
    };
    card.Frame(kernel, 1000, draws, &ahead, FOREVER, OWN_MOTION);
    read(0);
    card.Frame(kernel, 1001, {}, &ahead, FOREVER, OWN_MOTION);
    card.Frame(kernel, 6001, {}, &ahead, FOREVER, OWN_MOTION);
    read(1);
    return masks;
  };
  constexpr std::array<uint32_t, 4> CLOTH_BESIDE = {0x03, 0x01, 0x01, 0x04};
  const auto cloth_now = cloth_masks(place.Get());
  const auto cloth_drawn = cloth_masks(card.Pipeline(PLACE_CLOTH_DRAWN).Get());
  const auto cloth_kept = cloth_masks(card.Pipeline(PLACE_CLOTH_KEPT).Get());
  const auto cloth_alone = cloth_masks(card.Pipeline(PLACE_CLOTH_ALONE).Get());
  Bar("cloth", cloth_now[0] == CLOTH_BESIDE && cloth_now[1] == CLOTH_BESIDE,
      cloth_drawn[0] != CLOTH_BESIDE && cloth_kept[0] == CLOTH_BESIDE && cloth_kept[1] != CLOTH_BESIDE && cloth_alone[0] != CLOTH_BESIDE,
      std::format("the awning {:02X} drawn, {:02X} kept; {:02X}, {:02X} and {:02X} with the faults", cloth_now[0][0], cloth_now[1][0], cloth_drawn[0][0], cloth_kept[1][0], cloth_alone[0][0]));

  // sway: the masks of the placed copies, near, far and beside the picture.
  const auto sway_masks = [&](ID3D12PipelineState* kernel, bool whole_trees) {
    constexpr uint32_t FOLIAGE = 1;
    constexpr uint32_t HIDDEN = 2;
    constexpr uint32_t GRASS = 4;
    constexpr uint32_t SWAYS_WHOLE = 256;
    constexpr uint32_t CUT_IN_VIEW = 3;
    const Mesh tree = {.record = 5, .box = engine.box};
    const Mesh grass = {.record = 6, .box = engine.box};
    start({tree, grass});
    const std::vector<Draw> draws = {
        {.mesh = &tree, .places = {Place(0.0, 0.0, 15.0), Place(0.0, 0.0, 75.0), Place(60.0, 0.0, 15.0)}, .job_flags = FOLIAGE | HIDDEN | (whole_trees ? SWAYS_WHOLE : 0u)},
        {.mesh = &grass, .places = {Place(3.0, 0.0, 15.0), Place(3.0, 0.0, 75.0)}, .job_flags = FOLIAGE | HIDDEN | GRASS}};
    card.Frame(kernel, 1000, draws, &ahead, FOREVER, CUT_IN_VIEW, {}, 50.f);
    std::map<std::array<float, 2>, uint32_t> masks;  // by x and z
    for (const Desc& desc : card.Scene()) masks[{desc.rows[3], desc.rows[11]}] = desc.id_and_mask >> 24;
    return masks;
  };
  using Masks = std::map<std::array<float, 2>, uint32_t>;
  constexpr uint32_t LEAF_SHOWN = 0x04;
  constexpr uint32_t GRASS_SHOWN = 0x08;
  constexpr uint32_t GRASS_STILL = 0x20;
  const Masks by_range = {{{0.f, 15.f}, 0u}, {{0.f, 75.f}, LEAF_SHOWN}, {{60.f, 15.f}, LEAF_SHOWN}, {{3.f, 15.f}, GRASS_STILL}, {{3.f, 75.f}, GRASS_SHOWN}};
  const Masks trees_whole = {{{0.f, 15.f}, 0u}, {{0.f, 75.f}, 0u}, {{60.f, 15.f}, 0u}, {{3.f, 15.f}, GRASS_STILL}, {{3.f, 75.f}, GRASS_SHOWN}};
  const bool sway_by_range = sway_masks(place.Get(), false) == by_range;
  const bool sway_whole = sway_masks(place.Get(), true) == trees_whole;
  Bar("sway", sway_by_range && sway_whole, sway_masks(card.Pipeline(PLACE_SWAY_UNHEARD).Get(), true) != trees_whole,
      std::format("by the range {}, trees at any distance {}", sway_by_range ? "right" : "WRONG", sway_whole ? "right" : "WRONG"));

  // off: the same random scenes and frames for each shader; where each scene's records were built.
  std::vector<std::vector<Rows>> builds(61, std::vector<Rows>(41));
  const auto lists_of = [&](ID3D12PipelineState* kernel, unsigned scenes) {
    std::vector<std::vector<Desc>> lists;
    for (unsigned seed = 1; seed <= scenes; ++seed) {
      std::mt19937 numbers(seed);
      const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(numbers); };
      const auto one_in = [&](uint32_t count) { return numbers() % count == 0; };
      std::vector<Mesh> meshes(40);
      std::vector<std::vector<Rows>> places(meshes.size());
      std::vector<std::vector<std::array<float, 4>>> corners;
      std::vector<uint32_t> kinds(meshes.size());
      for (uint32_t index = 0; index < meshes.size(); ++index) {
        meshes[index].record = index + 1;
        meshes[index].box = house;
        for (size_t count = 1 + (numbers() % 6); count > 0; --count) places[index].push_back(Place(between(-60.0, 60.0), 0.0, between(-60.0, 60.0), between(-3.0, 3.0)));
        meshes[index].build = places[index][0];
        builds[seed][index + 1] = meshes[index].build;
        corners.push_back(Captured(Corners(house), meshes[index].build));
        kinds[index] = one_in(5) ? 2u : 0u;  // grass
        kinds[index] |= one_in(6) ? 32u : 0u;  // a solid cut-out
      }
      card.Clear();
      card.Build(meshes, corners, boxes_kernel.Get());
      const uint32_t recent_frames = std::array<uint32_t, 3>{300, FOREVER, 5000}[seed % 3];
      uint32_t frame = 1000;
      for (int step = 0; step < 40; ++step) {
        frame += 1 + (one_in(4) ? (numbers() % 400) : (numbers() % 3));
        const View view = MakeView({between(-20.0, 20.0), 2.0, between(-20.0, 20.0)}, between(-3.1, 3.1), 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0);
        std::vector<Draw> draws;
        std::map<uint32_t, uint32_t> bits;
        for (size_t index = 0; index < meshes.size(); ++index) {
          // The helper sends the bits 64 and 128 with the row off too.
          bits[meshes[index].record] = kinds[index] | (one_in(3) ? DRAWN_ONCE : 0u) | (one_in(9) ? MOVED : 0u);
          if (one_in(3)) continue;
          Draw draw = {.mesh = &meshes[index], .bits = DRAWN};
          if (one_in(2)) {
            for (Rows at : places[index]) {
              if (one_in(10)) at[3] += static_cast<float>(between(-1.5, 1.5));
              if (!one_in(3)) draw.places.push_back(at);
            }
            draw.bits |= one_in(2) ? WHOLE : 0u;
            draw.bits |= one_in(12) ? (MOVED | MOVING_NOW) : 0u;
          }
          draw.bits |= draw.places.empty() ? RESTED : 0u;
          draws.push_back(std::move(draw));
        }
        card.Frame(kernel, frame, draws, one_in(12) ? nullptr : &view, recent_frames, seed % 2 == 0 ? ONE_AT_A_PLACE : 0u, bits);
        lists.push_back(card.Scene());
      }
    }
    return lists;
  };
  const auto before_row = lists_of(card.Pipeline(PLACE_BEFORE).Get(), 60);
  // rt_place.cs_6_5.hlsl MovedKey's first half.
  const auto first_half = [](uint32_t record, const std::array<int, 2>& cell) {
    uint32_t key = (record | 0x80000000u) * 0x9E3779B1u;
    key = (key ^ static_cast<uint32_t>(cell[0])) * 0x85EBCA77u;
    key *= 0xC2B2AE3Du;
    key = (key ^ static_cast<uint32_t>(cell[1])) * 0x27D4EB2Fu;
    return (key ^ (key >> 15)) | 1u;
  };
  // Whether BASE lost `lost` to the key's first half: see the bar.
  const auto lost_to_half = [&](const std::vector<Desc>& list, const std::vector<Rows>& build, const Desc& lost) {
    const auto cell_of = [&](const Desc& desc) {
      const Rows& own = build[desc.Record()];
      const auto along = [&](size_t row) {
        return static_cast<int>(std::floor((desc.rows[row] * own[3]) + (desc.rows[row + 1] * own[7]) + (desc.rows[row + 2] * own[11]) + desc.rows[row + 3]));
      };
      return std::array<int, 2>{along(0), along(8)};
    };
    uint32_t frame = 0;
    for (const Desc& desc : list) frame = std::max(frame, desc.frame_and_flags & 0xFFFFFF);
    const std::array<int, 2> cell = cell_of(lost);
    bool same_half_far = false;
    for (const Desc& desc : list) {
      if (desc.Record() != lost.Record() || (desc.frame_and_flags & 0xFFFFFF) != frame) continue;
      const std::array<int, 2> drawn = cell_of(desc);
      if (std::abs(drawn[0] - cell[0]) <= 1 && std::abs(drawn[1] - cell[1]) <= 1) return false;
      for (int x = -1; x <= 1; ++x) {
        for (int z = -1; z <= 1; ++z) same_half_far = same_half_far || first_half(lost.Record(), {cell[0] + x, cell[1] + z}) == first_half(lost.Record(), drawn);
      }
    }
    return same_half_far;
  };
  // Frames that differ from BASE otherwise than by such objects; such objects.
  const auto differ = [&](ID3D12PipelineState* kernel, unsigned scenes) {
    const auto lists = lists_of(kernel, scenes);
    std::array<size_t, 2> count = {};
    std::vector<Desc> lost;  // of this scene: BASE has none of them in its later frames either
    for (size_t index = 0; index < lists.size(); ++index) {
      if (index % 40 == 0) lost.clear();
      const std::vector<Desc>& a = lists[index];
      const std::vector<Desc>& b = before_row[index];
      size_t matched = 0;
      bool same = true;
      for (const Desc& desc : a) {
        if (matched < b.size() && std::memcmp(&desc, &b[matched], sizeof(Desc)) == 0) {
          ++matched;
        } else if (std::ranges::any_of(lost, [&](const Desc& known) { return std::memcmp(&known, &desc, sizeof(Desc)) == 0; })) {
          continue;
        } else if (lost_to_half(a, builds[(index / 40) + 1], desc)) {
          lost.push_back(desc);
          ++count[1];
        } else {
          same = false;
        }
      }
      count[0] += (same && matched == b.size()) ? 0 : 1;
    }
    return count;
  };
  size_t instances = 0;
  for (const auto& list : before_row) instances += list.size();
  const std::array<size_t, 2> off_half = differ(card.Pipeline(PLACE_HALF_KEY).Get(), 60);
  const std::array<size_t, 2> off_now = differ(place.Get(), 60);
  const size_t off_once = differ(card.Pipeline(PLACE_ONCE_WITHOUT).Get(), 10)[0];
  const size_t off_rest = differ(card.Pipeline(PLACE_REST_WITHOUT).Get(), 10)[0];
  const size_t off_missed = differ(card.Pipeline(PLACE_MOVED_MISSED).Get(), 10)[0];
  Bar("off", off_half == std::array<size_t, 2>{} && off_now[0] == 0 && instances > 10000, off_once != 0 && off_rest != 0 && off_missed != 0,
      std::format("{} of {} frames differ ({} instances), {} objects BASE lost to half a key; the first half alone {} and {}; of 400: {} with bit 64 heard, {} with bit 128, {} with the moved rule deaf",
                  off_now[0], before_row.size(), instances, off_now[1], off_half[0], off_half[1], off_once, off_rest, off_missed));

  ScratchBars();

  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
