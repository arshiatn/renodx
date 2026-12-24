/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The builder follows the steps of Falcor 9's light BVH (Source/Falcor/Rendering/Lights/LightBVHBuilder.cpp,
 * LightBVHSampler.cpp: Copyright (c) 2015-23, NVIDIA CORPORATION, BSD 3-Clause License); no code of it is copied.
 */

// NVIDIA's light tree over the frame's torches (R-2574): a surface that no screen list knows picks one of thousands with a
// walk of a dozen steps (rt_light_tree.hlsli LightTreePick) [NV: Moreau + Clarberg, "Importance Sampling of Many Lights on
// the GPU", Ray Tracing Gems chapter 18, 2019; Falcor 9 Rendering/Lights]. It is cut beside the frame and refitted on the card
// (rt_light_tree_refit.hlsl) [NV: Moreau + Pharr + Clarberg, "Dynamic Many-Light Sampling for Real-Time Ray Tracing", HPG 2019,
// section 3.2].
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <future>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "rt_light_list.hpp"

namespace twattila::dlaa_helper {

// rt_light_tree.hlsli LightTreeNode, which only the card writes. Node 0 is the root; N torches make 2 N - 1 nodes. The torches that
// came since the cut have a tree of their own, its root at LIGHT_TREE_NEW_ROOT.
struct LightTreeNode {
  std::array<float, 3> low = {};   // its box, from the frame's eye
  uint32_t power_reach = 0;        // two halves, both rounded up: the power (the root's is 60,000); above it the reach, 0 = no end
  std::array<float, 3> high = {};
  uint32_t link = 0;               // the first of its two children, which lie side by side, or LIGHT_TREE_LEAF + the torch's number
};
static_assert(sizeof(LightTreeNode) == 32);
inline constexpr uint32_t LIGHT_TREE_LEAF = 0x80000000u;
inline constexpr uint32_t LIGHT_TREE_NEWCOMERS = 1024;  // that may come before the next cut is there
inline constexpr uint32_t LIGHT_TREE_NEW_ROOT = dlaa_bridge::RT_LISTED_LIGHTS * 2;  // rt_light_tree.hlsli
inline constexpr uint32_t LIGHT_TREE_NODES = LIGHT_TREE_NEW_ROOT + (LIGHT_TREE_NEWCOMERS * 2);  // rt_light_tree_refit.hlsl PLAN_ORDER

struct LightTreeTorch {
  std::array<double, 3> place = {};
  double power = 0.;

  bool operator==(const LightTreeTorch&) const = default;
};

// A list's torches with the light each one sends, as rt_light_pdf.hlsl weighs it (in Game's Look the brightness alone, since the
// fall-off to the reach stands beside it, OP-223): every torch of a list has the same form, so the factors they share are left out. One
// without a reach sends none, and neither does one with a number that is not finite, which stands where the one before it does: summed up
// to the root it would take every torch's chance with it [NV: Falcor 2 emissive_triangle_tree.cpp:581-594 refuses a tree with
// such a node].
inline std::vector<LightTreeTorch> LightTreeTorches(std::span<const dlaa_bridge::RtLight> lights) {
  std::vector<LightTreeTorch> torches;
  torches.reserve(lights.size());
  for (const dlaa_bridge::RtLight& light : lights) {
    constexpr double LINEAR_FIT = 0.0256234743 / 0.0131040977;  // torch_falloff.hlsli TORCH_FIT_LINEAR / TORCH_FIT_SMOOTH
    double power = (0.2126 * std::max(light.colour[0], 0.f)) + (0.7152 * std::max(light.colour[1], 0.f)) + (0.0722 * std::max(light.colour[2], 0.f));
    if ((light.kind & dlaa_bridge::RT_LIGHT_REAL) != 0) {
      power *= double{light.reach} * light.reach * ((light.kind & dlaa_bridge::RT_LIGHT_LINEAR) != 0 ? LINEAR_FIT : 1.);
    }
    if (std::ranges::all_of(light.place, [](float axis) { return std::isfinite(axis); }) && std::isfinite(light.reach) && light.reach > 0.f && std::isfinite(power)) {
      torches.push_back({.place = {light.place[0], light.place[1], light.place[2]}, .power = power});
    } else {
      torches.push_back({.place = (torches.empty() ? std::array<double, 3>{} : torches.back().place)});
    }
  }
  return torches;
}

class LightTree {
 public:
  // `radius`: the torches' (rt_scene.hlsli light_size). Light goes to a point of the torch's sphere, so its box holds all of it
  // [NV: LightBVHBuilder.cpp:250-254 takes the emitter's own corners]; 1 mm at least, torch_falloff.hlsli TorchFalloff's nearest.
  LightTree(std::span<const LightTreeTorch> torches, float radius)
      : radius_(std::max(double{radius}, 1e-3)), torches_(static_cast<uint32_t>(torches.size())) {
    links_ = Cut(torches, 0, 0);
    SetNewcomers({});
  }

