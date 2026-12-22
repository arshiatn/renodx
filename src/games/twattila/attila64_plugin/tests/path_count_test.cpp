/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The path count (path_count.hpp): on made-up campaign maps, with the game's own search and its two doors when the
// game's file is there. Every script of questions runs twice, first without the hook and then through it: the answers
// and the ways have to be the same, and the counts have to be the ones this file works out from the questions' values.
// Each question's lists and permission set are made anew for every ask, at another place and in another tree shape.
//
// path_count_test.exe [<the game's Linux executable> [dll <renodx_attila64.dll> on|off|foreign]]

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../battle_step.hpp"
#include "../patcher.hpp"
#include "../path_count.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

constexpr uintptr_t GAME_DOOR = 0x1b98880;
constexpr uintptr_t GAME_DOOR_FROM_POINT = 0x1b98990;
constexpr uintptr_t GAME_MAKE_SEARCH = 0x1c02330;
constexpr uintptr_t GAME_MALLOC = 0x525f10;
constexpr uintptr_t GAME_FREE = 0x525fd0;
constexpr uintptr_t GAME_AUTOSAVE = 0x1761280;
constexpr uintptr_t GAME_FACTION_NAME = 0xed7910;
constexpr uintptr_t GAME_REGION_TABLE = 0x38f3250;
constexpr uintptr_t GAME_DIRECT_OWNER = 0x12f0500;
// Imports the search's start and its allocators call: the mutex's five.
constexpr std::array<uintptr_t, 5> GAME_MUTEX_IMPORTS = {0x409bd0, 0x40a1a0, 0x4096c0, 0x409d30, 0x409d20};
// The search's four state words, which the game's static start fills.
constexpr uintptr_t SEARCH_STATES = 0x524e3fc;
constexpr std::array<uint32_t, 4> SEARCH_STATE_VALUES = {0, 1, 2, 6};

constexpr uint32_t REGIONS = 40;
constexpr uint32_t FACTIONS = 8;
constexpr size_t ARENA_BYTES = size_t{64} << 20;

using DoorFn = bool(ATTILA64_GAME_CALL*)(void* map, const void* from, const void* to, const void* start_costs,
                                         const void* target_costs, void* path, bool any_land_mass, uint32_t limit) noexcept;
using DoorFromPointFn = bool(ATTILA64_GAME_CALL*)(void* map, const void* from, const void* point, const void* to,
                                                  const void* start_costs, const void* target_costs, void* path,
                                                  bool any_land_mass, uint32_t limit) noexcept;
using MakeSearchFn = void(ATTILA64_GAME_CALL*)(void* search, void* map, uint32_t nodes) noexcept;

// The memory every ask's own objects come from: handed out front to back with gaps, filled anew, around for ever.
uint8_t* arena = nullptr;
size_t arena_at = 0;
std::mt19937 gaps(7);
uint8_t* Take(size_t bytes) {
  arena_at += 16 * (gaps() % 5);
  if (arena_at + bytes > ARENA_BYTES) {
    arena_at = 0;
  }
  uint8_t* taken = arena + arena_at;
  arena_at += (bytes + 15) & ~size_t{15};
  std::memset(taken, 0xcd, bytes);
  return taken;
}

ATTILA64_GAME_CALL void* GameMalloc(uint64_t size, uint32_t /*heap*/) noexcept { return std::malloc(size); }
ATTILA64_GAME_CALL void GameFree(void* freed) noexcept { std::free(freed); }
ATTILA64_GAME_CALL int MutexCall() noexcept { return 0; }
ATTILA64_GAME_CALL void Autosave(void* /*campaign*/) noexcept {}
ATTILA64_GAME_CALL void* FactionName(void* /*faction*/) noexcept { return nullptr; }
uint32_t turns_told = 0;
ATTILA64_GAME_CALL void TellTurn(void* /*listener*/, void* /*name*/) noexcept { ++turns_told; }

// One of the game's ordered lists or sets with `count` elements, its nodes `node_bytes` long, in a random tree shape.
template <typename Write>
void MakeTree(uint8_t* tree, size_t count, size_t node_bytes, size_t end_offset, std::mt19937* random, const Write& write) {
  uint8_t* const head = Take(node_bytes);
  head[end_offset] = 1;
  std::vector<uint8_t*> nodes(count);
  for (size_t index = 0; index < count; ++index) {
    nodes[index] = Take(node_bytes);
    nodes[index][end_offset] = 0;
    write(nodes[index], index);
  }
  const auto link = [&](const auto& self, size_t first, size_t end, uint8_t* parent) -> uint8_t* {
    if (first == end) return head;
    const size_t middle = first + ((*random)() % (end - first));
    At<uint8_t*>(nodes[middle], path_count::NODE_PARENT) = parent;
    At<uint8_t*>(nodes[middle], path_count::NODE_LEFT) = self(self, first, middle, nodes[middle]);
    At<uint8_t*>(nodes[middle], path_count::NODE_RIGHT) = self(self, middle + 1, end, nodes[middle]);
    return nodes[middle];
  };
  At<uint8_t*>(head, path_count::NODE_PARENT) = link(link, 0, count, head);
  At<uint8_t*>(head, path_count::NODE_LEFT) = ((count == 0) ? head : nodes.front());
  At<uint8_t*>(head, path_count::NODE_RIGHT) = ((count == 0) ? head : nodes.back());
  At<uint8_t*>(tree, path_count::TREE_HEAD) = head;
  At<uint64_t>(tree, path_count::TREE_COUNT) = count;
}

