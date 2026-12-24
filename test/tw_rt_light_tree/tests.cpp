/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's light tree over the frame's torches (R-2574): rt_light_tree.hpp makes it, rt_light_tree.hlsli walks it.
// A, processor: every torch once at its own place, boxes, powers and reaches hold what is below them, each cut is the one
//    Falcor's rule picks (worked out again by its definition), a list that moves keeps its tree.
// B, graphics card: 16.8 million walks give the light of all torches, for both weights, both looks, surfaces and the fog.
// C: the chance of each pick is the one its weight's formula gives, in double and by another way.
// Every planted fault must be caught.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_light_tree.hpp"
#include "../tw_rt_neeat/gpu.hpp"

namespace {

using twattila::dlaa_bridge::RtLight;
using twattila::dlaa_helper::LIGHT_TREE_LEAF;
using twattila::dlaa_helper::LightTree;
using twattila::dlaa_helper::LightTreeNode;
using twattila::dlaa_helper::NO_MATCHING_LIGHT;
using Vector = std::array<double, 3>;

constexpr float RADIUS = 0.05f;
constexpr std::array<float, 3> EYE = {812.4f, 35.2f, -407.7f};
constexpr double ENDLESS = std::numeric_limits<double>::infinity();
constexpr uint32_t POINTS = 4096;
constexpr uint32_t THREADS = 64;
constexpr uint32_t WALKS = 4096;

int failures = 0;

void Report(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  failures += right ? 0 : 1;
}

std::string Text(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) gpu::Fail("no " + path);
  std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::erase(text, '\r');  // a planted fault's text ends with a line feed; a checkout may have both
  return text;
}

double PowerOf(const RtLight& light) {
  const double luminance = (0.2126 * light.colour[0]) + (0.7152 * light.colour[1]) + (0.0722 * light.colour[2]);
  if ((light.kind & 8) == 0) return luminance;
  return luminance * light.reach * light.reach * ((light.kind & 1) != 0 ? 0.0256234743 / 0.0131040977 : 1.);
}

double ReachOf(const RtLight& light) { return ((light.kind & 8) != 0) ? ENDLESS : light.reach; }

double HalfOf(uint32_t bits) { return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(bits)); }

struct Box {
  Vector low = {ENDLESS, ENDLESS, ENDLESS};
  Vector high = {-ENDLESS, -ENDLESS, -ENDLESS};
  void Add(const RtLight& light, double radius) {
    for (size_t axis = 0; axis < 3; ++axis) {
      low[axis] = std::min(low[axis], light.place[axis] - radius);
      high[axis] = std::max(high[axis], light.place[axis] + radius);
    }
  }
  double Side(size_t axis) const { return high[axis] - low[axis]; }
  double Area() const { return (Side(0) * Side(1)) + (Side(1) * Side(2)) + (Side(2) * Side(0)); }
};

// A town of 800 x 800 m: reaches 4 to 80 m, one torch in ten at the place of the one before, one in 200 black, both fall-offs.
std::vector<RtLight> Town(size_t count, bool real, uint32_t seed) {
  std::mt19937 random(seed);
  const auto between = [&](float low, float high) { return low + ((high - low) * (static_cast<float>(random() >> 8) / 16777216.f)); };
  std::vector<RtLight> lights(count);
  for (size_t index = 0; index < count; ++index) {
    RtLight& light = lights[index];
    light = {.place = {between(400.f, 1200.f), between(0.f, 60.f), between(-800.f, 0.f)}, .reach = 4.f * std::pow(20.f, between(0.f, 1.f)), .colour = {between(0.3f, 3.f), between(0.2f, 1.5f), between(0.05f, 0.5f)}, .kind = (real ? 8u : 0u) + (random() % 4 == 0 ? 1u : 0u)};
    if (index % 10 == 9) std::ranges::copy(lights[index - 1].place, light.place);
    if (index % 200 == 199) std::ranges::fill(light.colour, 0.f);
  }
  return lights;
}

struct Shape {
  std::string wrong;  // the first thing that is
  uint32_t longest = 0;
  size_t cuts = 0;        // how many were worked out again
  size_t other_cuts = 0;  // how many of them are not the rule's
};

