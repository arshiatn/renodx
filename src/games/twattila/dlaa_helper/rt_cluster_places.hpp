/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "./rt_compact_draws.h"

// Where a frame's ray tracing clusters (CLASes) lie, each at its real size (R-2514): the numbers rt_d3d12.hpp records with,
// in plain C++, so that test/tw_cluster_places can prove them without a graphics card (a CLAS written at a wrong place can
// hang one). NVIDIA's form: each template's size is asked once without corners, a running sum gives its instances their
// places [NV: vk_animated_clusters 497b6d0 renderer_raytrace_clusters.cpp:351-375, :801-851; RTXMG 5895f73
// cluster_tessellator.cpp:529-575], and one budget in 128-byte blocks holds them all [NV: cluster_tessellator.cpp:797, :1045].
namespace twattila::dlaa_helper {

inline constexpr uint64_t CLUSTER_BLOCK_BYTES = 128;  // NVAPI_D3D12_RAYTRACING_CLAS_BYTE_ALIGNMENT

inline constexpr uint64_t ClusterBlocks(uint64_t bytes) { return (bytes + CLUSTER_BLOCK_BYTES - 1) / CLUSTER_BLOCK_BYTES; }

// The room `count` template instances take when each may be as large as the driver's most. An EXPLICIT query answers for one
// result, an IMPLICIT one for all of them (DirectX-Specs Raytracing2.md:542): this takes the EXPLICIT answer. For EXPLICIT
// places and address space only: the room of an IMPLICIT batch is the driver's answer for that whole batch.
inline constexpr uint64_t RoomBytes(uint64_t explicit_answer, uint32_t count) {
  return ClusterBlocks(explicit_answer) * CLUSTER_BLOCK_BYTES * count;
}

// cluster_args_ (and the sway's copy): the template arguments, the places, the arguments of the clusters built from triangles, each for
// the whole room, so one count holds both runs however they share it [NV: vk_tessellated_clusters 6cebbf7
// renderer_raytrace_clusters_tess.cpp:290-301, :693, :727]. The room grows once a request, before the compact pass writes any of them.
// Behind them, for `repairs` clusters with a garbage triangle, what rt_compact writes to build them from their triangles: the count,
// the places, the arguments, the lists, the corners.
struct ArgumentsLayout {
  uint32_t room = 0;
  uint32_t repairs = 0;