  // The torches that came since the cut, numbered on behind the tree's. They stand in a tree of their own, and a surface looks at
  // candidates of both: so nothing of the big tree changes, and a new torch is found at once by the surfaces beside it
  // [NV: PhysX 5 GuAABBPruner.cpp:249-287, every query asks the old tree and the second structure that holds what came while
  // the next one is built; RTXDI DI/InitialSampling.hlsli:592-646, each set of lights has a number of candidates of its own].
  // LIGHT_TREE_NEWCOMERS at most. None: the root is a leaf without a torch, its table entry is the first one behind the tree's.
  void SetNewcomers(std::span<const LightTreeTorch> newcomers) {
    new_links_ = newcomers.empty() ? std::vector<uint32_t>{LIGHT_TREE_LEAF + torches_} : Cut(newcomers, torches_, LIGHT_TREE_NEW_ROOT);
    SetOrder();
  }

  [[nodiscard]] uint32_t Torches() const { return torches_; }  // of the cut
  // Each node's first child, or LIGHT_TREE_LEAF + the torch's number in the tree: of the nodes from 0 on, and of those from
  // LIGHT_TREE_NEW_ROOT on.
  [[nodiscard]] std::span<const uint32_t> Links() const { return links_; }
  [[nodiscard]] std::span<const uint32_t> NewLinks() const { return new_links_; }
  // The nodes of both trees as the card refits them: the leaves, then the inner nodes from the deepest level up, the roots last
  // [NV: Falcor 9 LightBVH.cpp:219-270]; Levels: where each of these parts ends.
  [[nodiscard]] std::span<const uint32_t> Order() const { return order_; }
  [[nodiscard]] std::span<const uint32_t> Levels() const { return levels_; }
#if defined(RENODX_RECORDER)
  double cut_ms = 0.;  // how long its cut took
#endif

 private:
  struct Box {
    std::array<double, 3> low = {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
    std::array<double, 3> high = {-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};

    void Add(const Box& other) {
      for (size_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], other.low[axis]);
        high[axis] = std::max(high[axis], other.high[axis]);
      }
    }
  };
  struct Leaf {
    LightTreeTorch torch;
    uint32_t number = 0;
  };
  struct Bin {
    Box places;  // the torches' centres
    double power = 0.;
    size_t torches = 0;

    void Add(const Bin& other) {
      places.Add(other.places);
      power += other.power;
      torches += other.torches;
    }
  };

  // The links of a tree over `torches`, numbered from `first_number` on; its root stands at `root`, its other nodes behind it.
  [[nodiscard]] std::vector<uint32_t> Cut(std::span<const LightTreeTorch> torches, uint32_t first_number, uint32_t root) const {
    std::vector<Leaf> leaves(torches.size());
    for (uint32_t number = 0; number < torches.size(); ++number) leaves[number] = {.torch = torches[number], .number = first_number + number};
    std::vector<uint32_t> links;
    links.reserve(torches.size() * 2);
    links.resize(1);
    CutNode(leaves, root, 0, 0, &links);
    return links;
  }

