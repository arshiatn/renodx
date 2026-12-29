// NVIDIA room: none. Looked at: RTXDI's and RTXPT's rooms (Cornell, Bistro, Kitchen) and Khronos' glTF samples: they are about light; none has a card
// without memory. This is about our own wiring: which draws a full card keeps, and how many heaps are made. No graphics card is needed.
//
// dlaa_helper/rt_full_card.hpp and RequestCorners::LeaveOut, against a card worked out here a second time and by itself (Card). Every rule has a
// planted fault in run.ps1 that must turn it red; the calls in rt_d3d12.hpp stand in lines.py.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_full_card.hpp"
#include "src/games/twattila/dlaa_helper/rt_micromap_budget.hpp"
#include "src/games/twattila/dlaa_helper/rt_request_corners.hpp"

namespace {

using namespace twattila::dlaa_helper;
namespace bridge = twattila::dlaa_bridge;

int failures = 0;
void Check(bool holds, const std::string& what) {
  std::printf("%s %s\n", holds ? "ok  " : "FAIL", what.c_str());
  failures += holds ? 0 : 1;
}

constexpr uint64_t MB = uint64_t{1} << 20;
constexpr uint64_t HEAP = 64 * MB;

// How many heaps a card with `free` bytes gives, asked one by one.
uint32_t HeapsMade(HeapCount* count, const HeapAllowance& allowed, uint32_t asked) {
  uint32_t made = 0;
  for (; made < asked && count->Begin(HEAP, allowed); ++made) count->End(HEAP, true);
  return made;
}

void TestAllowance() {
  const auto fresh = [](uint64_t free, bool needed) {
    HeapCount count;
    const HeapsAllowed allowed = HeapsAllowedFor(count.Made(), free * MB);
    return HeapsMade(&count, needed ? allowed.needed : allowed.spare, 100);
  };
  Check(fresh(1000, true) == 7, "1,000 MB free: seven heaps for what the scene needs, 552 MB stay");
  Check(fresh(1000, false) == 1, "1,000 MB free: one heap to spare, 936 MB stay");
  Check(fresh(800, true) == 4 && fresh(800, false) == 0, "800 MB free: four needed ones, none to spare");
  Check(fresh(512, true) == 0 && fresh(100, true) == 0 && fresh(0, false) == 0, "at 512 MB free or less: none");
  const HeapsAllowed whole = HeapsAllowedFor(3 * HEAP, UINT64_MAX);
  Check(whole.needed.bytes > UINT64_MAX / 2 && whole.spare.bytes > UINT64_MAX / 2, "a card that tells no number sets no end");

  // Request after request while nothing is picked up: a heap being made or just made counts from its making on.
  {
    HeapCount count;
    uint64_t card = 1000 * MB;
    uint32_t on_and_off = 0;
    bool paused = false;
    for (int request = 0; request < 40; ++request) {
      const HeapsAllowed allowed = HeapsAllowedFor(count.Made(), card);
      const bool made = count.Begin(HEAP, allowed.needed);
      if (made) {
        card -= HEAP;
        count.End(HEAP, true);
      }
      on_and_off += (paused && made) ? 1 : 0;
      paused = !made;
    }
    Check(card == 552 * MB && on_and_off == 0, "40 requests, a heap each: seven come, then none, without going on and off");
  }
  {
    // The step is made behind this request's look at the card: the same allowance, asked twice.
    HeapCount count;
    const HeapsAllowed allowed = HeapsAllowedFor(count.Made(), 616 * MB);
    Check(HeapsMade(&count, allowed.needed, 1) == 1 && HeapsMade(&count, allowed.needed, 1) == 0, "616 MB free: the second heap of a request is told no");
  }
  {
    HeapCount count;
    const HeapAllowance allowed = {.bytes = HEAP, .kept = VIDEO_ROOM_FLOOR};
    const bool first = count.Begin(HEAP, allowed);
    Check(first && !count.Begin(HEAP, allowed) && !count.Fits(HEAP, allowed), "one that is being made on another thread counts");
    count.End(HEAP, false);
    Check(count.Made() == 0 && count.Fits(HEAP, allowed), "one that the card refused does not");
  }
  {
    HeapCount count;
    const HeapAllowance allowed = {.bytes = 100 * HEAP, .kept = VIDEO_ROOM_FLOOR};
    std::vector<std::thread> threads;
    for (int thread = 0; thread < 8; ++thread) threads.emplace_back([&] { HeapsMade(&count, allowed, 50); });
    for (std::thread& thread : threads) thread.join();
    Check(count.Made() == 100 * HEAP, "eight threads that ask for 400 heaps get the 100 that are allowed");
  }
  {
    HeapCount before;
    HeapsMade(&before, HeapAllowance{}, 90);
    const HeapCount after;  // Render Scale changed: a new scene on an empty card
    Check(after.Made() == 0 && after.Fits(HEAP, {.bytes = HEAP}), "a second scene counts its own heaps alone");
  }
}

// The card, by itself: whole tiles of each pool's end and of the clusters' memory.
struct Card {
  static constexpr uint64_t TILE = 65536;
  uint64_t tiles = 0;
  uint64_t clusters = UINT64_MAX;
  uint64_t cluster_bytes = UINT64_MAX;
  uint64_t repair_bytes = 0;
  static uint64_t Tiles(uint64_t bytes) { return (bytes + TILE - 1) / TILE; }
  [[nodiscard]] bool Holds(uint64_t all_clusters, uint64_t built, uint64_t blocks, uint64_t own_end, uint64_t still_triangles) const {
    return all_clusters <= clusters && repair_bytes + (built * 6000) + (blocks * 128) <= cluster_bytes
           && Tiles(own_end * 16) + Tiles(all_clusters * 24) + Tiles(still_triangles * 36) <= tiles;
  }
  [[nodiscard]] bool operator()(const CardSum& sum) const { return Holds(sum.clusters, sum.built, sum.blocks, sum.own_end, sum.still_triangles); }
  // What the draws let in really take, not by CardSum.
  [[nodiscard]] bool HoldsDraws(const std::vector<CardDraw>& draws) const {
    uint64_t all_clusters = 0, built = 0, blocks = 0, own_end = 0, still = 0;
    for (const CardDraw& draw : draws) {
      if (draw.granted == 0) continue;
      all_clusters += draw.clusters * draw.granted;
      built += draw.built ? draw.clusters * draw.granted : 0;
      blocks += draw.blocks * draw.granted;
      own_end = draw.own_corners == 0 ? own_end : std::max(own_end, draw.own_first + draw.own_corners * draw.granted);
      still += draw.still_triangles * draw.granted;
    }
    return Holds(all_clusters, built, blocks, own_end, still);
  }
};

using Stood = std::unordered_map<uint64_t, uint32_t>;
// The scene of a request, by key: captures and sets apart.
StoodIn Scene(const std::vector<CardDraw>& draws) {
  StoodIn stood;
  for (const CardDraw& draw : draws) {
    if (draw.granted != 0) (draw.capture ? stood.captures : stood.sets)[draw.key] += draw.granted;
  }
  return stood;
}
std::map<uint64_t, uint64_t> Asked(const std::vector<CardDraw>& draws, bool captures) {
  std::map<uint64_t, uint64_t> asked;
  for (const CardDraw& draw : draws) {
    if (draw.capture == captures) asked[draw.key] += draw.instances;
  }
  return asked;
}
// Every key keeps the smaller of what it had and what it asks.
bool AllKept(const StoodIn& before, const std::vector<CardDraw>& draws) {
  const StoodIn now = Scene(draws);
  bool kept = true;
  for (const bool captures : {false, true}) {
    const auto& had = captures ? before.captures : before.sets;
    const auto& has = captures ? now.captures : now.sets;
    for (const auto& [key, asks] : Asked(draws, captures)) {
      const auto old = had.find(key);
      const auto found = has.find(key);
      kept = kept && (old == had.end() || (found == has.end() ? 0 : found->second) >= std::min(old->second, asks));
    }
  }
  return kept;
}

CardDraw Soldiers(uint64_t key, uint32_t instances) {
  return {.key = key, .instances = instances, .turn = CardTurn::SOLDIERS, .clusters = 40, .blocks = 400};
}
CardDraw Cape(uint64_t key) { return {.key = key, .turn = CardTurn::SOLDIERS, .capture = true, .built = true, .clusters = 12}; }
CardDraw Ground(uint64_t key) { return {.key = key, .clusters = 200, .blocks = 2000}; }

void TestStill() {
  // A card that holds two thirds of it, the camera stands: the same draws at each request.
  const Card card = {.tiles = 40, .clusters = 20000, .cluster_bytes = 14 * MB};
  std::vector<CardDraw> draws = {Cape(1), Cape(2), Ground(10), Soldiers(20, 200), Soldiers(21, 200), Soldiers(20, 100)};
  StoodIn stood;
  std::vector<uint32_t> first;
  bool same = true;
  bool holds = true;
  for (int request = 0; request < 40; ++request) {
    GrantRoom(stood, Stood{}, CardSum{}, card, &draws);
    std::vector<uint32_t> granted;
    for (const CardDraw& draw : draws) granted.push_back(draw.granted);
    if (request == 0) first = granted;
    same = same && granted == first;
    holds = holds && card.HoldsDraws(draws);
    stood = Scene(draws);
  }
  Check(same && holds, "a still camera: 40 requests with the same draws, all of them held by the card");
  Check(first[0] == 1 && first[1] == 1 && first[2] == 1 && first[3] == 200 && first[4] > 0 && first[4] < 200, "ground and capes whole, of the soldiers a part of a draw");
  std::vector<CardDraw> one_more = draws;
  ++one_more[4].granted;
  Check(!card.HoldsDraws(one_more), "and not one man more would fit");
  // The memory is there again.
  const CardSum all = GrantRoom(stood, Stood{}, CardSum{}, Card{.tiles = 4000}, &draws);
  Check(std::ranges::all_of(draws, [](const CardDraw& draw) { return draw.granted == draw.instances; }) && all.clusters == 224 + (500 * 40), "heaps given again: all of it is back");
}

void TestMoving() {
  // Each kept draw goes up and down by one man, four new draws stand in front of the standing ones, the camera turns to and fro.
  for (const bool pools_full : {false, true}) {
    Card card = {.tiles = 60, .clusters = 40000, .cluster_bytes = 20 * MB};
    if (pools_full) card = {.tiles = 6, .clusters = 40000, .cluster_bytes = 400 * MB};
    StoodIn stood;
    bool kept = true;
    bool holds = true;
    bool full = false;
    uint32_t flicker = 0;
    std::map<uint64_t, uint64_t> two_ago;
    std::map<uint64_t, uint64_t> one_ago;
    for (int request = 0; request < 80; ++request) {
      std::vector<CardDraw> draws = {Cape(1), Cape(2), Cape(3)};
      if (request >= 10) {
        for (uint64_t added = 0; added < 4; ++added) draws.push_back(Soldiers(1000 + (request * 4) + added, 30));
        for (uint64_t added = 0; added < 3 && request % 2 != 0; ++added) draws.push_back(Cape(500 + (request * 4) + added));
      }
      draws.push_back(Ground(10));
      for (uint64_t unit = 0; unit < 6; ++unit) draws.push_back(Soldiers(20 + unit, 60 + ((request + unit) % 2)));
      // The capes come behind in every second request: their order says nothing.
      if (request % 2 != 0) std::ranges::rotate(draws, draws.begin() + 3);
      GrantRoom(stood, Stood{}, CardSum{}, card, &draws);
      kept = kept && AllKept(stood, draws);
      holds = holds && card.HoldsDraws(draws);
      full = full || std::ranges::any_of(draws, [](const CardDraw& draw) { return draw.granted != draw.instances; });
      stood = Scene(draws);
      std::map<uint64_t, uint64_t> now(stood.sets.begin(), stood.sets.end());
      for (uint64_t unit = 20; unit < 26; ++unit) {
        flicker += (now[unit] == 0 && one_ago[unit] != 0) || (now[unit] != 0 && one_ago[unit] == 0 && two_ago[unit] != 0) ? 1 : 0;
      }
      two_ago = std::exchange(one_ago, now);
    }
    const std::string which = pools_full ? "the pools full" : "the clusters' memory full";
    Check(full && holds, which + ": the card is short, and what is let in is held");
    Check(kept, which + ": every key keeps the smaller of what it had and what it asks, whatever comes in front of it");
    Check(flicker == 0, which + ": no key goes out in one request and in at the next");
  }
}

void TestOwnPiece() {
  // Grass in the own piece: its end is what costs, and what lies below it costs nothing.
  const Card card = {.tiles = 20};
  std::vector<CardDraw> draws;
  for (uint64_t block = 0; block < 12; ++block) {
    draws.push_back({.key = 30 + block, .instances = 4, .turn = CardTurn::GRASS, .built = true, .clusters = 2, .own_first = block * 8192, .own_corners = 2048});
  }
  GrantRoom({}, Stood{}, CardSum{}, card, &draws);
  Check(card.HoldsDraws(draws) && draws[0].granted == 4 && draws[11].granted == 0, "grass past the own piece's memory stays out: the pool's mapping never fails");
  std::vector<CardDraw> below = {{.key = 1, .clusters = 1, .own_first = 70000, .own_corners = 5000}};
  for (uint64_t block = 0; block < 60; ++block) below.push_back({.key = 100 + block, .clusters = 1, .own_first = block * 1000, .own_corners = 5000});
  GrantRoom({}, Stood{}, CardSum{}, card, &below);
  Check(std::ranges::all_of(below, [](const CardDraw& draw) { return draw.granted == 1; }), "draws below the highest block come in: they cost nothing");
  // Out of the add-on's own pieces: nothing of the own one.
  std::vector<CardDraw> streamed = {{.key = 1, .instances = 10, .turn = CardTurn::SOLDIERS, .clusters = 4, .blocks = 4, .own_first = (2u << 24)}};
  GrantRoom({}, Stood{}, CardSum{}, Card{.tiles = 2}, &streamed);
  Check(streamed[0].granted == 10, "soldiers in the add-on's pieces take none of it");
}

void TestTurns() {
  const Card card = {.tiles = 100, .clusters = 1000, .cluster_bytes = 1000 * MB};
  std::vector<CardDraw> draws = {
      {.key = 1, .instances = 100, .turn = CardTurn::GRASS, .built = true, .clusters = 4},
      {.key = 2, .instances = 100, .sized = false, .clusters = 4},
      {.key = 3, .instances = 100, .turn = CardTurn::SOLDIERS, .clusters = 4},
      {.key = 4, .instances = 50, .built = true, .clusters = 4},
      {.key = 5, .instances = 50, .clusters = 4},
      {.key = 6, .instances = 1, .still_copy = true, .clusters = 4},
  };
  GrantRoom({}, Stood{}, CardSum{}, card, &draws);
  Check(draws[4].granted == 50 && draws[3].granted == 50 && draws[2].granted == 100 && draws[0].granted == 50 && draws[1].granted == 0,
        "new ones: ground, walls and cloth, then soldiers, then grass, a set without a size last");
  Check(draws[5].granted == 0, "a plant with a still copy stays still while one of the others is left out");
  draws[0].instances = 49;
  draws[1].clusters = 7;  // four clusters are left: too few for it, enough for the plant
  GrantRoom({}, Stood{}, CardSum{}, card, &draws);
  Check(draws[0].granted == 49 && draws[1].granted == 0 && draws[5].granted == 0, "even where the plant alone would fit");
  draws[1].instances = 0;
  draws[0].instances = 40;
  draws.push_back({.key = 7, .instances = 5, .still_copy = true, .clusters = 4});
  draws.push_back({.key = 7, .instances = 4, .still_copy = true, .clusters = 4});
  GrantRoom({}, Stood{{6, 0u}}, CardSum{}, card, &draws);
  Check(draws[6].granted == 5 && draws[7].granted == 4 && draws[5].granted == 1, "with room the plants sway, each mesh whole");
  draws[7].instances = 5;  // 40 clusters are left: ten plants of the mesh that swayed, none of the one that stood still
  GrantRoom({}, Stood{{6, 0u}}, CardSum{}, card, &draws);
  Check(draws[6].granted == 5 && draws[7].granted == 5 && draws[5].granted == 0, "the mesh that stood still comes behind those that swayed");
  draws[7].instances = 6;
  GrantRoom({}, Stood{{6, 0u}}, CardSum{}, card, &draws);
  Check(draws[6].granted == 0 && draws[7].granted == 0 && draws[5].granted == 1, "half a mesh never sways");
  // It stands still in the scene: that is no place among those that stood in it.
  StoodIn stood;
  stood.sets[6] = 1;
  std::vector<CardDraw> short_card = {{.key = 3, .instances = 250, .turn = CardTurn::SOLDIERS, .clusters = 4}, draws[5]};
  GrantRoom(stood, Stood{{6, 0u}}, CardSum{}, card, &short_card);
  Check(short_card[0].granted == 250 && short_card[1].granted == 0, "no soldier stays out for a plant that stood still");
}

void TestMiddle() {
  // The card fills up in the middle of a build: five heaps are asked for, two come. What stood is in, the rest waits, and nothing is mapped that
  // is not there.
  HeapCount count;
  HeapsMade(&count, HeapAllowance{}, 1);
  const HeapsAllowed allowed = HeapsAllowedFor(count.Made(), (512 + 128 + 10) * MB);
  const uint32_t made = HeapsMade(&count, allowed.needed, 5);
  Check(made == 2, "five heaps asked for with room for two: two are made");
  std::vector<CardDraw> draws = {Soldiers(1, 1000)};
  const Card before = {.tiles = 100, .cluster_bytes = HEAP};
  GrantRoom({}, Stood{}, CardSum{}, before, &draws);
  Check(draws[0].granted == 1000, "(all of it stood before)");
  const StoodIn stood = Scene(draws);
  std::vector<CardDraw> next = {Soldiers(2, 5000), Soldiers(1, 1000)};
  const Card now = {.tiles = 100, .cluster_bytes = (1 + made) * HEAP};
  GrantRoom(stood, Stood{}, CardSum{}, now, &next);
  Check(next[1].granted == 1000 && next[0].granted != 0 && next[0].granted < 5000 && now.HoldsDraws(next), "what stood is in, of the new ones as many as the two heaps hold");
  // What is in whatever comes, more than the card has: nothing else comes in, and nothing breaks.
  GrantRoom(stood, Stood{}, CardSum{.own_end = 1u << 24}, now, &next);
  Check(next[0].granted == 0 && next[1].granted == 0, "a card without room for the start lets nothing in");
}

// The card gets smaller under a full scene (the repairs' memory grows, a cape costs more, another program takes some): of those who stood as many
// stay as fit, before anything new.
void TestSmaller() {
  const Card before = {.tiles = 1000, .cluster_bytes = 1000 * 51200};
  std::vector<CardDraw> draws = {Soldiers(1, 1000)};
  GrantRoom({}, Stood{}, CardSum{}, before, &draws);
  Check(draws[0].granted == 1000, "(all 1,000 stood)");
  std::vector<CardDraw> next;
  for (uint64_t wall = 0; wall < 60; ++wall) next.push_back(Ground(100 + wall));
  next.push_back(Soldiers(1, 1000));
  Card now = before;
  now.repair_bytes = 32 * 51200;
  GrantRoom(Scene(draws), Stood{}, CardSum{}, now, &next);
  Check(next.back().granted == 968 && std::all_of(next.begin(), next.end() - 1, [](const CardDraw& draw) { return draw.granted == 0; }),
        "smaller: 32 of 1,000 men go, the others stay before every new wall");

  // Random scenes on cards that lose up to a third of each measure from one request to the next. What an instance costs is its key's own, so who
  // stood can be counted without the draws: one more of a kind that lost some must not fit beside those who stood and are still in.
  std::mt19937 random(200);
  const auto thing = [](uint64_t key, bool capture) {
    CardDraw draw = {.key = key, .turn = static_cast<CardTurn>(key % 3), .capture = capture, .built = capture || key % 2 == 0, .clusters = 1 + ((key * 7) % 50)};
    draw.built_triangles = (draw.built ? draw.clusters * 20 : 0);
    draw.blocks = (draw.built ? 0 : draw.clusters * 10);
    draw.still_triangles = (capture ? (key % 2) * 500 : 0);
    return draw;
  };
  bool holds = true;
  bool first = true;
  bool most = true;
  uint32_t lost = 0;
  for (int round = 0; round < 3000; ++round) {
    Card card = {.tiles = 20 + (random() % 60), .clusters = 2000 + (random() % 20000), .cluster_bytes = (4 + (random() % 30)) * MB};
    StoodIn stood;
    for (int request = 0; request < 6; ++request) {
      std::vector<CardDraw> list;
      for (uint32_t index = 0; index < 5 + (random() % 20); ++index) {
        const bool capture = random() % 4 == 0;
        CardDraw& draw = list.emplace_back(thing(random() % 12, capture));
        if (!capture) {
          draw.instances = random() % 60;
        }
      }
      GrantRoom(stood, Stood{}, CardSum{}, card, &list);
      holds = holds && card.HoldsDraws(list);
      const StoodIn now = Scene(list);
      std::vector<CardDraw> kept;
      std::vector<size_t> shorter;
      for (const bool captures : {false, true}) {
        const auto& had = captures ? stood.captures : stood.sets;
        const auto& has = captures ? now.captures : now.sets;
        for (const auto& [key, asks] : Asked(list, captures)) {
          const auto old = had.find(key);
          if (old == had.end()) continue;
          const auto found = has.find(key);
          const uint64_t due = std::min(old->second, asks);
          CardDraw& stays = kept.emplace_back(thing(key, captures));
          stays.granted = static_cast<uint32_t>(std::min(due, found == has.end() ? uint64_t{0} : found->second));
          if (stays.granted < due) shorter.push_back(kept.size() - 1);
        }
      }
      for (const size_t index : shorter) {
        std::vector<CardDraw> one_more = kept;
        ++one_more[index].granted;
        first = first && !card.HoldsDraws(one_more);
      }
      lost += static_cast<uint32_t>(shorter.size());
      for (size_t index = 0; index < list.size(); ++index) {
        if (list[index].granted == list[index].instances) continue;
        std::vector<CardDraw> one_more = list;
        ++one_more[index].granted;
        most = most && !card.HoldsDraws(one_more);
      }
      stood = now;
      card.tiles = card.tiles * (67 + (random() % 34)) / 100;
      card.clusters = card.clusters * (67 + (random() % 34)) / 100;
      card.cluster_bytes = card.cluster_bytes * (67 + (random() % 34)) / 100;
      card.repair_bytes += random() % 100000;
    }
  }
  Check(lost > 1000 && first, "smaller: 3,000 random cards that shrink, whoever stood goes only where the card has no room for him beside the others who stood");
  Check(holds && most, "smaller: what is let in is held, and nothing is left out that still fits");
}

// The driver's answer for the clusters from triangles goes by how many there are and by the triangles told: ropes with few triangles a cluster are
// cheap by the second. A new cloth that stays out must not make them dearer.
void TestRefusedCloth() {
  const auto cost = [](const CardSum& sum) { return std::min((sum.built * 1500) + 4096, (sum.built_triangles * 50) + (sum.built * 200)) + (sum.blocks * 128); };
  std::vector<CardDraw> draws;
  for (uint64_t rope = 0; rope < 40; ++rope) draws.push_back({.key = 1 + rope, .capture = true, .built = true, .clusters = 20, .built_triangles = 400});
  draws.push_back(Soldiers(100, 200));
  CardSum all;
  for (const CardDraw& draw : draws) all.Add(draw, draw.instances);
  const uint64_t card = cost(all);  // full to the last byte
  const auto fits = [&](const CardSum& sum) { return cost(sum) <= card; };
  GrantRoom({}, Stood{}, CardSum{}, fits, &draws);
  const StoodIn stood = Scene(draws);
  std::vector<CardDraw> next = {{.key = 900, .capture = true, .built = true, .clusters = 157, .built_triangles = 20000}};
  next.insert(next.end(), draws.begin(), draws.end());
  const CardSum sum = GrantRoom(stood, Stood{}, CardSum{}, fits, &next);
  Check(next[0].granted == 0 && std::all_of(next.begin() + 1, next.end(), [](const CardDraw& draw) { return draw.granted == draw.instances; }),
        "cloth: one of 20,000 triangles that finds no room takes no rope and no soldier with it");
  Check(sum.built == 800 && sum.built_triangles == 16000, "cloth: the sum told to the driver is that of the ropes let in");
}

void TestRandom() {
  std::mt19937 random(34);
  bool holds = true;
  bool kept = true;
  bool most = true;
  for (int round = 0; round < 3000; ++round) {
    const Card card = {.tiles = 5 + (random() % 60), .clusters = 500 + (random() % 20000), .cluster_bytes = (1 + (random() % 30)) * MB, .repair_bytes = (random() % 1000) * 100};
    StoodIn stood;
    std::vector<CardDraw> draws;
    for (uint32_t index = 0; index < 5 + (random() % 20); ++index) {
      const uint32_t key = random() % 12;  // what an instance costs is its set's own
      CardDraw draw = {.key = key, .instances = random() % 60, .turn = static_cast<CardTurn>(key % 3), .clusters = 1 + ((key * 7) % 50)};
      draw.capture = random() % 4 == 0;
      if (draw.capture) {
        draw.instances = 1;
        draw.still_triangles = (key % 2) * 500;
      }
      draw.built = draw.capture || key % 2 == 0;
      draw.blocks = draw.built ? 0 : draw.clusters * 10;
      draw.own_first = random() % 60000;
      draw.own_corners = (random() % 2) * 300;
      draws.push_back(draw);
    }
    for (int request = 0; request < 4; ++request) {
      GrantRoom(stood, Stood{}, CardSum{}, card, &draws);
      holds = holds && card.HoldsDraws(draws);
      kept = kept && AllKept(stood, draws);
      for (size_t index = 0; index < draws.size(); ++index) {
        std::vector<CardDraw> one_more = draws;
        if (one_more[index].granted == one_more[index].instances) continue;
        ++one_more[index].granted;
        most = most && !card.HoldsDraws(one_more);
      }
      stood = Scene(draws);
      std::ranges::shuffle(draws, random);
      for (CardDraw& draw : draws) {
        if (!draw.capture && random() % 2 == 0) draw.instances = random() % 60;
        draw.own_first = 0;  // (a draw that moves in the own piece may cost more than it did: TestSmaller's)
        draw.own_corners = 0;
      }
    }
  }
  Check(holds, "3,000 random cards: what is let in is held");
  Check(kept, "what stood stays, by key and number");
  Check(most, "nothing is left out that still fits");
}

// A card without a free tile: what is mapped of the still meshes' pool is all there is (36 bytes a triangle, steps of 2 MB).
void TestHoles() {
  constexpr uint32_t POOL = 16u << 20;
  Ranges pool = {.free = {{0, POOL}}};
  std::vector<uint32_t> towers(20);
  for (uint32_t& tower : towers) pool.Take(200000, &tower);
  const uint32_t mapped = 2 * MB * ((uint64_t{TakenEnd(pool, POOL)} * 36 + (2 * MB) - 1) / (2 * MB)) / 36;
  pool.Give(towers[7], 200000);  // it falls
  const uint32_t taken = TakenEnd(pool, POOL);
  const auto fits = [&](const CardSum& sum) { return taken + sum.still_triangles <= mapped; };
  PoolTrial trial = {.free = pool, .taken = taken};
  std::vector<CardDraw> ruins;
  for (const uint32_t triangles : {80000u, 100000u, 60000u}) {
    ruins.push_back({.key = triangles, .capture = true, .still_triangles = trial.Behind(triangles)});
  }
  GrantRoom({}, Stood{}, CardSum{}, fits, &ruins);
  Check(ruins[0].granted == 1 && ruins[1].granted == 1, "holes: two ruins come into the fallen tower's place on a card without a free tile");
  Check(ruins[2].granted == 0, "holes: the third finds none left and stays out");

  // Whatever holes a pool has: what the trial counts is the end that first fit really makes, no more and no less.
  std::mt19937 random(187);
  bool same = true;
  for (int round = 0; round < 3000; ++round) {
    constexpr uint32_t SMALL = 100000;
    Ranges real = {.free = {{0, SMALL}}};
    std::vector<std::pair<uint32_t, uint32_t>> held;
    for (int step = 0; step < 60; ++step) {
      if (!held.empty() && random() % 100 < 45) {
        std::swap(held[random() % held.size()], held.back());
        real.Give(held.back().first, held.back().second);
        held.pop_back();
        continue;
      }
      const uint32_t count = 1 + (random() % 1500);
      if (uint32_t place = 0; real.Take(count, &place)) {
        held.emplace_back(place, count);
      }
    }
    PoolTrial tried = {.free = real, .taken = TakenEnd(real, SMALL)};
    uint64_t behind = 0;
    for (uint32_t index = 0; index < 1 + (random() % 6); ++index) {
      const uint32_t count = 1 + (random() % 1500);
      uint32_t place = 0;
      behind += tried.Behind(count);
      real.Take(count, &place);
    }
    same = same && TakenEnd(real, SMALL) == tried.taken + behind;
  }
  Check(same, "holes: 3,000 random pools, the end counted is the end that first fit makes");
}

// The add-on sends every set again when the helper's count changes, all in its next frame; a set in view that finds no place comes each time.
void TestSetsOwed() {
  struct Said {
    uint32_t asked = 0;   // how often all sets were asked for again
    uint32_t in = 0;      // the frame at which the set found its place (0: never)
  };
  const auto play = [](uint32_t frames, uint32_t room_from, uint32_t freed_after) {
    Said said;
    SetsOwed owed;
    bool comes = true;
    uint64_t held = UINT64_MAX;  // the request whose sets let go the card may still read
    bool unused = freed_after != 0;
    for (uint32_t frame = 1; frame <= frames && said.in == 0; ++frame) {
      if (held != UINT64_MAX && frame >= held + freed_after) held = UINT64_MAX;
      bool again = false;
      if (owed.AskAgain(frame, held)) {
        ++said.asked;
        again = true;
      }
      if (comes) {
        const bool room = frame >= room_from || (freed_after != 0 && !unused && held == UINT64_MAX);
        if (room) {
          owed.retry.Given(frame);
          said.in = frame;
        } else {
          if (unused) {
            held = frame;
            ++said.asked;
            again = true;
          }
          owed.Refused(frame, unused ? frame : 0);
          unused = false;
        }
      }
      comes = again;
    }
    return said;
  };
  const Said full = play(400, UINT32_MAX, 0);
  Check(full.asked >= 1 && full.asked <= 3, "sets: one that never fits has all sent again three times at most in 400 frames");
  const Said late = play(1000, 100, 0);
  Check(late.in >= 100 && late.in <= 190, "sets: with room again it stands behind the wait, it is not forgotten");
  const Said freed = play(400, UINT32_MAX, 3);
  Check(freed.in != 0 && freed.in <= 8, "sets: where unused ones went for it, it stands as soon as their place is free");
}

// Many plants, none or few of which fit: a mesh is asked for once, whatever number of draws it has.
void TestPlantsWork() {
  struct CountedStood {
    std::set<uint64_t> keys;
    uint32_t* looks = nullptr;
    [[nodiscard]] bool contains(uint64_t key) const {
      ++*looks;
      return keys.contains(key);
    }
  };
  std::mt19937 random(186);
  std::vector<CardDraw> draws;
  for (int index = 0; index < 1000; ++index) draws.push_back({.key = random() % 60, .still_copy = true, .clusters = 1});
  uint32_t looks = 0;
  uint32_t asked = 0;
  GrantRoom({}, CountedStood{.keys = {1, 2, 3}, .looks = &looks}, CardSum{}, [&](const CardSum&) { ++asked; return false; }, &draws);
  Check(asked <= 60 && looks <= 120, "plants: 1,000 draws of 60 meshes on a short card, each mesh is asked for once");

  // The same draws as mesh after mesh in the order of the first draws, worked out here by itself.
  bool same = true;
  for (int round = 0; round < 400; ++round) {
    std::vector<CardDraw> list;
    for (uint32_t index = 0; index < 1 + (random() % 60); ++index) list.push_back({.key = random() % 12, .still_copy = true, .clusters = 1 + (random() % 3)});
    std::set<uint64_t> stood;
    for (uint64_t key = 0; key < 12; ++key) {
      if (random() % 5 < 2) stood.insert(key);
    }
    const uint64_t most = 1 + (random() % 90);
    GrantRoom({}, stood, CardSum{}, [&](const CardSum& sum) { return sum.clusters <= most; }, &list);
    std::set<uint64_t> in;
    uint64_t clusters = 0;
    for (const bool before : {false, true}) {
      std::set<uint64_t> tried;
      for (const CardDraw& first : list) {
        if (stood.contains(first.key) != before || !tried.insert(first.key).second) continue;
        uint64_t mesh = 0;
        for (const CardDraw& draw : list) mesh += (draw.key == first.key ? draw.clusters : 0);
        if (clusters + mesh > most) continue;
        clusters += mesh;
        in.insert(first.key);
      }
    }
    same = same && std::ranges::all_of(list, [&](const CardDraw& draw) { return draw.granted == (in.contains(draw.key) ? 1u : 0u); });
  }
  Check(same, "plants: 400 random lists, the meshes that come in are those of the simple count");
}

struct NoPieces {
  struct Piece {
    bool buffer = false;
    uint32_t corners = 0;
  };
  bool held = false;
  [[nodiscard]] bool Holds(uint32_t, uint64_t) const { return held; }
  [[nodiscard]] Piece Rows() const { return {.buffer = held, .corners = 100}; }
  [[nodiscard]] Piece Smoke() const { return {.buffer = held, .corners = 100}; }
};

void TestLeaveOut() {
  using Corners = RequestCorners<NoPieces>;
  auto shared = std::make_unique<bridge::Shared>();
  for (uint32_t index = 0; index < 3; ++index) {
    shared->rt_captures[index] = {};
    shared->rt_captures[index].first_vertex = index * 300;
    shared->rt_captures[index].vertex_count = 300;
    shared->rt_captures[index].flags = (index == 1 ? bridge::RT_INSTANCED : 0u);
    shared->rt_captures[index].instances = (index == 1 ? 5u : 1u);
  }
  for (const bool in_pieces : {false, true}) {
    const NoPieces pieces = {.held = in_pieces};
    Corners corners(*shared, bridge::RT_PIECES_VERSION, 3, in_pieces, pieces, 0);
    const size_t copies = corners.copies.size();
    const uint32_t end = corners.end;
    const uint32_t others = std::max(corners.capture_ends[0], corners.capture_ends[1]);
    corners.LeaveOut(2);
    const std::string which = in_pieces ? "in the add-on's pieces: " : "in the shared texture: ";
    Check(corners.captures[2].first_vertex == Corners::LEFT_OUT && uint64_t{corners.captures[2].first_vertex} + 3 > Corners::OWN_CORNERS, which + "a capture left out is past every room");
    Check(corners.capture_ends[2] == 0 && std::max(corners.capture_ends[0], corners.capture_ends[1]) == others && others < end, which + "the others' end is lower than all three's");
    Check(corners.copies.size() == (in_pieces ? copies - 1 : 0) && std::ranges::none_of(corners.copies, [](const auto& copy) { return copy.capture == 2; }),
          which + "none of its corners is copied: its place in the own piece may have no memory");
    Check(corners.captures[0].first_vertex != Corners::LEFT_OUT && corners.captures[1].first_vertex != Corners::LEFT_OUT, which + "the others stay");
  }
}

// The captures' own piece on a full card: mapped to its end by the capes that stand, no tile is free, and new captures come in front of them.
void TestCapesStay() {
  using Corners = RequestCorners<NoPieces>;
  constexpr uint32_t CAPES = 40;
  constexpr uint32_t CORNERS = 6000;
  constexpr uint32_t MAPPED = CAPES * CORNERS;
  const NoPieces pieces = {.held = true};
  auto shared = std::make_unique<bridge::Shared>();
  std::unordered_map<uint64_t, uint64_t> stood;
  for (uint32_t cape = 0; cape < CAPES; ++cape) stood[100 + cape] = 1;
  for (const uint32_t new_corners : {3000u, 99999u}) {
    shared->rt_captures[0] = {};
    shared->rt_captures[0].key = 1;
    shared->rt_captures[0].vertex_count = new_corners;
    for (uint32_t cape = 0; cape < CAPES; ++cape) {
      shared->rt_captures[cape + 1] = {};
      shared->rt_captures[cape + 1].key = 100 + cape;
      shared->rt_captures[cape + 1].first_vertex = new_corners + (cape * CORNERS);
      shared->rt_captures[cape + 1].vertex_count = CORNERS;
      shared->rt_captures[cape + 1].flags = bridge::RT_DYNAMIC;
    }
    const Corners corners(*shared, bridge::RT_PIECES_VERSION, CAPES + 1, true, pieces, 0, &stood);
    std::vector<CardDraw> draws;
    for (uint32_t index = 0; index <= CAPES; ++index) {
      draws.push_back({.key = corners.captures[index].key, .capture = true, .own_first = corners.captures[index].first_vertex, .own_corners = corners.captures[index].vertex_count});
    }
    GrantRoom({.captures = stood}, Stood{}, CardSum{}, [](const CardSum& sum) { return sum.own_end <= MAPPED; }, &draws);
    Check(draws[0].granted == 0 && std::ranges::all_of(draws.begin() + 1, draws.end(), [](const CardDraw& draw) { return draw.granted == 1; }),
          "capes: all 40 that stand stay in, whatever comes in front of them in the list (" + std::to_string(new_corners) + " corners)");
  }
  // Two of one mesh are asked, one stood: the first of them has the front, as GrantRoom counts them.
  shared->rt_captures[1].key = shared->rt_captures[2].key = 100;
  const Corners twice(*shared, bridge::RT_PIECES_VERSION, 3, true, pieces, 0, &stood);
  Check(twice.captures[1].first_vertex == 0 && twice.captures[0].first_vertex == CORNERS && twice.captures[2].first_vertex > twice.captures[0].first_vertex,
        "capes: of two of one mesh the one that stood has the front");
  const Corners room(*shared, bridge::RT_PIECES_VERSION, 3, true, pieces, 0);
  Check(room.captures[0].first_vertex == 0 && room.captures[1].first_vertex < room.captures[2].first_vertex, "capes: on a card with room the places are the request's order");
}

// The old shared texture: a capture that runs past its end is left out by whoever builds it, and no memory is asked for it.
void TestPastTheTexture() {
  using Corners = RequestCorners<NoPieces>;
  auto shared = std::make_unique<bridge::Shared>();
  shared->rt_captures[0] = {};
  shared->rt_captures[0].vertex_count = 300;
  shared->rt_captures[1] = {};
  shared->rt_captures[1].first_vertex = Corners::OWN_CORNERS - 3;
  shared->rt_captures[1].vertex_count = 300;
  const NoPieces pieces;
  const Corners corners(*shared, bridge::RT_PIECES_VERSION, 2, false, pieces, 0);
  Check(corners.end == 300 && corners.capture_ends[1] == 0, "texture: a capture past its end asks for no memory, the end is the others'");
}

}  // namespace