  [[nodiscard]] constexpr uint64_t Places() const { return uint64_t{room} * 32; }
  [[nodiscard]] constexpr uint64_t Built() const { return uint64_t{room} * 40; }
  [[nodiscard]] constexpr uint64_t Repairs() const { return uint64_t{room} * RT_CLUSTER_ARGS_BYTES; }
  [[nodiscard]] constexpr uint64_t RepairPlaces() const { return Repairs() + RT_REPAIR_COUNT_BYTES; }
  [[nodiscard]] constexpr uint64_t RepairArguments() const { return RepairPlaces() + (uint64_t{repairs} * RT_REPAIR_PLACE_BYTES); }
  [[nodiscard]] constexpr uint64_t RepairLists() const { return RepairArguments() + (uint64_t{repairs} * RT_REPAIR_ARGS_BYTES); }
  [[nodiscard]] constexpr uint64_t RepairCorners() const { return RepairLists() + (uint64_t{repairs} * RT_REPAIR_LIST_BYTES); }
  [[nodiscard]] constexpr uint64_t Bytes() const {
    return ((repairs != 0) ? RepairCorners() + (uint64_t{repairs} * RT_REPAIR_CORNERS_BYTES) : Repairs());
  }
};

// The clusters with a garbage triangle that a room can repair: at first and a step more at a time, and the most, 54 MB of clusters and
// arguments [OURS OP-326: the three numbers].
inline constexpr uint32_t REPAIR_STEP = 256;
inline constexpr uint32_t REPAIRS_MOST = 4096;

// The repairs wanted from now on, `wanted` before, `live` in the room now: a request with room for `had` asked for `asked`. Past three
// quarters a step more; an answer older than the last growth doesn't count [NV: vk_lod_clusters 5da505b scene_streaming.cpp:2640-2683
// tryGrowClas, a fixed step up to a most; :542-551, :2644-2647, :2676-2680].
inline constexpr uint32_t GrownRepairs(uint32_t wanted, uint32_t live, uint32_t had, uint32_t asked) {
  if (had != live || uint64_t{asked} * 4 <= uint64_t{live} * 3) return wanted;
  return std::min(live + REPAIR_STEP, REPAIRS_MOST);
}

// Whether the worker's room is put in: the request may have grown past it meanwhile, and neither part may shrink.
inline constexpr bool RoomIsMore(const ArgumentsLayout& made, const ArgumentsLayout& live) {
  return made.room >= live.room && made.repairs >= live.repairs && (made.room != live.room || made.repairs != live.repairs);
}

// Each of a set's clusters' first block in one instance, and the instance's blocks. `asked`: from the driver's sizes, else
// every cluster has the driver's most.
struct ClusterPlaces {
  std::vector<uint32_t> first_blocks;
  uint32_t blocks = 0;
  bool asked = false;
  bool settled = false;  // no other size is to come: asked, or the driver refused the question or its answer can't be right
};

// A new set's places, safe before its sizes are back.
inline ClusterPlaces WorstPlaces(uint32_t clusters, uint32_t most_blocks) {
  ClusterPlaces places = {.first_blocks = std::vector<uint32_t>(clusters), .blocks = clusters * most_blocks};
  for (uint32_t cluster = 0; cluster < clusters; ++cluster) places.first_blocks[cluster] = cluster * most_blocks;
  return places;
}

// The driver's sizes summed up. None when one of them can't be a size: 0, or above the most (0xFFFFFFFF among them).
inline std::optional<ClusterPlaces> SumPlaces(std::span<const uint32_t> sizes, uint32_t most_blocks) {
  ClusterPlaces places;
  places.asked = true;
  places.settled = true;
  places.first_blocks.reserve(sizes.size());
  for (const uint32_t size : sizes) {
    const uint64_t blocks = ClusterBlocks(size);
    if (blocks == 0 || blocks > most_blocks) return std::nullopt;
    places.first_blocks.push_back(places.blocks);
    places.blocks += static_cast<uint32_t>(blocks);
  }
  return places;
}

// A size question's argument, NVAPI's MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS: no corners ("the maximum size for all
// possible vertex inputs", nvapi.h), and the cluster id and geometry number the largest a frame builds with. [OURS: NVIDIA
// asks and builds with geometry number 0 (renderer_raytrace_clusters.cpp:956); we build with the cluster's number, and
// nvapi.h doesn't say whether the size depends on it. On an RTX 5090 it doesn't.]
inline std::array<uint32_t, 8> SizeArguments(uint64_t template_address, uint32_t cluster_limit) {
  return {cluster_limit - 1, cluster_limit - 1, static_cast<uint32_t>(template_address), static_cast<uint32_t>(template_address >> 32),
          0, 0, 0, 0};
}

// One set's question under way: its templates' first place and the request that built them.
struct SizeRequest {
  uint64_t set = 0;
  uint32_t template_first = UINT32_MAX;
  uint32_t count = 0;
  uint64_t template_request = 0;

  // The set's templates are still the ones asked about. The first place alone doesn't say so: after a drop, another request's
  // templates may have it.
  [[nodiscard]] bool Matches(uint32_t set_template_first, uint32_t set_clusters, uint64_t set_template_request) const {
    return template_first == set_template_first && count == set_clusters && template_request == set_template_request;
  }
};

// A slot's answers, `sizes` in the order asked, given to use(request, sizes) one set at a time; the slot's list is empty
// after it, so no answer is read twice. The caller empties the list itself (clear) when the driver refused the question or the
// templates' build: the read-back then still holds an older request's sizes.
template <typename Use>
void TakeSizes(std::vector<SizeRequest>* asked, std::span<const uint32_t> sizes, const Use& use) {
  size_t first = 0;
  for (const SizeRequest& request : std::exchange(*asked, {})) {
    assert(first + request.count <= sizes.size());
    use(request, sizes.subspan(first, request.count));
    first += request.count;
  }
}

// The triangles of each thing in a capture that goes into clusters. No cluster goes past a thing's end: the next one stands anywhere, and a
// box round both is as wide as the way between them (ropes of a whole fleet: 400 m, R-3644) [NV: vk_animated_clusters 497b6d0
// src/scene.cpp:258, :276-312, each geometry is cut alone; :285-286, smaller clusters for better boxes]. Far trees' are their quads. Not told: a
// row of full clusters. At most 16 bits (rt_scene_data.cs_6_5.hlsl capture_table).
inline constexpr uint32_t ThingTriangles(uint32_t capture_flags, uint32_t instances) {
  if ((capture_flags & dlaa_bridge::RT_SCATTERED) != 0) return 2;
  const bool told = (capture_flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_INSTANCED)) == dlaa_bridge::RT_DYNAMIC && instances != 0 && instances <= UINT16_MAX;
  return told ? instances : dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
}

