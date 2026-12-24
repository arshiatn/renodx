/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <algorithm>
#include <array>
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

// cluster_args_ (and the sway's copy): the template arguments, the places, the arguments of the clusters built from
// triangles, for rooms of so many clusters. The built room may grow after the compact pass wrote the first two, so nothing
// that pass writes may lie behind the built arguments.
struct ArgumentsLayout {
  uint32_t templated = 0;
  uint32_t built = 0;

  [[nodiscard]] constexpr uint64_t Places() const { return uint64_t{templated} * 32; }
  [[nodiscard]] constexpr uint64_t Built() const { return uint64_t{templated} * 40; }
  [[nodiscard]] constexpr uint64_t Bytes() const { return Built() + (uint64_t{built} * 64); }
};

// Each of a set's clusters' first block in one instance, and the instance's blocks. `asked`: from the driver's sizes, else
// every cluster has the driver's most.
struct ClusterPlaces {
  std::vector<uint32_t> first_blocks;
  uint32_t blocks = 0;
  bool asked = false;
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

// What a request asks for, counted before anything grows or is placed [NV: vk_animated_clusters 497b6d0
// renderer_raytrace_clusters.cpp:836-851, :900-903, the sum of all sizes, then the room, then the addresses]. An upper bound:
// what a full pool leaves out later is counted too.
struct RequestCount {
  struct Blocks {
    uint64_t known = 0;
    uint64_t waiting_clusters = 0;  // their size not back yet
  };
  uint64_t templated = 0;
  uint64_t built = 0;     // the draws' from triangles
  uint64_t captured = 0;  // the captures', from triangles too, but for `drawn_grass`
  uint64_t drawn_grass = 0;
  uint64_t masked_triangles = 0;  // of all alpha-tested draws and captures
  Blocks placed = {};             // the templated draws' without a still copy
  Blocks swaying = {};            // and those' with one

  void AddDraw(const ClusterPlaces& places, uint64_t clusters, uint32_t instances, bool from_templates, bool still_copy) {
    if (!from_templates) {
      built += clusters;
      return;
    }
    templated += clusters;
    Blocks& blocks = (still_copy ? swaying : placed);
    if (places.asked) {
      blocks.known += uint64_t{places.blocks} * instances;
    } else {
      blocks.waiting_clusters += clusters;
    }
  }

  // `drawn`: alpha-tested grass, in no cluster while its UVs find room.
  void AddCapture(uint32_t triangles, uint32_t cluster_triangles, bool drawn) {
    (drawn ? drawn_grass : captured) += (triangles + cluster_triangles - 1) / cluster_triangles;
  }

  // The clusters from triangles, in a slot with room for `uvs` UVs: grass captured as drawn that finds none there loses its alpha
  // test and becomes clusters.
  [[nodiscard]] constexpr uint64_t FromTriangles(uint64_t uvs) const {
    return built + captured + ((masked_triangles * 3 <= uvs) ? 0 : drawn_grass);
  }
};

// The rooms in clusters of the two runs.
struct ClusterRuns {
  uint32_t templated = 0;
  uint32_t built = 0;

  bool operator==(const ClusterRuns&) const = default;
};
inline constexpr uint32_t CLUSTER_STEP = 8192;

// `rooms` for what was wanted: a run filled past 3/4 gets half again its room or a third more than it wanted, in steps of
// CLUSTER_STEP. Both together stay within `limit`, and neither shrinks.
inline constexpr ClusterRuns GrownRooms(const ClusterRuns& rooms, uint64_t templated_wanted, uint64_t built_wanted, uint32_t limit) {
  const auto grown = [limit](uint32_t room, uint64_t wanted, uint32_t other) {
    if (wanted * 4 <= uint64_t{room} * 3) return room;
    const uint64_t step = std::max<uint64_t>(uint64_t{room} * 3 / 2, wanted * 4 / 3);
    return static_cast<uint32_t>(std::min<uint64_t>((step + CLUSTER_STEP - 1) / CLUSTER_STEP * CLUSTER_STEP, limit - other));
  };
  const uint32_t templated = grown(rooms.templated, templated_wanted, rooms.built);
  return {.templated = templated, .built = grown(rooms.built, built_wanted, templated)};
}

// Where a request's runs start in clas_, in bytes: the clusters built from triangles (one IMPLICIT batch, its size known before the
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

  // The bytes of the clusters built from triangles, placed before the template instances: all this request's need, or when both runs
  // together need more than is mapped behind `front`, the same share of its need as the other run gets. `templated_need`: of the
  // draws without a still copy (a plant stands still before a soldier is left out). [OURS: RTXMG lowers the detail of everything by
  // one scale from the last build's load (update_tess_rate.hlsl); we have no detail to lower, so both runs leave clusters out by
  // that load.]
  [[nodiscard]] constexpr uint64_t KeptForBuilt(uint64_t templated_need, uint64_t built_need, uint64_t front = 0) const {
    const uint64_t room = mapped - std::min(front, mapped);
    const uint64_t needed = templated_need + built_need;
    if (needed <= room) return built_need;
    return static_cast<uint64_t>(static_cast<double>(built_need) * (static_cast<double>(room) / static_cast<double>(needed)));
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
  // often it is asked in it [NV: vk_lod_clusters scene_streaming.cpp:535-550, :2646-2661, which counts the loads under way at
  // their most as well].
  [[nodiscard]] constexpr uint64_t Target(uint64_t known, uint64_t waiting) const {
    const uint64_t wanted = std::max(known + waiting, known + STEP_BYTES);
    const uint64_t target = std::min((wanted + STEP_BYTES - 1) / STEP_BYTES * STEP_BYTES, limit);
    return (all_steps && !refused) ? target : std::min(target, mapped - grown + STEP_BYTES);
  }

  [[nodiscard]] constexpr uint64_t StepsTo(uint64_t target) const {
    return (target - std::min(target, mapped) + STEP_BYTES - 1) / STEP_BYTES;
  }

  // A growth to `target` of which the card gave the first `steps` (asked for one after the other, up to the first refusal):
  // they are kept, and nothing else changes, so the next request asks again [NV: vk_lod_clusters scene_streaming.cpp:535-550,
  // :2655-2666: one step a request, a refused one returns 0]. The caller asks on its worker while `refused` is set. [OURS:
  // the worker, as for every heap after the opening; NVIDIA grows inside the frame.]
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

// `places`: byte offsets in clas_ (one before it wraps around, so it is past the budget). A cluster's end counts the larger of
// its two sizes. The run built from triangles is one more entry: its start, and its whole answer twice (under 4 GB).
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
    // A place that would wrap (before clas_) has no end the next one could begin behind.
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
inline constexpr std::string_view STEP_CLAS = "clas";  // clas_: no write in a request may meet an earlier one of it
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