// The tree against its list. `cuts`: each cut against Falcor's rule too (a new tree only); `side_factor`: with its factor
// against long thin nodes.
Shape Check(std::span<const LightTreeNode> nodes, const std::vector<RtLight>& lights, bool cuts, bool side_factor = true) {
  Shape shape;
  const auto wrong = [&](const std::string& what) {
    if (shape.wrong.empty()) shape.wrong = what;
  };
  if (nodes.size() + 1 != lights.size() * 2) {
    wrong(std::format("{} nodes for {} torches", nodes.size(), lights.size()));
    return shape;
  }
  const double whole = std::accumulate(lights.begin(), lights.end(), 0., [](double sum, const RtLight& light) { return sum + PowerOf(light); });
  std::vector<uint32_t> found(lights.size());
  // Returns the torches below `node`.
  const auto visit = [&](const auto& self, uint32_t index, uint32_t depth) -> std::vector<uint32_t> {
    const LightTreeNode& node = nodes[index];
    shape.longest = std::max(shape.longest, depth);
    std::vector<uint32_t> below;
    if ((node.link & LIGHT_TREE_LEAF) != 0) {
      const uint32_t torch = node.link - LIGHT_TREE_LEAF;
      if (torch >= lights.size()) {
        wrong(std::format("leaf {} names torch {}", index, torch));
        return below;
      }
      ++found[torch];
      below = {torch};
      for (size_t axis = 0; axis < 3; ++axis) {
        const double place = double{lights[torch].place[axis]} - EYE[axis];
        if (std::abs(node.low[axis] - (place - RADIUS)) > 1e-3 || std::abs(node.high[axis] - (place + RADIUS)) > 1e-3) wrong(std::format("leaf {} is not at its torch {}", index, torch));
      }
    } else {
      if (node.link <= index + 1 || node.link >= nodes.size()) {
        wrong(std::format("node {} has the right child {}", index, node.link));
        return below;
      }
      below = self(self, index + 1, depth + 1);
      const size_t left_torches = below.size();
      std::ranges::copy(self(self, node.link, depth + 1), std::back_inserter(below));
      for (const uint32_t child : {index + 1, node.link}) {
        for (size_t axis = 0; axis < 3; ++axis) {
          if (nodes[child].low[axis] < node.low[axis] || nodes[child].high[axis] > node.high[axis]) wrong(std::format("node {} does not hold its child {}", index, child));
        }
      }
      if (cuts && depth < 32) {
        Box box;
        for (const uint32_t torch : below) box.Add(lights[torch], RADIUS);
        const double longest = std::max({box.Side(0), box.Side(1), box.Side(2)});
        double least = ENDLESS;
        std::vector<bool> least_left;
        for (size_t axis = 0; axis < 3; ++axis) {
          double axis_least = ENDLESS;
          std::vector<bool> axis_left;
          for (uint32_t cut = 1; cut < 16; ++cut) {
            std::array<Box, 2> sides;
            std::array<double, 2> powers = {};
            std::vector<bool> is_left;
            for (const uint32_t torch : below) {
              const bool left = std::min(std::floor((lights[torch].place[axis] - box.low[axis]) * (16. / box.Side(axis))), 15.) < cut;
              is_left.push_back(left);
              sides[left ? 0 : 1].Add(lights[torch], RADIUS);
              powers[left ? 0 : 1] += PowerOf(lights[torch]);
            }
            double cost = 0.;
            for (size_t side = 0; side < 2; ++side) {
              if (sides[side].low[0] < ENDLESS) cost += powers[side] * sides[side].Area();
            }
            if (cost < axis_least * (1. - 1e-12)) {
              axis_least = cost;
              axis_left = is_left;
            }
          }
          if (side_factor) axis_least *= longest / box.Side(axis);
          const bool parts = std::ranges::find(axis_left, true) != axis_left.end() && std::ranges::find(axis_left, false) != axis_left.end();
          if (parts && axis_least < least * (1. - 1e-12)) {
            least = axis_least;
            least_left = axis_left;
          }
        }
        ++shape.cuts;
        bool same = true;
        for (size_t torch = 0; torch < least_left.size(); ++torch) same = same && least_left[torch] == (torch < left_torches);
        if (least_left.empty()) same = left_torches == below.size() / 2;
        shape.other_cuts += same ? 0 : 1;
      }
    }
    double power = 0.;
    double reach = 0.;
    for (const uint32_t torch : below) {
      power += PowerOf(lights[torch]);
      reach = std::max(reach, ReachOf(lights[torch]));
    }
    power *= (whole > 0.) ? 60000. / whole : 0.;
    const double kept_power = HalfOf(node.power_reach & 0xFFFF);
    const double kept_reach = HalfOf(node.power_reach >> 16);
    if (kept_power < power * (1. - 1e-9) || kept_power > (power * 1.002) + 6e-8 || (power == 0. && kept_power != 0.)) wrong(std::format("node {}: power {} for {}", index, kept_power, power));
    if ((reach == ENDLESS) ? (kept_reach != 0.) : (kept_reach < reach || kept_reach > reach * 1.002)) wrong(std::format("node {}: reach {} for {}", index, kept_reach, reach));
    return below;
  };
  visit(visit, 0, 0);
  if (std::ranges::any_of(found, [](uint32_t times) { return times != 1; })) wrong("a torch is not in one leaf");
  if (shape.longest > 48) wrong(std::format("a walk of {} steps", shape.longest));
  return shape;
}

