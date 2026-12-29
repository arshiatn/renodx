// The bars of template_order.py: the helper's lines that give cluster sets their templates (rt_d3d12.hpp Record), over made draws and a small pool.
// Exit 0: all hold, 1: not.
#include <Windows.h>

#include <d3d12.h>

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
#include "src/games/twattila/dlaa_helper/rt_cluster_places.hpp"
#include "src/games/twattila/dlaa_helper/rt_full_card.hpp"

using namespace twattila;
using namespace twattila::dlaa_helper;

namespace {

// Of the helper's set what the lines read.
struct ClusterSet {
  uint32_t clusters = 0;
  uint32_t template_first = UINT32_MAX;
  D3D12_RAYTRACING_GEOMETRY_FLAGS template_flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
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
#include "words.inc"
#include "record_flags.inc"
#include "pending.inc"

  static constexpr uint32_t TEMPLATE_BUILDS = 200;

  std::unordered_map<uint64_t, ClusterSet> sets_;
  Ranges free_templates_;
  std::vector<PendingSetFree> pending_set_frees_;
  uint64_t scene_ = 0;
  uint64_t own_value_ = 0;
  bool templates_off = false;
  uint64_t twins_refused_ = 0;
  // A card with room for all, behind the opening, until a case says otherwise.
  uint32_t full_card_requests_ = 0;
  StoodIn stood_in_;
  bool room_opening = false;
  // The last request's.
  std::vector<Templates> built;
  std::vector<std::pair<D3D12_RAYTRACING_GEOMETRY_FLAGS, bool>> built_kinds;  // their geometry flags, with micromaps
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
    const auto add_templates = [&](uint64_t key, const ClusterSet& set, uint32_t first, D3D12_RAYTRACING_GEOMETRY_FLAGS flags, bool micromaps) {
      built.push_back({.set = key, .first = first, .count = set.clusters});
      built_kinds.emplace_back(flags, micromaps);
      template_builds += set.clusters;
    };
    // The helper's, on a card with room for its tiles.
    const auto take_templates = [&](uint32_t clusters, uint32_t* first) { return free_templates_.Take(clusters, first); };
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

// The templates' sizes: the helper's own lines over the driver's answers written here.
struct Sizes {
  struct ClusterSet {
    uint32_t clusters = 0;
    uint32_t template_first = UINT32_MAX;
    uint32_t twin_first = UINT32_MAX;
    bool twin_fits = false;
    ClusterPlaces places;
    uint64_t template_request = 0;
    uint64_t twin_request = 0;
    uint32_t answers_owed = 0;
    std::vector<uint32_t> asked_sizes;
  };
  struct Slot {
    uint32_t* template_sizes_data = nullptr;
    std::vector<SizeRequest> sizes_asked;
  };

  std::unordered_map<uint64_t, ClusterSet> sets_ = {{1, {.clusters = 2}}};
  std::vector<uint64_t> places_changed_;
  uint64_t own_value_ = 0;
  uint32_t cluster_most_blocks_ = 10;
  uint32_t cluster_refusals_said_ = 0;
  std::string slow_report_;

#include "new.inc"
#include "take.inc"

