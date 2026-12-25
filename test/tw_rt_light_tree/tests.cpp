/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's light tree over the frame's torches (R-2574): rt_light_tree.hpp cuts it beside the frame, rt_light_tree_refit.hlsl gives
// it this frame's boxes and powers on the graphics card, rt_light_tree.hlsli walks it.
// A, the nodes the card wrote, read back: every torch with power in one leaf that a walk reaches, the links as cut, boxes, powers and
//    reaches the processor's own refit (Truth); each cut the one Falcor's rule picks (worked out again by its definition); lists
//    that move, shuffle, lose and gain torches while the next tree is cut, whose leaves still name the torches they were cut for.
// B: many walks through both trees give the light of all torches, for both weights, both looks, surfaces and the fog.
// C: the chance of each pick is the one its weight's formula gives, in double and by another way: within 0.1 %, no pick excepted
//    (told: how many further off the rounding of the shader's 32-bit numbers could explain, ChanceRange).
// N: how noisy the light beside torches that came since the cut is, against a tree cut from this frame's list.
// Every planted fault must be caught. LIGHT_TREE_HPP: rt_light_tree.hpp or a copy with a planted fault (run.ps1), whose program is
// started with the word "faulty" and has to end red.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <execution>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <DirectXPackedVector.h>

#ifndef LIGHT_TREE_HPP
#define LIGHT_TREE_HPP "../../src/games/twattila/dlaa_helper/rt_light_tree.hpp"
#endif
#include LIGHT_TREE_HPP
#include "../tw_rt_neeat/gpu.hpp"

namespace {

using twattila::dlaa_bridge::RtLight;
using twattila::dlaa_helper::LIGHT_TREE_LEAF;
using twattila::dlaa_helper::LIGHT_TREE_NEW_ROOT;
using twattila::dlaa_helper::LIGHT_TREE_NEWCOMERS;
using twattila::dlaa_helper::LIGHT_TREE_NODES;
using twattila::dlaa_helper::LightMaps;
using twattila::dlaa_helper::LightPlace;
using twattila::dlaa_helper::LightTree;
using twattila::dlaa_helper::LightTreeNode;
using twattila::dlaa_helper::LightTreeTorch;
using twattila::dlaa_helper::LightTreeTorches;
using twattila::dlaa_helper::LightTreeUpkeep;
using twattila::dlaa_helper::MatchLights;
using twattila::dlaa_helper::MAX_LISTED_TORCHES;
using twattila::dlaa_helper::NO_MATCHING_LIGHT;
using Vector = std::array<double, 3>;
using Lights = std::vector<RtLight>;
using Table = std::vector<std::array<uint32_t, 2>>;

constexpr float RADIUS = 0.05f;
constexpr std::array<float, 3> EYE = {812.4f, 35.2f, -407.7f};
constexpr double ENDLESS = std::numeric_limits<double>::infinity();
constexpr uint32_t POINTS = 4096;
constexpr uint32_t THREADS = 64;
constexpr uint32_t NEW_THREADS = 16;  // walk.hlsl: the last ones of a point's keep a pick from the newcomers' tree
constexpr uint32_t WALKS = 4096;

int failures = 0;

void Report(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
  failures += right ? 0 : 1;
}

std::string Text(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) gpu::Fail("no " + path);
  std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::erase(text, '\r');  // a planted fault's text ends with a line feed; a checkout may have both
  return text;
}

// A shader's text with one place of it in another form.
struct Fault {
  std::string name;
  std::string from;
  std::string to;
};

std::string WriteFaulty(const std::string& source, const std::string& scratch, const Fault& fault) {
  std::string text = Text(source);
  const size_t at = text.find(fault.from);
  if (at == std::string::npos || text.find(fault.from, at + 1) != std::string::npos) gpu::Fail("fault " + fault.name + ": its text is not there once");
  std::string path = scratch + "\\" + fault.name + ".hlsli";
  std::ofstream(path, std::ios::binary) << text.replace(at, fault.from.size(), fault.to);
  std::ranges::replace(path, '\\', '/');
  return path;
}

double PowerOf(const RtLight& light) {
  const double luminance = (0.2126 * light.colour[0]) + (0.7152 * light.colour[1]) + (0.0722 * light.colour[2]);
  if ((light.kind & 8) == 0) return luminance;
  return luminance * light.reach * light.reach * ((light.kind & 1) != 0 ? 0.0256234743 / 0.0131040977 : 1.);
}

double HalfOf(uint32_t bits) { return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(bits)); }
double NodePower(const LightTreeNode& node) { return HalfOf(node.power_reach & 0xFFFF); }
// The smallest half that is not below the 32-bit number `value` (rt_light_tree_refit.hlsl HalfUp).
double HalfAbove(double value) {
  const auto held = static_cast<float>(value);
  const uint32_t nearest = DirectX::PackedVector::XMConvertFloatToHalf(held);
  return HalfOf((HalfOf(nearest) < held) ? nearest + 1 : nearest);
}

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
Lights Town(size_t count, bool real, uint32_t seed) {
  std::mt19937 random(seed);
  const auto between = [&](float low, float high) { return low + ((high - low) * (static_cast<float>(random() >> 8) / 16777216.f)); };
  Lights lights(count);
  for (size_t index = 0; index < count; ++index) {
    RtLight& light = lights[index];
    light = {.place = {between(400.f, 1200.f), between(0.f, 60.f), between(-800.f, 0.f)}, .reach = 4.f * std::pow(20.f, between(0.f, 1.f)), .colour = {between(0.3f, 3.f), between(0.2f, 1.5f), between(0.05f, 0.5f)}, .kind = (real ? 8u : 0u) + (random() % 4 == 0 ? 1u : 0u)};
    if (index % 10 == 9) std::ranges::copy(lights[index - 1].place, light.place);
    if (index % 200 == 199) std::ranges::fill(light.colour, 0.f);
  }
  return lights;
}

// A kept list (-Lists; 16 bytes "TWLL", 1, 1, the count, then the lights).
Lights Kept(const std::string& folder, const std::string& name) {
  const std::string bytes = [&] {
    std::ifstream file(folder + "\\" + name + ".twll", std::ios::binary);
    if (!file) gpu::Fail("no list " + name);
    return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }();
  uint32_t count = 0;
  std::memcpy(&count, bytes.data() + 12, sizeof(count));
  if (bytes.size() != 16 + (count * sizeof(RtLight))) gpu::Fail("the list " + name + " has another size");
  Lights lights(count);
  std::memcpy(lights.data(), bytes.data() + 16, count * sizeof(RtLight));
  return lights;
}

Lights WithLook(Lights lights, bool real) {
  for (RtLight& light : lights) light.kind = (light.kind & 1u) | (real ? 8u : 0u);
  return lights;
}

// As the helper sends a list to the card (rt_d3d12.hpp KeepListedLights): places from the eye.
Lights FromEye(Lights lights, const std::array<float, 3>& eye) {
  for (RtLight& light : lights) {
    for (size_t axis = 0; axis < 3; ++axis) light.place[axis] = static_cast<float>(double{light.place[axis]} - eye[axis]);
  }
  return lights;
}

// A cut against Falcor's rule.
struct Shape {
  std::string wrong;  // the first thing that is
  uint32_t longest = 0;
  size_t cuts = 0;        // how many were worked out again
  size_t other_cuts = 0;  // how many of them are not the rule's
};

// `links` of the tree over `lights`, whose root stands at `root` and whose torches are numbered from `first_number`. `cuts`: each cut
// is worked out again; `side_factor`: with the rule's factor against long thin nodes.
Shape CheckCut(std::span<const uint32_t> links, const Lights& lights, bool cuts, uint32_t root = 0, uint32_t first_number = 0, bool side_factor = true) {
  Shape shape;
  const auto wrong = [&](const std::string& what) {
    if (shape.wrong.empty()) shape.wrong = what;
  };
  if (links.size() + 1 != lights.size() * 2) {
    wrong(std::format("{} nodes for {} torches", links.size(), lights.size()));
    return shape;
  }
  std::vector<uint32_t> found(lights.size());
  // Returns the torches below `index`.
  const auto visit = [&](const auto& self, uint32_t index, uint32_t depth) -> std::vector<uint32_t> {
    shape.longest = std::max(shape.longest, depth);
    if ((links[index] & LIGHT_TREE_LEAF) != 0) {
      const uint32_t torch = links[index] - LIGHT_TREE_LEAF - first_number;
      if (torch >= lights.size()) {
        wrong(std::format("leaf {} names torch {}", index, torch));
        return {};
      }
      ++found[torch];
      return {torch};
    }
    const uint32_t pair = links[index] - root;
    if (pair <= index || pair + 1 >= links.size()) {
      wrong(std::format("node {} has the children {}", index, pair));
      return {};
    }
    std::vector<uint32_t> below = self(self, pair, depth + 1);
    const size_t left_torches = below.size();
    std::ranges::copy(self(self, pair + 1, depth + 1), std::back_inserter(below));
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
    return below;
  };
  visit(visit, 0, 0);
  if (std::ranges::any_of(found, [](uint32_t times) { return times != 1; })) wrong("a torch is not in one leaf");
  if (shape.longest > 48) wrong(std::format("a walk of {} steps", shape.longest));
  return shape;
}

// What the card is given for one frame.
struct Frame {
  const LightTree* tree = nullptr;
  std::span<const std::array<uint32_t, 2>> table;
  uint32_t plan_number = 0;
};

// LightTreeUpkeep's table for a tree whose torches are `numbers` of `lights`.
Table TableOf(const LightTree& tree, const Lights& lights, const std::vector<uint32_t>& numbers) {
  const std::vector<LightTreeTorch> torches = LightTreeTorches(lights);
  const double power = std::accumulate(torches.begin(), torches.end(), 0., [](double sum, const auto& torch) { return sum + torch.power; });
  Table table;
  for (const uint32_t number : numbers) table.push_back({number, std::bit_cast<uint32_t>(static_cast<float>((power > 0.) ? (torches[number].power / power * 60000.) : 0.))});
  if (table.size() == tree.Torches()) table.push_back({NO_MATCHING_LIGHT, 0u});
  return table;
}