// Proof A.
void Trees() {
  std::vector<std::pair<std::string, std::vector<RtLight>>> lists;
  for (const size_t count : {1, 2, 3, 128, 9576, 32768}) lists.emplace_back(std::format("{} torches", count), Town(count, true, 7));
  lists.emplace_back("9576 torches, Game's Look", Town(9576, false, 7));
  std::vector<RtLight> list = Town(512, true, 11);
  for (size_t index = 0; index < list.size(); ++index) {
    list[index].place[1] = 3.f;
    list[index].place[2] = -100.f;
  }
  lists.emplace_back("512 torches on a line", list);
  for (RtLight& light : list) light.place[0] = 500.f;
  lists.emplace_back("512 torches at one place", list);
  // Each cut takes only the brightest end off: the list that asks for more than 32 levels (43 without the halves).
  list = Town(4096, true, 13);
  for (size_t index = 0; index < list.size(); ++index) {
    list[index] = {.place = {static_cast<float>(index), 0.f, 0.f}, .reach = std::pow(1.01f, static_cast<float>(index)), .colour = {0.f, 1e-3f * std::pow(1.02f, static_cast<float>(index)), 0.f}, .kind = 8};
  }
  lists.emplace_back("4096 torches, each brighter than the last", list);
  for (const auto& [name, lights] : lists) {
    LightTree tree;
    const Shape shape = Check(tree.Update(lights, {}, EYE, RADIUS), lights, lights.size() < 20000);
    const bool deep = &lights != &lists.back().second || shape.longest > 32;
    Report(shape.wrong.empty() && shape.other_cuts == 0 && deep, std::format("A {}: the longest walk {} steps, {} cuts worked out again, {} other ones {}", name, shape.longest, shape.cuts, shape.other_cuts, shape.wrong));
  }

  // The same torches in another order, 100 of them moved.
  const std::vector<RtLight> first = Town(9576, true, 7);
  std::vector<uint32_t> map(first.size());
  std::iota(map.begin(), map.end(), 0u);
  std::mt19937 random(17);
  std::ranges::shuffle(map, random);
  std::vector<RtLight> second(first.size());
  for (size_t now = 0; now < map.size(); ++now) second[now] = first[map[now]];
  for (size_t torch = 0; torch < 100; ++torch) {
    second[torch * 90].place[0] += 2.5f;
    second[torch * 90].colour[0] *= 1.5f;
  }
  LightTree tree;
  const auto links_of = [](std::span<const LightTreeNode> nodes) {
    std::vector<uint32_t> links;
    for (const LightTreeNode& node : nodes) links.push_back(node.link);
    return links;
  };
  const std::vector<uint32_t> links_first = links_of(tree.Update(first, {}, EYE, RADIUS));
  const std::span<const LightTreeNode> moved = tree.Update(second, map, EYE, RADIUS);
  std::vector<uint32_t> links_moved = links_of(moved);
  Shape shape = Check(moved, second, false);
  size_t kept = 0;
  for (size_t node = 0; node < links_moved.size(); ++node) {
    const bool leaf = (links_moved[node] & LIGHT_TREE_LEAF) != 0;
    kept += (leaf ? LIGHT_TREE_LEAF + map[links_moved[node] - LIGHT_TREE_LEAF] : links_moved[node]) == links_first[node] ? 1 : 0;
  }
  Report(shape.wrong.empty() && kept == links_moved.size(), std::format("A shuffled, 100 moved: {} of {} links are the old tree's {}", kept, links_moved.size(), shape.wrong));
  // One torch in twenty goes 10 m, then 70 m on: the tree stays (its subtrees 1.01 times as far apart), then it is a new one (1.36).
  std::vector<uint32_t> still(first.size());
  std::iota(still.begin(), still.end(), 0u);
  std::vector<RtLight> walking = first;
  LightTree followed;
  followed.Update(first, {}, EYE, RADIUS);
  std::vector<std::vector<uint32_t>> links_walking;
  for (const float way : {10.f, 70.f}) {
    for (size_t torch = 0; torch < walking.size(); torch += 20) walking[torch].place[2] += way;
    links_walking.push_back(links_of(followed.Update(walking, still, EYE, RADIUS)));
  }
  LightTree anew;
  Report(links_walking[0] == links_first && links_walking[1] != links_first && links_walking[1] == links_of(anew.Update(walking, {}, EYE, RADIUS)), "A torches that go far from where the tree was made: a new tree");
  // Two leaves that name each other's torch.
  std::vector<LightTreeNode> swapped(moved.begin(), moved.end());
  std::vector<size_t> leaves;
  for (size_t node = 0; node < swapped.size(); ++node) {
    if ((swapped[node].link & LIGHT_TREE_LEAF) != 0) leaves.push_back(node);
  }
  std::swap(swapped[leaves[5]].link, swapped[leaves[5000]].link);
  shape = Check(swapped, second, false);
  Report(!shape.wrong.empty(), "A fault two_leaves_swapped: " + shape.wrong);
  // Falcor's rule without its last factor is another rule.
  shape = Check(tree.Update(first, {}, EYE, RADIUS), first, true, false);
  Report(shape.other_cuts != 0, std::format("A fault no_long_side_factor: {} of {} cuts other", shape.other_cuts, shape.cuts));

  // A frame without the tree: the map of the third list is to the second, which the tree never had, so it gets none.
  tree.Update(first, {}, EYE, RADIUS);
  std::vector<RtLight> third = second;
  std::ranges::reverse(third);
  shape = Check(tree.Update(third, {}, EYE, RADIUS), third, false);
  Report(shape.wrong.empty(), "A a list the tree skipped: a new tree " + shape.wrong);
  // Maps that are none: a torch new, a torch twice, another count.
  std::vector<uint32_t> back(third.size());
  std::iota(back.rbegin(), back.rend(), 0u);
  std::vector<uint32_t> twice = back;
  twice[4] = twice[3];
  std::vector<uint32_t> fresh = back;
  fresh[4] = NO_MATCHING_LIGHT;
  std::string wrong;
  for (const std::vector<uint32_t>& bad : {twice, fresh}) {
    wrong += Check(tree.Update(second, bad, EYE, RADIUS), second, false).wrong;
    wrong += Check(tree.Update(third, {}, EYE, RADIUS), third, false).wrong;
  }
  const std::vector<RtLight> fewer(second.begin(), second.begin() + 9000);
  wrong += Check(tree.Update(fewer, std::span(back).first(9000), EYE, RADIUS), fewer, false).wrong;
  const bool none = tree.Update({}, {}, EYE, RADIUS).empty();
  wrong += Check(tree.Update(first, {}, EYE, RADIUS), first, false).wrong;
  Report(wrong.empty() && none, "A a new torch, one matched twice, fewer torches, an empty list " + wrong);

  // Three torches with a number that is none: the others keep their light, these have none.
  std::vector<RtLight> broken = first;
  broken[5].place[1] = std::numeric_limits<float>::quiet_NaN();
  broken[6].colour[0] = std::numeric_limits<float>::infinity();
  broken[7].reach = std::numeric_limits<float>::quiet_NaN();
  bool finite = true;
  bool others_only = true;
  const std::span<const LightTreeNode> held = tree.Update(broken, {}, EYE, RADIUS);
  for (const LightTreeNode& node : held) {
    for (size_t axis = 0; axis < 3; ++axis) finite = finite && std::isfinite(node.low[axis]) && std::isfinite(node.high[axis]);
    if ((node.link & LIGHT_TREE_LEAF) == 0) continue;
    const uint32_t torch = node.link - LIGHT_TREE_LEAF;
    others_only = others_only && ((HalfOf(node.power_reach & 0xFFFF) > 0.) == ((torch < 5 || torch > 7) && PowerOf(first[torch]) > 0.));
  }
  Report(finite && others_only && HalfOf(held[0].power_reach & 0xFFFF) == 60000., "A three torches with NaN and infinite numbers: only they are dark");

  for (const size_t count : {9576, 32768}) {
    const std::vector<RtLight> lights = Town(count, true, 7);
    std::vector<uint32_t> same(count);
    std::iota(same.begin(), same.end(), 0u);
    std::array<std::vector<double>, 2> times;
    LightTree timed;
    for (size_t run = 0; run < 21; ++run) {
      for (size_t refit = 0; refit < 2; ++refit) {
        const auto start = std::chrono::steady_clock::now();
        timed.Update(lights, (refit != 0) ? std::span<const uint32_t>(same) : std::span<const uint32_t>{}, EYE, RADIUS);
        times[refit].push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      }
    }
    for (std::vector<double>& row : times) std::ranges::sort(row);
    std::printf("told A %zu torches: a new tree %.2f ms (best %.2f), a refit %.2f ms (best %.2f), the middle of 21\n", count, times[0][10], times[0][0], times[1][10], times[1][0]);
  }
}