// The campaign's map as the game's search reads it.
struct Point {
  std::array<uint16_t, 2> place = {};
  std::array<uint16_t, 2> twin_place = {};
  uint32_t cost = 0;
  uint16_t area = 0;  // the twin's
  uint8_t index = 0;
  uint8_t other_land_mass = 0;
  uint32_t port = 0;
};
static_assert(sizeof(Point) == 0x14);
struct PointNode {
  PointNode* next = nullptr;
  std::array<uint16_t, 2> key = {};
  Point point;
  uint64_t hash = 0;
};
static_assert(offsetof(PointNode, point) == 0xc && offsetof(PointNode, hash) == 0x20);
struct Area {
  uint16_t index = 0;
  std::array<uint16_t, 2> place = {};
  uint32_t land_mass = 0;
  PointNode** buckets = nullptr;
  uint64_t bucket_count = 1;
  PointNode* first = nullptr;
  uint64_t point_count = 0;
  std::array<uint64_t, 2> growth = {};
  PointNode* single_bucket = nullptr;
  uint32_t* distances = nullptr;
};
static_assert(offsetof(Area, land_mass) == 0x8 && offsetof(Area, buckets) == 0x10 && offsetof(Area, first) == 0x20
              && offsetof(Area, point_count) == 0x28 && offsetof(Area, distances) == 0x48 && sizeof(Area) == 0x50);
struct AreaList {
  uint64_t unused = 0;
  uint32_t capacity = 1;
  uint32_t count = 1;
  Area* areas = nullptr;
};
static_assert(offsetof(AreaList, count) == 0xc && offsetof(AreaList, areas) == 0x10 && sizeof(AreaList) == 24);

struct Campaign {
  std::array<uint8_t, 0x200> map = {};
  std::vector<Area> areas = std::vector<Area>(REGIONS);
  std::vector<AreaList> lists = std::vector<AreaList>(REGIONS);
  std::vector<PointNode*> points;
  std::vector<std::vector<uint32_t>> distances = std::vector<std::vector<uint32_t>>(REGIONS);
  std::array<std::array<uint8_t, 0x50>, FACTIONS> factions = {};
  std::array<std::array<uint8_t, 0x200>, REGIONS> regions = {};
  std::array<std::array<void*, 2>, REGIONS> settlements = {};
  std::array<void*, REGIONS> region_list = {};
  std::array<void*, 8> settlement_table = {};
  std::array<uint8_t, 0x20> sea = {};
  std::array<uint8_t, 0x110> world = {};
  std::array<uint8_t, 0xc0> centre = {};
  std::array<uint8_t, 0xa0> pool = {};
};
Campaign campaign;

void MakeCampaign(std::mt19937* random, bool with_game) {
  Campaign& c = campaign;
  uint16_t next_place = 1;
  for (uint32_t index = 0; index < REGIONS; ++index) {
    c.areas[index].index = static_cast<uint16_t>(index);
    c.areas[index].place = {static_cast<uint16_t>((*random)() % 400), static_cast<uint16_t>((*random)() % 400)};
    c.areas[index].land_mass = index / (REGIONS / 2);
    c.lists[index].areas = &c.areas[index];
  }
  const auto connect = [&](uint32_t first, uint32_t second) {
    const std::array<uint32_t, 2> sides = {first, second};
    std::array<PointNode*, 2> nodes = {};
    std::array<std::array<uint16_t, 2>, 2> places = {};
    for (auto& place : places) {
      place = {next_place++, static_cast<uint16_t>((*random)() % 400)};
    }
    const uint32_t cost = 1 + ((*random)() % 30);
    for (uint32_t side = 0; side < 2; ++side) {
      Area& area = c.areas[sides[side]];
      auto* const node = new PointNode;
      node->key = places[side];
      node->point = {.place = places[side], .twin_place = places[1 - side], .cost = cost,
                     .area = static_cast<uint16_t>(sides[1 - side]), .index = static_cast<uint8_t>(area.point_count),
                     .other_land_mass = static_cast<uint8_t>(area.land_mass != c.areas[sides[1 - side]].land_mass)};
      node->hash = (uint64_t{places[side][1]} * 0x3f8) + places[side][0];
      node->next = area.first;
      area.first = node;
      ++area.point_count;
      c.points.push_back(node);
    }
  };
  for (uint32_t index = 1; index < REGIONS; ++index) {
    connect(index, (*random)() % index);
    connect(index, (index + 1 + ((*random)() % (REGIONS - 1))) % REGIONS);
  }
  for (uint32_t index = 0; index < REGIONS; ++index) {
    Area& area = c.areas[index];
    // The bucket holds the place of the node in front of its first one: the list's start.
    area.single_bucket = reinterpret_cast<PointNode*>(&area.first);
    area.buckets = &area.single_bucket;
    c.distances[index].resize(std::max<uint64_t>(1, area.point_count * (area.point_count - 1)));
    for (uint32_t& distance : c.distances[index]) {
      distance = 1 + ((*random)() % 60);
    }
    area.distances = c.distances[index].data();
  }
  for (uint32_t index = 0; index < FACTIONS; ++index) {
    At<uint32_t>(c.factions[index].data(), 0x40) = index;  // its number, which orders the sets
  }
  c.settlement_table[4] = reinterpret_cast<void*>(GAME_DIRECT_OWNER);
  At<uint32_t>(c.sea.data(), 0x10) = 1;
  for (uint32_t index = 0; index < REGIONS; ++index) {
    c.settlements[index] = {c.settlement_table.data(), c.factions[(*random)() % FACTIONS].data()};
    At<uintptr_t>(c.regions[index].data(), 0) = GAME_REGION_TABLE;
    At<void*>(c.regions[index].data(), 0x8) = ((index % 13 == 5) ? nullptr : c.settlements[index].data());
    At<void*>(c.regions[index].data(), 0x180) = ((index % 11 == 3) ? c.sea.data() : nullptr);
    c.region_list[index] = c.regions[index].data();
  }
  At<uint32_t>(c.world.data(), path_count::WORLD_REGION_COUNT) = REGIONS;
  At<void*>(c.world.data(), path_count::WORLD_REGIONS) = c.region_list.data();
  At<void*>(c.centre.data(), path_count::CENTRE_WORLD) = c.world.data();
  At<void*>(c.pool.data(), path_count::POOL_CENTRE) = c.centre.data();
  At<void*>(c.map.data(), 0x10) = c.lists.data();
  if (with_game) {
    reinterpret_cast<MakeSearchFn>(GAME_MAKE_SEARCH)(c.map.data() + 0x18, c.map.data(), 0x80);
  }
}

