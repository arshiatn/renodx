/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The builder follows the steps of Falcor 9's light BVH (Source/Falcor/Rendering/Lights/LightBVHBuilder.cpp,
 * LightBVHSampler.cpp, LightBVHRefit.cs.slang: Copyright (c) 2015-23, NVIDIA CORPORATION, BSD 3-Clause License); no code of
 * it is copied.
 */

// NVIDIA's light tree over the frame's torches (R-2574): a surface that no screen list knows picks one of thousands with a
// walk of a dozen steps (rt_light_tree.hlsli LightTreePick) [NV: Moreau + Clarberg, "Importance Sampling of Many Lights on
// the GPU", Ray Tracing Gems chapter 18, 2019; Falcor 9 Rendering/Lights].
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_

#include <windows.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "../dlaa_bridge.h"
#include "rt_light_list.hpp"

namespace twattila::dlaa_helper {

// rt_light_tree.hlsli LightTreeNode. Node 0 is the root; N torches make 2 N - 1 nodes, at most 65,535 (2.1 MB).
struct LightTreeNode {
  std::array<float, 3> low = {};   // its box, from the eye given to Update
  uint32_t power_reach = 0;        // two halves, both rounded up: the power (the root's is 60,000); above it the reach, 0 = no end
  std::array<float, 3> high = {};
  uint32_t link = 0;               // the right child (the left one follows its parent), or LIGHT_TREE_LEAF + the torch's number
};
static_assert(sizeof(LightTreeNode) == 32);
inline constexpr uint32_t LIGHT_TREE_LEAF = 0x80000000u;

class LightTree {
 public:
  // The tree over `lights` as sent (true places); valid until the next Update. `current_to_previous`: MatchLights'
  // map to the list of the last Update; empty when any list came between the two, or none did: a new tree. `eye`: what the
  // surfaces' places are counted from (0 when nothing is taken off them). `radius`: the torches' (rt_scene.hlsli light_size).
  // The same torches keep their tree, with new boxes and powers [NV: LightBVHSampler.cpp:50-72: a new layout is built, moved
  // lights are refitted], until it is worn out (below).
  std::span<const LightTreeNode> Update(std::span<const dlaa_bridge::RtLight> lights, std::span<const uint32_t> current_to_previous,
                                        const std::array<float, 3>& eye, float radius) {
    if (lights.empty()) {
      links_.clear();
      return {};
    }
    // Light goes to a point of the torch's sphere, so its box holds all of it [NV: LightBVHBuilder.cpp:250-254 takes the
    // emitter's own corners]; 1 mm at least, torch_falloff.hlsli TorchFalloff's nearest.
    radius_ = std::max(double{radius}, 1e-3);
    // The light a torch sends, as rt_light_pdf.hlsl weighs it: every torch of a list has the same form, so the factors they
    // share are left out.
    powers_.resize(lights.size());
    std::ranges::transform(lights, powers_.begin(), [](const dlaa_bridge::RtLight& light) {
      constexpr double LINEAR_FIT = 0.0256234743 / 0.0131040977;  // torch_falloff.hlsli TORCH_FIT_LINEAR / TORCH_FIT_SMOOTH
      const double luminance = (0.2126 * std::max(light.colour[0], 0.f)) + (0.7152 * std::max(light.colour[1], 0.f))
                               + (0.0722 * std::max(light.colour[2], 0.f));
      if ((light.kind & dlaa_bridge::RT_LIGHT_REAL) == 0) return luminance;
      return luminance * light.reach * light.reach * ((light.kind & dlaa_bridge::RT_LIGHT_LINEAR) != 0 ? LINEAR_FIT : 1.);
    });
    // A torch with a number that is not finite gives no light and stands at the eye: summed up to the root it would take every
    // torch's chance with it [NV: Falcor 2 emissive_triangle_tree.cpp:581-594 refuses a tree with such a node].
    places_.resize(lights.size());
    for (size_t number = 0; number < lights.size(); ++number) {
      const dlaa_bridge::RtLight& light = lights[number];
      places_[number] = {light.place[0], light.place[1], light.place[2]};
      if (std::ranges::all_of(light.place, [](float axis) { return std::isfinite(axis); }) && std::isfinite(light.reach) && std::isfinite(powers_[number])) continue;
      places_[number] = {eye[0], eye[1], eye[2]};
      powers_[number] = 0.;
    }

    // Where each torch of the tree is in this list: only when each of them is there once and no other torch is.
    bool same = links_.size() + 1 == lights.size() * 2 && current_to_previous.size() == lights.size();
    if (same) {
      moved_.assign(lights.size(), NO_MATCHING_LIGHT);
      for (uint32_t now = 0; same && now < lights.size(); ++now) {
        const uint32_t before = current_to_previous[now];
        same = before < lights.size() && moved_[before] == NO_MATCHING_LIGHT;
        if (same) moved_[before] = now;
      }
    }
    if (same) {
      for (uint32_t& link : links_) {
        if ((link & LIGHT_TREE_LEAF) != 0) link = LIGHT_TREE_LEAF + moved_[link - LIGHT_TREE_LEAF];
      }
    }
    const auto new_tree = [&] {
      torches_.resize(lights.size());
      for (uint32_t number = 0; number < lights.size(); ++number) {
        torches_[number] = {.place = places_[number], .power = powers_[number], .number = number};
      }
      links_.clear();
      links_.reserve((lights.size() * 2) - 1);
      Build(0, lights.size(), 0);
    };

    // From the leaves up, in the full numbers [NV: LightBVHRefit.cs.slang updateLeafNodes, updateInternalNodes]: a child's
    // number is always higher than its parent's. Returns how far the middles of a node's two children are apart, all nodes' sum.
    const auto sum_up = [&]() -> double {
      double apart = 0.;
      sums_.resize(links_.size());
      for (size_t node = links_.size(); node-- > 0;) {
        if ((links_[node] & LIGHT_TREE_LEAF) != 0) {
          const uint32_t number = links_[node] - LIGHT_TREE_LEAF;
          const dlaa_bridge::RtLight& light = lights[number];
          const bool real = (light.kind & dlaa_bridge::RT_LIGHT_REAL) != 0;
          sums_[node] = {.power = powers_[number], .reach = (real ? std::numeric_limits<double>::infinity() : (std::isfinite(light.reach) ? light.reach : 0.))};
          for (size_t axis = 0; axis < 3; ++axis) {
            sums_[node].box.low[axis] = places_[number][axis] - radius_;
            sums_[node].box.high[axis] = places_[number][axis] + radius_;
          }
        } else {
          const Sum& left = sums_[node + 1];
          const Sum& right = sums_[links_[node]];
          double apart_squared = 0.;
          for (size_t axis = 0; axis < 3; ++axis) {
            const double along = (left.box.low[axis] + left.box.high[axis] - right.box.low[axis] - right.box.high[axis]) * 0.5;
            apart_squared += along * along;
          }
          apart += std::sqrt(apart_squared);
          sums_[node] = {.box = left.box, .power = left.power + right.power, .reach = std::max(left.reach, right.reach)};
          sums_[node].box.Add(right.box);
        }
      }
      return apart;
    };

    // A tree whose torches went far picks badly (its noise doubles where 5 % of them went 50 m), so once its subtrees are a
    // tenth farther apart than at their nearest it is made anew [REF: Sosnowski + Szajerman, "BVH Trees of Many Dynamic Lights
    // for Real-Time Ray Tracing", ICCS 2025, section 3: algorithm 2, its "distance of subtrees", S = 1.1. NVIDIA's paper leaves
    // the question open: Moreau + Pharr + Clarberg, "Dynamic Many-Light Sampling for Real-Time Ray Tracing", HPG 2019, section 5].
    if (!same) new_tree();
    double apart = sum_up();
    if (same && apart > least_apart_ * 1.1) {
      same = false;
      new_tree();
      apart = sum_up();
    }
    least_apart_ = same ? std::min(least_apart_, apart) : apart;

    const auto half_up = [](double value) -> uint32_t {
      const double held = std::min(value, 65504.);  // the largest half
      const DirectX::PackedVector::HALF half = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(held));
      return (DirectX::PackedVector::XMConvertHalfToFloat(half) < held) ? half + 1u : half;
    };
    const double scale = (sums_[0].power > 0.) ? (60000. / sums_[0].power) : 0.;
    nodes_.resize(links_.size());
    for (size_t node = 0; node < links_.size(); ++node) {
      const Sum& sum = sums_[node];
      const double reach = (sum.reach < std::numeric_limits<double>::infinity()) ? sum.reach : 0.;
      nodes_[node] = {.power_reach = half_up(sum.power * scale) | (half_up(reach) << 16), .link = links_[node]};
      for (size_t axis = 0; axis < 3; ++axis) {
        nodes_[node].low[axis] = static_cast<float>(sum.box.low[axis] - eye[axis]);
        nodes_[node].high[axis] = static_cast<float>(sum.box.high[axis] - eye[axis]);
      }
    }
    return nodes_;
  }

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
  struct Torch {
    std::array<double, 3> place = {};
    double power = 0.;
    uint32_t number = 0;
  };
  struct Sum {
    Box box;
    double power = 0.;
    double reach = 0.;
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