std::vector<uint32_t> Counting(size_t count) {
  std::vector<uint32_t> numbers(count);
  std::iota(numbers.begin(), numbers.end(), 0u);
  return numbers;
}

// Every tree node by the processor, in double, from what the card got: the truth for its refit. `places`: from the eye.
struct TruthNode {
  Box box;  // of what has power
  double power = 0.;
  double half_power = 0.;  // as the refit has to write it: the sum of its children's halves, rounded up to a half
  double reach = 0.;
  uint32_t torches = 0;  // with power, below it
  uint32_t height = 0;   // levels below it
  uint32_t link = 0;
};
std::vector<TruthNode> Truth(const Frame& frame, const Lights& places) {
  std::vector<TruthNode> nodes(LIGHT_TREE_NODES);
  const auto visit = [&](const auto& self, uint32_t index) -> void {
    TruthNode& node = nodes[index];
    const uint32_t link = (index < LIGHT_TREE_NEW_ROOT) ? frame.tree->Links()[index] : frame.tree->NewLinks()[index - LIGHT_TREE_NEW_ROOT];
    node.link = link;
    if ((link & LIGHT_TREE_LEAF) != 0) {
      const auto& [number, bits] = frame.table[link - LIGHT_TREE_LEAF];
      const double power = std::bit_cast<float>(bits);
      node.link = LIGHT_TREE_LEAF;
      if (number == NO_MATCHING_LIGHT || !(power > 0.)) return;
      const RtLight& light = places[number];
      node.link = LIGHT_TREE_LEAF | number;
      node.box.Add(light, RADIUS);
      node.power = power;
      node.half_power = HalfAbove(power);
      node.reach = ((light.kind & 8) != 0) ? ENDLESS : light.reach;
      node.torches = 1;
      return;
    }
    self(self, link);
    self(self, link + 1);
    const TruthNode& left = nodes[link];
    const TruthNode& right = nodes[link + 1];
    node.power = left.power + right.power;
    node.half_power = HalfAbove(left.half_power + right.half_power);
    node.reach = std::max(left.reach, right.reach);
    node.torches = left.torches + right.torches;
    node.height = std::max(left.height, right.height) + 1;
    for (size_t axis = 0; axis < 3; ++axis) {
      node.box.low[axis] = std::min(left.box.low[axis], right.box.low[axis]);
      node.box.high[axis] = std::max(left.box.high[axis], right.box.high[axis]);
    }
  };
  visit(visit, 0);
  visit(visit, LIGHT_TREE_NEW_ROOT);
  return nodes;
}

// The first thing that is wrong of each kind: "links", "boxes", "power", "half", "reach", "order", "coverage".
using Wrongs = std::map<std::string, std::string>;
std::string Said(const Wrongs& wrongs) {
  std::string said;
  for (const auto& [kind, what] : wrongs) said += std::format("[{}: {}] ", kind, what);
  return said;
}

// The nodes the card wrote. Each power is the very half that rounding up gives. `most_power`: how far above the truth it may be; none:
// one half's step for each level below it (2^-10, each sum is rounded up once), for the trees the bar of 1 % was not written for.
void CheckNodes(std::span<const LightTreeNode> nodes, const Frame& frame, const Lights& places, std::optional<double> most_power, Wrongs* wrongs, double* farthest_power) {
  const std::vector<TruthNode> truth = Truth(frame, places);
  const auto wrong = [&](const std::string& kind, const std::string& what) { wrongs->try_emplace(kind, what); };

  std::vector<uint8_t> done(LIGHT_TREE_NODES);
  size_t place = 0;
  for (const uint32_t end : frame.tree->Levels()) {
    std::vector<uint32_t> part;
    for (; place < end; ++place) {
      const uint32_t index = frame.tree->Order()[place];
      const uint32_t link = (index < LIGHT_TREE_NEW_ROOT) ? frame.tree->Links()[index] : frame.tree->NewLinks()[index - LIGHT_TREE_NEW_ROOT];
      if (done[index] != 0) wrong("order", std::format("node {} twice", index));
      if ((link & LIGHT_TREE_LEAF) == 0 && (done[link] == 0 || done[link + 1] == 0)) wrong("order", std::format("node {} before its children", index));
      part.push_back(index);
    }
    for (const uint32_t index : part) done[index] = 1;
  }
  if (frame.tree->Order().size() != frame.tree->Links().size() + frame.tree->NewLinks().size()) wrong("order", std::format("{} nodes in it", frame.tree->Order().size()));

  const auto compare = [&](uint32_t index) {
    const LightTreeNode& node = nodes[index];
    const TruthNode& right = truth[index];
    if (node.link != right.link) wrong("links", std::format("node {}: {:08X} for {:08X}", index, node.link, right.link));
    const double power = NodePower(node);
    const double above = (right.power > 0.) ? (power / right.power) - 1. : 0.;
    if (power > 0.01) *farthest_power = std::max(*farthest_power, above);
    const double limit = right.power * (1. + most_power.value_or(std::pow(1. + (1. / 1024.), right.height + 1.) - 1.));
    if (power < right.power || power > limit + (6e-8 * right.torches)) wrong("power", std::format("node {}: {} for {}", index, power, right.power));
    if (power != right.half_power) wrong("half", std::format("node {}: {} for {}", index, power, right.half_power));
    if (right.torches == 0) return;
    const uint32_t reach = node.power_reach >> 16;
    const auto exact = static_cast<uint32_t>(DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(std::min(right.reach, 65504.))));
    if ((right.reach == ENDLESS) ? (reach != 0) : (HalfOf(reach) < right.reach || reach > exact + 1)) wrong("reach", std::format("node {}: {} for {}", index, HalfOf(reach), right.reach));
    for (size_t axis = 0; axis < 3; ++axis) {
      for (const auto& [here, there] : {std::pair(node.low[axis], right.box.low[axis]), std::pair(node.high[axis], right.box.high[axis])}) {
        const auto exact_side = static_cast<float>(there);
        if (!(here >= std::nextafter(exact_side, -INFINITY) && here <= std::nextafter(exact_side, INFINITY))) wrong("boxes", std::format("node {}: {} for {}", index, here, there));
      }
    }
  };
  for (uint32_t index = 0; index < frame.tree->Links().size(); ++index) compare(index);
  for (uint32_t index = 0; index < frame.tree->NewLinks().size(); ++index) compare(LIGHT_TREE_NEW_ROOT + index);

  // As a walk goes: from both roots, through nodes with power.
  std::vector<uint32_t> found(places.size());
  for (const uint32_t root : {0u, LIGHT_TREE_NEW_ROOT}) {
    std::vector<uint32_t> open = {root};
    for (size_t steps = 0; !open.empty() && steps < LIGHT_TREE_NODES; ++steps) {
      const uint32_t index = open.back();
      open.pop_back();
      if (index >= LIGHT_TREE_NODES || !(NodePower(nodes[index]) > 0.)) continue;
      const uint32_t link = nodes[index].link;
      if ((link & LIGHT_TREE_LEAF) == 0) {
        open.push_back(link);
        open.push_back(link + 1);
      } else if (const uint32_t number = link - LIGHT_TREE_LEAF; number < places.size()) {
        ++found[number];
      } else {
        wrong("coverage", std::format("leaf {} names torch {} of {}", index, number, places.size()));
      }
    }
  }
  const std::vector<LightTreeTorch> torches = LightTreeTorches(places);
  size_t missing = 0;
  size_t others = 0;
  for (uint32_t number = 0; number < places.size(); ++number) {
    missing += (torches[number].power > 0. && found[number] == 0) ? 1 : 0;
    others += (found[number] > 1 || (torches[number].power <= 0. && found[number] != 0)) ? 1 : 0;
  }
  if (missing + others != 0) wrong("coverage", std::format("{} torches with power in no leaf, {} dark or twice", missing, others));
}

// The tree's buffers and its refit, recorded as rt_d3d12.hpp does it.
class Card {
 public:
  Card(gpu::Device* gpu, const std::string& repository, std::string scratch) : gpu_(gpu), helper_(repository + "\\src\\games\\twattila\\dlaa_helper"), scratch_(std::move(scratch)) {
    rtxdi_ = repository + "\\build\\downloads\\rtxdi\\extracted\\RTXDI-Library-b67f61cd\\Include";
    if (!std::filesystem::exists(rtxdi_)) gpu::Fail("no RTXDI in build\\downloads");
    nodes_ = gpu_->Buffer(LIGHT_TREE_NODES * sizeof(LightTreeNode));
    plan_ = gpu_->Buffer(plan_words_.size() * sizeof(uint32_t));
    lights_ = gpu_->Buffer(list_.size() * sizeof(RtLight));
    // Whatever the refit does not write is a leaf with much power and a torch that is not there.
    const std::vector<LightTreeNode> stale(LIGHT_TREE_NODES, {.power_reach = 0x7BFF, .link = LIGHT_TREE_LEAF + (MAX_LISTED_TORCHES - 1)});
    gpu_->Write(nodes_.Get(), stale.data(), stale.size() * sizeof(LightTreeNode));
    gpu_->Execute();
    Compile(nullptr);
  }

  // The refit's shaders, or (`fault`) those with one.
  void Compile(const Fault* fault) {
    const std::string path = (fault == nullptr) ? (helper_ + "\\rt_light_tree_refit.hlsl") : WriteFaulty(helper_ + "\\rt_light_tree_refit.hlsl", scratch_, *fault);
    std::vector<std::string> flags = {"-D", "PATH_REGIR", "-I", rtxdi_, "-I", helper_};
    for (size_t part = 0; part < 2; ++part) {
      if (part == 1) flags.insert(flags.end(), {"-D", "LIGHT_TREE_INNER"});
      passes_[part] = gpu_->Compile(path, "main", flags);
      gpu_->Bind(&passes_[part], {
                                     {"light_tree_written", {.resource = nodes_.Get(), .elements = LIGHT_TREE_NODES, .stride = sizeof(LightTreeNode)}},
                                     {"light_tree_plan", {.resource = plan_.Get(), .elements = static_cast<UINT>(plan_words_.size()), .stride = sizeof(uint32_t)}},
                                     {"lights_all", {.resource = lights_.Get(), .elements = static_cast<UINT>(list_.size()), .stride = sizeof(RtLight)}},
                                 });
    }
  }