  // `node` over `torches` and all below it [NV: LightBVHBuilder.cpp buildInternal, :671-870 its default heuristic BinnedSAOH
  // with one torch a leaf (maxTriangleCountPerLeaf) and without cones: torches shine to all sides].
  void CutNode(std::span<Leaf> torches, uint32_t root, uint32_t node, uint32_t depth, std::vector<uint32_t>* links) const {
    if (torches.size() == 1) {
      (*links)[node] = LIGHT_TREE_LEAF + torches[0].number;
      return;
    }

    Box places;
    for (const Leaf& leaf : torches) places.Add({.low = leaf.torch.place, .high = leaf.torch.place});
    std::array<double, 3> sides;
    for (size_t axis = 0; axis < 3; ++axis) sides[axis] = places.high[axis] - places.low[axis] + (2. * radius_);
    const double longest = std::ranges::max(sides);

    // Halves by number along the longest side, where no cut parts the torches [NV: :851, computeSplitWithEqual], and from level
    // 32 on, so that no walk is longer than 48 steps: Falcor stops with an error at level 64 (:390), Embree makes a balanced
    // tree of what is left near its deepest level [REF: Embree kernels/builders/bvh_builder_sah.h createLargeLeaf].
    size_t cut_axis = (sides[2] == longest) ? 2 : ((sides[1] == longest) ? 1 : 0);
    size_t cut = torches.size() / 2;
    double least = std::numeric_limits<double>::infinity();
    for (size_t axis = 0; axis < 3 && depth < 32; ++axis) {
      constexpr size_t BINS = 16;
      std::array<Bin, BINS> bins;
      for (const Leaf& leaf : torches) {
        const double along = leaf.torch.place[axis] - places.low[axis] + radius_;
        bins[std::min(static_cast<size_t>(along * (BINS / sides[axis])), BINS - 1)].Add(
            {.places = {.low = leaf.torch.place, .high = leaf.torch.place}, .power = leaf.torch.power, .torches = 1});
      }
      // A side's cost: its power x its box's area [NV: :671 evalSAOH].
      const auto cost_of = [&](const Bin& side) {
        const double x = side.places.high[0] - side.places.low[0] + (2. * radius_);
        const double y = side.places.high[1] - side.places.low[1] + (2. * radius_);
        const double z = side.places.high[2] - side.places.low[2] + (2. * radius_);
        return side.power * ((x * y) + (y * z) + (z * x));
      };
      // An empty bin (13 of 16 on average: eight nodes in ten hold at most 8 torches) leaves the side and its cost as they are.
      std::array<double, BINS - 1> costs;
      Bin left;
      double side_cost = 0.;
      for (size_t bin = 0; bin < costs.size(); ++bin) {
        if (bins[bin].torches != 0) {
          left.Add(bins[bin]);
          side_cost = cost_of(left);
        }
        costs[bin] = side_cost;
      }
      Bin right;
      side_cost = 0.;
      for (size_t bin = costs.size(); bin > 0; --bin) {
        if (bins[bin].torches != 0) {
          right.Add(bins[bin]);
          side_cost = cost_of(right);
        }
        costs[bin - 1] += side_cost;
      }
      const size_t cheapest = static_cast<size_t>(std::ranges::min_element(costs) - costs.begin());
      size_t axis_cut = 0;
      for (size_t bin = 0; bin <= cheapest; ++bin) axis_cut += bins[bin].torches;
      const double cost = costs[cheapest] * (longest / sides[axis]);  // against long thin nodes [NV: :819-820]
      if (axis_cut == 0 || axis_cut == torches.size() || !(cost < least)) continue;
      least = cost;
      cut = axis_cut;
      cut_axis = axis;
    }
    std::ranges::nth_element(torches, torches.begin() + static_cast<ptrdiff_t>(cut), {}, [cut_axis](const Leaf& leaf) { return leaf.torch.place[cut_axis]; });
    const auto pair = static_cast<uint32_t>(links->size());
    (*links)[node] = root + pair;
    links->resize(pair + 2);
    CutNode(torches.first(cut), root, pair, depth + 1, links);
    CutNode(torches.subspan(cut), root, pair + 1, depth + 1, links);
  }

