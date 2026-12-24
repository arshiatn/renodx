// The bars of template_order.py: the helper's lines that give cluster sets their templates (rt_d3d12.hpp Record), over made draws and a small pool.
// Exit 0: all hold, 1: not.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#define RENODX_RECORDER  // the counts of the second ones refused
#include "src/games/twattila/dlaa_bridge.h"

using namespace twattila;

namespace {

// Of the helper's set what the lines read.
struct ClusterSet {
  uint32_t clusters = 0;
  uint32_t template_first = UINT32_MAX;
  bool template_masked = false;
  uint32_t twin_first = UINT32_MAX;
  bool micromaps = false;
};

// Templates built, or asked for their sizes.
struct Templates {
  uint64_t set = 0;
  uint32_t first = 0;
  uint32_t count = 0;

  bool operator==(const Templates&) const = default;
};

struct Helper {
#include "ranges.inc"
#include "pending.inc"

  static constexpr uint32_t TEMPLATE_BUILDS = 200;

  std::unordered_map<uint64_t, ClusterSet> sets_;
  Ranges free_templates_;
  std::vector<PendingSetFree> pending_set_frees_;
  uint64_t own_value_ = 0;
  bool atlas_ = true;
  bool templates_off = false;
  uint64_t twins_refused_ = 0;
  // The last request's.
  std::vector<Templates> built;
  std::vector<std::pair<bool, bool>> built_kinds;  // asked, with micromaps
  std::vector<Templates> size_requests;
  uint32_t template_builds = 0;

#include "give.inc"

  static bool Severed(uint32_t flags) { return (flags & dlaa_bridge::RT_SEVERED) != 0; }

  static Templates NewTemplates(uint64_t key, ClusterSet* set, bool twin) {
    return {.set = key, .first = twin ? set->twin_first : set->template_first, .count = set->clusters};
  }

  void Record(const std::vector<dlaa_bridge::RtCompactDraw>& draws) {
    const struct {
      const std::vector<dlaa_bridge::RtCompactDraw>& rt_compact;
    } shared = {draws};
    const auto compact_count = static_cast<uint32_t>(draws.size());
    const uint32_t version = 31;
    std::vector<ClusterSet*> new_templated_sets;
    std::vector<ClusterSet*> twinned_sets;
    built.clear();
    built_kinds.clear();
    size_requests.clear();
    template_builds = 0;
    const auto used_sets = [&] {
      std::unordered_set<uint64_t> used;
      for (const dlaa_bridge::RtCompactDraw& draw : draws) used.insert(draw.set);
      return used;
    };
    const auto add_templates = [&](uint64_t key, const ClusterSet& set, uint32_t first, bool asked, bool micromaps) {
      built.push_back({.set = key, .first = first, .count = set.clusters});
      built_kinds.emplace_back(asked, micromaps);
      template_builds += set.clusters;
    };
#include "draws.inc"
#include "loops.inc"
    ++own_value_;
  }

  // The card is past every request so far.
  void Pass() {
    for (const PendingSetFree& pending : pending_set_frees_) free_templates_.Give(pending.template_first, pending.templates);
    pending_set_frees_.clear();
  }

  [[nodiscard]] bool Own(uint64_t set) const { return sets_.at(set).template_first != UINT32_MAX; }
  [[nodiscard]] bool Twin(uint64_t set) const { return sets_.at(set).twin_first != UINT32_MAX; }
};

constexpr uint32_t MAN = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED;
constexpr uint32_t HAIR = MAN | dlaa_bridge::RT_FOLIAGE;
constexpr uint32_t HORSE = dlaa_bridge::RT_UNIT;
constexpr uint32_t GRASS = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS;

int failures = 0;

void Expect(bool holds, const char* what) {
  std::printf("  %s %s\n", holds ? "ok  " : "FAIL", what);
  failures += holds ? 0 : 1;
}

Helper Made(uint32_t pool, std::initializer_list<std::pair<uint64_t, uint32_t>> sets) {
  Helper helper;
  helper.free_templates_.Give(0, pool);
  for (const auto& [key, clusters] : sets) helper.sets_[key].clusters = clusters;
  return helper;
}

dlaa_bridge::RtCompactDraw Draw(uint64_t set, uint32_t flags) { return {.set = set, .instances = 2, .flags = flags}; }

}  // namespace