  // The list alone, as in a frame without a paths' request.
  void Send(const Lights& places) {
    half_ = 1 - half_;
    std::ranges::copy(places, list_.begin() + static_cast<ptrdiff_t>(half_ * MAX_LISTED_TORCHES));
  }

  std::vector<LightTreeNode> Refit(const Frame& frame, const Lights& places) {
    Send(places);
    if (plan_number_ != frame.plan_number) {
      std::ranges::copy(frame.tree->Links(), plan_words_.begin());
      std::ranges::copy(frame.tree->NewLinks(), plan_words_.begin() + LIGHT_TREE_NEW_ROOT);
      std::ranges::copy(frame.tree->Order(), plan_words_.begin() + LIGHT_TREE_NODES);
      cut_table_.assign(frame.table.begin(), frame.table.end());
      plan_number_ = frame.plan_number;
    }
    for (size_t torch = 0; torch < frame.table.size(); ++torch) {
      plan_words_[(LIGHT_TREE_NODES * 2) + (torch * 2)] = frame.table[torch][0];
      plan_words_[(LIGHT_TREE_NODES * 2) + (torch * 2) + 1] = (fault == "dark_at_cut") ? cut_table_[torch][1] : frame.table[torch][1];
    }
    gpu_->Write(plan_.Get(), plan_words_.data(), plan_words_.size() * sizeof(uint32_t));
    gpu_->Write(lights_.Get(), list_.data(), list_.size() * sizeof(RtLight));
    gpu_->Execute();
    const std::span<const uint32_t> levels = frame.tree->Levels();
    for (size_t turn = 0; turn < levels.size(); ++turn) {
      const size_t part = (fault == "levels_down") ? (levels.size() - 1 - turn) : turn;
      gpu::Pass* pass = &passes_[(part == 0) ? 0 : 1];
      const uint32_t first = (part == 0) ? 0 : levels[part - 1];
      const uint32_t count = levels[part] - first;
      gpu_->Set(pass, "LightTreeRefit", "refit_first", first);
      gpu_->Set(pass, "LightTreeRefit", "refit_nodes", count);
      gpu_->Set(pass, "LightTreeRefit", "refit_radius", RADIUS);
      gpu_->Set(pass, "Lights", "listed_first", static_cast<uint32_t>(half_ * MAX_LISTED_TORCHES));
      gpu_->Dispatch(pass, (count + 127) / 128, 1, 1);
    }
    gpu_->Execute();
    return gpu_->Read<LightTreeNode>(nodes_.Get(), LIGHT_TREE_NODES);
  }

  // Of a tree that no LightTreeUpkeep holds.
  std::vector<LightTreeNode> Refit(const LightTree& tree, const Table& table, const Lights& places) {
    plan_number_ = 0;
    return Refit({.tree = &tree, .table = table, .plan_number = UINT32_MAX}, places);
  }

  void ForgetPlan() { plan_number_ = 0; }
  void TakePlanAsCopied(uint32_t number) { plan_number_ = number; }
  [[nodiscard]] ID3D12Resource* Nodes() const { return nodes_.Get(); }

  std::string fault;  // dark_at_cut, levels_down (here), plan_lost (Follow)

 private:
  gpu::Device* gpu_;
  std::string helper_;
  std::string scratch_;
  std::string rtxdi_;
  std::array<gpu::Pass, 2> passes_;
  gpu::ComPtr<ID3D12Resource> nodes_;
  gpu::ComPtr<ID3D12Resource> plan_;
  gpu::ComPtr<ID3D12Resource> lights_;
  std::vector<uint32_t> plan_words_ = std::vector<uint32_t>(size_t{LIGHT_TREE_NODES} * 3);
  Lights list_ = Lights(size_t{MAX_LISTED_TORCHES} * 2);
  Table cut_table_;
  size_t half_ = 0;
  uint32_t plan_number_ = 0;
};

// Lists in a row as the helper takes them: the map from the last list, the tree's upkeep, the refit.
class Play {
 public:
  Play(Card* card, std::optional<uint32_t> lands_after) : card_(card), lands_after_(lands_after) { card_->ForgetPlan(); }

  // `map`: where the last list's torches are in this one; none: MatchLights' own. False: no tree to walk in this frame.
  bool Next(const Lights& lights, std::optional<std::vector<uint32_t>> map = {}, uint32_t frames = 1) {
    std::vector<LightPlace> places;
    for (const RtLight& light : lights) places.push_back({.place = {light.place[0], light.place[1], light.place[2]}, .reach = light.reach});
    if (!map) {
      LightMaps maps;
      MatchLights(places, last_, &maps);
      map = std::move(maps.previous_to_current);
    }
    last_map = *map;
    last_ = std::move(places);
    frame_ += frames;
    return upkeep.Update(LightTreeTorches(lights), *map, frame_, RADIUS, lands_after_);
  }
  [[nodiscard]] Frame Now() const { return {.tree = &upkeep.Tree(), .table = upkeep.Table(), .plan_number = upkeep.PlanNumber()}; }
  std::vector<LightTreeNode> Refit(const Lights& places) { return card_->Refit(Now(), places); }

  LightTreeUpkeep upkeep;
  std::vector<uint32_t> last_map;  // where the list before stands in the last one

 private:
  Card* card_;
  std::optional<uint32_t> lands_after_;
  std::vector<LightPlace> last_;
  uint32_t frame_ = 100;
};

struct Followed {
  Wrongs wrongs;
  size_t walked = 0;     // frames whose nodes were compared
  uint32_t newcomers = 0;  // the most in a frame
  double farthest_power = 0.;
};

// All of `lists`, the eye going on from frame to frame; every third frame has no paths' request.
Followed Follow(Card* card, const std::vector<Lights>& lists, uint32_t lands_after) {
  Followed followed;
  Play play(card, lands_after);
  std::vector<std::vector<uint32_t>> maps;
  for (uint32_t turn = 0; turn < lists.size(); ++turn) {
    const bool usable = play.Next(lists[turn]);
    maps.push_back(play.last_map);
    if (usable != (turn >= lands_after)) followed.wrongs.try_emplace("flag", std::format("frame {}: {}", turn, usable));
    if (!usable) continue;
    // Each leaf of the cut names the torch it was cut for: the maps since the cut's list, one after the other.
    std::vector<uint32_t> now_of = Counting(play.upkeep.Tree().Torches());
    for (size_t later = play.upkeep.CutFrame() - 100; later < maps.size(); ++later) {  // Play's first frame is 101
      for (uint32_t& number : now_of) number = (number < maps[later].size()) ? maps[later][number] : NO_MATCHING_LIGHT;
    }
    for (size_t torch = 0; torch < now_of.size(); ++torch) {
      const uint32_t named = play.upkeep.Table()[torch][0];
      if (named != now_of[torch]) followed.wrongs.try_emplace("map", std::format("frame {}: leaf of torch {} names {} for {}", turn, torch, named, now_of[torch]));
    }
    std::array<float, 3> eye = {lists[0][0].place[0] + (0.7f * static_cast<float>(turn)), lists[0][0].place[1], lists[0][0].place[2] - 20.f};
    const Lights places = FromEye(lists[turn], eye);
    followed.newcomers = std::max(followed.newcomers, play.upkeep.Newcomers());
    if (turn % 3 == 2) {
      card->Send(places);
      if (card->fault == "plan_lost") card->TakePlanAsCopied(play.upkeep.PlanNumber());
      continue;
    }
    CheckNodes(play.Refit(places), play.Now(), places, 0.01, &followed.wrongs, &followed.farthest_power);
    ++followed.walked;
  }
  return followed;
}

using Sequences = std::vector<std::pair<std::string, std::vector<Lights>>>;
// Ten frames each: a town that shuffles, moves, loses and gains torches; one of whose torches a tenth lights up after the first
// frame's cut; the take of -Lists, forth and back.
Sequences MovingLists(const std::string& kept) {
  Sequences sequences;
  std::mt19937 random(17);
  std::vector<Lights> shuffled = {Town(9582, false, 7)};
  for (size_t turn = 1; turn < 10; ++turn) {
    Lights next = shuffled.back();
    std::ranges::shuffle(next, random);
    for (size_t torch = 0; torch < 100; ++torch) {
      next[torch * 90].place[0] += 2.5f;
      next[torch * 90].colour[0] *= 1.5f;
    }
    if (turn > 6) {  // nobody comes or goes any more: a cut lands without newcomers
      shuffled.push_back(shuffled[6]);
      continue;
    }
    next.resize(next.size() - 40);
    // From another part of the map: no torch that went is matched to them.
    for (RtLight& came : Town(turn * 7, false, static_cast<uint32_t>(100 + turn))) {
      came.place[1] += 100.f * static_cast<float>(turn);
      next.push_back(came);
    }
    shuffled.push_back(std::move(next));
  }
  sequences.emplace_back("a town that shuffles, 40 go, some come", std::move(shuffled));
  std::vector<Lights> lit(10, Town(1000, true, 7));
  for (size_t turn = 0; turn < lit.size(); ++turn) {
    // One tenth is dark in the first frame, another until the sixth, a third from then on.
    for (size_t torch = 0; torch < lit[turn].size(); ++torch) {
      if ((torch % 10 == 0 && turn == 0) || (torch % 10 == 3 && turn < 6) || (torch % 10 == 5 && turn >= 6)) std::ranges::fill(lit[turn][torch].colour, 0.f);
    }
  }
  sequences.emplace_back("a tenth lights up after the cut, a tenth goes out", std::move(lit));
  if (!kept.empty()) {
    std::vector<Lights> take;
    for (int turn = 0; turn < 8; ++turn) take.push_back(Kept(kept, std::format("take_{}", turn)));
    for (const size_t back : {6, 5}) take.push_back(take[back]);
    sequences.emplace_back("the take", std::move(take));
  }
  return sequences;
}