// The clusters of `triangles` in things of `thing_triangles` (the last one may be cut short), and the triangles of the one that starts at
// triangle `first`.
inline constexpr uint64_t CapturedClusters(uint32_t triangles, uint32_t thing_triangles) {
  constexpr uint32_t MOST = dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
  return (uint64_t{triangles / thing_triangles} * ((thing_triangles + MOST - 1) / MOST)) + (((triangles % thing_triangles) + MOST - 1) / MOST);
}
inline constexpr uint32_t CapturedClusterTriangles(uint32_t first, uint32_t triangles, uint32_t thing_triangles) {
  return std::min({dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES, thing_triangles - (first % thing_triangles), triangles - first});
}

// What a request asks for, counted before anything grows or is placed [NV: vk_animated_clusters 497b6d0
// renderer_raytrace_clusters.cpp:836-851, :900-903, the sum of all sizes, then the room, then the addresses]. An upper bound:
// what the vertex buffer or the clusters' limit leaves out later is counted too (Record cuts the bytes to that limit).
struct RequestCount {
  struct Blocks {
    uint64_t clusters = 0;
    uint64_t known = 0;
    uint64_t waiting_clusters = 0;  // their size not back yet
  };
  uint64_t templated = 0;
  uint64_t built = 0;     // the draws' from triangles
  uint64_t captured = 0;  // the captures', from triangles too
  uint64_t captured_triangles = 0;
  Blocks placed = {};     // the templated draws' without a still copy
  Blocks swaying = {};    // and those' with one

  void AddDraw(const ClusterPlaces& places, uint64_t clusters, uint32_t instances, bool from_templates, bool still_copy) {
    if (!from_templates) {
      built += clusters;
      return;
    }
    templated += clusters;
    Blocks& blocks = (still_copy ? swaying : placed);
    blocks.clusters += clusters;
    if (places.settled) {
      blocks.known += uint64_t{places.blocks} * instances;
    } else {
      blocks.waiting_clusters += clusters;
    }
  }

  // Not smoke, the cards only the sun meets or alpha-tested grass: they are in no cluster (rt_d3d12.hpp CapturePart).
  void AddCapture(uint32_t triangles, uint32_t thing_triangles) {
    captured += CapturedClusters(triangles, thing_triangles);
    captured_triangles += triangles;
  }

  // The most triangles in `clusters` of the run from triangles, `most` in one at most: the captures' are seldom full, the last one of each
  // thing [NV: vk_animated_clusters 497b6d0 renderer_raytrace_clusters.cpp:462-464, the driver is told the sum].
  [[nodiscard]] uint32_t BuiltTriangles(uint32_t clusters, uint32_t most) const {
    return static_cast<uint32_t>(std::min(uint64_t{clusters} * most, std::max<uint64_t>((built * most) + captured_triangles, most)));
  }
};

inline constexpr uint32_t CLUSTER_STEP = 8192;