// RTX Remix's budget of the micromaps, by her numbers (rt_micromap_budget.hpp).
void TestMicromaps() {
  constexpr uint64_t WINDOWS = 24'000 * MB;
  const auto fresh = [](uint64_t free, uint64_t system_budget, bool low_memory) {
    MicromapBudget micromaps;
    micromaps.Update(free * MB, system_budget, low_memory);
    return micromaps.Budget() / MB;
  };
  Check(fresh(1'100, WINDOWS, false) == 204 && fresh(1'000, WINDOWS, false) == 0, "micromaps: 1,100 MB free give 204, 1,000 none (under 128)");
  Check(fresh(20'000, WINDOWS, false) == 1'536, "micromaps: 1,536 MB at most");
  Check(fresh(20'000, 8'000 * MB, false) == 1'200 && fresh(20'000, 8'000 * MB, true) == 600, "micromaps: 15 % of what Windows gives, half of it on a small card");
  MicromapBudget micromaps;
  micromaps.Update(1'296 * MB, WINDOWS, false);
  const bool takes = micromaps.Allocate(300 * MB);
  Check(takes && !micromaps.Allocate(101 * MB) && micromaps.Used() == 300 * MB, "micromaps: 300 of 400 MB taken, 101 more refused and not counted");
  micromaps.Update(600 * MB, WINDOWS, false);
  Check(micromaps.Budget() == 400 * MB && micromaps.Over() == 0, "micromaps: 600 MB free lie between her marks: the budget stays");
  micromaps.Update(1'000 * MB, WINDOWS, false);
  Check(micromaps.Budget() == 404 * MB, "micromaps: 1,000 MB free: what is held and 104 more");
  micromaps.Update(400 * MB, WINDOWS, false);
  Check(micromaps.Budget() == 300 * MB && micromaps.Over() == 0, "micromaps: 400 MB free: no more than what is held");
  micromaps.Release(200 * MB);
  Check(micromaps.Used() == 300 * MB && !micromaps.Allocate(MB), "micromaps: what was let go counts until its memory is back");
  micromaps.Returned(200 * MB);
  micromaps.Update(400 * MB, WINDOWS, false);
  Check(micromaps.Used() == 100 * MB && micromaps.Budget() == 0 && micromaps.Over() == 100 * MB, "micromaps: under 128 MB none: the last 100 have to go");
}

int main() {
  TestAllowance();
  TestMicromaps();
  TestStill();
  TestMoving();
  TestOwnPiece();
  TestTurns();
  TestMiddle();
  TestSmaller();
  TestRefusedCloth();
  TestRandom();
  TestLeaveOut();
  TestHoles();
  TestSetsOwed();
  TestPlantsWork();
  TestCapesStay();
  TestPastTheTexture();
  std::printf(failures == 0 ? "FULL CARD: ALL PASSED\n" : "FULL CARD: %d FAILED\n", failures);
  return failures != 0;
}