  void SetOrder() {
    order_.clear();
    levels_.clear();
    const auto link_of = [&](uint32_t node) { return (node < LIGHT_TREE_NEW_ROOT) ? links_[node] : new_links_[node - LIGHT_TREE_NEW_ROOT]; };
    std::vector<uint32_t> inner;  // level by level from the roots down
    const auto add = [&](uint32_t node) {
      std::vector<uint32_t>& to = ((link_of(node) & LIGHT_TREE_LEAF) != 0 ? order_ : inner);
      to.push_back(node);
    };
    add(0);
    add(LIGHT_TREE_NEW_ROOT);
    std::vector<size_t> starts = {0};  // of the levels in `inner`
    while (starts.back() < inner.size()) {
      const size_t end = inner.size();
      for (size_t place = starts.back(); place < end; ++place) {
        const uint32_t pair = link_of(inner[place]);
        add(pair);
        add(pair + 1);
      }
      starts.push_back(end);
    }
    levels_.push_back(static_cast<uint32_t>(order_.size()));
    for (size_t level = starts.size() - 1; level-- > 0;) {
      order_.insert(order_.end(), inner.begin() + static_cast<ptrdiff_t>(starts[level]), inner.begin() + static_cast<ptrdiff_t>(starts[level + 1]));
      levels_.push_back(static_cast<uint32_t>(order_.size()));
    }
  }

  double radius_ = 0.;
  uint32_t torches_ = 0;
  std::vector<uint32_t> links_;
  std::vector<uint32_t> new_links_;
  std::vector<uint32_t> order_;
  std::vector<uint32_t> levels_;
};