// `room` in clusters for the `wanted` ones: filled past 3/4 it gets half again its size or a third more than was wanted, in steps of
// CLUSTER_STEP. `limit`, `room` and `wanted` count both runs [NV: vk_tessellated_clusters 6cebbf7
// cluster_classify_transient_lowtess.comp.glsl:283-284, :331, :714-720: "both template instantiation and transient build count against
// same upper limit", one counter].
inline constexpr uint32_t GrownRoom(uint32_t room, uint64_t wanted, uint32_t limit) {
  if (wanted * 4 <= uint64_t{room} * 3) return room;
  const uint64_t grown = std::max<uint64_t>(uint64_t{room} * 3 / 2, wanted * 4 / 3);
  return static_cast<uint32_t>(std::min<uint64_t>((grown + CLUSTER_STEP - 1) / CLUSTER_STEP * CLUSTER_STEP, limit));
}

// A room for exactly `clusters`, in steps of CLUSTER_STEP.
inline constexpr uint32_t ExactRoom(uint64_t clusters, uint32_t limit) {
  return static_cast<uint32_t>(std::min<uint64_t>((clusters + CLUSTER_STEP - 1) / CLUSTER_STEP * CLUSTER_STEP, limit));
}

// The worker's second try after a refused third to spare: what is wanted, and the sixteenth that a plant which stood still must find free
// to sway again (rt_d3d12.hpp STILL_REQUESTS, OP-270). A room without it is paid for while the plants stand on.
inline constexpr uint32_t SecondRoom(uint64_t wanted, uint32_t limit) { return ExactRoom((wanted * 16 + 14) / 15, limit); }

// No memory for what a thing asked for: that thing alone waits, 60 frames at first, twice as many after each further refusal (3,840 at
// most), then asks again; memory for it sets the count to 0 [NV: RTX Remix a437ee8 rtx_geometry_initializer.cpp:190-194, :215-224, :226,
// rtx_asset_replacer.h:86-87]. Meanwhile the room grows by one fixed step a frame for what nothing stands in for, until a step is refused:
// what came stays, also under what is needed, as soldiers come in one by one [NV: vk_lod_clusters 5da505b scene_streaming.cpp:519-550,
// :2640-2666, scene_streaming_utils.cpp:252-271, docs/clas_allocation.md:15-24, a step for the newest finished request of a frame. Her step
// is 128 MiB of CLASes (ClusterBudget::STEP_BYTES); the count of clusters, which she never grows, takes CLUSTER_STEP (OP-431)]. The steps
// change nothing about the wait.
struct AllocationRetry {
  uint32_t frame = 0;  // the first that may ask for all of it again
  uint32_t failures = 0;
  uint32_t step_frame = 0;  // while it waits: the first that may ask for a step

  [[nodiscard]] constexpr bool Waits(uint32_t now) const { return static_cast<int32_t>(frame - now) > 0; }
  constexpr void Refused(uint32_t now, uint32_t room, uint32_t asked) {
    if (Waits(now)) {
      step_frame = frame;
      return;
    }
    frame = now + (60u << std::min(failures, 6u));
    ++failures;
    step_frame = ((asked > room + CLUSTER_STEP) ? (now + 1) : frame);
  }
  // The most to ask for now: all of `limit`, or while it waits the next step.
  [[nodiscard]] constexpr uint32_t Limit(uint32_t now, uint32_t room, uint32_t limit) const {
    if (!Waits(now)) return limit;
    return (static_cast<int32_t>(step_frame - now) > 0) ? room : std::min(room + CLUSTER_STEP, limit);
  }
  // Whether the worker's refused room of `asked` clusters was a step of this wait: not one for more repaired clusters alone, and not one that
  // a request has made itself since. Those end no steps.
  [[nodiscard]] constexpr bool RefusedStep(uint32_t now, uint32_t room, uint32_t asked) const { return Waits(now) && asked > room; }
  // A room came. During the wait it is only a part of what was asked: the count stays, and the next step is the next frame's.
  constexpr void Given(uint32_t now) {
    if (Waits(now)) {
      step_frame = now + 1;
    } else {
      failures = 0;
    }
  }
  // What was refused is no longer asked for: behind its wait the count ends too, as nothing would come that ends it, and the next refusal is a first one.
  constexpr void NotWanted(uint32_t now) {
    if (!Waits(now)) {
      failures = 0;
    }
  }
};

