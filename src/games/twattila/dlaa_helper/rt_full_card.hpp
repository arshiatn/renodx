#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "./rt_cluster_places.hpp"

// A graphics card without memory for all that a trace asks for: how many heaps the ray scene may still make, what a pool has room for, and which
// draws come into the rays then. Without Direct3D (test/tw_full_card).
namespace twattila::dlaa_helper {

// What stays free beside anything optional that is made, and where last frame's scene goes [NV: dxvk-remix
// rtx_opacity_micromap_manager.cpp:157-209, .h:57-62: nothing new from the last 512 + 384 MiB].
inline constexpr uint64_t VIDEO_ROOM_FLOOR = uint64_t{512} << 20;
inline constexpr uint64_t VIDEO_ROOM_KEPT = VIDEO_ROOM_FLOOR + (uint64_t{384} << 20);

// The most that the scene's heaps may hold together.
struct HeapAllowance {
  uint64_t bytes = UINT64_MAX;
  uint64_t kept = 0;  // what stays free for the game then
};
// By one reading of the card's free memory: heaps for what nothing stands in for are made while VIDEO_ROOM_FLOOR stays free, the others (the one
// made ahead, room to spare, plants with a still copy) while VIDEO_ROOM_KEPT does [NV: dxvk-remix rtx_opacity_micromap_manager.cpp:187-201, a budget
// of what is held and what is free past the reserve; two reserves: Blender Cycles intern/cycles/device/device.cpp GPUDevice::generic_alloc]
// [OURS OP-491: RTX Remix asks for the free memory for her micromaps alone. Of her scene, new replacement meshes wait under a ceiling by the card's
// size and show their original meanwhile, what is skinned never waits (rtx_blas_build_budget.h:40-48); ours shares the card with a game and has no
// original to show]. Heaps are never given back, so nothing swings here and her band between the two is not needed.
struct HeapsAllowed {
  HeapAllowance needed;
  HeapAllowance spare;
};
// `made`: the heaps' bytes, read before `free`: one made in between then counts once at most.
inline constexpr HeapsAllowed HeapsAllowedFor(uint64_t made, uint64_t free) {
  const auto beside = [&](uint64_t kept) {
    const uint64_t more = free - std::min(free, kept);
    return HeapAllowance{.bytes = made + std::min(more, UINT64_MAX - made), .kept = kept};
  };
  return {.needed = beside(VIDEO_ROOM_FLOOR), .spare = beside(VIDEO_ROOM_KEPT)};
}

// A scene's heaps, counted where they are made, on whatever thread [NV: dxvk-remix rtx_opacity_micromap_manager.cpp:215-223, at the allocation
// itself]: at the pickup one just made would be missing here and gone from the free memory already.
class HeapCount {
 public:
  // Whether one more of `bytes` fits beside those made and those being made.
  [[nodiscard]] bool Fits(uint64_t bytes, const HeapAllowance& allowed) const {
    const std::shared_lock lock(mutex_);
    return made_ + making_ + bytes <= allowed.bytes;
  }
  // The same, and it is being made from now on.
  [[nodiscard]] bool Begin(uint64_t bytes, const HeapAllowance& allowed) {
    const std::unique_lock lock(mutex_);
    if (made_ + making_ + bytes > allowed.bytes) return false;
    making_ += bytes;
    return true;
  }
  void End(uint64_t bytes, bool made) {
    const std::unique_lock lock(mutex_);
    making_ -= bytes;
    made_ += (made ? bytes : 0);
  }
  [[nodiscard]] uint64_t Made() const {
    const std::shared_lock lock(mutex_);
    return made_;
  }

 private:
  mutable std::shared_mutex mutex_;
  uint64_t made_ = 0;
  uint64_t making_ = 0;
};

// A pool's free ranges (offset -> count), first fit (as Tales of Arise's rt_shadows.hpp).
struct Ranges {
  std::map<uint32_t, uint32_t> free;

  bool Take(uint32_t count, uint32_t* offset) {
    for (auto range = free.begin(); range != free.end(); ++range) {
      if (range->second < count) continue;
      *offset = range->first;
      const uint32_t left = range->second - count;
      free.erase(range);
      if (left != 0) free.emplace(*offset + count, left);
      return true;
    }
    return false;
  }