// What is wrong with the nodes of `play`'s tree over `lights`, "" for nothing. `most_power`: CheckNodes'.
std::string NodesWrong(Play* play, const Lights& lights, std::optional<double> most_power = 0.01) {
  Wrongs wrongs;
  double farthest = 0.;
  const Lights places = FromEye(lights, EYE);
  CheckNodes(play->Refit(places), play->Now(), places, most_power, &wrongs, &farthest);
  return Said(wrongs);
}

// Another list for one frame while a cut runs: all torches stand beside the tree, or it is given up, and the list stays as it is from
// then on. Then no torch at all.
void OtherListForOneFrame(Card* card) {
  for (const size_t count : {500, 9582}) {
    Play play(card, 2);
    const Lights first = Town(count, true, 7);
    Lights other = Town(count, true, 41);
    for (RtLight& light : other) light.place[1] += 100.f;
    play.Next(first);
    play.Next(other);
    bool whole = false;
    for (int turn = 0; turn < 6; ++turn) whole = play.Next(first) && play.upkeep.Newcomers() == 0;
    const std::string wrong = whole ? NodesWrong(&play, first) : "";
    Report(whole && wrong.empty(), std::format("A {} torches, another list for one frame: a whole tree again {} {}", count, whole, wrong));
    const bool none = !play.Next({});
    Report(!play.Next({}) && none, "A no torch at all: no tree, nothing is cut");
  }
}

// Proof A.
void Trees(Card* card, const std::string& kept) {
  std::vector<std::pair<std::string, Lights>> lists;
  for (const size_t count : {1, 2, 3, 43, 1000, 9582, 32768}) lists.emplace_back(std::format("{} torches", count), Town(count, true, 7));
  lists.emplace_back("9582 torches, Game's Look", Town(9582, false, 7));
  const size_t bar_lists = lists.size();
  Lights list = Town(512, true, 11);
  for (size_t index = 0; index < list.size(); ++index) {
    list[index].place[1] = 3.f;
    list[index].place[2] = -100.f;
  }
  lists.emplace_back("512 torches on a line", list);
  for (RtLight& light : list) light.place[0] = 500.f;
  lists.emplace_back("512 torches at one place", list);
  // Powers over all a 32-bit number holds: 60,000 of the whole list down to 5e-37 (the card counts what is under 1.2e-38 as 0, as
  // Falcor's 32-bit flux; the game's lists end at 1e-5).
  list = Lights(2300);
  for (size_t index = 0; index < list.size(); ++index) {
    list[index] = {.place = {static_cast<float>(index), 0.f, 0.f}, .reach = std::pow(1.01f, static_cast<float>(index)), .colour = {0.f, 1e-3f * std::pow(1.02f, static_cast<float>(index)), 0.f}, .kind = 8};
  }
  lists.emplace_back("2300 torches, each brighter than the last", list);
  // Each cut takes one torch off, the farthest and brightest: 63 levels without the halves from level 32 on (over the limit of
  // 48, which CheckCut holds every tree to), 37 with them.
  list.resize(64);
  for (size_t index = 0; index < list.size(); ++index) {
    list[index] = {.place = {std::pow(1.5f, static_cast<float>(index)), 0.f, 0.f}, .reach = 1.f, .colour = {0.f, std::ldexp(1.f, static_cast<int>(index)), 0.f}, .kind = 8};
  }
  lists.emplace_back("64 torches, each twice as bright and 1.5 times as far as the last", list);
  for (size_t index = 0; index < lists.size(); ++index) {
    const auto& [name, lights] = lists[index];
    const LightTree tree(LightTreeTorches(lights), RADIUS);
    const Shape shape = CheckCut(tree.Links(), lights, lights.size() < 20000);
    const bool deep = index + 1 != lists.size() || shape.longest > 32;
    Report(shape.wrong.empty() && shape.other_cuts == 0 && deep, std::format("A {}: the longest walk {} steps, {} cuts worked out again, {} other ones {}", name, shape.longest, shape.cuts, shape.other_cuts, shape.wrong));
    const Table table = TableOf(tree, lights, Counting(lights.size()));
    const Lights places = FromEye(lights, EYE);
    Wrongs wrongs;
    double farthest = 0.;
    CheckNodes(card->Refit(tree, table, places), {.tree = &tree, .table = table}, places, (index < bar_lists) ? std::optional(0.01) : std::nullopt, &wrongs, &farthest);
    Report(wrongs.empty(), std::format("A {}: the card's nodes, a power at most {:.2f} % above {}", name, farthest * 100., Said(wrongs)));
  }

  // Falcor's rule without its last factor is another rule.
  const Lights town = Town(9582, true, 7);
  LightTree tree(LightTreeTorches(town), RADIUS);
  const std::vector<uint32_t> links(tree.Links().begin(), tree.Links().end());
  Shape shape = CheckCut(links, town, true, 0, 0, false);
  Report(shape.other_cuts != 0, std::format("A fault no_long_side_factor: {} of {} cuts other", shape.other_cuts, shape.cuts));

  // The newcomers' own tree beside it: the same rule, and nothing of the big one changes.
  const Lights came = Town(1000, true, 31);
  tree.SetNewcomers(LightTreeTorches(came));
  shape = CheckCut(tree.NewLinks(), came, true, LIGHT_TREE_NEW_ROOT, tree.Torches());
  Report(shape.wrong.empty() && shape.other_cuts == 0 && std::ranges::equal(tree.Links(), links), std::format("A 1000 newcomers: {} cuts worked out again, {} other ones, the big tree's links are the cut's {}", shape.cuts, shape.other_cuts, shape.wrong));

  for (const auto& [name, lists_in_row] : MovingLists(kept)) {
    for (const uint32_t lands_after : {1, 2, 3, 7}) {
      const Followed followed = Follow(card, lists_in_row, lands_after);
      Report(followed.wrongs.empty() && followed.walked != 0, std::format("A {}, a cut lands after {}: {} frames, at most {} newcomers, a power at most {:.2f} % above {}", name, lands_after, followed.walked, followed.newcomers, followed.farthest_power * 100., Said(followed.wrongs)));
    }
  }
  // Faults in what the card is told, or in its refit; `kind`: what must be wrong.
  const auto planted = [&](const std::string& name, const std::string& kind, uint32_t lands_after) {
    Wrongs wrongs;
    for (const auto& [_, lists_in_row] : MovingLists("")) wrongs.merge(Follow(card, lists_in_row, lands_after).wrongs);
    Report(wrongs.contains(kind), std::format("A fault {}: {}", name, Said(wrongs)));
  };
  for (const auto& [name, kind] : {std::pair("dark_at_cut", "coverage"), std::pair("levels_down", "boxes"), std::pair("plan_lost", "links")}) {
    card->fault = name;
    planted(name, kind, 2);
  }
  card->fault.clear();
  const Fault last_half = {.name = "last_half", .from = "ListedLightOf(number, false)", .to = "ListedLightOf(number, true)"};
  card->Compile(&last_half);
  planted(last_half.name, "boxes", 2);
  card->Compile(nullptr);

  // A gap, many new torches at once, numbers that are none.
  const auto with = [](Lights lights, const Lights& more) {
    lights.insert(lights.end(), more.begin(), more.end());
    return lights;
  };
  {
    Play play(card, 1);
    const Lights other = Town(3000, true, 41);
    const bool first = play.Next(town);
    const bool second = play.Next(town);
    const bool after_gap = play.Next(other, {}, 2);  // b4's torches, or none, stood between: no light of the old tree
    const bool then = play.Next(other);
    const std::string wrong = then ? NodesWrong(&play, other) : "";
    Report(!first && second && !after_gap && then && wrong.empty(), std::format("A a gap of a frame: {} {} {} {} {}", first, second, after_gap, then, wrong));
  }
  {
    Play play(card, 1);
    play.Next(town);
    play.Next(town);
    Lights high = Town(1500, true, 43);
    for (RtLight& light : high) light.place[1] += 100.f;
    const Lights more = with(town, high);
    const bool at_once = play.Next(more);
    const uint32_t given_up = play.upkeep.counts.given_up;
    const bool then = play.Next(more);
    const std::string wrong = then ? NodesWrong(&play, more) : "";
    Report(!at_once && given_up == 1 && then && wrong.empty(), std::format("A 1500 new torches at once: {} then {} {}", at_once, then, wrong));
  }
  {
    Play play(card, 1);
    play.Next(town);
    play.Next(town);
    Lights same(1000, town[3]);
    for (RtLight& light : same) light.place[1] = 200.f;
    const Lights more = with(town, same);
    const bool at_once = play.Next(more);
    const std::string wrong = at_once ? NodesWrong(&play, more) : "";
    const uint32_t depth = CheckCut(play.upkeep.Tree().NewLinks(), same, false, LIGHT_TREE_NEW_ROOT, play.upkeep.Tree().Torches()).longest;
    Report(at_once && depth == 10 && wrong.empty(), std::format("A 1000 new torches at one place: at once {}, {} levels {}", at_once, depth, wrong));
  }
  OtherListForOneFrame(card);
  for (const uint32_t count : {LIGHT_TREE_NEWCOMERS, LIGHT_TREE_NEWCOMERS + 1}) {
    // As many as the plan holds (33,792 torches, 67,582 of its 67,584 nodes), and one more.
    Play play(card, 1);
    Lights many = Town(MAX_LISTED_TORCHES, true, 7);
    play.Next(many);
    play.Next(many);
    uint32_t moved = 0;
    for (RtLight& light : many) {
      if (moved == count || PowerOf(light) <= 0.) continue;
      light.place[1] += 100.f;
      ++moved;
    }
    const bool usable = play.Next(many);
    const bool fits = count == LIGHT_TREE_NEWCOMERS;
    const std::string wrong = usable ? NodesWrong(&play, many) : "";
    Report(usable == fits && (!fits || play.upkeep.Newcomers() == count) && wrong.empty(), std::format("A {} torches, {} of them others than at the cut: at once {} {}", many.size(), count, usable, wrong));
  }
  const auto unlit = [](Lights lights) {
    for (RtLight& light : lights) std::ranges::fill(light.colour, 0.f);
    return lights;
  };
  for (const size_t count : {1, 1000}) {
    Play play(card, 1);
    const Lights lit = Town(count, true, 7);
    const bool first = play.Next(lit);
    const bool second = play.Next(lit);
    const bool dark = play.Next(unlit(lit));
    const bool again = play.Next(lit);
    const std::string wrong = again ? NodesWrong(&play, lit) : "";
    Report(!first && second && !dark && again && wrong.empty(), std::format("A {} torches, all dark for one frame: {} {} {} {} {}", count, first, second, dark, again, wrong));
  }
  {
    Play play(card, 1);
    const bool first = play.Next(unlit(town));
    const bool dark = play.Next(unlit(town));
    const bool then = play.Next(town);
    // Its cut saw no light: every split costs nothing, and the first of equal ones is taken [NV: LightBVHBuilder.cpp:808-817; Falcor itself
    // leaves lights without flux out, :247, ours keeps them], one bin of 16 a level. So this tree, in use until the next cut lands, is
    // deeper than those the bar of 1 % was written for.
    const std::string wrong = then ? NodesWrong(&play, town, std::nullopt) : "";
    const uint32_t levels = then ? Truth(play.Now(), FromEye(town, EYE))[0].height : 0;
    Report(!first && !dark && then && levels > 32 && wrong.empty(), std::format("A all dark when the tree was cut: {} {}, then lit: {}, {} levels {}", first, dark, then, levels, wrong));
    const bool later = play.Next(town);  // the cut asked for in that frame is there
    const std::string wrong_later = later ? NodesWrong(&play, town) : "";
    const uint32_t levels_later = later ? Truth(play.Now(), FromEye(town, EYE))[0].height : 0;
    Report(later && levels_later <= 32 && wrong_later.empty(), std::format("A its next cut, with light: {}, {} levels {}", later, levels_later, wrong_later));
  }
  {
    // Three torches with a number that is none, and one that ends at once: the others keep their light, these have none.
    Lights broken = town;
    broken[5].place[1] = std::numeric_limits<float>::quiet_NaN();
    broken[6].colour[0] = std::numeric_limits<float>::infinity();
    broken[7].reach = std::numeric_limits<float>::quiet_NaN();
    broken[8].reach = 0.f;
    broken[8].kind = 0;  // Game's Look: its brightness alone would be its power
    const LightTree held(LightTreeTorches(broken), RADIUS);
    const std::vector<LightTreeNode> nodes = card->Refit(held, TableOf(held, broken, Counting(broken.size())), FromEye(broken, EYE));
    bool finite = true;
    std::vector<uint8_t> lit(broken.size());
    for (size_t node = 0; node < held.Links().size(); ++node) {
      for (size_t axis = 0; axis < 3; ++axis) finite = finite && std::isfinite(nodes[node].low[axis]) && std::isfinite(nodes[node].high[axis]);
      if ((nodes[node].link & LIGHT_TREE_LEAF) != 0 && NodePower(nodes[node]) > 0.) lit[nodes[node].link - LIGHT_TREE_LEAF] = 1;
    }
    bool others_only = true;
    for (size_t torch = 0; torch < lit.size(); ++torch) others_only = others_only && (lit[torch] != 0) == ((torch < 5 || torch > 8) && PowerOf(town[torch]) > 0.);
    Report(finite && others_only, "A three torches with NaN and infinite numbers, one without a reach: only they are dark");
  }
  {
    // The end while a cut runs, and a cut nobody waits for.
    const Lights many = Town(32768, true, 7);
    double longest_cut = 0.;
    double longest_update = 0.;
    bool landed = false;
    for (int run = 0; run < 4; ++run) {
      Play play(card, {});
      play.Next(many);
      if (run == 3) break;  // `play` goes with its cut running
      for (int frame = 0; frame < 400 && !landed; ++frame) {
        Sleep(1);
        landed = play.Next(many);
      }
      longest_cut = std::max(longest_cut, play.upkeep.counts.longest_cut_ms);
      longest_update = std::max(longest_update, play.upkeep.counts.longest_update_ms);
    }
    Report(landed, std::format("A 32768 torches, never waited for: the longest cut {:.1f} ms, the longest Update {:.2f} ms (told)", longest_cut, longest_update));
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
  if (!(NodePower(node) > 0.)) return weighed;  // it has no box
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
    const auto weight = [&](const Weighed& node) { return ends ? game(node, node.nearest) : ((node.light > 0.) ? node.light / std::pow(std::max(node.middle, node.half_side), 2.) : 0.); };
    return share(weight(left), weight(right));
  }
  if (ends) {
    const double by_nearest = share(game(left, left.nearest), game(right, right.nearest));
    const double by_farthest = share(game(left, left.farthest), game(right, right.farthest));
    return (by_farthest < 0.) ? by_nearest : (by_nearest + by_farthest) / 2.;
  }
  if (left.light + right.light == 0.) return -1.;
  if (left.light == 0. || right.light == 0.) return (left.light > 0.) ? 1. : 0.;  // whichever box it has
  const double by_farthest = share(left.light / (left.farthest * left.farthest), right.light / (right.farthest * right.farthest));
  double by_nearest = share(left.light, right.light);
  if (left.light > 0. && right.light > 0. && (left.nearest > 0. || right.nearest > 0.)) {
    by_nearest = (left.nearest == 0.) ? 1. : ((right.nearest == 0.) ? 0. : share(left.light / (left.nearest * left.nearest), right.light / (right.nearest * right.nearest)));
  }
  return (by_nearest + by_farthest) / 2.;
}