  // What the draw's row gives the card as the second one.
  [[nodiscard]] uint32_t Picked() const {
    const ClusterSet& set = sets_.at(1);
    const bool templated_run = true;
    return
#include "picked.inc"
        ;
  }
  SizeRequest Make(bool twin) {
    ClusterSet& set = sets_.at(1);
    (twin ? set.twin_first : set.template_first) = (twin ? 7u : 3u);
    return NewTemplates(1, &set, twin);
  }
  // A request later its answers are back.
  void Answer(std::vector<SizeRequest> requests, std::vector<uint32_t> sizes) {
    ++own_value_;
    places_changed_.clear();
    Slot slot = {.template_sizes_data = sizes.data(), .sizes_asked = std::move(requests)};
    TakeTemplateSizes(&slot);
  }
  [[nodiscard]] bool Holds(uint32_t blocks, bool asked, bool settled, uint32_t picked) const {
    const ClusterPlaces& places = sets_.at(1).places;
    return places.blocks == blocks && places.asked == asked && places.settled == settled && Picked() == picked;
  }
};

constexpr uint32_t MAN = dlaa_bridge::RT_UNIT | dlaa_bridge::RT_SEVERED;
constexpr uint32_t HAIR = MAN | dlaa_bridge::RT_FOLIAGE;
constexpr uint32_t HORSE = dlaa_bridge::RT_UNIT;
constexpr uint32_t GRASS = dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_GRASS;
constexpr uint32_t CAPE = MAN | dlaa_bridge::RT_THIN;
// A template's geometry flags.
constexpr auto SOLID = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
constexpr auto ASKS = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
constexpr auto ASKS_ONCE = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;
using Kinds = std::vector<std::pair<D3D12_RAYTRACING_GEOMETRY_FLAGS, bool>>;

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
    Expect(helper.built_kinds == Kinds{{SOLID, false}, {SOLID, false}, {ASKS, false}, {ASKS, false}}, "3. only the grass's and the second ones ask");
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
    Expect(helper.Twin(3) && helper.built_kinds[2] == std::pair{ASKS, true} && helper.built_kinds.back() == std::pair{ASKS, false}, "5. one with micromaps: a second one without them");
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
  {
    // Cloth's light is multiplied at each hit, so its templates hand a triangle over once; no cloth has micromaps (3 is made for the second one's flags).
    Helper helper = Made(1000, {{1, 10}, {2, 10}, {3, 10}});
    helper.sets_[3].micromaps = true;
    helper.Record({Draw(1, dlaa_bridge::RT_THIN), Draw(2, CAPE), Draw(3, CAPE | dlaa_bridge::RT_FOLIAGE)});
    Expect(helper.built_kinds == Kinds{{ASKS_ONCE, false}, {ASKS_ONCE, false}, {ASKS_ONCE, true}, {ASKS_ONCE, false}}, "11. cloth, a man's cape and one with a mask: each hit once");
    Expect(!helper.Twin(2) && helper.Twin(3), "11. a cape asks already: no second one");
  }
  {
    Sizes helper;
    const SizeRequest own = helper.Make(false);
    Expect(helper.Holds(20, false, false, UINT32_MAX), "8. a new set counts at the driver's most");
    helper.Answer({own}, {128, 256});
    Expect(helper.Holds(3, true, true, UINT32_MAX) && helper.places_changed_.size() == 1, "8. its sizes are back: its places are theirs");
    helper.places_changed_.clear();
    const SizeRequest twin = helper.Make(true);
    Expect(helper.Holds(3, true, true, UINT32_MAX) && helper.places_changed_.empty(), "8. a second one asked: the places stay, no draw takes it");
    helper.Answer({twin}, {384, 128});
    Expect(helper.Holds(5, true, true, 7) && helper.places_changed_.size() == 1, "8. its answer is back: the larger of both, and the draws take it");
  }
  {
    Sizes helper;
    const SizeRequest own = helper.Make(false);
    const SizeRequest twin = helper.Make(true);
    Expect(helper.Holds(20, false, false, 7), "9. both in one request: at the most either fits");
    helper.Answer({own}, {128, 256});
    Expect(helper.Holds(20, false, false, 7), "9. one answer alone changes nothing");
    helper.Answer({twin}, {384, 128});
    Expect(helper.Holds(5, true, true, 7), "9. both are back: the larger of both");
  }
  {
    Sizes helper;
    helper.Answer({helper.Make(false)}, {0, 256});
    Expect(helper.Holds(20, false, true, UINT32_MAX), "10. an answer that can't be right: at the most for good");
    helper.Answer({helper.Make(true)}, {384, 128});
    Expect(helper.Holds(20, false, true, 7), "10. a second one fits there, its answer changes nothing");
  }
  {
    Helper helper = Made(100, {{1, 30}, {2, 30}});
    helper.full_card_requests_ = 32;
    helper.stood_in_.sets[1] = 2;
    helper.Record({Draw(1, HORSE), Draw(2, HORSE)});
    Expect(!helper.Own(1) && helper.Own(2), "11. a full card: one that stands from triangles stays so, a new one gets its templates");
    helper.full_card_requests_ = 0;
    helper.Record({Draw(1, HORSE), Draw(2, HORSE)});
    Expect(helper.Own(1), "11. with room again it gets them too");
  }
  {
    Helper helper = Made(100, {{1, 30}});
    helper.full_card_requests_ = 32;
    helper.stood_in_.sets[1] = 2;
    helper.room_opening = true;
    helper.Record({Draw(1, HORSE)});
    Expect(helper.Own(1), "12. in the opening it gets them on a full card");
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