  void Give(uint32_t offset, uint32_t count) {
    auto next = free.lower_bound(offset);
    if (next != free.end() && offset + count == next->first) {
      count += next->second;
      next = free.erase(next);
    }
    if (next != free.begin()) {
      auto previous = std::prev(next);
      if (previous->first + previous->second == offset) {
        previous->second += count;
        return;
      }
    }
    free.emplace(offset, count);
  }
};

// The end of a first-fit pool's taken units (everything taken lies under it): the free range reaching its end starts it.
inline uint32_t TakenEnd(const Ranges& ranges, uint32_t size) {
  if (ranges.free.empty()) return size;
  const auto& [offset, count] = *ranges.free.rbegin();
  return (offset + count == size) ? offset : size;
}

// Where first fit would put a request's new ones in a pool, tried on a copy of it. What finds a hole costs the pool no memory, only what comes to
// lie behind `taken`, the pool's end before them [NV: vk_lod_clusters 5da505b scene_streaming.cpp:1012-1038: whether a load fits is the
// allocator's own answer].
struct PoolTrial {
  Ranges free;
  uint32_t taken = 0;

  // The units of the next `count` ones that lie behind the end: none or all, for a hole lies whole in front of it.
  [[nodiscard]] uint32_t Behind(uint32_t count) {
    uint32_t place = 0;
    return (count != 0 && free.Take(count, &place) && place < taken) ? 0 : count;
  }
};

// A cluster set that found no place counts as sent with the add-on, so all sets are asked for again: once what was let go for it is free, and where
// nothing could go behind AllocationRetry's wait, else a full card has every set sent and checked anew in each frame [NV: RTX Remix a437ee8
// rtx_geometry_initializer.cpp:190-194, :215-224].
struct SetsOwed {
  AllocationRetry retry;
  bool owed = false;
  uint64_t let_go = 0;  // the request that let unused sets go for it (0: none)

  // `request`: this one, which let some go; 0: there was nothing to let go.
  constexpr void Refused(uint32_t frame, uint64_t request) {
    owed = true;
    if (request != 0) {
      let_go = request;
    } else if (let_go == 0) {
      retry.Refused(frame, 0, 0);
    }
  }
  // Whether all are asked for again now, once for each refusal. `oldest_held`: the first request whose sets let go are still held (UINT64_MAX: none).
  [[nodiscard]] constexpr bool AskAgain(uint32_t frame, uint64_t oldest_held) {
    if (!owed || (let_go != 0 ? oldest_held <= let_go : retry.Waits(frame))) return false;
    owed = false;
    let_go = 0;
    return true;
  }
};

// Who comes first where the room is short, of what nothing stands in for: the ground, walls and cloth (with the captures: ships' sails and
// ropes), then the soldiers one by one, then the grass. [NV: where a list is full, what is seen largest keeps its place and the smallest
// goes, NVIDIA-RTX/godot 49a825d render_raytracing.cpp:5270-5298, :5322-5333] [OURS OP-381: by kind; her solid angle needs each
// soldier's place, which only the card knows here.]
enum class CardTurn : uint8_t { REST,
                                SOLDIERS,
                                GRASS };

// What asks to come into the rays: a compact draw's instances, or a capture, which comes in whole.
struct CardDraw {
  uint64_t key = 0;  // its set's, or the captured mesh's
  uint32_t instances = 1;
  CardTurn turn = CardTurn::REST;
  bool capture = false;
  bool built = false;       // its clusters are built from triangles
  bool sized = true;        // the driver has told its clusters' sizes
  bool still_copy = false;  // a plant that can stand still in the rays instead
  // An instance's: clusters, the most triangles in them (from triangles alone), blocks in the clusters' memory (from templates alone), corners in
  // the helper's own piece, from `own_first` on.
  uint64_t clusters = 0;
  uint64_t built_triangles = 0;
  uint64_t blocks = 0;
  uint64_t own_first = 0;
  uint64_t own_corners = 0;
  // Of the still meshes' pools.
  uint64_t still_triangles = 0;
  uint64_t still_corners = 0;
  uint32_t granted = 0;  // GrantRoom's answer: the instances let in
};

// What stands in the scene together.
struct CardSum {
  uint64_t clusters = 0;
  uint64_t built = 0;            // of them, from triangles
  uint64_t built_triangles = 0;  // the most in those
  uint64_t blocks = 0;
  uint64_t own_end = 0;  // the highest corner, not a sum: what lies below it costs nothing
  uint64_t still_triangles = 0;
  uint64_t still_corners = 0;