double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// What a node weighs at a surface, by the definitions, in double: the paper's angle bound and Falcor's, each times the power.
struct Weighed {
  double light = 0.;    // power x angle bound
  double nearest = 0.;  // distances
  double farthest = 0.;
  double middle = 0.;
  double half_side = 0.;
  double reach = 0.;
};
Weighed Weigh(const LightTreeNode& node, const Vector& surface, const Vector& normal, bool falcor) {
  Weighed weighed = {.reach = HalfOf(node.power_reach >> 16)};
  Vector to_nearest;
  Vector to_farthest;
  Vector to_middle;
  double sphere_squared = 0.;
  for (size_t axis = 0; axis < 3; ++axis) {
    const double low = node.low[axis] - surface[axis];
    const double high = node.high[axis] - surface[axis];
    to_nearest[axis] = std::clamp(0., low, high);
    to_farthest[axis] = std::max(std::abs(low), std::abs(high));
    to_middle[axis] = (low + high) / 2.;
    const double half_side = (high - low) / 2.;
    weighed.half_side = std::max(weighed.half_side, half_side);
    sphere_squared += half_side * half_side;
  }
  weighed.nearest = std::sqrt(Dot(to_nearest, to_nearest));
  weighed.farthest = std::sqrt(Dot(to_farthest, to_farthest));
  weighed.middle = std::sqrt(Dot(to_middle, to_middle));
  double bound = 1.;
  if (Dot(normal, normal) != 0.) {
    if (falcor) {
      if (weighed.middle * weighed.middle >= sphere_squared) {
        const double angle = std::acos(std::clamp(Dot(normal, to_middle) / weighed.middle, -1., 1.));
        bound = std::max(std::cos(std::max(angle - std::asin(std::sqrt(sphere_squared) / weighed.middle), 0.)), 0.);
      }
    } else {
      double highest = -ENDLESS;
      for (uint32_t corner = 0; corner < 8; ++corner) {
        Vector to_corner;
        for (size_t axis = 0; axis < 3; ++axis) to_corner[axis] = ((corner >> axis) & 1 ? node.high[axis] : node.low[axis]) - surface[axis];
        highest = std::max(highest, Dot(normal, to_corner));
      }
      const double along = Dot(to_nearest, normal);
      const double sideways_squared = std::max(Dot(to_nearest, to_nearest) - (along * along), 0.);
      bound = (highest <= 0.) ? 0. : highest / std::sqrt((highest * highest) + sideways_squared);
    }
  }
  weighed.light = HalfOf(node.power_reach & 0xFFFF) * bound;
  return weighed;
}