// A question by its values.
struct Permissions {
  bool stand_checked = false;
  std::vector<uint32_t> pass;  // factions
  std::vector<uint32_t> stand;
  std::vector<uint16_t> regions;
  std::vector<uint8_t> areas;
  auto operator<=>(const Permissions&) const = default;
};
struct Question {
  uint32_t from = 0;
  uint32_t to = 0;
  std::optional<uint32_t> point;  // of campaign.points: the second door
  std::map<uint32_t, uint32_t> start_costs;  // a point's number, the cost
  std::map<uint32_t, uint32_t> target_costs;
  bool any_land_mass = false;
  uint32_t limit = 0xffffffff;
  std::optional<Permissions> permissions;
  auto operator<=>(const Question&) const = default;
};

template <typename Key>
void Toggle(std::vector<Key>* set, Key key) {
  if (const auto at = std::ranges::lower_bound(*set, key); at != set->end() && *at == key) {
    set->erase(at);
  } else {
    set->insert(at, key);
  }
}

// Another element in place of the first one: the count stays.
template <typename Key>
void Exchange(std::vector<Key>* set) {
  Key other = 0;
  while (std::ranges::binary_search(*set, other)) {
    ++other;
  }
  set->front() = other;
  std::ranges::sort(*set);
}

Question MakeQuestion(std::mt19937* random) {
  const auto below = [random](uint32_t count) { return static_cast<uint32_t>((*random)() % count); };
  Question question = {.from = below(REGIONS), .to = below(REGIONS), .any_land_mass = below(4) != 0};
  if (below(4) == 0) {
    question.limit = 60 + below(200);
  }
  for (uint32_t number = 0; number < campaign.points.size(); ++number) {
    // The points come in pairs, so number ^ 1 is the twin.
    const uint32_t area = campaign.points[number ^ 1]->point.area;
    if (area == question.from) question.start_costs[number] = 1 + below(50);
    if (area == question.to) question.target_costs[number] = 1 + below(50);
    if (area == question.from && below(8) == 0) question.point = number;
  }
  if (below(4) != 0) {
    Permissions& permissions = question.permissions.emplace();
    permissions.stand_checked = below(2) == 0;
    for (uint32_t faction = 0; faction < FACTIONS; ++faction) {
      if (below(4) != 0) permissions.pass.push_back(faction);
      if (below(2) != 0) permissions.stand.push_back(faction);
    }
    for (uint32_t region = 0; region < REGIONS; ++region) {
      if (below(12) == 0) permissions.regions.push_back(static_cast<uint16_t>(region));
      if (below(20) == 0) permissions.areas.push_back(static_cast<uint8_t>(region));
    }
  }
  return question;
}

struct PathList {
  uint32_t capacity = 0;
  uint32_t count = 0;
  void** nodes = nullptr;
};
static_assert(offsetof(PathList, count) == path_count::PATH_COUNT && offsetof(PathList, nodes) == path_count::PATH_NODES);
struct Answer {
  bool found = false;
  std::vector<const void*> way;  // every node's point and area
  bool operator==(const Answer&) const = default;
};