  // `more` instances of it behind the `granted` ones.
  void Add(const CardDraw& draw, uint32_t more) {
    clusters += draw.clusters * more;
    built += (draw.built ? draw.clusters * more : 0);
    built_triangles += draw.built_triangles * more;
    blocks += draw.blocks * more;
    if (draw.own_corners != 0 && draw.granted + more != 0) {
      own_end = std::max(own_end, draw.own_first + (draw.own_corners * (uint64_t{draw.granted} + more)));
    }
    still_triangles += draw.still_triangles * more;
    still_corners += draw.still_corners * more;
  }
};

// The last request's scene: how many instances of each set, and how many captures of each mesh. By key and number, not by draw: with one man more
// a whole draw would else count as new, and lose its rays to every draw that comes into view.
struct StoodIn {
  std::unordered_map<uint64_t, uint64_t> sets;
  std::unordered_map<uint64_t, uint64_t> captures;
};

// Shares out a card that has no room for all of `draws`: what stood in the last scene stays, only what is new is left out [NV: vk_lod_clusters
// 5da505b scene_streaming.cpp:1013-1038, what is resident stays, the new load is dropped]; with less room than then those of it that fit, one by
// one, and nothing new in their place. Then what is new, instance by instance, by its turn
// (CardTurn, OP-381: templates of known size, clusters from triangles, soldiers, grass, sets without a size), then plants with a still copy,
// each mesh whole: while one of the others is left out none, and one that stood still behind those that swayed. `start`: what is in whatever
// comes. `fits(sum)`: the card holds that much; for more it may not say yes where it said no for less. `stood_still`: the plants' meshes that
// stood still in the last scene.
template <typename StoodStill, typename Fits>
CardSum GrantRoom(const StoodIn& stood, const StoodStill& stood_still, const CardSum& start, const Fits& fits, std::vector<CardDraw>* draws) {
  const auto rank = [](const CardDraw* draw) {
    if (!draw->sized) return 4;
    if (draw->turn == CardTurn::GRASS) return 3;
    if (draw->turn == CardTurn::SOLDIERS && !draw->capture) return 2;
    return draw->built ? 1 : 0;
  };
  std::vector<CardDraw*> placed;
  std::vector<CardDraw*> plants;
  for (CardDraw& draw : *draws) {
    draw.granted = 0;
    if (draw.instances == 0) continue;
    (draw.still_copy ? plants : placed).push_back(&draw);
  }
  std::ranges::stable_sort(placed, std::ranges::less{}, rank);
  CardSum sum = start;
  const auto let_in = [&](CardDraw* draw, uint32_t more) {
    CardSum with = sum;
    with.Add(*draw, more);
    if (!fits(with)) return false;
    sum = with;
    draw->granted += more;
    return true;
  };
  // As many of `most` as fit: all of them, else by halves.
  const auto let_in_most = [&](CardDraw* draw, uint32_t most) {
    const uint32_t end = draw->granted + most;
    for (uint32_t more = most; more != 0;) {
      const bool came = let_in(draw, more);
      more = (came ? std::min(more, end - draw->granted) : more / 2);
    }
  };
  StoodIn left = stood;
  for (CardDraw* const draw : placed) {
    std::unordered_map<uint64_t, uint64_t>& kind = (draw->capture ? left.captures : left.sets);
    const auto had = kind.find(draw->key);
    if (had == kind.end()) continue;
    const auto stays = static_cast<uint32_t>(std::min<uint64_t>(draw->instances, had->second));
    had->second -= stays;
    if (stays != 0) {
      let_in_most(draw, stays);
    }
  }
  bool left_out = false;
  for (CardDraw* const draw : placed) {
    let_in_most(draw, draw->instances - draw->granted);
    left_out = left_out || draw->granted != draw->instances;
  }
  if (left_out) return sum;
  std::vector<std::vector<CardDraw*>> meshes;  // each plant mesh's draws, in the order of their first ones
  std::unordered_map<uint64_t, size_t> mesh_of;
  for (CardDraw* const draw : plants) {
    const auto [place, first] = mesh_of.try_emplace(draw->key, meshes.size());
    if (first) {
      meshes.emplace_back();
    }
    meshes[place->second].push_back(draw);
  }
  for (const bool stood_before : {false, true}) {
    for (const std::vector<CardDraw*>& mesh : meshes) {
      if (stood_still.contains(mesh.front()->key) != stood_before) continue;
      CardSum with = sum;
      for (const CardDraw* const draw : mesh) with.Add(*draw, draw->instances);
      if (!fits(with)) continue;
      sum = with;
      for (CardDraw* const draw : mesh) draw->granted = draw->instances;
    }
  }
  return sum;
}

}  // namespace twattila::dlaa_helper