double LeftChance(const LightTreeNode& left_node, const LightTreeNode& right_node, const Vector& surface, const Vector& normal, bool falcor) {
  const Weighed left = Weigh(left_node, surface, normal, falcor);
  const Weighed right = Weigh(right_node, surface, normal, falcor);
  const auto share = [](double a, double b) { return (a + b > 0.) ? a / (a + b) : -1.; };
  const auto game = [](const Weighed& node, double distance) { return node.light * std::pow(std::max(1. - (distance / node.reach), 0.), 2.); };
  const bool ends = left.reach > 0. && right.reach > 0.;
  if (falcor) {
    const auto weight = [&](const Weighed& node) { return ends ? game(node, node.nearest) : node.light / std::pow(std::max(node.middle, node.half_side), 2.); };
    return share(weight(left), weight(right));
  }
  if (ends) {
    const double by_nearest = share(game(left, left.nearest), game(right, right.nearest));
    const double by_farthest = share(game(left, left.farthest), game(right, right.farthest));
    return (by_farthest < 0.) ? by_nearest : (by_nearest + by_farthest) / 2.;
  }
  if (left.light + right.light == 0.) return -1.;
  const double by_farthest = share(left.light / (left.farthest * left.farthest), right.light / (right.farthest * right.farthest));
  double by_nearest = share(left.light, right.light);
  if (left.light > 0. && right.light > 0. && (left.nearest > 0. || right.nearest > 0.)) {
    by_nearest = (left.nearest == 0.) ? 1. : ((right.nearest == 0.) ? 0. : share(left.light / (left.nearest * left.nearest), right.light / (right.nearest * right.nearest)));
  }
  return (by_nearest + by_farthest) / 2.;
}