// The question put to the game's door, or (ask set) the search's record form handed to `ask`.
using AskFn = bool (*)(void* search, void* path, const void* start, const void* const* target, float limit);
Answer Ask(const Question& question, std::mt19937* random, AskFn ask = nullptr) {
  const auto make_costs = [random](const std::map<uint32_t, uint32_t>& costs) {
    std::vector<std::pair<const PointNode*, uint32_t>> sorted;
    for (const auto& [number, cost] : costs) {
      sorted.emplace_back(campaign.points[number], cost);
    }
    std::ranges::sort(sorted, {}, [](const auto& cost) { return cost.first->point.place; });
    uint8_t* const tree = Take(0x18);
    MakeTree(tree, sorted.size(), 0x30, path_count::COST_NODE_END, random, [&](uint8_t* node, size_t index) {
      // The key is a copy of the point elsewhere, as an asker's list may hold it.
      auto* const point = reinterpret_cast<Point*>(Take(sizeof(Point)));
      *point = sorted[index].first->point;
      At<const Point*>(node, path_count::NODE_KEY) = point;
      At<uint32_t>(node, path_count::COST_NODE_VALUE) = sorted[index].second;
    });
    return tree;
  };
  const uint8_t* const start_costs = make_costs(question.start_costs);
  const uint8_t* const target_costs = make_costs(question.target_costs);
  uint8_t* permissions = nullptr;
  if (question.permissions.has_value()) {
    const Permissions& wanted = *question.permissions;
    permissions = Take(0x70);
    At<void*>(permissions, path_count::PERMISSIONS_POOL) = campaign.pool.data();
    permissions[path_count::PERMISSIONS_STAND_CHECKED] = (wanted.stand_checked ? 1 : 0);
    for (const auto& [offset, set] : {std::pair{path_count::PERMISSIONS_PASS_FACTIONS, &wanted.pass},
                                      std::pair{path_count::PERMISSIONS_STAND_FACTIONS, &wanted.stand}}) {
      MakeTree(permissions + offset, set->size(), 0x28, path_count::FACTION_NODE_END, random,
               [&](uint8_t* node, size_t index) {
                 At<void*>(node, path_count::NODE_KEY) = campaign.factions[(*set)[index]].data();
               });
    }
    MakeTree(permissions + path_count::PERMISSIONS_REGIONS, wanted.regions.size(), 0x20, path_count::REGION_NODE_END,
             random,
             [&](uint8_t* node, size_t index) { At<uint16_t>(node, path_count::NODE_KEY) = wanted.regions[index]; });
    MakeTree(permissions + path_count::PERMISSIONS_AREAS, wanted.areas.size(), 0x20, path_count::AREA_NODE_END, random,
             [&](uint8_t* node, size_t index) { node[path_count::NODE_KEY] = wanted.areas[index]; });
  }
  void* const map = campaign.map.data();
  At<void*>(map, path_count::MAP_PERMISSIONS) = permissions;
  const Area* const from = &campaign.areas[question.from];
  const Area* const to = &campaign.areas[question.to];
  PathList path;
  Answer answer;
  if (ask != nullptr) {
    uint8_t* const start = Take(0x30);
    uint8_t* const target = Take(0x30);
    for (uint8_t* const record : {start, target}) {
      At<const void*>(record, path_count::RECORD_MAP) = map;
      At<const void*>(record, path_count::RECORD_START_COSTS) = start_costs;
      At<const void*>(record, path_count::RECORD_TARGET_COSTS) = target_costs;
      At<const void*>(record, path_count::RECORD_POINT) =
          ((record == start && question.point.has_value()) ? &campaign.points[*question.point]->point : nullptr);
      At<const void*>(record, path_count::RECORD_AREA) = ((record == start) ? from : to);
      record[path_count::RECORD_ANY_LAND_MASS] = (question.any_land_mass ? 1 : 0);
    }
    answer.found = ask(static_cast<uint8_t*>(map) + 0x18, &path, start, reinterpret_cast<const void* const*>(&target),
                       static_cast<float>(question.limit));
  } else if (question.point.has_value()) {
    answer.found = reinterpret_cast<DoorFromPointFn>(GAME_DOOR_FROM_POINT)(
        map, from, &campaign.points[*question.point]->point, to, start_costs, target_costs, &path,
        question.any_land_mass, question.limit);
  } else {
    answer.found = reinterpret_cast<DoorFn>(GAME_DOOR)(map, from, to, start_costs, target_costs, &path,
                                                       question.any_land_mass, question.limit);
  }
  for (uint32_t index = 0; index < path.count; ++index) {
    answer.way.push_back(At<void*>(path.nodes[index], path_count::RECORD_POINT));
    answer.way.push_back(At<void*>(path.nodes[index], path_count::RECORD_AREA));
  }
  std::free(path.nodes);
  return answer;
}
// The door hands a question to the search only when it may leave the land mass or need not.
bool ReachesSearch(const Question& question) {
  return question.any_land_mass || campaign.areas[question.from].land_mass == campaign.areas[question.to].land_mass;
}

// A script: questions of a small pool, asked again and again, a region changing hands in between now and then.
struct Step {
  Question question;
  std::optional<std::array<uint32_t, 2>> new_owner;  // region, faction: before the question
};
std::vector<Step> MakeScript(std::mt19937* random, uint32_t asks) {
  std::vector<Question> pool(80);
  for (Question& question : pool) {
    question = MakeQuestion(random);
  }
  std::vector<Step> script(asks);
  for (Step& step : script) {
    step.question = pool[(*random)() % pool.size()];
    if ((*random)() % 40 == 0) {
      step.new_owner = {(*random)() % REGIONS, (*random)() % FACTIONS};
    }
  }
  return script;
}
using Owners = std::array<std::array<void*, 2>, REGIONS>;
void PlayOwner(const Step& step) {
  if (step.new_owner.has_value()) {
    const auto& [region, faction] = *step.new_owner;
    campaign.settlements[region][1] = campaign.factions[faction].data();
  }
}