// The descs a request's scene holds at most, counted before any is written, so that their room is there in the same frame [NV: RTX Remix
// a437ee8 rtx_accel_manager.cpp:2555-2568, compared before every build; dx12_forest_ray_tracing renderer_scene.cpp:349, room for the most
// the card may place]: what passes the room is cut (rt_d3d12.hpp place_end).
struct PlacedCount {
  static constexpr uint32_t CARD_SHARE = 8;  // the sprite soldiers' boxes stand behind the placed ones, in one of so many parts of the room

  uint64_t own = 0;       // the processor's instances
  uint64_t drawn = 0;     // the placed instances this request draws
  uint64_t standing = 0;  // the newest count read, and what each trace since then drew
  uint64_t cards = 0;     // the sprite soldiers

  // A new placed mesh's instances are placed by the request that builds it.
  constexpr void AddCapture(bool dynamic, bool instanced, uint32_t instances) {
    if (dynamic) return;
    if (instanced) {
      drawn += instances;
    } else {
      ++own;
    }
  }
  [[nodiscard]] constexpr uint64_t Most() const { return std::max(own + drawn + standing + cards, cards * CARD_SHARE); }
};

// The room for `most` descs, a power of two (rt_place's table) up to `limit`; `room` itself where that holds them or has reached the limit.
inline constexpr uint32_t PlacedRoomFor(uint64_t most, uint32_t room, uint32_t limit) {
  if (most <= room || room >= limit) return room;
  return static_cast<uint32_t>(std::min<uint64_t>(std::bit_ceil(most), limit));
}

// The room a request asks for `wanted` clusters. `needed`: those nothing stands in for, of which none may be out while the card has
// memory for them, so they are asked for exactly (`least`) where more was refused; what is to spare past them, and the room of plants that have a
// still copy, ends at `ahead_limit` (the room, while a refused growth ahead of need waits: AllocationRetry) [NV: RTX Remix a437ee8 rtx_accel_manager.cpp:477-488, scratch grown inside the frame to what it needs;
// rtx_scene_manager.cpp:971-989, only a replacement waits]. Not more than `room`: nothing is to be asked.
struct RoomQuestion {
  uint32_t asked = 0;
  uint32_t least = 0;  // 0: the needed ones have room
};
inline constexpr RoomQuestion AskForRoom(uint32_t room, uint64_t wanted, uint64_t needed, uint32_t limit, uint32_t ahead_limit) {
  const uint32_t least = ((needed > room) ? ExactRoom(needed, limit) : 0);
  return {.asked = std::max(least, GrownRoom(room, wanted, std::min(limit, ahead_limit))), .least = least};
}

// Of the free tiles, those the CLASes' growth leaves alone: what the pools may still take in this request, and what a room under way on
// the worker takes past the heaps it brings along.
inline constexpr uint64_t TilesKept(uint64_t pool_tiles, uint64_t room_tiles, uint64_t room_brings) {
  return pool_tiles + room_tiles - std::min(room_tiles, room_brings);
}

// Clusters and their blocks in a set's clas (rt_d3d12.hpp SceneSet).
struct ClusterSum {
  uint64_t clusters = 0;
  uint64_t blocks = 0;
};

// The bytes a request's clusters want. `placed`: the templated draws' with known sizes and no still copy, as many as the room lets in: a
// soldier who can't come in holds no memory. The others' stay within what `limit` leaves of clusters, at the driver's most each, and those
// of plants with a still copy within `plants_limit`. Both are the room once more was refused: past it nothing comes in meanwhile.
struct ClusterMemory {
  uint64_t known = 0;
  uint64_t waiting = 0;         // for sets without sizes, at their most
  uint64_t needed = 0;          // of the known ones, what nothing stands in for
  // And of the waiting ones [OURS OP-418: out of the rays for up to three requests, as the game gives no coarser level to show meanwhile].
  uint64_t needed_waiting = 0;
};
inline constexpr ClusterMemory MemoryFor(const RequestCount& count, const ClusterSum& placed, uint64_t built_clusters, uint64_t built_bytes,
                                         uint32_t limit, uint32_t plants_limit, uint32_t most_blocks) {
  const uint64_t most_bytes = most_blocks * CLUSTER_BLOCK_BYTES;
  const uint64_t left = limit - std::min<uint64_t>(limit, placed.clusters + built_clusters);
  const uint64_t placed_waiting = std::min(count.placed.waiting_clusters, left);
  const uint64_t plants_left =
      std::min(left - placed_waiting, plants_limit - std::min<uint64_t>(plants_limit, placed.clusters + built_clusters + placed_waiting));
  const uint64_t needed = built_bytes + (placed.blocks * CLUSTER_BLOCK_BYTES);
  return {.known = needed + std::min(count.swaying.known * CLUSTER_BLOCK_BYTES, plants_left * most_bytes),
          .waiting = (placed_waiting + std::min(count.swaying.waiting_clusters, plants_left)) * most_bytes,
          .needed = needed,
          .needed_waiting = placed_waiting * most_bytes};
}