int main() {
  {
    Helper helper = Made(100, {{1, 30}, {2, 30}, {3, 40}});
    helper.Record({Draw(1, MAN), Draw(2, MAN), Draw(3, HORSE)});
    Expect(helper.Own(1) && helper.Own(2) && helper.Own(3), "1. room for the sets' own alone: each set has its own");
    Expect(!helper.Twin(1) && !helper.Twin(2) && helper.free_templates_.free.empty() && helper.twins_refused_ == 2, "1. and no second ones: both refused, and counted");
  }
  {
    Helper helper = Made(100, {{1, 40}, {2, 30}, {3, 30}});
    helper.Record({Draw(1, GRASS), Draw(2, MAN), Draw(3, HORSE)});
    Expect(helper.Own(1) && helper.Own(2) && helper.Own(3) && !helper.Twin(2), "2. the grass, last of the own, comes before a man's second ones");
  }
  {
    Helper helper = Made(130, {{1, 30}, {2, 30}, {3, 40}});
    helper.Record({Draw(1, GRASS), Draw(2, MAN), Draw(3, HORSE)});
    const std::vector<Templates> expected = {{2, 0, 30}, {3, 30, 40}, {1, 70, 30}, {2, 100, 30}};
    Expect(helper.built == expected, "3. with room: the men's, the horses', the grass's, then the men's second ones");
    Expect(helper.size_requests == expected, "3. the sizes asked in the order built");
    Expect(helper.built_kinds == std::vector<std::pair<bool, bool>>{{false, false}, {false, false}, {true, false}, {true, false}}, "3. only the grass's and the second ones ask");
  }
  {
    Helper helper = Made(1000, {{1, 120}, {2, 120}});
    bool within = true;
    std::vector<uint32_t> held;
    for (int request = 0; request < 4; ++request) {
      helper.Record({Draw(1, MAN), Draw(2, MAN)});
      within = within && helper.template_builds <= Helper::TEMPLATE_BUILDS;
      held.push_back((helper.Own(1) ? 1u : 0u) | (helper.Own(2) ? 2u : 0u) | (helper.Twin(1) ? 4u : 0u) | (helper.Twin(2) ? 8u : 0u));
    }
    Expect(within, "4. a request builds no more than its list holds, second ones counted");
    Expect(held == std::vector<uint32_t>{1, 3, 7, 15}, "4. a list full: own, own, second, second, a request each");
  }
  {
    Helper helper = Made(1000, {{1, 10}, {2, 10}, {3, 10}});
    helper.sets_[3].micromaps = true;
    helper.Record({Draw(1, HORSE), Draw(1, MAN), Draw(1, MAN), Draw(2, HAIR), Draw(3, HAIR)});
    Expect(helper.Twin(1) && helper.built.size() == 5, "5. one second set of templates for three draws of a form");
    Expect(helper.Own(2) && !helper.Twin(2), "5. an alpha-tested form without micromaps asks already: none");
    Expect(helper.Twin(3) && helper.built_kinds[2] == std::pair{true, true} && helper.built_kinds.back() == std::pair{true, false}, "5. one with micromaps: a second one without them");
    helper.Record({Draw(1, MAN), Draw(2, HAIR), Draw(3, HAIR)});
    Expect(helper.built.empty(), "5. nothing more in the next request");
  }
  {
    Helper helper = Made(100, {{1, 30}, {2, 60}});
    helper.Record({Draw(1, MAN)});
    Expect(helper.Own(1) && helper.Twin(1), "6. a form with both");
    helper.Record({Draw(2, MAN)});
    Expect(!helper.Own(2) && !helper.Twin(2) && !helper.Own(1) && !helper.Twin(1) && helper.pending_set_frees_.size() == 2, "6. no room: the undrawn form gives both back, no second one alone");
    helper.Pass();
    helper.Record({Draw(2, MAN)});
    Expect(helper.Own(2) && !helper.Twin(2) && helper.twins_refused_ == 1, "6. a request later its own is there, the second one has no room");
  }
  {
    Helper helper = Made(1000, {{1, 10}});
    helper.templates_off = true;
    helper.Record({Draw(1, MAN)});
    Expect(helper.built.empty() && !helper.Own(1) && !helper.Twin(1), "7. templates off: none");
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