// What the count has to say, worked out from the questions' values and the answers without the hook.
path_count::Totals Expected(const std::vector<Step>& script, const std::vector<Answer>& answers) {
  struct Known {
    Answer answer;
    Owners owners = {};
  };
  std::map<Question, Known> known;
  path_count::Totals totals;
  for (size_t index = 0; index < script.size(); ++index) {
    PlayOwner(script[index]);
    const Question& question = script[index].question;
    if (!ReachesSearch(question)) continue;
    ++totals.calls;
    // A region without a settlement has no owner, whatever stands in the unused settlement.
    Owners owners = {};
    for (uint32_t region = 0; region < REGIONS && question.permissions.has_value(); ++region) {
      if (At<void*>(campaign.regions[region].data(), 0x8) != nullptr) owners[region] = campaign.settlements[region];
    }
    const auto [at, fresh] = known.try_emplace(question, Known{.answer = answers[index], .owners = owners});
    if (fresh) {
      ++totals.questions;
    } else if (at->second.answer == answers[index]) {
      ++totals.same;
    } else {
      ++((at->second.owners == owners) ? totals.unexplained : totals.owners);
    }
    at->second = {.answer = answers[index], .owners = owners};
  }
  return totals;
}
bool SameCounts(const path_count::Totals& left, const path_count::Totals& right) {
  const auto counts = [](const path_count::Totals& totals) {
    return std::array{totals.calls, totals.questions, totals.same, totals.owners, totals.unexplained, totals.not_kept};
  };
  return counts(left) == counts(right);
}
std::vector<Answer> Play(const std::vector<Step>& script, const Owners& owners, uint32_t seed) {
  campaign.settlements = owners;
  std::mt19937 random(seed);
  std::vector<Answer> answers;
  answers.reserve(script.size());
  for (const Step& step : script) {
    PlayOwner(step);
    answers.push_back(Ask(step.question, &random));
  }
  return answers;
}

// The turn hook's argument: a campaign with one faction to move.
struct Turn {
  std::array<uint8_t, 0x980> faction = {};
  std::array<uint8_t, 0x68> world = {};
  std::array<uint8_t, 0x2d38> model = {};
  std::array<void*, 32> listener_table = {};
  void* listener = nullptr;
  std::array<uint8_t, 0x50> listeners = {};
  std::array<uint8_t, 0x60> campaign = {};
};
Turn turn;
void MakeTurn() {
  At<void*>(turn.world.data(), path_count::WORLD_FACTION) = turn.faction.data();
  At<void*>(turn.model.data(), path_count::MODEL_WORLD) = turn.world.data();
  At<void*>(turn.campaign.data(), path_count::TURN_MODEL) = turn.model.data();
  turn.listener_table[0xa8 / sizeof(void*)] = reinterpret_cast<void*>(&TellTurn);
  turn.listener = turn.listener_table.data();
  At<void*>(turn.listeners.data(), 0x48) = &turn.listener;
  At<void*>(turn.campaign.data(), 0x58) = turn.listeners.data();
}
void StartTurn(bool player) {
  turn.faction[path_count::FACTION_IS_PLAYER] = (player ? 1 : 0);
  reinterpret_cast<path_count::TurnFn>(uintptr_t{path_count::TURN_SITE.address})(turn.campaign.data());
}
bool LineHas(const std::string& text) { return Logged(text.c_str()); }
std::string CountText(const path_count::Totals& totals) {
  return "calls " + std::to_string(totals.calls) + ", questions " + std::to_string(totals.questions) + ", same "
         + std::to_string(totals.same) + ", owners " + std::to_string(totals.owners) + ", unexplained "
         + std::to_string(totals.unexplained) + ", not kept " + std::to_string(totals.not_kept) + ", search ";
}
void Clear() {
  path_count::state.totals = {};
  ++path_count::state.turn;
}

// A stand-in for the search: its answer, and the way's one node.
bool fake_found = true;
std::array<const void*, 6> fake_node = {};
ATTILA64_GAME_CALL bool FakeSearch(void* /*search*/, void* path, const void* /*start*/, const void* const* /*target*/,
                                   float /*limit*/, void* /*scratch*/) noexcept {
  auto* const list = static_cast<PathList*>(path);
  if (!fake_found) return false;
  static thread_local void* node = fake_node.data();
  if (list->nodes == nullptr) {
    list->nodes = static_cast<void**>(std::malloc(sizeof(void*)));
  }
  list->nodes[0] = node;
  list->count = 1;
  return true;
}
// The same with a time that can be seen.
ATTILA64_GAME_CALL bool SlowSearch(void* search, void* path, const void* start, const void* const* target, float limit,
                                   void* scratch) noexcept {
  Sleep(1);
  return FakeSearch(search, path, start, target, limit, scratch);
}
bool AskHook(void* search, void* path, const void* start, const void* const* target, float limit) {
  return path_count::SearchEntry(search, path, start, target, limit, nullptr);
}