// The least and the most LeftChance gives when its numbers carry a shader's rounding. A place's coordinates have an error of up to eight
// roundings (2^-24 of the largest one: the products and sums from it to a distance or a cosine), the same as a surface moved that far; the
// share itself one of four. A cosine beside 0, or a light at the end of its reach, moves by far more than its last digit then.
std::array<double, 2> ChanceRange(const LightTreeNode& left_node, const LightTreeNode& right_node, const Vector& surface, const Vector& normal, bool falcor) {
  double largest = 0.;
  for (size_t axis = 0; axis < 3; ++axis) {
    largest = std::max(largest, std::abs(surface[axis]));
    for (const LightTreeNode* node : {&left_node, &right_node}) {
      if (NodePower(*node) > 0.) largest = std::max({largest, std::abs(double{node->low[axis]}), std::abs(double{node->high[axis]})});
    }
  }
  std::array<double, 2> range = {1., 0.};
  for (uint32_t corner = 0; corner < 9; ++corner) {
    Vector moved = surface;
    for (size_t axis = 0; axis < 3 && corner < 8; ++axis) moved[axis] += (((corner >> axis) & 1) != 0 ? 1. : -1.) * largest * std::ldexp(8., -24);
    const double chance = LeftChance(left_node, right_node, moved, normal, falcor);
    if (chance < 0.) continue;  // neither gives light there
    range = {std::min(range[0], chance), std::max(range[1], chance)};
  }
  return {std::max(range[0] - std::ldexp(4., -24), 0.), std::min(range[1] + std::ldexp(4., -24), 1.)};
}

// The chance of every torch below `root` for one surface, by the formulas in double.
std::vector<double> Chances(std::span<const LightTreeNode> nodes, uint32_t root, size_t torches, const Vector& surface, const Vector& normal, bool falcor) {
  std::vector<double> chances(torches);
  if (!(NodePower(nodes[root]) > 0.)) return chances;
  std::vector<std::pair<uint32_t, double>> open = {{root, 1.}};
  while (!open.empty()) {
    const auto [index, chance] = open.back();
    open.pop_back();
    const uint32_t link = nodes[index].link;
    if ((link & LIGHT_TREE_LEAF) != 0) {
      chances[link - LIGHT_TREE_LEAF] += chance;
      continue;
    }
    const double left = LeftChance(nodes[link], nodes[link + 1], surface, normal, falcor);
    if (left < 0.) continue;
    if (left > 0.) open.emplace_back(link, chance * left);
    if (left < 1.) open.emplace_back(link + 1, chance * (1. - left));
  }
  return chances;
}

// A torch's light on a surface, no wall; `light`: from the eye.
double LightAt(const RtLight& light, const Vector& surface, const Vector& normal) {
  Vector to_torch;
  for (size_t axis = 0; axis < 3; ++axis) to_torch[axis] = light.place[axis] - surface[axis];
  const double distance = std::sqrt(Dot(to_torch, to_torch));
  if (!(distance > 1e-3)) return 0.;
  const double cosine = std::max(Dot(to_torch, normal) / distance, 0.);
  if ((light.kind & 8) != 0) return PowerOf(light) * cosine / (distance * distance);
  const double left = std::max(1. - (distance / light.reach), 0.);
  return PowerOf(light) * cosine * ((light.kind & 1) != 0 ? left : left * left);
}

// The noise of one ray without a wall, over the light: three candidates of the old torches' set, one of the newcomers' (`is_new`: the
// torches that came; empty: none did) [NV: RTXDI-Library DI/InitialSampling.hlsli:592-646, each set over its own count].
double Noise(std::span<const double> light, std::span<const double> old_chances, std::span<const double> new_chances, std::span<const uint8_t> is_new) {
  std::array<double, 2> sums = {};
  std::array<double, 2> parts = {};
  for (size_t torch = 0; torch < light.size(); ++torch) {
    if (light[torch] <= 0.) continue;
    const size_t set = (!is_new.empty() && is_new[torch] != 0) ? 1 : 0;
    const double chance = (set == 0) ? old_chances[torch] : new_chances[torch];
    if (!(chance > 0.)) return ENDLESS;  // a light that is never picked: a wrong picture
    sums[set] += light[torch];
    parts[set] += light[torch] * light[torch] / chance;
  }
  return std::sqrt((std::max(parts[0] - (sums[0] * sums[0]), 0.) / 3.) + std::max(parts[1] - (sums[1] * sums[1]), 0.)) / (sums[0] + sums[1]);
}

double At(std::vector<double> values, double share) {
  std::ranges::sort(values);
  return values.empty() ? ENDLESS : values[std::min(static_cast<size_t>(share * static_cast<double>(values.size())), values.size() - 1)];
}