  // The node over torches_[begin, end) and all below it, the left child right behind its parent [NV: LightBVHBuilder.cpp
  // buildInternal, :671-870 its default heuristic BinnedSAOH with one torch a leaf (maxTriangleCountPerLeaf) and without
  // cones: torches shine to all sides].
  void Build(size_t begin, size_t end, uint32_t depth) {
    const size_t node = links_.size();
    links_.push_back(LIGHT_TREE_LEAF + torches_[begin].number);
    if (end - begin == 1) return;

    Box places;
    for (size_t torch = begin; torch < end; ++torch) places.Add({.low = torches_[torch].place, .high = torches_[torch].place});
    std::array<double, 3> sides;
    for (size_t axis = 0; axis < 3; ++axis) sides[axis] = places.high[axis] - places.low[axis] + (2. * radius_);
    const double longest = std::ranges::max(sides);

    // Halves by number along the longest side, where no cut parts the torches [NV: :851, computeSplitWithEqual], and from level
    // 32 on, so that no walk is longer than 48 steps: Falcor stops with an error at level 64 (:390), Embree makes a balanced
    // tree of what is left near its deepest level [REF: Embree kernels/builders/bvh_builder_sah.h createLargeLeaf].
    size_t cut_axis = (sides[2] == longest) ? 2 : ((sides[1] == longest) ? 1 : 0);
    size_t cut = (begin + end) / 2;
    double least = std::numeric_limits<double>::infinity();
    for (size_t axis = 0; axis < 3 && depth < 32; ++axis) {
      constexpr size_t BINS = 16;
      std::array<Bin, BINS> bins;
      for (size_t torch = begin; torch < end; ++torch) {
        const Torch& here = torches_[torch];
        const double along = here.place[axis] - places.low[axis] + radius_;
        bins[std::min(static_cast<size_t>(along * (BINS / sides[axis])), BINS - 1)].Add(
            {.places = {.low = here.place, .high = here.place}, .power = here.power, .torches = 1});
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
      size_t axis_cut = begin;
      for (size_t bin = 0; bin <= cheapest; ++bin) axis_cut += bins[bin].torches;
      const double cost = costs[cheapest] * (longest / sides[axis]);  // against long thin nodes [NV: :819-820]
      if (axis_cut == begin || axis_cut == end || !(cost < least)) continue;
      least = cost;
      cut = axis_cut;
      cut_axis = axis;
    }
    const auto first = torches_.begin();
    std::ranges::nth_element(first + static_cast<ptrdiff_t>(begin), first + static_cast<ptrdiff_t>(cut), first + static_cast<ptrdiff_t>(end), {},
                             [cut_axis](const Torch& torch) { return torch.place[cut_axis]; });
    Build(begin, cut, depth + 1);
    links_[node] = static_cast<uint32_t>(links_.size());
    Build(cut, end, depth + 1);
  }

  double radius_ = 0.;
  double least_apart_ = 0.;      // sum_up's since the tree was made
  std::vector<uint32_t> links_;  // the nodes' links: the tree itself, kept while the torches stay the same
  std::vector<uint32_t> moved_;  // the last list's torches in this one
  std::vector<double> powers_;   // the list's torches
  std::vector<std::array<double, 3>> places_;
  std::vector<Torch> torches_;   // the same in the order of the leaves
  std::vector<Sum> sums_;
  std::vector<LightTreeNode> nodes_;
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_TREE_HPP_