// Where a request's runs start in its set's clas, in bytes: behind `front_bytes` (the repaired clusters) those built from triangles (one IMPLICIT batch, its size known before the
// draws are placed), the templates' instances of the draws without RT_UNIT, then the RT_UNIT ones, the open end. The first two starts
// are known before the draw loop, the last one behind it. Each run's blocks count from its own start.
struct ClusterStarts {
  uint64_t built = 0;
  uint64_t others = 0;
  uint64_t units = 0;
  uint64_t end = 0;
};
inline constexpr ClusterStarts StartsOf(uint64_t front_bytes, uint64_t built_bytes, uint64_t other_blocks, uint64_t unit_blocks) {
  const uint64_t built = ClusterBlocks(front_bytes) * CLUSTER_BLOCK_BYTES;
  const uint64_t others = built + (ClusterBlocks(built_bytes) * CLUSTER_BLOCK_BYTES);
  const uint64_t units = others + (other_blocks * CLUSTER_BLOCK_BYTES);
  return {.built = built, .others = others, .units = units, .end = units + (unit_blocks * CLUSTER_BLOCK_BYTES)};
}

// The CLASes' memory, in bytes (ClusterStarts' runs).
struct ClusterBudget {
  // [NV: vk_lod_clusters 5da505b scene_streaming_utils.hpp:24, :45-46 and docs/clas_allocation.md:15-24, a strictly growing
  // sparse buffer in steps of 128 MiB]
  static constexpr uint64_t STEP_BYTES = 128ull << 20;

  uint64_t mapped = 0;
  uint64_t limit = 0;    // the most it may grow to; a refused growth doesn't lower it, nor does a lower one free anything
  uint64_t grown = 0;    // what of `mapped` this request added; 0 again where the worker is asked for the next one
  bool refused = false;  // the last growth's last step was
  // Set in the opening: all the steps of a growth in one request, for what has no coarser level to show meanwhile (a soldier
  // without room is in no ray). NVIDIA steps only the levels it streams in above one that is always there; that one's room it
  // makes whole, at its real size, before it is drawn [NV: vk_lod_clusters scene_streaming.cpp:3036-3064,
  // scene_preloaded.cpp:482-493; vk_animated_clusters renderer_raytrace_clusters.cpp:838-851, :900-903]. A test arm leaves it off.
  bool all_steps = false;

  // `kept_free`: bytes another run needs behind this one. `wanted` may be a refused query's UINT64_MAX.
  [[nodiscard]] constexpr bool Fits(uint64_t used, uint64_t wanted, uint64_t kept_free) const {
    return used <= mapped && wanted <= mapped - used && kept_free <= mapped - used - wanted;
  }

  // Of a draw's `instances`, `instance_bytes` each, those that fit behind `used` with `kept_free` left: a draw is one model's
  // soldiers, so on a full card it gives way one by one, not whole [NV: RTXMG compute_cluster_tiling.hlsl:633-650, surface by
  // surface].
  [[nodiscard]] constexpr uint32_t InstancesThatFit(uint64_t used, uint64_t instance_bytes, uint32_t instances, uint64_t kept_free) const {
    assert(instance_bytes != 0);
    if (!Fits(used, instance_bytes, kept_free)) return 0;
    return static_cast<uint32_t>(std::min<uint64_t>((mapped - used - kept_free) / instance_bytes, instances));
  }