struct Point {
  std::array<float, 3> place;
  float random;
  std::array<float, 3> normal;
  float unused = 0.f;
};
struct Pick {
  uint32_t torch;
  float chance;
};

// Proofs B and C on the graphics card.
class Walker {
 public:
  Walker(gpu::Device* gpu, std::string repository, std::string scratch) : gpu_(gpu), repository_(std::move(repository)), scratch_(std::move(scratch)) {
    const D3D12_QUERY_HEAP_DESC queries = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = 2};
    if (FAILED(gpu_->device->CreateQueryHeap(&queries, IID_PPV_ARGS(&stamps_)))) gpu::Fail("time stamps");
    gpu::ComPtr<ID3D12CommandQueue> queue;  // of the same kind as gpu.hpp's: the same clock
    const D3D12_COMMAND_QUEUE_DESC direct = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(gpu_->device->CreateCommandQueue(&direct, IID_PPV_ARGS(&queue))) || FAILED(queue->GetTimestampFrequency(&frequency_))) gpu::Fail("the clock");
    truth_ = gpu_->Buffer(POINTS * sizeof(float));
    sums_ = gpu_->Buffer(POINTS * THREADS * sizeof(float));
    picks_ = gpu_->Buffer(POINTS * THREADS * sizeof(Pick));
    ticks_ = gpu_->Buffer(256);
    all_ = gpu_->Compile(repository_ + "\\test\\tw_rt_light_tree\\walk.hlsl", "AllTorches", {});
  }

  // `fault`: a line of rt_light_tree.hlsli in another form, or (`from` empty) the tree counted from the map's origin, the surfaces
  // from the eye. `by_mean`: the walks' mean light must catch it, else the picks' chances.
  void Run(bool falcor, bool real, bool fog, const std::string& fault = "", const std::string& from = "", const std::string& to = "", bool by_mean = true) {
    const std::vector<RtLight> lights = Town(9576, real, 7);
    std::vector<RtLight> placed = lights;
    for (RtLight& light : placed) {
      for (size_t axis = 0; axis < 3; ++axis) light.place[axis] = static_cast<float>(double{light.place[axis]} - EYE[axis]);
    }
    std::mt19937 random(23);
    const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.f; };
    const auto direction = [&] {
      const float up = (2.f * unit()) - 1.f;
      const float around = 6.2831853f * unit();
      const float side = std::sqrt(1.f - (up * up));
      return std::array<float, 3>{side * std::cos(around), up, side * std::sin(around)};
    };
    // Each point 0.3 to 60 m from a torch, every second one turned away from the nearest.
    std::vector<Point> points(POINTS);
    for (uint32_t index = 0; index < POINTS; ++index) {
      const RtLight& torch = placed[random() % placed.size()];
      const std::array<float, 3> away = direction();
      const float distance = 0.3f * std::pow(200.f, unit());
      Point& point = points[index];
      point = {.random = unit(), .normal = direction()};
      for (size_t axis = 0; axis < 3; ++axis) point.place[axis] = torch.place[axis] + (away[axis] * distance);
      const auto squared = [&](const RtLight& light) {
        return std::pow(light.place[0] - point.place[0], 2.f) + std::pow(light.place[1] - point.place[1], 2.f) + std::pow(light.place[2] - point.place[2], 2.f);
      };
      const RtLight& nearest = *std::ranges::min_element(placed, {}, squared);
      float facing = 0.f;
      for (size_t axis = 0; axis < 3; ++axis) facing += point.normal[axis] * (nearest.place[axis] - point.place[axis]);
      if ((facing > 0.f) == (index % 2 == 0)) {
        for (float& value : point.normal) value = -value;
      }
      if (fog) point.normal = {};
    }
    const bool wrong_eye = !fault.empty() && from.empty();
    const std::span<const LightTreeNode> made = tree_.Update(lights, {}, wrong_eye ? std::array<float, 3>{} : EYE, RADIUS);
    const std::vector<LightTreeNode> nodes(made.begin(), made.end());

    std::vector<std::string> flags;
    if (falcor) flags = {"-D", "LIGHT_TREE_FALCOR=true"};
    if (!from.empty()) {
      std::string text = Text(repository_ + "\\src\\games\\twattila\\dlaa_helper\\rt_light_tree.hlsli");
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail("fault " + fault + ": its text is not there once");
      std::string path = scratch_ + "\\" + fault + ".hlsli";
      std::ofstream(path, std::ios::binary) << text.replace(at, from.size(), to);
      std::ranges::replace(path, '\\', '/');
      flags.insert(flags.end(), {"-D", "TREE_FILE=\"" + path + "\""});
    }
    gpu::Pass walks = gpu_->Compile(repository_ + "\\test\\tw_rt_light_tree\\walk.hlsl", "Walks", flags);
    const auto count = static_cast<UINT>(placed.size());
    const auto torches = gpu_->Upload(placed.data(), placed.size() * sizeof(RtLight));
    const auto surfaces = gpu_->Upload(points.data(), points.size() * sizeof(Point));
    const auto tree = gpu_->Buffer(nodes.size() * sizeof(LightTreeNode));
    gpu_->Write(tree.Get(), nodes.data(), nodes.size() * sizeof(LightTreeNode));
    gpu_->Execute();
    const gpu::Views views = {
        {"torches", {.resource = torches.Get(), .elements = count, .stride = sizeof(RtLight)}},
        {"points", {.resource = surfaces.Get(), .elements = POINTS, .stride = sizeof(Point)}},
        {"light_tree", {.resource = tree.Get(), .elements = static_cast<UINT>(nodes.size()), .stride = sizeof(LightTreeNode)}},
        {"truths", {.resource = truth_.Get(), .elements = POINTS, .stride = sizeof(float)}},
        {"sums", {.resource = sums_.Get(), .elements = POINTS * THREADS, .stride = sizeof(float)}},
        {"picks", {.resource = picks_.Get(), .elements = POINTS * THREADS, .stride = sizeof(Pick)}},
    };
    gpu_->Bind(&all_, views);
    gpu_->Set(&all_, "Constants", "torch_count", count);
    gpu_->Dispatch(&all_, POINTS / THREADS, 1, 1);
    gpu_->Bind(&walks, views);
    gpu_->list->EndQuery(stamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    for (uint32_t part = 0; part < 16; ++part) {
      gpu_->Set(&walks, "Constants", "first_point", part * (POINTS / 16));
      gpu_->Dispatch(&walks, POINTS / 16, 1, 1);
    }
    const D3D12_RESOURCE_BARRIER done = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    gpu_->list->ResourceBarrier(1, &done);
    gpu_->list->EndQuery(stamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    gpu_->list->ResolveQueryData(stamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, ticks_.Get(), 0);
    gpu_->Finish();
    const std::vector<uint64_t> ticks = gpu_->Read<uint64_t>(ticks_.Get(), 2);
    const std::vector<float> truth = gpu_->Read<float>(truth_.Get(), POINTS);
    const std::vector<float> sums = gpu_->Read<float>(sums_.Get(), POINTS * THREADS);
    const std::vector<Pick> picks = gpu_->Read<Pick>(picks_.Get(), POINTS * THREADS);

    // B: the walks' mean light over all points against the torches' sum.
    const double light = std::accumulate(sums.begin(), sums.end(), 0.) / WALKS;
    const double all = std::accumulate(truth.begin(), truth.end(), 0.);
    const double mean = light / all;
    const bool mean_right = mean >= 0.998 && mean <= 1.002;  // false for a NaN

    // C: the picks' chances along their ways.
    std::vector<uint32_t> parents(nodes.size());
    std::vector<uint32_t> leaves(lights.size());
    for (uint32_t node = 0; node < nodes.size(); ++node) {
      if ((nodes[node].link & LIGHT_TREE_LEAF) != 0) {
        leaves[nodes[node].link - LIGHT_TREE_LEAF] = node;
      } else {
        parents[node + 1] = node;
        parents[nodes[node].link] = node;
      }
    }
    size_t taken = 0;
    size_t none = 0;
    size_t close = 0;
    size_t near_enough = 0;
    size_t steps = 0;
    size_t longest = 0;
    bool in_list = true;
    for (size_t index = 0; index < picks.size(); index += 7) {
      const Pick& pick = picks[index];
      if (pick.torch >= lights.size()) {
        in_list = in_list && pick.torch == UINT32_MAX && pick.chance == 0.f;
        ++none;
        continue;
      }
      const Point& point = points[index / THREADS];
      const Vector surface = {point.place[0], point.place[1], point.place[2]};
      const Vector normal = {point.normal[0], point.normal[1], point.normal[2]};
      double chance = 1.;
      size_t way = 0;
      for (uint32_t node = leaves[pick.torch]; node != 0; node = parents[node], ++way) {
        const uint32_t parent = parents[node];
        const double left = LeftChance(nodes[parent + 1], nodes[nodes[parent].link], surface, normal, falcor);
        chance *= (node == parent + 1) ? left : 1. - left;
      }
      const double off = std::abs((pick.chance / chance) - 1.);
      close += off <= 1e-3 ? 1 : 0;
      near_enough += off <= 0.05 ? 1 : 0;
      steps += way;
      longest = std::max(longest, way);
      ++taken;
    }
    const double close_share = static_cast<double>(close) / static_cast<double>(std::max<size_t>(taken, 1));
    const double near_share = static_cast<double>(near_enough) / static_cast<double>(std::max<size_t>(taken, 1));
    const bool chances_right = in_list && taken != 0 && close_share >= 0.98 && near_share >= 0.999;

    const std::string name = std::format("{}, {}, {}", falcor ? "Falcor's weight" : "the paper's weight", real ? "Real" : "Game's Look", fog ? "fog" : "surfaces");
    if (fault.empty()) {
      Report(mean_right, std::format("B {}: the walks' light is {:.5f} of all torches'", name, mean));
      Report(chances_right, std::format("C {}: {:.3f} % of the chances within 0.1 %, {:.3f} % within 5 %", name, close_share * 100., near_share * 100.));
      std::printf("told B %s: %.2f ms for 16.8 million walks; a walk %.1f steps, the longest %zu; %.2f %% end without a torch\n", name.c_str(),
                  1000. * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(frequency_), static_cast<double>(steps) / static_cast<double>(std::max<size_t>(taken, 1)), longest,
                  100. * static_cast<double>(none) / static_cast<double>(none + taken));
    } else {
      Report(by_mean ? !mean_right : !chances_right, std::format("{} fault {} ({}): the walks' light {:.5f}, {:.3f} % of the chances within 0.1 %", by_mean ? "B" : "C", fault, name, mean, close_share * 100.));
    }
  }

 private:
  gpu::Device* gpu_;
  std::string repository_;
  std::string scratch_;
  LightTree tree_;
  gpu::Pass all_;
  uint64_t frequency_ = 1;
  gpu::ComPtr<ID3D12QueryHeap> stamps_;
  gpu::ComPtr<ID3D12Resource> truth_;
  gpu::ComPtr<ID3D12Resource> sums_;
  gpu::ComPtr<ID3D12Resource> picks_;
  gpu::ComPtr<ID3D12Resource> ticks_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::printf("usage: rt_light_tree.exe <repository> <dxc folder> <scratch folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string falloff = Text(repository + "\\src\\games\\twattila\\torch_falloff.hlsli");
  const std::string builder = Text(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_light_tree.hpp");
  const auto holds = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
  Report(holds(falloff, "TORCH_FIT_SMOOTH = 0.0131040977f;") && holds(falloff, "TORCH_FIT_LINEAR = 0.0256234743f;") && holds(builder, "0.0256234743 / 0.0131040977"),
         "A the two fall-offs' fits are torch_falloff.hlsli's");
  Trees();

  gpu::Device gpu(argv[2]);
  Walker walker(&gpu, repository, argv[3]);
  for (const bool falcor : {false, true}) {
    for (const bool real : {true, false}) {
      for (const bool fog : {false, true}) walker.Run(falcor, real, fog);
    }
  }
  walker.Run(false, true, false, "last_step_left_out", "    walked *= step_chance;\n", "    if ((link & LIGHT_TREE_LEAF) == 0u) walked *= step_chance;\n");
  walker.Run(false, true, false, "tree_not_from_the_eye");
  walker.Run(false, true, false, "nearest_points_alone", "chance = 0.5f * (nearest_share + LightTreeShare(left_farthest, right_farthest, left_light, right_light));", "chance = nearest_share;", false);
  walker.Run(true, true, false, "no_least_distance", "max(distance_squared, longest * longest)", "distance_squared", false);

  std::printf("%s\n", (failures == 0) ? "ALL OK" : std::format("FAILED: {}", failures).c_str());
  return (failures == 0) ? 0 : 1;
}