// One input changed at a time: every variant is a question of its own, and asked again it is a repeat.
void TestOneInput(std::mt19937* random) {
  path_count::state.search = &FakeSearch;
  fake_found = true;
  Question base = MakeQuestion(random);
  while (base.start_costs.size() < 2 || base.target_costs.size() < 2 || !base.permissions.has_value()
         || base.permissions->pass.empty() || base.permissions->pass.size() == FACTIONS || base.permissions->stand.empty()
         || base.permissions->stand.size() == FACTIONS || base.permissions->regions.empty()
         || base.permissions->areas.empty() || base.point.has_value() || base.from == base.to) {
    base = MakeQuestion(random);
  }
  std::vector<std::pair<const char*, Question>> variants = {{"the base", base}};
  const auto vary = [&](const char* what, const auto& change) {
    Question varied = base;
    change(varied);
    variants.emplace_back(what, varied);
  };
  vary("the start's area", [](Question& q) { q.from = (q.from + 1) % REGIONS; });
  vary("the target's area", [](Question& q) { q.to = (q.to + 1) % REGIONS; });
  vary("the two areas exchanged", [](Question& q) { std::swap(q.from, q.to); });
  vary("the start's point", [](Question& q) { q.point = 0; });
  vary("another start's point", [](Question& q) { q.point = 1; });
  vary("the land mass byte", [](Question& q) { q.any_land_mass = !q.any_land_mass; });
  vary("the limit", [](Question& q) { q.limit = 1234; });
  vary("another limit", [](Question& q) { q.limit = 1235; });
  vary("a start cost", [](Question& q) { ++q.start_costs.begin()->second; });
  vary("the last start cost", [](Question& q) { ++q.start_costs.rbegin()->second; });
  vary("a start cost less", [](Question& q) { q.start_costs.erase(q.start_costs.begin()); });
  vary("a start cost at another point", [](Question& q) {
    uint32_t number = 0;
    while (q.start_costs.contains(number)) {
      ++number;
    }
    q.start_costs[number] = q.start_costs.begin()->second;
    q.start_costs.erase((number == q.start_costs.begin()->first) ? std::next(q.start_costs.begin()) : q.start_costs.begin());
  });
  vary("no start costs", [](Question& q) { q.start_costs.clear(); });
  vary("a target cost", [](Question& q) { ++q.target_costs.begin()->second; });
  vary("the last target cost", [](Question& q) { ++q.target_costs.rbegin()->second; });
  vary("the two cost lists exchanged", [](Question& q) { std::swap(q.start_costs, q.target_costs); });
  vary("no permission set", [](Question& q) { q.permissions.reset(); });
  vary("the standing check", [](Question& q) { q.permissions->stand_checked = !q.permissions->stand_checked; });
  vary("a faction to pass", [](Question& q) { Toggle(&q.permissions->pass, uint32_t{3}); });
  vary("the last faction to pass", [](Question& q) { Toggle(&q.permissions->pass, FACTIONS - 1); });
  vary("a faction to stand", [](Question& q) { Toggle(&q.permissions->stand, uint32_t{3}); });
  vary("a region", [](Question& q) { Toggle(&q.permissions->regions, uint16_t{17}); });
  vary("an area", [](Question& q) { Toggle(&q.permissions->areas, uint8_t{17}); });
  vary("another faction to pass", [](Question& q) { Exchange(&q.permissions->pass); });
  vary("another faction to stand", [](Question& q) { Exchange(&q.permissions->stand); });
  vary("another region", [](Question& q) { Exchange(&q.permissions->regions); });
  vary("another area", [](Question& q) { Exchange(&q.permissions->areas); });
  Clear();
  const path_count::Totals& totals = path_count::state.totals;
  for (size_t index = 0; index < variants.size(); ++index) {
    Ask(variants[index].second, random, &AskHook);
    Expect(totals.questions == index + 1 && totals.same == 0,
           (std::string("one input: a question of its own: ") + variants[index].first).c_str());
  }
  for (size_t index = 0; index < variants.size(); ++index) {
    Ask(variants[index].second, random, &AskHook);
    Expect(totals.questions == variants.size() && totals.same == index + 1 && totals.owners + totals.unexplained == 0,
           (std::string("one input: asked again: ") + variants[index].first).c_str());
  }
  // Another answer: nothing seen changed, then a region with another owner; an empty region's owner is not read.
  fake_node[path_count::RECORD_POINT / sizeof(void*)] = &fake_node;
  Ask(base, random, &AskHook);
  Expect(totals.unexplained == 1 && totals.owners == 0, "another way with every owner as before is unexplained");
  fake_found = false;
  campaign.settlements[2][1] = campaign.factions[(campaign.settlements[2][1] == campaign.factions[0].data()) ? 1 : 0].data();
  Ask(base, random, &AskHook);
  Expect(totals.unexplained == 1 && totals.owners == 1, "no way any more with another owner is the owners'");
  Ask(base, random, &AskHook);
  Expect(totals.same == variants.size() + 1 && totals.calls == (2 * variants.size()) + 3, "the newest answer is kept");
  // An owner change that changes no answer, then another answer without one: unexplained, not the owner's. Neither
  // the first repeat after the change nor another answer is time a memory keeps; the repeat after them is.
  const auto change_owner = [] {
    campaign.settlements[2][1] = campaign.factions[(campaign.settlements[2][1] == campaign.factions[0].data()) ? 1 : 0].data();
  };
  change_owner();
  path_count::state.search = &SlowSearch;
  const int64_t kept_before = totals.kept_ticks;
  Ask(base, random, &AskHook);
  Expect(totals.kept_ticks == kept_before, "a repeat after an owner change is no time a memory keeps");
  fake_found = true;
  Ask(base, random, &AskHook);
  Expect(totals.unexplained == 2 && totals.owners == 1, "another way after an owner change that changed nothing is unexplained");
  Ask(base, random, &AskHook);
  Expect(totals.kept_ticks > kept_before && totals.kept_ticks < totals.same_ticks, "a repeat with every owner as before is");
  fake_node = {};
}

