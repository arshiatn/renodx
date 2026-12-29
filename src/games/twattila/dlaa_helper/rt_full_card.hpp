#pragma once

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

// A graphics card without memory for all that a trace asks for: how many heaps the ray scene may still make, and which of its draws come into the
// rays then. Without Direct3D (test/tw_full_card).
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
// of what is held and what is free past the reserve; two reserves: Blender Cycles intern/cycles/device/device.cpp GPUDevice::generic_alloc] [OURS
// OP-491: RTX Remix asks nothing for her scene, her renderer owns the card; ours shares it with a game]. Heaps are never given back, so nothing
// swings here and her band between the two is not needed.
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
  // An instance's: clusters, blocks in the clusters' memory (from templates alone), corners in the helper's own piece, from `own_first` on.
  uint64_t clusters = 0;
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
  uint64_t built = 0;  // of them
  uint64_t blocks = 0;
  uint64_t own_end = 0;  // the highest corner, not a sum: what lies below it costs nothing
  uint64_t still_triangles = 0;
  uint64_t still_corners = 0;

  // `more` instances of it behind the `granted` ones.
  void Add(const CardDraw& draw, uint32_t more) {
    clusters += draw.clusters * more;
    built += (draw.built ? draw.clusters * more : 0);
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
// 5da505b scene_streaming.cpp:1013-1038, what is resident stays, the new load is dropped]. Then what is new, instance by instance, by its turn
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
  StoodIn left = stood;
  for (CardDraw* const draw : placed) {
    std::unordered_map<uint64_t, uint64_t>& kind = (draw->capture ? left.captures : left.sets);
    const auto had = kind.find(draw->key);
    if (had == kind.end()) continue;
    const auto stays = static_cast<uint32_t>(std::min<uint64_t>(draw->instances, had->second));
    had->second -= stays;
    if (stays != 0) {
      let_in(draw, stays);
    }
  }
  bool left_out = false;
  for (CardDraw* const draw : placed) {
    // As many as fit: all of them, else by halves.
    for (uint32_t more = draw->instances - draw->granted; more != 0;) {
      const bool came = let_in(draw, more);
      more = (came ? std::min(more, draw->instances - draw->granted) : more / 2);
    }
    left_out = left_out || draw->granted != draw->instances;
  }
  if (left_out) return sum;
  for (const bool stood_before : {false, true}) {
    for (CardDraw* const first : plants) {
      if (first->granted != 0 || stood_still.contains(first->key) != stood_before) continue;
      CardSum with = sum;
      for (const CardDraw* const draw : plants) {
        if (draw->key == first->key) {
          with.Add(*draw, draw->instances);
        }
      }
      if (!fits(with)) continue;
      sum = with;
      for (CardDraw* const draw : plants) {
        if (draw->key == first->key) {
          draw->granted = draw->instances;
        }
      }
    }
  }
  return sum;
}

}  // namespace twattila::dlaa_helper