// Surfaces 0.5 to 10 m off one of `torches`, 1 m under it, facing up, where the torches from number `came` on give a tenth of the
// light or more. `places`: from the eye.
std::vector<Vector> SurfacesBeside(const Lights& places, std::span<const uint32_t> torches, size_t came, size_t count, std::mt19937* random) {
  const auto unit = [&] { return static_cast<double>((*random)() >> 8) / 16777216.; };
  const double most = PowerOf(*std::ranges::max_element(places, {}, PowerOf));
  std::vector<Vector> surfaces;
  for (size_t tries = 0; surfaces.size() < count && tries < count * 60; ++tries) {
    const RtLight& torch = places[torches[(*random)() % torches.size()]];
    const double around = 6.283185307 * unit();
    const double off = 0.5 + (9.5 * unit());
    const Vector surface = {torch.place[0] + (off * std::cos(around)), torch.place[1] - 1., torch.place[2] + (off * std::sin(around))};
    double all = 0.;
    double of_new = 0.;
    double brightest = 0.;
    for (size_t number = 0; number < places.size(); ++number) {
      const double light = LightAt(places[number], surface, {0., 1., 0.});
      all += light;
      brightest = std::max(brightest, light);
      if (number >= came) of_new += light;
    }
    if (all > 0. && of_new >= all * 0.1 && ((places[0].kind & 8) != 0 || brightest > 1e-3 * most)) surfaces.push_back(surface);
  }
  return surfaces;
}

// One cell of N: the noise of many surfaces with the tree as kept, with one cut from this list, and with both trees of the kept one
// under one node and three candidates from there (LTNV's form, the planted fault one_root).
struct Cell {
  std::vector<double> kept;
  std::vector<double> fresh;
  std::vector<double> one_root;
};
// `lights`: the old torches, then the newcomers. The list came one frame (`late`: as many as the cut took) after the tree's.
void Measure(Card* card, const Frame& frame, const Lights& places, size_t old_torches, size_t count, std::mt19937* random, std::array<Cell, 2>* by_weight) {
  std::vector<uint32_t> came;
  for (uint32_t number = static_cast<uint32_t>(old_torches); number < places.size(); ++number) came.push_back(number);
  const std::vector<Vector> surfaces = SurfacesBeside(places, came, old_torches, count, random);
  const std::vector<LightTreeNode> kept = card->Refit(frame, places);
  const LightTree anew(LightTreeTorches(places), RADIUS);
  const std::vector<LightTreeNode> fresh = card->Refit(anew, TableOf(anew, places, Counting(places.size())), places);
  card->ForgetPlan();
  std::vector<uint8_t> is_new(places.size());
  std::fill(is_new.begin() + static_cast<ptrdiff_t>(old_torches), is_new.end(), uint8_t{1});
  for (const bool falcor : {false, true}) {
    std::vector<std::array<double, 3>> noises(surfaces.size());
    std::for_each(std::execution::par, noises.begin(), noises.end(), [&](std::array<double, 3>& noise) {
      const Vector& surface = surfaces[static_cast<size_t>(&noise - noises.data())];
      const Vector up = {0., 1., 0.};
      std::vector<double> light;
      for (const RtLight& torch : places) light.push_back(LightAt(torch, surface, up));
      std::vector<double> old_chances = Chances(kept, 0, places.size(), surface, up, falcor);
      std::vector<double> new_chances = Chances(kept, LIGHT_TREE_NEW_ROOT, places.size(), surface, up, falcor);
      noise[0] = Noise(light, old_chances, new_chances, is_new);
      noise[1] = Noise(light, Chances(fresh, 0, places.size(), surface, up, falcor), {}, {});
      const double left = std::max(LeftChance(kept[0], kept[LIGHT_TREE_NEW_ROOT], surface, up, falcor), 0.);
      for (size_t torch = 0; torch < light.size(); ++torch) old_chances[torch] = (old_chances[torch] * left) + (new_chances[torch] * (1. - left));
      noise[2] = Noise(light, old_chances, {}, {});
    });
    Cell& cell = (*by_weight)[falcor ? 1 : 0];
    for (const std::array<double, 3>& noise : noises) {
      cell.kept.push_back(noise[0]);
      cell.fresh.push_back(noise[1]);
      cell.one_root.push_back(noise[2]);
    }
  }
}