// The tree in use and the next one, which is cut from a copy of the list on a thread of its own while the card refits the old
// one [NV: Moreau + Pharr + Clarberg 2019, section 3.2 and figure 5; PhysX 5 GuAABBPruner.h, .cpp: the same with what comes and
// goes in between]. A default one forgets everything (its cut, if one is running, is waited for: std::async's future does that).
class LightTreeUpkeep {
 public:
  // Once a frame, before any walk. `torches`: LightTreeTorches of the whole list. `previous_to_current`: MatchLights' map from
  // the last frame's list to it; after a frame without an Update everything starts anew. `lands_after`: a cut lands exactly so many
  // frames after it began, waited for (equal plays); none: once it is ready, never waited for. True: the card may walk Tree() with
  // Table() in this frame; false: no tree yet, too many newcomers for it, or no light at all.
  [[nodiscard]] bool Update(std::vector<LightTreeTorch> torches, std::span<const uint32_t> previous_to_current, uint32_t frame, float radius,
                            std::optional<uint32_t> lands_after) {
#if defined(RENODX_RECORDER)
    struct Longest {
      double* kept;
      std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
      ~Longest() { *kept = std::max(*kept, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()); }
    };
    const Longest longest = {.kept = &counts.longest_update_ms};
#endif
    if (last_frame_ != std::optional(frame - 1)) {
      tree_.reset();
      now_of_used_.clear();
      cut_from_.clear();
      stale_ = cut_.valid();
    }
    last_frame_ = frame;
    const auto follow = [&](std::vector<uint32_t>* now_of) {
      for (uint32_t& number : *now_of) number = (number < previous_to_current.size() ? previous_to_current[number] : NO_MATCHING_LIGHT);
    };
    follow(&now_of_used_);
    follow(&now_of_making_);

    if (cut_.valid() && (lands_after ? frame - cut_frame_ >= *lands_after : cut_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
      std::unique_ptr<LightTree> made = cut_.get();
      if (!std::exchange(stale_, false)) {
        tree_ = std::move(made);
        now_of_used_ = std::move(now_of_making_);
        used_frame_ = cut_frame_;
        ++plan_number_;
#if defined(RENODX_RECORDER)
        ++counts.cuts;
        counts.longest_cut_ms = std::max(counts.longest_cut_ms, tree_->cut_ms);
#endif
      }
      now_of_making_.clear();
    }

    if (tree_) {
      std::vector<uint8_t> known(torches.size());
      for (const uint32_t number : now_of_used_) {
        if (number != NO_MATCHING_LIGHT) known[number] = 1;
      }
      // Who came since the cut stands behind the cut's own torches, and leaves when it goes.
      const size_t before = now_of_used_.size();
      now_of_used_.erase(std::remove(now_of_used_.begin() + tree_->Torches(), now_of_used_.end(), NO_MATCHING_LIGHT), now_of_used_.end());
      bool others = now_of_used_.size() != before;
      for (uint32_t number = 0; number < torches.size(); ++number) {
        if (known[number] != 0 || torches[number].power <= 0.) continue;
        now_of_used_.push_back(number);
        others = true;
      }
      if (now_of_used_.size() - tree_->Torches() > LIGHT_TREE_NEWCOMERS) {
        tree_.reset();
        now_of_used_.clear();
#if defined(RENODX_RECORDER)
        ++counts.given_up;
#endif
      } else if (others) {
        std::vector<LightTreeTorch> newcomers;
        for (const uint32_t number : std::span(now_of_used_).subspan(tree_->Torches())) newcomers.push_back(torches[number]);
        tree_->SetNewcomers(newcomers);
        ++plan_number_;
      }
    }

    const double power = std::accumulate(torches.begin(), torches.end(), 0., [](double sum, const LightTreeTorch& torch) { return sum + torch.power; });
    table_.clear();
    for (const uint32_t number : now_of_used_) {
      const double share = (number != NO_MATCHING_LIGHT && power > 0.) ? (torches[number].power / power) : 0.;
      table_.push_back({number, std::bit_cast<uint32_t>(static_cast<float>(share * 60000.))});
    }
    if (tree_ && now_of_used_.size() == tree_->Torches()) table_.push_back({NO_MATCHING_LIGHT, 0u});  // SetNewcomers: none

    // The same list as the last cut's gives the same tree [NV: Falcor 9 LightBVHSampler.cpp:51-73]; while the tree was given up or
    // torches stand beside it the next one is needed all the same [NV: PhysX 5 GuAABBPruner.cpp:438]. No torch: nothing to cut.
    if (!cut_.valid() && !torches.empty() && (torches != cut_from_ || !tree_ || now_of_used_.size() != tree_->Torches())) {
      cut_from_ = std::move(torches);
      cut_frame_ = frame;
      now_of_making_.resize(cut_from_.size());
      std::iota(now_of_making_.begin(), now_of_making_.end(), 0u);
      cut_ = std::async(std::launch::async, [from = cut_from_, radius] {
        // The thread is a pool's: it gets its priority back.
        struct Lowest {
          int before = GetThreadPriority(GetCurrentThread());
          Lowest() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST); }
          ~Lowest() { SetThreadPriority(GetCurrentThread(), before); }
        };
        [[maybe_unused]] const Lowest lowest;
#if defined(RENODX_RECORDER)
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        std::unique_ptr<LightTree> made = std::make_unique<LightTree>(from, radius);
        made->cut_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return made;
#else
        return std::make_unique<LightTree>(from, radius);
#endif
      });
    }
    return tree_ && power > 0.;
  }

  // Valid while Update's last answer was true.
  [[nodiscard]] const LightTree& Tree() const { return *tree_; }
  // How many came since the cut and still burn.
  [[nodiscard]] uint32_t Newcomers() const { return static_cast<uint32_t>(now_of_used_.size()) - tree_->Torches(); }
  // Two words for each torch of the tree: its number in this frame's list (NO_MATCHING_LIGHT: gone), its power as a float (all
  // the list's together 60,000).
  [[nodiscard]] std::span<const std::array<uint32_t, 2>> Table() const { return table_; }
  // Another number: Tree()'s links (of either tree) and order are others.
  [[nodiscard]] uint32_t PlanNumber() const { return plan_number_; }
  [[nodiscard]] uint32_t CutFrame() const { return used_frame_; }
#if defined(RENODX_RECORDER)
  struct Counts {
    uint32_t cuts = 0;      // that were taken into use
    uint32_t given_up = 0;  // trees with more than LIGHT_TREE_NEWCOMERS new torches
    double longest_cut_ms = 0.;
    double longest_update_ms = 0.;
  } counts;
#endif

 private:
  std::unique_ptr<LightTree> tree_;
  std::vector<uint32_t> now_of_used_;  // the tree's torches in the last Update's list
  std::vector<std::array<uint32_t, 2>> table_;
  uint32_t plan_number_ = 0;
  uint32_t used_frame_ = 0;
  std::optional<uint32_t> last_frame_;
  std::vector<LightTreeTorch> cut_from_;  // the last cut's list
  std::vector<uint32_t> now_of_making_;   // the same torches in the last Update's list, while it is cut
  uint32_t cut_frame_ = 0;
  bool stale_ = false;  // the running cut began before a gap
  std::future<std::unique_ptr<LightTree>> cut_;
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_