  // Clusters built from triangles that fit from `built_start` on: `wanted`, or fewer, but the `admitted` ones Fits let in
  // before. They are one IMPLICIT batch, so batch_bytes(count) is the driver's answer for that whole batch (UINT64_MAX: it
  // refused): answers for its parts summed up are no upper bound (DirectX-Specs Raytracing2.md:542). One question when all fit.
  template <typename BatchBytes>
  [[nodiscard]] uint32_t BuiltThatFit(uint64_t built_start, uint32_t admitted, uint32_t wanted, const BatchBytes& batch_bytes) const {
    const uint64_t room = mapped - std::min(built_start, mapped);
    uint32_t fits = admitted;
    uint32_t most = wanted;
    for (uint32_t count = wanted; fits < most; count = fits + ((most - fits + 1) / 2)) {
      if (batch_bytes(count) <= room) {
        fits = count;
      } else {
        most = count - 1;
      }
    }
    return fits;
  }

  // What should be mapped (a growth is due when that is more than `mapped`): a step to spare past the known bytes; none past
  // the clusters still waiting for their size, whose bytes shrink when it is back. After the opening one step a request, however
  // often it is asked in it [NV: vk_lod_clusters scene_streaming.cpp:535-550, :2642-2661, which counts the loads under way at
  // their most as well]. `needed`: those of the known bytes that nothing stands in for, whole at once [NV: RTX Remix a437ee8
  // rtx_accel_manager.cpp:1303, a structure's memory is made at the size the driver answers in the frame that builds it].
  [[nodiscard]] constexpr uint64_t Target(uint64_t known, uint64_t waiting, uint64_t needed) const {
    const auto in_steps = [this](uint64_t bytes) { return std::min((bytes + STEP_BYTES - 1) / STEP_BYTES * STEP_BYTES, limit); };
    const uint64_t target = in_steps(std::max(known + waiting, known + STEP_BYTES));
    if (refused) return std::min(target, mapped - grown + STEP_BYTES);
    return all_steps ? target : std::max(std::min(target, mapped - grown + STEP_BYTES), in_steps(needed));
  }

  // The heaps are made inside the request: in the opening, and for what nothing stands in for (`needed` bytes, sets without sizes at
  // their most). A refused growth is asked again on the worker.
  [[nodiscard]] constexpr bool GrowsInside(bool opening, uint64_t needed) const { return (opening || needed > mapped) && !refused; }

  [[nodiscard]] constexpr uint64_t StepsTo(uint64_t target) const {
    return (target - std::min(target, mapped) + STEP_BYTES - 1) / STEP_BYTES;
  }

  // A growth to `target` of which the card gave the first `steps` (asked for one after the other, up to the first refusal):
  // they are kept, and nothing else changes, so the next request asks again [NV: vk_lod_clusters scene_streaming.cpp:535-550,
  // :2655-2666: one step a request, a refused one returns 0]. The caller asks on its worker while `refused` is set, and for
  // plants whose still copy stands in meanwhile.
  constexpr void TakeSteps(uint64_t target, uint64_t steps) {
    const uint64_t before = mapped;
    refused = steps < StepsTo(target);
    mapped = std::max(mapped, std::min(target, mapped + (steps * STEP_BYTES)));
    grown += mapped - before;
  }
};

// The check switch: a frame's clusters held against their places. How many fail each test, and the first cluster that fails
// any (UINT32_MAX: none).
struct PlaceFaults {
  uint32_t too_large = 0;    // its real size is 0 or more than the size asked for
  uint32_t overlapping = 0;  // it begins before the end of the one placed before it
  uint32_t past_budget = 0;
  uint32_t misaligned = 0;
  uint32_t first_cluster = UINT32_MAX;
};