ATTILA64_GAME_CALL void GameTurn(void* /*campaign*/) noexcept { ++turns_told; }
void TestTurns(std::mt19937* random) {
  path_count::state.search = &FakeSearch;
  Clear();
  path_count::state.end_turn = false;
  path_count::state.lines = 0;
  const Question question = MakeQuestion(random);
  const auto ask = [&](uint32_t times) {
    for (uint32_t index = 0; index < times; ++index) {
      Ask(question, random, &AskHook);
    }
  };
  const auto turn_of = [](bool player) {
    turn.faction[path_count::FACTION_IS_PLAYER] = (player ? 1 : 0);
    path_count::TurnEntry(turn.campaign.data());
  };
  path_count::state.turn_started = &GameTurn;
  turns_told = 0;
  log_lines.clear();
  ask(3);
  turn_of(false);
  ask(2);
  turn_of(false);
  ask(3);
  Expect(!LineHas("path count"), "turns: no line before the player's turn");
  const int64_t second = path_count::state.frequency;
  path_count::state.totals.search_ticks = 4 * second;
  path_count::state.totals.same_ticks = 3 * second;
  path_count::state.totals.kept_ticks = 2 * second;
  path_count::state.totals.own_ticks = second;
  turn_of(true);
  Expect(LineHas("path count: end turn 1: calls 5, questions 1, same 4, owners 0, unexplained 0, not kept 0, "
                 "search 4000.0 ms, same 3000.0 ms, kept 2000.0 ms, own 1000.0 ms, before 3"),
         "turns: the End Turn's line, the player's own questions beside it");
  ask(1);
  turn_of(false);
  log_lines.clear();
  ask(1);
  turn_of(true);
  Expect(LineHas("path count: end turn 2: calls 1, questions 1, same 0,") && LineHas(" ms, before 1"),
         "turns: the next End Turn starts from nothing");
  Expect(log_lines.size() == 1 && turns_told == 5, "turns: one line, and every turn goes on to the game");
}