// N1 to N5, a tree late, and what newcomers do to the old torches' chances.
void Newcomers(Card* card, const std::string& kept) {
  std::array<size_t, 2> one_root_red = {};
  const Lights map = kept.empty() ? Town(9582, false, 7) : Kept(kept, "map");
  std::printf("told N the map: %zu torches%s\n", map.size(), kept.empty() ? " (no -Lists: a made town, no take)" : "");
  for (const bool real : {true, false}) {
    const Lights old = WithLook(map, real);
    std::mt19937 random(real ? 7 : 8);
    const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.f; };
    const auto between = [&](float low, float high) { return low + ((high - low) * unit()); };
    const auto dark_field = [&]() -> std::array<float, 3> {  // 60 to 200 m from the next torch
      while (true) {
        std::array<float, 3> place = {between(-660.f, 1350.f), 0.f, between(-950.f, 710.f)};
        const auto away = [&](const RtLight& light) { return std::hypot(light.place[0] - place[0], light.place[2] - place[2]); };
        const RtLight& next = *std::ranges::min_element(old, {}, away);
        if (away(next) < 60.f || away(next) > 200.f) continue;
        place[1] = next.place[1];
        return place;
      }
    };
    std::vector<uint32_t> wide;  // the arrows and torches that shine more than 3 m
    for (uint32_t number = 0; number < old.size(); ++number) {
      if (old[number].reach > 3.f) wide.push_back(number);
    }
    const auto like_at = [&](std::span<const uint32_t> models, float x, float y, float z) {
      RtLight light = old[models.empty() ? (random() % old.size()) : models[random() % models.size()]];
      light.place[0] = x;
      light.place[1] = y;
      light.place[2] = z;
      return light;
    };
    const auto report = [&](const std::string& name, const std::array<Cell, 2>& cells) {
      for (const bool falcor : {false, true}) {
        const Cell& cell = cells[falcor ? 1 : 0];
        const std::array<double, 2> fresh = {At(cell.fresh, 0.5), At(cell.fresh, 0.95)};
        const auto within = [&](const std::vector<double>& noise) { return At(noise, 0.5) <= (fresh[0] * 2.) + 0.1 && At(noise, 0.95) <= (fresh[1] * 4.) + 1.; };
        Report(cell.kept.size() >= 100 && within(cell.kept), std::format("N {}, {}, {}: middle {:.2f} against {:.2f}, worst 5 % {:.2f} against {:.2f}, one root {:.2f} / {:.2f}, {} surfaces", name, real ? "Real" : "Game's Look", falcor ? "Falcor's weight" : "the paper's weight", At(cell.kept, 0.5), fresh[0], At(cell.kept, 0.95), fresh[1], At(cell.one_root, 0.5), At(cell.one_root, 0.95), cell.kept.size()));
        if (!within(cell.one_root) && !real) ++one_root_red[falcor ? 1 : 0];
      }
    };
    // The old list, then `lights` in the next frame: the map says who went.
    const auto play_one = [&](Lights lights, const std::vector<uint32_t>& now_of, size_t old_left, size_t count, std::array<Cell, 2>* cells) {
      Play play(card, 1);
      play.Next(old);
      if (!play.Next(lights, now_of)) gpu::Fail("no tree for the newcomers");
      std::array<float, 3> eye = {lights.back().place[0] + 5.f, lights.back().place[1] + 10.f, lights.back().place[2] - 30.f};
      Measure(card, play.Now(), FromEye(lights, eye), old_left, count, &random, cells);
    };
    const std::vector<uint32_t> all_stay = Counting(old.size());

    std::array<Cell, 2> cells;
    for (int run = 0; run < 100; ++run) {
      const std::array<float, 3> place = dark_field();
      Lights lights = old;
      lights.push_back(like_at({}, place[0], place[1], place[2]));
      play_one(lights, all_stay, old.size(), 2, &cells);
    }
    report("N1 a new torch on a dark field", cells);

    cells = {};
    for (int run = 0; run < 4; ++run) {
      const std::array<float, 3> corner = dark_field();
      Lights lights = old;
      for (int arrow = 0; arrow < 1000; ++arrow) lights.push_back(like_at(wide, corner[0] + static_cast<float>(arrow % 40), corner[1] + between(-.1f, .1f), corner[2] + static_cast<float>(arrow / 40)));
      play_one(lights, all_stay, old.size(), 30, &cells);
    }
    report("N2 1000 in ranks on a dark field", cells);

    cells = {};
    for (int run = 0; run < 4; ++run) {
      const RtLight street = old[random() % old.size()];
      Lights lights = old;
      for (int arrow = 0; arrow < 1000; ++arrow) lights.push_back(like_at(wide, street.place[0] + between(-30.f, 30.f), street.place[1] + between(-.6f, .6f), street.place[2] + between(-30.f, 30.f)));
      play_one(lights, all_stay, old.size(), 30, &cells);
    }
    report("N3 1000 in a street", cells);

    cells = {};
    for (int run = 0; run < 4; ++run) {
      const RtLight middle = old[random() % old.size()];
      std::vector<uint32_t> closest = Counting(old.size());
      std::ranges::partial_sort(closest, closest.begin() + 300, {}, [&](uint32_t number) {
        return std::hypot(old[number].place[0] - middle.place[0], old[number].place[1] - middle.place[1], old[number].place[2] - middle.place[2]);
      });
      std::vector<uint32_t> now_of(old.size());
      for (size_t gone = 0; gone < 300; ++gone) now_of[closest[gone]] = NO_MATCHING_LIGHT;
      Lights lights;
      for (uint32_t number = 0; number < old.size(); ++number) {
        if (now_of[number] == NO_MATCHING_LIGHT) continue;
        now_of[number] = static_cast<uint32_t>(lights.size());
        lights.push_back(old[number]);
      }
      const size_t stay = lights.size();
      for (size_t gone = 0; gone < 300; ++gone) {
        const RtLight& before = old[closest[gone]];
        lights.push_back(like_at({}, before.place[0] + between(-3.f, 3.f), before.place[1] + between(-.3f, .3f), before.place[2] + between(-3.f, 3.f)));
      }
      play_one(lights, now_of, stay, 30, &cells);
    }
    report("N5 300 go, 300 come in their places", cells);

    // Newcomers beside the old torches: with powers on one scale the old tree's nodes are the same bytes, so every chance is. Why not 0.1 %
    // between the two frames' own scales: the powers' sum changes, so each node's half is rounded up anew, by up to 2^-10 at every level
    // below it, and a chance is a product over a dozen of them: 17 levels on both sides are 1.7 %, the bar 2 %.
    {
      Lights lights = old;
      for (int arrow = 0; arrow < 1000; ++arrow) lights.push_back(like_at(wide, old[9].place[0] + between(-30.f, 30.f), old[9].place[1], old[9].place[2] + between(-30.f, 30.f)));
      const std::array<float, 3> eye = {old[9].place[0], old[9].place[1] + 10.f, old[9].place[2]};
      const Lights places = FromEye(lights, eye);
      LightTree tree(LightTreeTorches(old), RADIUS);
      Table table = TableOf(tree, lights, Counting(lights.size()));
      const std::vector<LightTreeTorch> torches = LightTreeTorches(lights);
      tree.SetNewcomers(std::span(torches).subspan(old.size()));
      const std::vector<LightTreeNode> with = card->Refit(tree, table, places);
      tree.SetNewcomers({});
      table.resize(old.size());
      table.push_back({NO_MATCHING_LIGHT, 0u});
      const std::vector<LightTreeNode> without = card->Refit(tree, table, places);
      const std::vector<LightTreeNode> alone = card->Refit(tree, TableOf(tree, old, Counting(old.size())), FromEye(old, eye));
      const bool same = std::memcmp(with.data(), without.data(), tree.Links().size() * sizeof(LightTreeNode)) == 0;
      double farthest = 0.;
      std::vector<double> apart;
      for (int index = 0; index < 50; ++index) {
        const Vector surface = {between(-20.f, 20.f), -11., between(-20.f, 20.f)};
        const std::vector<double> a = Chances(with, 0, lights.size(), surface, {0., 1., 0.}, true);
        const std::vector<double> b = Chances(alone, 0, lights.size(), surface, {0., 1., 0.}, true);
        for (size_t torch = 0; torch < old.size(); ++torch) {
          if (b[torch] > 1e-6) apart.push_back(std::abs((a[torch] / b[torch]) - 1.));
        }
      }
      farthest = At(apart, 1.);
      Report(same && farthest <= 0.02, std::format("N the old torches beside 1000 newcomers, {}: the old nodes {}; with their powers on the new sum's scale (halves, rounded up) a chance changes by {:.3f} % in the middle, {:.2f} % at most", real ? "Real" : "Game's Look", same ? "the same bytes" : "OTHER BYTES", At(apart, .5) * 100., farthest * 100.));
    }
    if (kept.empty()) continue;

    // N4: the take, its own newcomers; and a tree 7 frames late against one that is 1 frame late.
    std::vector<Lights> take;
    for (int turn = 0; turn < 8; ++turn) take.push_back(WithLook(Kept(kept, std::format("take_{}", turn)), real));
    for (const uint32_t late : {1u, 2u}) {
      cells = {};
      for (size_t start = 0; start + late < take.size(); ++start) {
        Play play(card, late);
        bool usable = false;
        for (size_t turn = 0; turn <= late; ++turn) usable = play.Next(take[start + turn]);
        if (!usable) gpu::Fail("no tree for the take");
        // The newcomers last, so that a number says who is one; the table's numbers follow.
        const std::span<const std::array<uint32_t, 2>> table = play.upkeep.Table();
        const uint32_t newcomers = play.upkeep.Newcomers();
        if (newcomers == 0) continue;
        std::vector<uint32_t> number_now(take[start + late].size());
        for (const auto& [number, _] : table.last(newcomers)) number_now[number] = 1;
        Lights lights;
        for (const uint32_t of_new : {0u, 1u}) {
          for (size_t number = 0; number < number_now.size(); ++number) {
            if ((number_now[number] & 1u) != of_new || (number_now[number] >> 1) != 0) continue;
            lights.push_back(take[start + late][number]);
            number_now[number] = (static_cast<uint32_t>(lights.size()) << 1) | of_new;
          }
        }
        Table sorted(table.begin(), table.end());
        for (std::array<uint32_t, 2>& torch : sorted) {
          if (torch[0] != NO_MATCHING_LIGHT) torch[0] = (number_now[torch[0]] >> 1) - 1;
        }
        const std::array<float, 3> eye = {lights.back().place[0], lights.back().place[1] + 10.f, lights.back().place[2]};
        Measure(card, {.tree = &play.upkeep.Tree(), .table = sorted, .plan_number = play.upkeep.PlanNumber()}, FromEye(lights, eye), lights.size() - newcomers, 30, &random, &cells);
      }
      report(std::format("N4 the take, {} late", late), cells);
    }
    const std::array<float, 3> eye = {take[7][0].place[0], take[7][0].place[1] + 10.f, take[7][0].place[2]};
    const Lights places = FromEye(take[7], eye);
    const std::vector<Vector> surfaces = SurfacesBeside(places, Counting(places.size()), 0, 200, &random);
    std::array<std::array<std::vector<double>, 2>, 2> noises;  // by lateness, by weight
    for (const size_t late : {0, 1}) {
      Play play(card, (late == 0) ? 1 : 7);
      bool usable = false;
      for (const Lights& lights : take) usable = play.Next(lights);
      if (!usable) gpu::Fail("no late tree");
      const std::vector<LightTreeNode> nodes = play.Refit(places);
      std::vector<uint8_t> is_new(places.size());
      if (play.upkeep.Newcomers() != 0) {
        for (const auto& [number, _] : play.upkeep.Table().last(play.upkeep.Newcomers())) is_new[number] = 1;
      }
      for (const size_t falcor : {0, 1}) {
        for (const Vector& surface : surfaces) {
          const std::vector<double> old_chances = Chances(nodes, 0, places.size(), surface, {0., 1., 0.}, falcor != 0);
          const std::vector<double> new_chances = Chances(nodes, LIGHT_TREE_NEW_ROOT, places.size(), surface, {0., 1., 0.}, falcor != 0);
          std::vector<double> light;
          for (const RtLight& torch : places) light.push_back(LightAt(torch, surface, {0., 1., 0.}));
          noises[late][falcor].push_back(Noise(light, old_chances, new_chances, is_new));
        }
      }
    }
    for (const size_t falcor : {0, 1}) {
      const auto mean = [](const std::vector<double>& values) { return std::accumulate(values.begin(), values.end(), 0.) / static_cast<double>(values.size()); };
      const double one = mean(noises[0][falcor]);
      const double seven = mean(noises[1][falcor]);
      Report(surfaces.size() == 200 && seven <= one * 1.03, std::format("N a tree 7 frames late, {}, {}: noise {:.4f} against {:.4f} at 1 frame", real ? "Real" : "Game's Look", falcor != 0 ? "Falcor's weight" : "the paper's weight", seven, one));
    }
  }
  Report(one_root_red[0] != 0 && one_root_red[1] != 0, std::format("N fault one_root, Game's Look: {} cells red with the paper's weight, {} with Falcor's", one_root_red[0], one_root_red[1]));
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
  Walker(gpu::Device* gpu, Card* card, std::string repository, std::string scratch) : gpu_(gpu), card_(card), repository_(std::move(repository)), scratch_(std::move(scratch)) {
    truth_ = gpu_->Buffer(POINTS * sizeof(float));
    sums_ = gpu_->Buffer(POINTS * THREADS * sizeof(float));
    picks_ = gpu_->Buffer(POINTS * THREADS * sizeof(Pick));
    all_ = gpu_->Compile(repository_ + "\\test\\tw_rt_light_tree\\walk.hlsl", "AllTorches", {});
  }

  // `fault`: a line of rt_light_tree.hlsli in another form, or (`from` empty) a fault named in walk.hlsl, or the tree counted from the
  // map's origin, the surfaces from the eye. `by_mean`: the walks' mean light must catch it, else the picks' chances.
  void Run(bool falcor, bool real, bool fog, const Fault& fault = {}, bool by_mean = true) {
    // 9576 torches when the tree was cut, 600 that came since; a tenth is dark now.
    Lights lights = Town(9576, real, 7);
    LightTree tree(LightTreeTorches(lights), RADIUS);
    const Lights came = Town(600, real, 29);
    lights.insert(lights.end(), came.begin(), came.end());
    for (size_t index = 3; index < lights.size(); index += 10) std::ranges::fill(lights[index].colour, 0.f);
    const std::vector<LightTreeTorch> torches_now = LightTreeTorches(lights);
    tree.SetNewcomers(std::span(torches_now).subspan(tree.Torches()));
    const Lights placed = FromEye(lights, EYE);
    std::mt19937 random(23);
    const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.f; };
    const auto direction = [&] {
      const float up = (2.f * unit()) - 1.f;
      const float around = 6.2831853f * unit();
      const float side = std::sqrt(1.f - (up * up));
      return std::array<float, 3>{side * std::cos(around), up, side * std::sin(around)};
    };
    // Each point 0.3 to 60 m from a torch, every second one turned away from the nearest; the first at the eye's own place, where a
    // node without power has its box of zeros.
    std::vector<Point> points(POINTS);
    for (uint32_t index = 0; index < POINTS; ++index) {
      const RtLight& torch = placed[random() % placed.size()];
      const std::array<float, 3> away = direction();
      const float distance = 0.3f * std::pow(200.f, unit());
      Point& point = points[index];
      point = {.random = unit(), .normal = direction()};
      for (size_t axis = 0; axis < 3; ++axis) point.place[axis] = (index == 0) ? 0.f : (torch.place[axis] + (away[axis] * distance));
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
    const std::vector<LightTreeNode> nodes = card_->Refit(tree, TableOf(tree, lights, Counting(lights.size())), (fault.name == "tree_not_from_the_eye") ? lights : placed);

    std::vector<std::string> flags;
    if (falcor) flags = {"-D", "LIGHT_TREE_FALCOR=true"};
    if (fault.name == "one_count") flags.insert(flags.end(), {"-D", "ONE_COUNT"});
    if (!fault.from.empty()) {
      flags.insert(flags.end(), {"-D", "TREE_FILE=\"" + WriteFaulty(repository_ + "\\src\\games\\twattila\\dlaa_helper\\rt_light_tree.hlsli", scratch_, fault) + "\""});
    }
    gpu::Pass walks = gpu_->Compile(repository_ + "\\test\\tw_rt_light_tree\\walk.hlsl", "Walks", flags);
    const auto count = static_cast<UINT>(placed.size());
    const auto torches = gpu_->Upload(placed.data(), placed.size() * sizeof(RtLight));
    const auto surfaces = gpu_->Upload(points.data(), points.size() * sizeof(Point));
    const gpu::Views views = {
        {"torches", {.resource = torches.Get(), .elements = count, .stride = sizeof(RtLight)}},
        {"points", {.resource = surfaces.Get(), .elements = POINTS, .stride = sizeof(Point)}},
        {"light_tree", {.resource = card_->Nodes(), .elements = LIGHT_TREE_NODES, .stride = sizeof(LightTreeNode)}},
        {"truths", {.resource = truth_.Get(), .elements = POINTS, .stride = sizeof(float)}},
        {"sums", {.resource = sums_.Get(), .elements = POINTS * THREADS, .stride = sizeof(float)}},
        {"picks", {.resource = picks_.Get(), .elements = POINTS * THREADS, .stride = sizeof(Pick)}},
    };
    gpu_->Bind(&all_, views);
    gpu_->Set(&all_, "Constants", "torch_count", count);
    gpu_->Dispatch(&all_, POINTS / THREADS, 1, 1);
    gpu_->Bind(&walks, views);
    for (uint32_t part = 0; part < 16; ++part) {
      gpu_->Set(&walks, "Constants", "first_point", part * (POINTS / 16));
      gpu_->Dispatch(&walks, POINTS / 16, 1, 1);
    }
    gpu_->Execute();
    const std::vector<float> truth = gpu_->Read<float>(truth_.Get(), POINTS);
    const std::vector<float> sums = gpu_->Read<float>(sums_.Get(), POINTS * THREADS);
    const std::vector<Pick> picks = gpu_->Read<Pick>(picks_.Get(), POINTS * THREADS);

    // B: the walks' mean light over all points against the torches' sum.
    const double mean = std::accumulate(sums.begin(), sums.end(), 0.) / WALKS / std::accumulate(truth.begin(), truth.end(), 0.);
    const bool mean_right = mean >= 0.998 && mean <= 1.002;  // false for a NaN

    // C: the picks' chances along their ways.
    std::vector<uint32_t> parents(LIGHT_TREE_NODES);
    std::vector<uint32_t> leaves(lights.size(), UINT32_MAX);
    for (const uint32_t node : tree.Order()) {
      if (!(NodePower(nodes[node]) > 0.)) continue;
      if ((nodes[node].link & LIGHT_TREE_LEAF) != 0) {
        leaves[nodes[node].link - LIGHT_TREE_LEAF] = node;
      } else {
        parents[nodes[node].link] = node;
        parents[nodes[node].link + 1] = node;
      }
    }
    size_t taken = 0;
    size_t none = 0;
    size_t close = 0;
    size_t rounded = 0;  // further off, within the rounding
    size_t wrong = 0;
    size_t steps = 0;
    size_t longest = 0;
    bool in_list = true;
    double farthest = 0.;
    for (size_t index = 0; index < picks.size(); index += 7) {
      const Pick& pick = picks[index];
      const uint32_t root = (index % THREADS >= THREADS - NEW_THREADS) ? LIGHT_TREE_NEW_ROOT : 0u;
      if (pick.torch >= lights.size() || leaves[pick.torch] == UINT32_MAX) {
        in_list = in_list && pick.torch == UINT32_MAX && pick.chance == 0.f;
        ++none;
        continue;
      }
      const Point& point = points[index / THREADS];
      const Vector surface = {point.place[0], point.place[1], point.place[2]};
      const Vector normal = {point.normal[0], point.normal[1], point.normal[2]};
      double chance = 1.;
      std::array<double, 2> range = {1., 1.};
      size_t way = 0;
      uint32_t node = leaves[pick.torch];
      for (; node != 0 && node != LIGHT_TREE_NEW_ROOT; node = parents[node], ++way) {
        const uint32_t pair = nodes[parents[node]].link;
        const double left = LeftChance(nodes[pair], nodes[pair + 1], surface, normal, falcor);
        chance *= (node == pair) ? left : 1. - left;
        const std::array<double, 2> lefts = ChanceRange(nodes[pair], nodes[pair + 1], surface, normal, falcor);
        range[0] *= (node == pair) ? lefts[0] : 1. - lefts[1];
        range[1] *= (node == pair) ? lefts[1] : 1. - lefts[0];
      }
      in_list = in_list && node == root;
      const double off = std::abs((pick.chance / chance) - 1.);
      if (off <= 1e-3) {
        ++close;
      } else if (pick.chance >= range[0] * (1. - 1e-3) && pick.chance <= range[1] * (1. + 1e-3)) {
        ++rounded;
        farthest = std::max(farthest, off);
      } else {
        ++wrong;
      }
      steps += way;
      longest = std::max(longest, way);
      ++taken;
    }
    const double close_share = static_cast<double>(close) / static_cast<double>(std::max<size_t>(taken, 1));
    const bool chances_right = in_list && taken != 0 && close == taken;

    const std::string name = std::format("{}, {}, {}", falcor ? "Falcor's weight" : "the paper's weight", real ? "Real" : "Game's Look", fog ? "fog" : "surfaces");
    if (fault.name.empty()) {
      Report(mean_right, std::format("B {}: the walks' light is {:.5f} of all torches'", name, mean));
      Report(chances_right, std::format("C {}: of {} chances {:.3f} % within 0.1 %, {} further off within the rounding of 32-bit numbers (the farthest {:.2f} %), {} wrong; a walk {:.1f} steps, the longest {}; {:.2f} % end without a torch", name, taken,
                                        close_share * 100., rounded, farthest * 100., wrong, static_cast<double>(steps) / static_cast<double>(std::max<size_t>(taken, 1)), longest, 100. * static_cast<double>(none) / static_cast<double>(none + taken)));
    } else {
      Report(by_mean ? !mean_right : !chances_right, std::format("{} fault {} ({}): the walks' light {:.5f}, {:.3f} % of the chances within 0.1 %", by_mean ? "B" : "C", fault.name, name, mean, close_share * 100.));
    }
  }

 private:
  gpu::Device* gpu_;
  Card* card_;
  std::string repository_;
  std::string scratch_;
  gpu::Pass all_;
  gpu::ComPtr<ID3D12Resource> truth_;
  gpu::ComPtr<ID3D12Resource> sums_;
  gpu::ComPtr<ID3D12Resource> picks_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: rt_light_tree.exe <repository> <dxc folder> <scratch folder> [lists folder or -] [faulty]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string kept = (argc > 4 && std::string_view(argv[4]) != "-") ? argv[4] : "";
  gpu::Device gpu(argv[2]);
  Card card(&gpu, repository, argv[3]);
  if (argc > 5) {
    for (const auto& [name, lists] : MovingLists("")) {
      const Wrongs wrongs = Follow(&card, lists, 3).wrongs;
      Report(wrongs.empty(), std::format("A {}: {}", name, Said(wrongs)));
    }
    OtherListForOneFrame(&card);
    return (failures == 0) ? 0 : 1;
  }
  const std::string falloff = Text(repository + "\\src\\games\\twattila\\torch_falloff.hlsli");
  const std::string builder = Text(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_light_tree.hpp");
  const std::string refit = Text(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_light_tree_refit.hlsl");
  const auto holds = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };
  Report(holds(falloff, "TORCH_FIT_SMOOTH = 0.0131040977f;") && holds(falloff, "TORCH_FIT_LINEAR = 0.0256234743f;") && holds(builder, "0.0256234743 / 0.0131040977"),
         "A the two fall-offs' fits are torch_falloff.hlsli's");
  Report(holds(refit, std::format("PLAN_ORDER = {}u;", LIGHT_TREE_NODES)) && holds(refit, std::format("PLAN_TORCHES = {}u;", LIGHT_TREE_NODES * 2)), "A the plan's places are the same on both sides");
  Trees(&card, kept);

  Walker walker(&gpu, &card, repository, argv[3]);
  for (const bool falcor : {false, true}) {
    for (const bool real : {true, false}) {
      for (const bool fog : {false, true}) walker.Run(falcor, real, fog);
    }
  }
  walker.Run(false, true, false, {.name = "last_step_left_out", .from = "    walked *= step_chance;\n", .to = "    if ((link & LIGHT_TREE_LEAF) == 0u) walked *= step_chance;\n"});
  walker.Run(false, true, false, {.name = "tree_not_from_the_eye"});
  walker.Run(false, true, false, {.name = "one_count"});
  const std::string both = "chance = 0.5f * (nearest_share + LightTreeShare(left_farthest, right_farthest, left_light, right_light));";
  walker.Run(false, true, false, {.name = "near_alone", .from = both, .to = "chance = nearest_share;"}, false);
  walker.Run(true, true, false, {.name = "half_side", .from = "max(distance_squared, longest * longest)", .to = "max(distance_squared, longest * longest * 4.f)"}, false);
  walker.Run(true, true, false, {.name = "dark_nan", .from = "    left_light = (left_light > 0.f) ? (left_light * LightTreeFalcorWeight(surface, normal, left, game_falloff)) : 0.f;\n    right_light = (right_light > 0.f) ? (right_light * LightTreeFalcorWeight(surface, normal, right, game_falloff)) : 0.f;\n",
                                 .to = "    left_light *= LightTreeFalcorWeight(surface, normal, left, game_falloff);\n    right_light *= LightTreeFalcorWeight(surface, normal, right, game_falloff);\n"});

  Newcomers(&card, kept);
  std::printf("%s\n", (failures == 0) ? "ALL OK" : std::format("FAILED: {}", failures).c_str());
  return (failures == 0) ? 0 : 1;
}