// `places`: byte offsets in the set's clas (one before it wraps around, so it is past the budget). A cluster's end counts the larger of
// its two sizes. The run built from triangles is one more entry: its start, and its whole answer twice (at most 32 bits of it).
inline PlaceFaults ComparePlaces(std::span<const uint64_t> places, std::span<const uint32_t> real_sizes,
                                 std::span<const uint32_t> asked_sizes, uint64_t budget_bytes) {
  assert(places.size() == real_sizes.size() && places.size() == asked_sizes.size());
  PlaceFaults faults;
  const auto count_fault = [&](uint32_t cluster, uint32_t* count) {
    ++*count;
    faults.first_cluster = std::min(faults.first_cluster, cluster);
  };
  std::vector<uint32_t> order(places.size());
  std::iota(order.begin(), order.end(), 0u);
  std::sort(order.begin(), order.end(), [&](uint32_t left, uint32_t right) {
    return std::pair{places[left], left} < std::pair{places[right], right};
  });
  uint64_t last_end = 0;
  for (const uint32_t cluster : order) {
    const uint64_t place = places[cluster];
    const uint64_t bytes = std::max(real_sizes[cluster], asked_sizes[cluster]);
    if (real_sizes[cluster] == 0 || real_sizes[cluster] > asked_sizes[cluster]) count_fault(cluster, &faults.too_large);
    if (place < last_end) count_fault(cluster, &faults.overlapping);
    if (place > budget_bytes || bytes > budget_bytes - place) count_fault(cluster, &faults.past_budget);
    if (place % CLUSTER_BLOCK_BYTES != 0) count_fault(cluster, &faults.misaligned);
    // A place that would wrap (before the clas) has no end the next one could begin behind.
    if (place <= UINT64_MAX - bytes) last_end = std::max(last_end, place + bytes);
  }
  return faults;
}

// The step log of one request (the check switch writes it, `tests.exe <log>` reads it): each write, copy, wait and read of a
// byte range, in the order recorded, the scratch every cluster call writes among them. The log starts with what the request
// finds: a MAP for each buffer's mapped bytes, a WRITE for what earlier requests left in it, a WAIT on STEP_ALL (a read-back
// still needs its own, the fence). A writer's name says which request's data it is ("compact:41", a set's "sized:12" with its
// templates' request), else what an earlier request left would pass for this one's. The lines stand by hand beside the calls and
// barriers they name: the log proves the order written down, D3D12's debug layer that the barriers are there.
enum class StepKind : uint8_t {
  MAP,
  WRITE,      // by a shader or a cluster call
  COPY,       // a write by a copy (the buffer in COPY_DEST)
  WAIT,       // on the whole buffer, whatever its range says; on one buffer: its transition or, for a read-back, the fence
  READ,       // on the card
  HOST_READ,  // on the processor, over before anything recorded after it
};
inline constexpr std::array<std::string_view, 6> STEP_NAMES = {"map", "write", "copy", "wait", "read", "host_read"};
inline constexpr std::string_view STEP_MARK = "RT step ";
inline constexpr std::string_view STEP_ALL = "all";    // a WAIT on every buffer (a UAV barrier without a resource)
inline constexpr std::string_view STEP_CLAS = "clas";  // a set's clas: no write in a request may meet an earlier one of it
// But the repaired clusters', over the empty ones the templates' call wrote there, behind a wait [OURS OP-326].
inline constexpr std::string_view STEP_EMPTIED = "emptied";
inline constexpr std::string_view STEP_REPAIRED = "repaired";
inline constexpr std::string_view STEP_TEMPLATES = "templates";
// They rest in NON_PIXEL_SHADER_RESOURCE: a transition lies between a read and a write of them, not only at a copy.
inline constexpr std::array<std::string_view, 3> STEP_SHADER_RESOURCES = {"cluster_args", "sway_args", "template_offsets"};

struct Step {
  StepKind kind = StepKind::MAP;
  std::string buffer;  // no spaces, as `writer`
  uint64_t first = 0;
  uint64_t end = 0;
  std::string writer = "-";  // a write's own name; a read's: who must have written the bytes last
};

inline std::string StepLine(const Step& step) {
  return std::format("{}{} {} {} {} {}", STEP_MARK, STEP_NAMES[static_cast<size_t>(step.kind)], step.buffer, step.first, step.end, step.writer);
}

}  // namespace twattila::dlaa_helper