// Eight threads at once, then more new questions than there is room for.
void TestThreadsAndRoom(std::mt19937* random) {
  path_count::state.search = &FakeSearch;
  Clear();
  const Question question = MakeQuestion(random);
  constexpr uint32_t THREADS = 8;
  constexpr uint32_t ASKS = 150000;
  // One made question, each thread with its own start record: only the area's address differs.
  static std::array<uint8_t, 0x30> model;
  static std::array<uint8_t, 0x30> model_target;
  Ask(question, random, [](void* search, void* path, const void* start, const void* const* target, float limit) {
    std::memcpy(model.data(), start, model.size());
    std::memcpy(model_target.data(), *target, model_target.size());
    return AskHook(search, path, start, target, limit);
  });
  const auto run = [](uint32_t first, uint32_t asks, uint32_t step) {
    std::array<uint8_t, 0x30> start = model;
    const void* target = model_target.data();
    PathList path;
    for (uint32_t index = 0; index < asks; ++index) {
      At<uint64_t>(start.data(), path_count::RECORD_AREA) = uint64_t{first} + (uint64_t{index} * step);
      path.count = 0;
      AskHook(campaign.map.data() + 0x18, &path, start.data(), &target, 1.0f);
    }
    std::free(path.nodes);
  };
  Clear();
  std::vector<std::thread> threads;
  for (uint32_t index = 0; index < THREADS; ++index) {
    threads.emplace_back(run, 0u, ASKS, 1u);
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  const path_count::Totals& totals = path_count::state.totals;
  Expect(totals.calls == uint64_t{THREADS} * ASKS && totals.questions == ASKS && totals.same == totals.calls - ASKS,
         "threads: every call is counted once");
  Clear();
  run(0, static_cast<uint32_t>(path_count::MOST_QUESTIONS) + 1000, 1);
  run(0, 5000, 1);
  Expect(totals.questions == path_count::MOST_QUESTIONS && totals.not_kept == 1000 && totals.same == 5000
             && totals.calls == totals.questions + 6000,
         "room: a full table keeps what it has and says what it could not keep");
}

// The game's own search, without and with the hook.
void TestGame() {
  std::mt19937 random(1222);
  const std::array<uint8_t, 5> entry = {0x55, 0x41, 0x57, 0x41, 0x56};
  const Owners owners = campaign.settlements;
  const std::vector<Step> script = MakeScript(&random, 20000);
  const std::vector<Answer> game = Play(script, owners, 1);
  campaign.settlements = owners;
  const path_count::Totals expected = Expected(script, game);
  const auto found = std::ranges::count(game, true, &Answer::found);
  const size_t longest = std::ranges::max(game, {}, [](const Answer& answer) { return answer.way.size(); }).way.size() / 2;
  std::printf("  the game's search: %zu asks, %lld ways, the longest %zu nodes; expected %s\n", game.size(),
              static_cast<long long>(found), longest, CountText(expected).c_str());
  Expect(found > 5000 && found < 19000 && longest >= 6 && expected.owners > 20 && expected.unexplained == 0,
         "game: the script has ways, no ways, long ways and answers another owner changed");
  path_count::state.search = reinterpret_cast<path_count::SearchFn>(
      FakeHook(path_count::SEARCH_SITE.address, entry.data(), entry.size(), reinterpret_cast<void*>(&path_count::SearchEntry)));
  Expect(path_count::state.search != nullptr, "game: the search is hooked");
  if (path_count::state.search == nullptr) return;
  Clear();
  Expect(Play(script, owners, 2) == game, "game: every answer and way is the game's, from lists in other places and shapes");
  std::printf("  counted %s\n", CountText(path_count::state.totals).c_str());
  Expect(SameCounts(path_count::state.totals, expected), "game: the counts are the ones worked out from the values");
  Expect(path_count::state.totals.search_ticks >= path_count::state.totals.same_ticks
             && path_count::state.totals.same_ticks > 0 && path_count::state.totals.own_ticks > 0,
         "game: the times add up");
  std::printf("  a call: search %.2f us, ours %.2f us (these maps)\n",
              static_cast<double>(path_count::state.totals.search_ticks) * 1e6 / static_cast<double>(path_count::state.frequency)
                  / static_cast<double>(expected.calls),
              static_cast<double>(path_count::state.totals.own_ticks) * 1e6 / static_cast<double>(path_count::state.frequency)
                  / static_cast<double>(expected.calls));
}

int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view variant) {
  std::mt19937 random(5);
  const Owners owners = campaign.settlements;
  const std::vector<Step> script = MakeScript(&random, 3000);
  const std::vector<Answer> game = Play(script, owners, 1);
  campaign.settlements = owners;
  const path_count::Totals expected = Expected(script, game);
  std::array<wchar_t, MAX_PATH> ini = {};
  GetModuleFileNameW(nullptr, ini.data(), MAX_PATH);
  std::wstring ini_path(ini.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  if (variant != L"off") {
    WritePrivateProfileStringW(INI_SECTION, path_count::INI_PATH_COUNT, L"1", ini_path.c_str());
  }
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  auto* const step_cost = reinterpret_cast<uint8_t*>(uintptr_t{path_count::CODE_RANGES[4].address});
  if (variant == L"foreign") step_cost[0x20] ^= 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0, "DLL: init");
  if (variant == L"foreign") step_cost[0x20] ^= 1;
  DeleteFileW(ini_path.c_str());
  plugin.game_started(&api);
  const bool on = variant == L"on";
  Expect(LineHas("path count: on") == on && LineHas("path count: DIFFERS") == (variant == L"foreign")
             && LineHas("path count: game code differs (0x1b99060+0x1b0)") == (variant == L"foreign")
             && LineHas("path count") == (variant != L"off"),
         "DLL: the start's line, and none without the key");
  for (const Site* const site : {&path_count::SEARCH_SITE, &path_count::TURN_SITE}) {
    const bool games_bytes = std::memcmp(reinterpret_cast<const void*>(uintptr_t{site->address} - SITE_MARGIN),
                                         site->window.data(), site->length + (2 * SITE_MARGIN))
                             == 0;
    Expect(games_bytes == !on && std::ranges::count(loader_sites, uintptr_t{site->address}) == (on ? 1 : 0),
           "DLL: the site is hooked with the key alone; without it nobody asks for it");
  }
  log_lines.clear();
  turns_told = 0;
  Ask(script[0].question, &random);
  StartTurn(false);
  Expect(Play(script, owners, 2) == game, "DLL: every answer and way is the game's");
  StartTurn(false);
  StartTurn(true);
  Expect(turns_told == 3, "DLL: every turn's start goes on in the game");
  Expect(LineHas("path count: end turn 1: " + CountText(expected)) == on && LineHas("path count") == on,
         "DLL: the End Turn's line with the expected counts, none without the hooks");
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* error) -> LONG {
    if (const DWORD code = error->ExceptionRecord->ExceptionCode; code >= EXCEPTION_ACCESS_VIOLATION && code != 0xe06d7363) {
      std::printf("FAIL: exception %#lx at %#llx, code at %#llx (exe %+lld)\n", code,
                  error->ExceptionRecord->ExceptionInformation[1], error->ContextRecord->Rip,
                  static_cast<long long>(error->ContextRecord->Rip - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
      TerminateProcess(GetCurrentProcess(), 1);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  path_count::state.entries = static_cast<path_count::Entry*>(VirtualAlloc(
      nullptr, path_count::ENTRY_COUNT * sizeof(path_count::Entry), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  path_count::state.frequency = frequency.QuadPart;
  const bool with_game = argc > 1;
  if (with_game) {
    GameImage image;
    if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
    WriteJump(GAME_MALLOC, reinterpret_cast<void*>(&GameMalloc));
    WriteJump(GAME_FREE, reinterpret_cast<void*>(&GameFree));
    WriteJump(GAME_AUTOSAVE, reinterpret_cast<void*>(&Autosave));
    WriteJump(GAME_FACTION_NAME, reinterpret_cast<void*>(&FactionName));
    for (const uintptr_t import : GAME_MUTEX_IMPORTS) {
      WriteJump(import, reinterpret_cast<void*>(&MutexCall));
    }
    std::memcpy(reinterpret_cast<void*>(SEARCH_STATES), SEARCH_STATE_VALUES.data(), sizeof(SEARCH_STATE_VALUES));
  }
  std::mt19937 random(1222);
  MakeCampaign(&random, with_game);
  MakeTurn();
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(api, argv[3], argv[4]);
  if (with_game) {
    Expect(battle_step::CheckCodeRanges(path_count::CODE_RANGES, {}, path_count::CODE_LINE, api)
               && CheckSite(path_count::SEARCH_SITE, FOREIGN).refusal == REFUSAL_NONE
               && CheckSite(path_count::TURN_SITE, FOREIGN).refusal == REFUSAL_NONE,
           "code: the game's file is the code that was read");
    TestGame();
  }
  TestOneInput(&random);
  TestTurns(&random);
  TestThreadsAndRoom(&random);
  std::printf("%s: %d checks, %d failure(s)%s\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures,
              (with_game ? "" : ", without the game's file"));
  return ((with_game || failures != 0) ? failures : EXIT_SKIPPED);
}
