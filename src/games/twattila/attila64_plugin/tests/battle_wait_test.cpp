/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The battle thread's stubs (game_code.hpp BARRICADE_SEARCH, STEP_AHEAD_UPDATE, STEP_AHEAD_ADVANCE, STEP_AHEAD_SQUADS)
// against the game's own code: the game's file is the referee, only the data around it is made up.
// battle_wait_test.exe <the game's Linux executable> [searches]
// battle_wait_test.exe <the game's Linux executable> dll <dll> <case>    the plugin DLL's own placement; cases: on, off,
//   no-key, changed, site-taken
// battle_wait_test.exe <the game's Linux executable> bench barricades <MB>
// battle_wait_test.exe <the game's Linux executable> bench <update | advance | squads> <MB> <bytes off a cache line>
//   <% of the fields read> <% switched off> <filler> [stub.bin ...]    raw code whose last four bytes are its jump back's
//   distance, an arm of its own each

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../game_code.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"
#include "stub_bed.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using Random = std::mt19937_64;

// A soldier and what hangs on him, by the game's offsets.
constexpr size_t MAN_BYTES = 0xac8;
constexpr size_t MAN_HOLDER = 0x18;  // -> + HOLDER_BATTLE: the battle
constexpr size_t HOLDER_BATTLE = 0x68;
constexpr size_t MAN_UP = 0x58;
constexpr size_t MAN_X = 0x78;
constexpr size_t MAN_Z = 0x80;
constexpr size_t MAN_RADIUS = 0x88;
constexpr size_t MAN_UNIT = 0x2f0;
constexpr size_t BATTLE_SQUARES = 0x108;  // the grid whose squares are read; the search asks the grid at + 8
constexpr size_t BATTLE_MANAGER = 0x128;
constexpr size_t MANAGER_BARRICADE_GROUPS = 0x25c;  // their count; + 4: their array
constexpr size_t GROUP_OBJECTS = 0x6c;              // the count; + 4: the array
constexpr size_t MANAGER_MEN = 0x3f4;               // the count; + 4: the array
constexpr size_t RECORD_BYTES = 0x30;
constexpr size_t RECORD_OWNER = 0x10;
constexpr size_t RECORD_NEXT = 0x20;
constexpr uint32_t KIND_OBJECT = 8;
constexpr size_t BARRICADE_BYTES = 0x240;
constexpr size_t BARRICADE_FLAGS = 0x18c;  // bit 0: destroyed
constexpr size_t BARRICADE_TYPE = 0x190;   // -> + 0x48 -> + 0x98: the state
constexpr size_t BARRICADE_ANSWER = 0x200;  // the made-up answer of the game's last question about it

// The game's list of squares and the code around the search.
constexpr uintptr_t SQUARE_LIST = 0x4c391b0;  // room, count, + 8: the array
constexpr uint32_t SQUARE_ROOM = 4096;
constexpr const Site& SEARCH = SITES[LABEL_BARRICADE_SEARCH_78D340];
constexpr uintptr_t SEARCH_START = 0x78d322;
constexpr uintptr_t SEARCH_FOUND = 0x78d4f9;  // r12: the barricade
constexpr uintptr_t SEARCH_NONE = 0x78d52a;   // behind the store that empties the list
constexpr uintptr_t GAME_ANSWER = 0xe22f10;
constexpr size_t FRAME_RADIUS = 0x24;
constexpr size_t FRAME_LINE = 0x50;

using GameTable = std::array<void*, 0x300 / 8>;

template <typename T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

// ---- the memory ----

// Men take slots of 3,072 bytes in a random order over `megabytes`; everything else comes from the front.
struct Arena {
  uint8_t* base = nullptr;
  size_t bytes = 0;
  size_t used = 0;
  std::vector<uint32_t> slots;
  size_t slots_taken = 0;
  uint8_t* men = nullptr;

  static constexpr size_t SLOT_BYTES = 3072;
  void Make(size_t front_bytes, size_t slot_count, Random* random) {
    if (base != nullptr) VirtualFree(base, 0, MEM_RELEASE);
    bytes = front_bytes;
    used = 0;
    slots_taken = 0;
    base = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, front_bytes + (slot_count * SLOT_BYTES) + PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (base == nullptr) {
      std::printf("FAIL: no memory for the made-up battle\n");
      ExitProcess(1);
    }
    men = base + front_bytes;
    slots.resize(slot_count);
    std::iota(slots.begin(), slots.end(), 0u);
    std::ranges::shuffle(slots, *random);
  }
  uint8_t* Take(size_t size) {
    uint8_t* taken = base + used;
    used += (size + 15) & ~size_t{15};
    if (used > bytes) {
      std::printf("FAIL: the made-up battle's memory is full\n");
      ExitProcess(1);
    }
    return taken;
  }
  uint8_t* TakeSlot(size_t shift) { return men + (size_t{slots[slots_taken++]} * SLOT_BYTES) + shift; }
  void Clear() {
    std::memset(base, 0, used);
    used = 0;
  }
};
Arena arena;

// ---- the barricade search ----

ATTILA64_GAME_CALL void* NoBarricade(void* /*object*/) { return nullptr; }
ATTILA64_GAME_CALL float BarricadeRadius(void* barricade) { return Field<float>(barricade, MAN_RADIUS); }
std::vector<void*> asked;
ATTILA64_GAME_CALL uintptr_t Answer(void* barricade, void* /*man*/, uint32_t /*own*/) {
  asked.push_back(barricade);
  return 0x5a5a5a00 | Field<uint8_t>(barricade, BARRICADE_ANSWER);
}
// The kind of barricade a unit may pass.
void* passed_type = nullptr;
ATTILA64_GAME_CALL void* PassedType(void* /*unit's object*/) { return passed_type; }
GameTable barricade_table = {};
GameTable other_table = {};
GameTable passing_table = {};

struct Battle {
  static constexpr uint32_t SHIFT = 7;
  static constexpr uint32_t ACROSS = 1u << SHIFT;
  static constexpr float SQUARE = 4.f;
  uint8_t* holder = nullptr;
  uint8_t* battle = nullptr;
  uint8_t* manager = nullptr;
  uint8_t** squares = nullptr;
  std::vector<uint8_t*> men;
  std::vector<uint8_t*> barricades;

  void Make() {
    holder = arena.Take(HOLDER_BATTLE + 8);
    battle = arena.Take(0x140);
    manager = arena.Take(0x400);
    uint8_t* grid = arena.Take(0x30);
    squares = reinterpret_cast<uint8_t**>(arena.Take(size_t{ACROSS} * ACROSS * 8));
    men.clear();
    barricades.clear();
    Put(holder, HOLDER_BATTLE, battle);
    Put(battle, BATTLE_SQUARES, grid);
    Put(battle, BATTLE_SQUARES + 8, grid);
    Put(battle, BATTLE_MANAGER, manager);
    Put(grid, 0, squares);
    Put(grid, 0x10, uint8_t{SHIFT});
    Put(grid, 0x18, ACROSS / 2);
    Put(grid, 0x1c, ACROSS - 1);
    Put(grid, 0x24, SQUARE * ACROSS / 2);
    Put(grid, 0x28, SQUARE);
    Put(grid, 0x2c, 1 / SQUARE);
  }
  // A record of `kind` in each square the object's circle touches, at the front of its chain.
  void Enter(uint8_t* object, uint32_t kind, uint32_t id) {
    const float radius = Field<float>(object, MAN_RADIUS);
    const auto square_of = [](float place) {
      return std::clamp(static_cast<int>(std::floor((place / SQUARE) + (ACROSS / 2))), 0, static_cast<int>(ACROSS) - 1);
    };
    for (int row = square_of(Field<float>(object, MAN_Z) - radius); row <= square_of(Field<float>(object, MAN_Z) + radius); ++row) {
      for (int column = square_of(Field<float>(object, MAN_X) - radius); column <= square_of(Field<float>(object, MAN_X) + radius);
           ++column) {
        uint8_t* record = arena.Take(RECORD_BYTES);
        uint8_t*& head = squares[(static_cast<size_t>(row) << SHIFT) + column];
        Put(record, 0, kind);
        Put(record, 4, id);
        Put(record, RECORD_OWNER, object);
        Put(record, RECORD_NEXT, head);
        head = record;
      }
    }
  }
  void Stand(uint8_t* object, const GameTable& table, float x, float z, float radius) {
    Put(object, 0, table.data());
    Put(object, MAN_HOLDER, holder);
    Put(object, MAN_X, x);
    Put(object, MAN_Z, z);
    Put(object, MAN_RADIUS, radius);
  }
  // The battle's groups of barricades: `sizes` barricades each.
  void OwnBarricades(const std::vector<uint32_t>& sizes) {
    uint8_t* groups = arena.Take((sizes.size() * 8) + 8);
    Put(manager, MANAGER_BARRICADE_GROUPS, static_cast<uint32_t>(sizes.size()));
    Put(manager, MANAGER_BARRICADE_GROUPS + 4, groups);
    for (size_t group_index = 0; group_index < sizes.size(); ++group_index) {
      uint8_t* group = arena.Take(0xa0);
      uint8_t* objects = arena.Take((size_t{sizes[group_index]} * 8) + 8);
      Put(groups, group_index * 8, group);
      Put(group, GROUP_OBJECTS, sizes[group_index]);
      Put(group, GROUP_OBJECTS + 4, objects);
      for (uint32_t index = 0; index < sizes[group_index]; ++index) {
        uint8_t* barricade = arena.Take(BARRICADE_BYTES);
        uint8_t* type = arena.Take(0x50);
        uint8_t* state = arena.Take(0xa0);
        Put(objects, size_t{index} * 8, barricade);
        Put(barricade, BARRICADE_TYPE, type);
        Put(type, 0x48, state);
        barricades.push_back(barricade);
      }
    }
  }
  static bool IsUp(const uint8_t* barricade) {
    return barricade[MAN_UP] != 0 && (barricade[BARRICADE_FLAGS] & 1) == 0;
  }
};

alignas(64) std::array<uint8_t, 0x400> frame = {};
uint8_t* const frame_rsp = frame.data() + 0x100;

// Code near the game that goes to `target` and touches no register and no flag; `counter` is counted up on the way.
uint8_t* Landing(uintptr_t target, uint64_t* counter = nullptr) {
  auto* code = static_cast<uint8_t*>(FakeCodeNearGame(64));
  uint8_t* at = code;
  if (counter != nullptr) {
    // push rax; mov rax, counter; inc qword [rax]; pop rax
    *at++ = 0x50;
    *at++ = 0x48;
    *at++ = 0xb8;
    Put(at, 0, counter);
    at += 8;
    for (const uint8_t byte : {0x48, 0xff, 0x00, 0x58}) *at++ = byte;
  }
  for (const uint8_t byte : {0xff, 0x25, 0x00, 0x00, 0x00, 0x00}) *at++ = byte;
  Put(at, 0, target);
  FlushInstructionCache(GetCurrentProcess(), code, 64);
  return code;
}
// The game's code at `address` goes to RunCodeEnd while this lives.
struct Land {
  uintptr_t address;
  std::array<uint8_t, 5> kept = {};
  explicit Land(uintptr_t at) : address(at) {
    static uint8_t* const landing = Landing(reinterpret_cast<uintptr_t>(&RunCodeEnd));
    std::memcpy(kept.data(), At(address), kept.size());
    std::array<uint8_t, 5> jump = {0xe9};
    Put(jump.data(), 1, static_cast<int32_t>(reinterpret_cast<intptr_t>(landing) - static_cast<intptr_t>(address + 5)));
    Write(address, jump.data(), jump.size());
  }
  ~Land() { Write(address, kept.data(), kept.size()); }
  Land(const Land&) = delete;
  Land& operator=(const Land&) = delete;
};

struct Found {
  uint64_t barricade = 0;
  uint32_t squares = 0;  // the list as the game's next code finds it
  std::vector<void*> asked;
  std::array<uint8_t, 0x300> frame = {};
  bool operator==(const Found&) const = default;
};
// The game's search of `man` along his line, from the load of the battle to the answer.
uint64_t Search(uint8_t* man, const std::array<float, 4>& line, Machine* machine) {
  machine->gpr[4] = reinterpret_cast<uintptr_t>(frame_rsp);
  machine->gpr[12] = 0;  // left alone on the way out with no squares
  machine->gpr[13] = reinterpret_cast<uintptr_t>(man);
  Put(machine->ymm[0].data(), 0, Field<float>(man, MAN_RADIUS));
  std::memcpy(frame_rsp + FRAME_LINE, line.data(), sizeof(line));
  Machine out;
  RunCode(machine, SEARCH_START, &out);
  return out.gpr[12];
}

void PrepareSearch() {
  static std::vector<uint64_t> squares(SQUARE_ROOM);
  Put(At(SQUARE_LIST), 0, SQUARE_ROOM);
  Put(At(SQUARE_LIST), 4, 0u);
  Put(At(SQUARE_LIST), 8, squares.data());
  WriteJump(GAME_ANSWER, reinterpret_cast<void*>(&Answer));
  barricade_table[0x80 / 8] = reinterpret_cast<void*>(uintptr_t{0xebb970});
  barricade_table[0x168 / 8] = reinterpret_cast<void*>(&BarricadeRadius);
  other_table[0x80 / 8] = reinterpret_cast<void*>(&NoBarricade);
  passing_table[0x80 / 8] = reinterpret_cast<void*>(&PassedType);
}

// What a battle's barricades are, all of one battle alike or each by chance.
enum Owned : uint8_t { NONE, NOT_PLACED, PLACED, DESTROYED, ON_AGAIN, MIXED, OWNED_COUNT };

void MakeSearchBattle(Battle* made, Owned owned, Random* random) {
  arena.Clear();
  const auto between = [random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(*random); };
  made->Make();
  std::vector<uint32_t> sizes;
  if (owned != NONE || (*random)() % 2 == 0) {
    sizes.resize(1 + ((*random)() % 4));
    for (uint32_t& size : sizes) size = ((owned == NONE) ? 0 : static_cast<uint32_t>((*random)() % 5));
  }
  made->OwnBarricades(sizes);
  passed_type = made->barricades.empty() ? nullptr : Field<void*>(made->barricades[0], BARRICADE_TYPE);
  std::vector<std::pair<uint8_t*, uint32_t>> objects;
  for (uint8_t* barricade : made->barricades) {
    const uint64_t noise = (*random)();
    const uint64_t kind = (owned == MIXED) ? (1 + ((*random)() % 4)) : owned;
    made->Stand(barricade, barricade_table, between(-24, 24), between(-24, 24), between(0.5f, 3));
    barricade[MAN_UP] = static_cast<uint8_t>((kind == NOT_PLACED) ? 0 : (1 + (noise % 254)));
    // A placed one that is on again after its group was told to remove it looks as any other.
    barricade[BARRICADE_FLAGS] = static_cast<uint8_t>(((noise >> 8) & 0xfe) | ((kind == DESTROYED) ? 1 : 0));
    barricade[BARRICADE_ANSWER] = static_cast<uint8_t>((noise >> 16) % 4 != 0);
    Put(Field<uint8_t*>(Field<uint8_t*>(barricade, BARRICADE_TYPE), 0x48), 0x98, static_cast<uint32_t>((noise >> 24) % 9));
    objects.emplace_back(barricade, KIND_OBJECT);
  }
  for (uint32_t index = 0; index < 60; ++index) {
    uint8_t* object = arena.Take(MAN_BYTES);
    const uint64_t noise = (*random)();
    made->Stand(object, other_table, between(-24, 24), between(-24, 24), between(0.2f, 1));
    object[MAN_UP] = static_cast<uint8_t>(noise % 8 != 0);
    objects.emplace_back(object, ((noise >> 8) % 8 == 0) ? 0x9000 : KIND_OBJECT);
    if (index < 20) {
      made->men.push_back(object);
      if ((noise >> 16) % 2 == 0) {
        // His unit, with or without a kind of barricade it may pass.
        uint8_t* unit = arena.Take(0x3400);
        const auto one = static_cast<uint32_t>((noise >> 24) % 3);
        Put(object, MAN_UNIT, unit);
        Put(unit, 0x2ff8, static_cast<uint32_t>((noise >> 28) % 2));
        Put(unit, 0x2ffc, one);
        Put(unit, 0x310 + (size_t{one} * 0x120), passing_table.data());
      }
    }
  }
  std::ranges::shuffle(objects, *random);
  for (uint32_t id = 0; const auto& [object, kind] : objects) made->Enter(object, kind, id++);
}

struct SearchCount {
  uint64_t searches = 0;
  uint64_t differ = 0;
  uint64_t found = 0;
  uint64_t wrong_calls = 0;  // the game's search run with no barricade up, or left out with one
};
SearchCount CompareSearches(uint64_t searches, std::span<const uint8_t> code, Random* random) {
  const std::array<Land, 2> lands = {Land(SEARCH_FOUND), Land(SEARCH_NONE)};
  static uint64_t game_calls = 0;
  static uint8_t* const to_call = Landing(game_code::BARRICADE_SEARCH_EXITS[0].target, &game_calls);
  uint8_t* stub = Place(code, game_code::BARRICADE_SEARCH_EXITS);
  Put(stub, game_code::BARRICADE_SEARCH_EXITS[0].rel32_offset,
      static_cast<int32_t>(to_call - (stub + game_code::BARRICADE_SEARCH_EXITS[0].rel32_offset + 4)));
  const SiteBytes game = GameBytes(SEARCH);
  const SiteBytes ours = JumpTo(SEARCH, stub);
  SearchCount count;
  Battle battle;
  while (count.searches < searches) {
    MakeSearchBattle(&battle, static_cast<Owned>((*random)() % OWNED_COUNT), random);
    const bool any_up = std::ranges::any_of(battle.barricades, &Battle::IsUp);
    for (uint32_t turn = 0; turn < 80; ++turn) {
      uint8_t* man = battle.men[turn % battle.men.size()];
      const float angle = std::uniform_real_distribution<float>(-3.2f, 3.2f)(*random);
      const float length = std::uniform_real_distribution<float>(0, 12)(*random);
      const std::array<float, 4> line = {Field<float>(man, MAN_X), Field<float>(man, MAN_Z),
                                         Field<float>(man, MAN_X) + (length * std::cos(angle)),
                                         Field<float>(man, MAN_Z) + (length * std::sin(angle))};
      Machine in;
      for (uint64_t& value : in.gpr) value = (*random)();
      std::array<Found, 2> results;
      const uint64_t calls_before = game_calls;
      for (size_t arm = 0; arm < 2; ++arm) {
        SetSite(SEARCH, (arm == 0) ? game : ours);
        frame.fill(0xcd);
        asked.clear();
        Put(At(SQUARE_LIST), 4, 0u);
        results[arm].barricade = Search(man, line, &in);
        results[arm].squares = Field<uint32_t>(At(SQUARE_LIST), 4);
        results[arm].asked = asked;
        std::memcpy(results[arm].frame.data(), frame_rsp + 0x20, results[arm].frame.size() - 0x20);
      }
      // What the walk writes on its way (its own words of the frame) dies with it; what stays is the line and the width.
      for (Found& result : results) std::memset(result.frame.data() + 0x10, 0, 0x20);
      count.differ += ((results[0] == results[1]) ? 0 : 1);
      count.found += ((results[0].barricade != 0) ? 1 : 0);
      count.wrong_calls += ((game_calls - calls_before == (any_up ? 1u : 0u)) ? 0 : 1);
      ++count.searches;
    }
  }
  SetSite(SEARCH, game);
  return count;
}

void TestSearch(uint64_t searches) {
  Random random(842);
  PrepareSearch();
  arena.Make(size_t{4} << 20, 1, &random);
  const SearchCount all = CompareSearches(searches, game_code::BARRICADE_SEARCH, &random);
  Expect(all.differ == 0, "barricade search: the game's barricade, its questions and its list of squares in every search");
  Expect(all.wrong_calls == 0, "barricade search: the game's search runs exactly where a barricade is up");
  Expect(all.found * 100 > all.searches, "barricade search: more than one search in a hundred finds one");
  std::printf("  searches: %llu, found: %llu, differ: %llu\n", all.searches, all.found, all.differ);
  // Planted faults: one byte each.
  struct Fault {
    const char* what;
    size_t offset;
    uint8_t was;
    uint8_t now;
    bool same_answers;  // slower alone: seen by the count of the game's searches
  };
  for (const Fault& fault : {Fault{"the last group is left out", 0x17, 0x01, 0x02, false},
                             Fault{"a group's last barricade is left out", 0x28, 0x01, 0x02, false},
                             Fault{"only one that is not placed counts", 0x34, 0x74, 0x75, false},
                             Fault{"only a destroyed one counts", 0x3e, 0x75, 0x74, false},
                             Fault{"one that is not placed counts too", 0x33, 0x00, 0xff, true}}) {
    std::vector<uint8_t> code(game_code::BARRICADE_SEARCH.begin(), game_code::BARRICADE_SEARCH.end());
    const bool there = code[fault.offset] == fault.was;
    code[fault.offset] = fault.now;
    const SearchCount planted = CompareSearches(20000, code, &random);
    const std::string text = std::string("barricade search, planted: ") + fault.what + ": seen";
    Expect(there && planted.wrong_calls != 0 && (planted.differ != 0) != fault.same_answers, text.c_str());
    std::printf("  %s: %llu answers differ, %llu calls wrong\n", fault.what, planted.differ, planted.wrong_calls);
  }
}

// ---- the early fetches ----

// The fields the three loops' work on a man waits for most (P1's samples; game_code.hpp), as each stub must name them.
constexpr std::array<uint32_t, 32> UPDATE_FIELDS = {0x0,   0x20,  0x58,  0x80,  0xa0,  0xf9,  0x12c, 0x19f, 0x1d4, 0x1f0, 0x238,
                                                    0x254, 0x280, 0x2cc, 0x2f0, 0x320, 0x340, 0x464, 0x4a8, 0x5a0, 0x5e0, 0x72c,
                                                    0x738, 0x7c0, 0x808, 0x870, 0x9b0, 0x9f0, 0xa3f, 0xa44, 0xa88, 0xac0};
constexpr std::array<uint32_t, 19> ADVANCE_FIELDS = {0x0,   0x20,  0x58,  0x80,  0xbc,  0xf9,  0x110, 0x154, 0x198, 0x1c5,
                                                     0x239, 0x24c, 0x2d0, 0x2e8, 0x330, 0x732, 0x838, 0xa00, 0xa88};
constexpr std::array<uint32_t, 7> SQUADS_FIELDS = {0x0, 0x28, 0x78, 0x98, 0xf9, 0x838, 0xa74};
constexpr uint32_t AHEAD = 2;

struct Loop {
  const char* name;
  const Site* site;
  std::span<const uint8_t> stub;
  std::span<const game_code::StubExit> exits;
  std::span<const uint32_t> fields;
  uint32_t free_registers;  // the stub may change these
  bool flags;               // the game reads the site's flags
  uintptr_t loop_start;     // the bench enters the game's loop here
  uintptr_t loop_end;
};
constexpr uint32_t Bits(std::initializer_list<uint32_t> registers) {
  uint32_t bits = 0;
  for (const uint32_t one : registers) bits |= 1u << one;
  return bits;
}
const std::array<Loop, 3> LOOPS = {{
    {.name = "update", .site = &SITES[LABEL_STEP_AHEAD_5DD5E0], .stub = game_code::STEP_AHEAD_UPDATE,
     .exits = game_code::STEP_AHEAD_UPDATE_EXITS, .fields = UPDATE_FIELDS, .free_registers = Bits({2, 8, 9, 10}), .flags = true,
     .loop_start = 0x5dd5bd, .loop_end = 0x5dd60c},
    {.name = "advance", .site = &SITES[LABEL_STEP_AHEAD_5DF7C0], .stub = game_code::STEP_AHEAD_ADVANCE,
     .exits = game_code::STEP_AHEAD_ADVANCE_EXITS, .fields = ADVANCE_FIELDS, .free_registers = Bits({2, 8, 9, 10}), .flags = true,
     .loop_start = 0x5df7a1, .loop_end = 0x5df7ec},
    {.name = "squads", .site = &SITES[LABEL_STEP_AHEAD_70FF60], .stub = game_code::STEP_AHEAD_SQUADS,
     .exits = game_code::STEP_AHEAD_SQUADS_EXITS, .fields = SQUADS_FIELDS, .free_registers = Bits({2, 8}), .flags = false,
     .loop_start = 0x70ff3f, .loop_end = 0x70fff9},
}};

// While `watched` code runs, each prefetch in it is an illegal instruction of the same length: the handler notes the
// address it names and goes on behind it. A read past the end of memory there ends the run instead of the test.
std::span<uint8_t> watched;
std::vector<uint64_t> fetched;
uint32_t faults = 0;
LONG CALLBACK OnWatched(EXCEPTION_POINTERS* error) {
  CONTEXT* context = error->ContextRecord;
  const uintptr_t offset = context->Rip - reinterpret_cast<uintptr_t>(watched.data());
  if (offset >= watched.size()) return EXCEPTION_CONTINUE_SEARCH;
  if (error->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
    ++faults;
    context->Rip = reinterpret_cast<uintptr_t>(&RunCodeEnd);
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  const uint8_t* at = watched.data() + offset;
  if (error->ExceptionRecord->ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION || at[0] != 0x41 || at[1] != 0x0f || at[2] != 0x0b) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  // [r8 to r15 + distance]
  const std::array<uint64_t, 8> bases = {context->R8, context->R9, context->R10, context->R11,
                                         context->R12, context->R13, context->R14, context->R15};
  const uint8_t mode = at[3] >> 6;
  int32_t distance = 0;
  if (mode == 1) distance = static_cast<int8_t>(at[4]);
  if (mode == 2) std::memcpy(&distance, at + 4, sizeof(distance));
  fetched.push_back(bases[at[3] & 7] + distance);
  context->Rip += (mode == 0) ? 4 : ((mode == 1) ? 5 : 8);
  return EXCEPTION_CONTINUE_EXECUTION;
}

struct AheadCount {
  uint64_t places = 0;
  uint64_t differ = 0;
  uint64_t wrong_fetches = 0;
  uint64_t fetches = 0;
  uint32_t faults = 0;
};
// One man of a list in each run, by the site's own instructions and by `code` in front of the jump back.
AheadCount CompareAhead(const Loop& loop, std::vector<uint8_t> code, uint32_t rounds, Random* random) {
  const Land land(loop.site->address + loop.site->length);
  for (size_t offset = 0; offset + 3 < code.size(); ++offset) {
    if (code[offset] == 0x41 && code[offset + 1] == 0x0f && code[offset + 2] == 0x18) code[offset + 2] = 0x0b;
  }
  const game_code::StubExit back = {.rel32_offset = static_cast<uint16_t>(code.size() - 4), .target = loop.exits[0].target};
  uint8_t* stub = Place(code, std::span(&back, 1));
  watched = {stub, code.size()};
  faults = 0;
  void* const handler = AddVectoredExceptionHandler(1, &OnWatched);
  // Objects of the sizes such a list holds, each ending where memory ends.
  static const std::vector<uint8_t*> objects = [] {
    std::vector<uint8_t*> made;
    for (uint32_t index = 0; index < 48; ++index) {
      made.push_back(EndsAtPage(std::array<size_t, 4>{MAN_BYTES, 368, 440, 576}[index % 4]));
      made.back()[MAN_UP] = static_cast<uint8_t>((index % 3) * 0x7f);
    }
    return made;
  }();
  static const std::vector<uint8_t*> lists = [] {
    std::vector<uint8_t*> made;
    for (size_t count = 1; count <= 12; ++count) made.push_back(EndsAtPage(count * 8));
    return made;
  }();
  const SiteBytes game = GameBytes(*loop.site);
  AheadCount result;
  for (uint32_t round = 0; round < rounds; ++round) {
    const uint32_t count = 1 + (round % 12);
    uint8_t* list = lists[count - 1];
    for (uint32_t place = 0; place < count; ++place) Put(list, size_t{place} * 8, objects[(*random)() % objects.size()]);
    for (uint32_t place = 0; place < count; ++place) {
      Machine in;
      for (uint64_t& value : in.gpr) value = (*random)();
      for (auto& value : in.ymm) Put(value.data(), 0, (*random)());
      std::array<uint8_t, 0x18> holder = {};
      Put(holder.data(), 0xc, count);
      Put(holder.data(), 0x10, list);
      in.gpr[4] = reinterpret_cast<uintptr_t>(frame_rsp);
      const uintptr_t at = reinterpret_cast<uintptr_t>(list) + (size_t{place} * 8);
      if (loop.site->address == SITES[LABEL_STEP_AHEAD_5DD5E0].address) {
        in.gpr[3] = at;
        in.gpr[1] = reinterpret_cast<uintptr_t>(list);
        in.gpr[0] = count;
      } else if (loop.site->address == SITES[LABEL_STEP_AHEAD_5DF7C0].address) {
        in.gpr[3] = at;
        in.gpr[0] = reinterpret_cast<uintptr_t>(list);
        in.gpr[5] = count;
      } else {
        in.gpr[5] = at;
        in.gpr[0] = reinterpret_cast<uintptr_t>(holder.data());
      }
      std::array<Machine, 2> outs;
      std::array<std::array<uint8_t, 0x300>, 2> frames;
      const uint32_t faults_before = faults;
      for (size_t arm = 0; arm < 2; ++arm) {
        SetSite(*loop.site, (arm == 0) ? game : JumpTo(*loop.site, stub));
        frame.fill(0xcd);
        fetched.clear();
        RunCode(&in, loop.site->address, &outs[arm]);
        std::memcpy(frames[arm].data(), frame_rsp, frames[arm].size());
      }
      bool same = frames[0] == frames[1] && faults == faults_before && (!loop.flags || outs[0].flags == outs[1].flags);
      for (uint32_t reg = 0; reg < 16; ++reg) {
        same = same && ((loop.free_registers >> reg) % 2 != 0 || outs[0].gpr[reg] == outs[1].gpr[reg])
               && std::equal(outs[0].ymm[reg].begin(), outs[0].ymm[reg].begin() + 16, outs[1].ymm[reg].begin());
      }
      std::vector<uint64_t> expected;
      if (place + AHEAD < count) {
        for (const uint32_t field : loop.fields) expected.push_back(Field<uint64_t>(list, size_t{place + AHEAD} * 8) + field);
      }
      result.differ += (same ? 0 : 1);
      result.wrong_fetches += ((fetched == expected) ? 0 : 1);
      result.fetches += expected.size();
      ++result.places;
    }
  }
  RemoveVectoredExceptionHandler(handler);
  watched = {};
  SetSite(*loop.site, game);
  result.faults = faults;
  return result;
}

void TestAhead() {
  Random random(843);
  for (const Loop& loop : LOOPS) {
    const std::vector<uint8_t> shipped(loop.stub.begin(), loop.stub.end());
    const auto expect = [&loop](bool ok, const char* what) {
      const std::string text = std::string("early fetch, ") + loop.name + ": " + what;
      Expect(ok, text.c_str());
    };
    const AheadCount all = CompareAhead(loop, shipped, 6000, &random);
    expect(all.differ == 0 && all.faults == 0, "the game's registers, flags and frame behind the site, no read past a list");
    expect(all.wrong_fetches == 0 && all.fetches > 10000, "the table's fields of the man two places on, and none at the end");
    std::printf("  %s: %llu places, %llu fetches\n", loop.name, all.places, all.fetches);
    // Planted faults. The test of the list's end is cmp r8, rdx (49 39 d0) and a jump behind it.
    const std::array<uint8_t, 3> end_test = {0x49, 0x39, 0xd0};
    std::vector<uint8_t> endless = shipped;
    const auto jump = std::ranges::search(endless, end_test).end();
    expect(jump != endless.end() && (jump[0] == 0x73 || (jump[0] == 0x0f && jump[1] == 0x83)), "the end test is where it was");
    std::fill_n(jump, ((jump[0] == 0x73) ? 2 : 6), uint8_t{0x90});
    expect(CompareAhead(loop, endless, 240, &random).faults != 0, "planted, no test of the list's end: seen");
    if (loop.flags) {
      std::vector<uint8_t> flags = shipped;
      const std::array<uint8_t, 4> add = {0x49, 0x83, 0xc0, 0x01};  // add r8, 1 behind the compare
      flags.insert(flags.end() - 5, add.begin(), add.end());
      expect(CompareAhead(loop, flags, 240, &random).differ != 0, "planted, a sum behind the site's compare: seen");
    }
  }
  // A stub at the other loop's place, whose list and count stand in other registers.
  Loop swapped = LOOPS[1];
  swapped.fields = LOOPS[0].fields;
  const AheadCount wrong = CompareAhead(swapped, {LOOPS[0].stub.begin(), LOOPS[0].stub.end()}, 240, &random);
  Expect(wrong.wrong_fetches != 0 || wrong.faults != 0, "early fetch, planted: the update's stub in the advance loop: seen");
}

// ---- the benches ----

struct Arm {
  std::string name;
  SiteBytes bytes = {};
  std::vector<double> samples;
  uint64_t sum = 0;
};
std::vector<Arm> MakeArms(const Site& site, std::span<const uint8_t> shipped, std::span<const game_code::StubExit> exits, int first,
                          int argc, wchar_t** argv) {
  std::vector<Arm> arms = {{.name = "game", .bytes = GameBytes(site)}, {.name = "game again", .bytes = GameBytes(site)}};
  arms.push_back({.name = "ours", .bytes = JumpTo(site, Place(shipped, exits))});
  for (int index = first; index < argc; ++index) {
    std::ifstream file(argv[index], std::ios::binary);
    const std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::wstring_view name(argv[index]);
    name.remove_prefix(name.find_last_of(L"\\/") + 1);
    if (code.size() < 5) continue;
    const game_code::StubExit back = {.rel32_offset = static_cast<uint16_t>(code.size() - 4), .target = exits[0].target};
    arms.push_back({.name = std::string(name.begin(), name.end()), .bytes = JumpTo(site, Place(code, std::span(&back, 1)))});
  }
  return arms;
}
// Every arm once a round, in turn; the caches hold another memory before each. `run` gives a sum of what it read.
template <typename Run>
int TimeArms(const Site& site, std::vector<Arm>* arms, uint32_t rounds, size_t units, Run run) {
  SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << 14);
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  std::vector<uint64_t> other((size_t{160} << 20) / 8);
  uint64_t kept = 0;
  bool equal = true;
  for (uint32_t round = 0; round <= rounds; ++round) {
    for (size_t turn = 0; turn < arms->size(); ++turn) {
      Arm& arm = (*arms)[(turn + round) % arms->size()];
      for (size_t index = 0; index < other.size(); index += 8) kept += other[index]++;
      SetSite(site, arm.bytes);
      LARGE_INTEGER begin;
      LARGE_INTEGER end;
      QueryPerformanceCounter(&begin);
      arm.sum = run();
      QueryPerformanceCounter(&end);
      // The first round warms up.
      if (round != 0) {
        arm.samples.push_back(static_cast<double>(end.QuadPart - begin.QuadPart) * 1e9 / static_cast<double>(frequency.QuadPart)
                              / static_cast<double>(units));
      }
    }
    equal = equal && std::ranges::all_of(*arms, [arms](const Arm& arm) { return arm.sum == (*arms)[0].sum; });
  }
  const auto at = [](Arm* arm, double part) {
    std::ranges::sort(arm->samples);
    return arm->samples[static_cast<size_t>(part * static_cast<double>(arm->samples.size() - 1))];
  };
  const double base = at(&(*arms)[0], 0.5);
  const double floor = std::max({std::abs(at(&(*arms)[1], 0.5) - base), (at(&(*arms)[0], 0.75) - at(&(*arms)[0], 0.25)) / 2,
                                 (at(&(*arms)[1], 0.75) - at(&(*arms)[1], 0.25)) / 2});
  for (Arm& arm : *arms) {
    const double median = at(&arm, 0.5);
    std::printf("  %-20s p10 %8.1f  median %8.1f  p90 %8.1f ns | %+7.1f ns %+6.1f %%\n", arm.name.c_str(), at(&arm, 0.1), median,
                at(&arm, 0.9), median - base, 100 * (median / base - 1));
  }
  const double gain = base - at(&(*arms)[2], 0.5);
  std::printf("  floor %.1f ns, ours %s, sums %s (%llu)\n", floor, (gain > floor) ? "UNDER THE GAME" : "not under the game",
              equal ? "equal" : "DIFFER", kept % 10);
  return equal ? 0 : 1;
}

constexpr uint32_t BENCH_MEN = 47355;  // the stress replay's objects

int BenchSearch(size_t megabytes) {
  Random random(842);
  PrepareSearch();
  const std::array<Land, 2> lands = {Land(SEARCH_FOUND), Land(SEARCH_NONE)};
  int result = 0;
  for (const Owned owned : {NONE, NOT_PLACED, PLACED}) {
    arena.Make(size_t{32} << 20, std::max<size_t>(BENCH_MEN, (megabytes << 20) / Arena::SLOT_BYTES), &random);
    Battle battle;
    battle.Make();
    // Units of men who stand side by side; the list goes from neighbour to neighbour, their memory does not.
    constexpr uint32_t ROW = 218;
    std::vector<std::array<float, 4>> lines;
    std::uniform_real_distribution<float> nudge(-0.5f, 0.5f);
    for (uint32_t index = 0; index < BENCH_MEN; ++index) {
      uint8_t* man = arena.TakeSlot(0);
      battle.Stand(man, other_table, (static_cast<float>(index % ROW) * 1.8f) - 196 + nudge(random),
                   (static_cast<float>(index / ROW) * 1.8f) - 196 + nudge(random), 0.4f);
      man[MAN_UP] = 1;
      battle.men.push_back(man);
      lines.push_back({Field<float>(man, MAN_X), Field<float>(man, MAN_Z), Field<float>(man, MAN_X) + 2 + nudge(random),
                       Field<float>(man, MAN_Z) + 2 + nudge(random)});
      battle.Enter(man, KIND_OBJECT, index);
    }
    battle.OwnBarricades((owned == NONE) ? std::vector<uint32_t>{} : std::vector<uint32_t>(12, 5));
    for (uint8_t* barricade : battle.barricades) battle.Stand(barricade, barricade_table, 250, 250, 1);
    // One is up, the last the stub looks at, on nobody's path.
    if (owned == PLACED) battle.barricades[0][MAN_UP] = 1;
    std::printf("barricades, %s, %zu MB: ns a search\n",
                (owned == NONE) ? "none owned" : ((owned == PLACED) ? "60 owned, one up" : "60 owned, none placed"), megabytes);
    std::vector<Arm> arms = MakeArms(SEARCH, game_code::BARRICADE_SEARCH, game_code::BARRICADE_SEARCH_EXITS, 0, 0, nullptr);
    uint32_t step = 0;
    Machine in;
    result += TimeArms(SEARCH, &arms, 48, BENCH_MEN / 8, [&] {
      uint64_t sum = 0;
      // Every eighth man a step; the same eighth for each arm of a round.
      const uint32_t part = (step++ / static_cast<uint32_t>(arms.size())) % 8;
      for (uint32_t index = 0; index < BENCH_MEN / 8; ++index) {
        const uint32_t man = (index * 8) + part;
        sum += Search(battle.men[man], lines[man], &in);
      }
      return sum;
    });
  }
  SetSite(SEARCH, GameBytes(SEARCH));
  return result;
}

// The work of one man in a loop: `fields` read as the made-up share of them says, `filler` steps of work behind each.
struct Work {
  std::span<const uint32_t> fields;
  std::vector<uint64_t> read;  // a bit for each field, by the man's place
  uint32_t filler = 0;
  size_t next = 0;
  uint64_t state = 0;
} work;
template <size_t BYTES>
ATTILA64_GAME_CALL void WorkOn(uint8_t* object) {
  uint64_t state = work.state;
  const uint64_t read = work.read[work.next++];
  for (size_t index = 0; index < work.fields.size(); ++index) {
    if ((read >> index) % 2 != 0 && work.fields[index] < BYTES) state ^= object[work.fields[index]];
    for (uint32_t step = 0; step < work.filler; ++step) {
      state ^= state << 13;
      state ^= state >> 7;
      state ^= state << 17;
    }
  }
  work.state = state;
}
ATTILA64_GAME_CALL void* SquadVehicle(uint8_t* man) {
  WorkOn<MAN_BYTES>(man);
  return nullptr;
}
ATTILA64_GAME_CALL void SquadAppend(void* /*list*/, const uint64_t* values) { work.state += values[0] ^ values[3]; }

int BenchLoop(const Loop& loop, int argc, wchar_t** argv) {
  const auto number = [argc, argv](int index, int fallback) { return (argc > index) ? _wtoi(argv[index]) : fallback; };
  const auto megabytes = static_cast<size_t>(number(4, 131));
  const auto shift = static_cast<size_t>(number(5, 0));
  const int share = number(6, 100);
  const int off = number(7, 0);
  Random random(843);
  work.filler = static_cast<uint32_t>(number(8, 10));
  work.fields = loop.fields;
  arena.Make(size_t{8} << 20, std::max<size_t>(BENCH_MEN, (megabytes << 20) / Arena::SLOT_BYTES), &random);
  static GameTable man_table = {};
  static GameTable small_table = {};
  man_table[0x20 / 8] = reinterpret_cast<void*>(&WorkOn<MAN_BYTES>);
  man_table[0x28 / 8] = man_table[0x20 / 8];
  man_table[0x38 / 8] = reinterpret_cast<void*>(uintptr_t{0x7e4b20});
  man_table[0xb0 / 8] = reinterpret_cast<void*>(uintptr_t{0x7e4bb0});
  small_table[0x20 / 8] = reinterpret_cast<void*>(&WorkOn<368>);
  small_table[0x28 / 8] = small_table[0x20 / 8];
  uint8_t* manager = arena.Take(0x400);
  uint8_t* list = arena.Take(size_t{BENCH_MEN} * 8);
  const bool squads = loop.site->address == SITES[LABEL_STEP_AHEAD_70FF60].address;
  for (uint32_t index = 0; index < BENCH_MEN; ++index) {
    uint8_t* man = arena.TakeSlot(shift);
    const uint64_t noise = random();
    Put(man, 0, ((squads || noise % 20 != 0) ? man_table : small_table).data());
    man[MAN_UP] = static_cast<uint8_t>(static_cast<int>((noise >> 8) % 100) >= off);
    Put(man, MAN_HOLDER, noise);
    Put(list, size_t{index} * 8, man);
  }
  work.read.resize(BENCH_MEN);
  for (uint64_t& read : work.read) {
    read = 0;
    for (size_t index = 0; index < work.fields.size(); ++index) {
      read |= uint64_t{static_cast<int>(random() % 100) < share} << index;
    }
  }
  Put(manager, MANAGER_MEN, BENCH_MEN);
  Put(manager, MANAGER_MEN + 4, list);
  WriteJump(0x795d50, reinterpret_cast<void*>(&SquadVehicle));
  WriteJump(0x746420, reinterpret_cast<void*>(&SquadAppend));
  const Land land(loop.loop_end);
  std::printf("%s, %zu MB, %zu off a line, %d %% of the fields, %d %% off, filler %u: ns a man\n", loop.name, megabytes, shift, share,
              off, work.filler);
  std::vector<Arm> arms = MakeArms(*loop.site, loop.stub, loop.exits, 9, argc, argv);
  const int result = TimeArms(*loop.site, &arms, 20, BENCH_MEN, [&] {
    work.next = 0;
    work.state = 88172645463325252;
    Machine in;
    Machine out;
    in.gpr[4] = reinterpret_cast<uintptr_t>(frame_rsp);
    if (squads) {
      // Squads of 160 men.
      for (uint32_t first = 0; first < BENCH_MEN; first += 160) {
        std::array<uint8_t, 0x18> holder = {};
        std::array<uint8_t, 0x20> squad = {};
        Put(holder.data(), 0xc, std::min(BENCH_MEN - first, 160u));
        Put(holder.data(), 0x10, list + (size_t{first} * 8));
        Put(squad.data(), 0x10, holder.data());
        in.gpr[15] = reinterpret_cast<uintptr_t>(squad.data());
        RunCode(&in, loop.loop_start, &out);
      }
    } else {
      in.gpr[15] = reinterpret_cast<uintptr_t>(manager);
      RunCode(&in, loop.loop_start, &out);
    }
    return work.state;
  });
  SetSite(*loop.site, GameBytes(*loop.site));
  return result;
}

// ---- the plugin's own placement ----

struct Switch {
  const char* words;
  const wchar_t* key;
  int without_key;
  std::vector<const Site*> sites;
  uintptr_t changed;  // a byte of the first site's held code
};
int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view name) {
  const std::array<Switch, 2> switches = {{
      {"barricade search", INI_BARRICADE_SEARCH, BARRICADE_SEARCH_DEFAULT, {&SEARCH}, 0x78d350},
      {"step ahead", INI_STEP_AHEAD, STEP_AHEAD_DEFAULT, {LOOPS[0].site, LOOPS[1].site, LOOPS[2].site}, 0x5dd609},
  }};
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  std::wstring ini_path(exe.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  if (name != L"no-key") {
    for (const Switch& one : switches) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, one.key, ((name == L"off") ? L"0" : L"1"), ini_path.c_str());
    }
  }
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0, "DLL: init");
  DeleteFileW(ini_path.c_str());
  const auto standing = [](const Switch& one) {
    return static_cast<size_t>(std::ranges::count_if(one.sites, [](const Site* site) { return Standing(*site) != GameBytes(*site); }));
  };
  for (const Switch& one : switches) {
    const bool on = (name == L"no-key") ? (one.without_key != 0) : (name != L"off");
    const size_t places = one.sites.size();
    const std::string line = std::string(one.words) + ": " + (on ? "on, " + std::to_string(places) : "off, 0") + " of "
                             + std::to_string(places) + " places" + (on ? "" : " (its key is 0)");
    Expect(standing(one) == (on ? places : 0) && LineWith(line),
           "DLL: our jumps stand on a switch's sites with its key alone, and its line says so");
  }
  // A byte of the game's code behind a site changes after our init, as another party's patch would; or a site itself.
  if (name == L"changed") {
    for (const Switch& one : switches) *At(one.changed) ^= 0x01;
  }
  const SiteBytes taken = {0xe9, 0x10, 0x20, 0x30, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
  if (name == L"site-taken") SetSite(SEARCH, taken);
  log_lines.clear();
  plugin.game_started(&api);
  if (name == L"changed") {
    Expect(standing(switches[0]) == 0 && standing(switches[1]) == 2 && LineWith("barricade search: off, the game code at")
               && LineWith("step ahead update: off, the game code at"),
           "DLL: held code changed by the game's start: that site has the game's bytes back");
    for (const Switch& one : switches) *At(one.changed) ^= 0x01;
  }
  Expect(LineWith("changed after we patched it") == (name == L"site-taken"), "DLL: a site another party took is named");
  if (name == L"site-taken") {
    Expect(std::memcmp(Standing(SEARCH).data(), taken.data(), SEARCH.length) == 0, "DLL: and left alone");
  }
  if (name == L"on") {
    // The jumps the DLL wrote, run once: the same answers as the game's.
    Random random(7);
    const SiteBytes ours = Standing(SEARCH);
    PrepareSearch();
    arena.Make(size_t{4} << 20, 1, &random);
    const std::array<Land, 2> lands = {Land(SEARCH_FOUND), Land(SEARCH_NONE)};
    Battle battle;
    uint64_t differ = 0;
    uint64_t found = 0;
    for (uint32_t round = 0; round < 600; ++round) {
      MakeSearchBattle(&battle, static_cast<Owned>(round % OWNED_COUNT), &random);
      for (uint8_t* man : battle.men) {
        const std::array<float, 4> line = {Field<float>(man, MAN_X), Field<float>(man, MAN_Z), Field<float>(man, MAN_X) + 5,
                                           Field<float>(man, MAN_Z) - 4};
        Machine in;
        SetSite(SEARCH, GameBytes(SEARCH));
        const uint64_t first = Search(man, line, &in);
        // The next code of the game empties the list on this way too.
        Put(At(SQUARE_LIST), 4, 0u);
        SetSite(SEARCH, ours);
        differ += ((Search(man, line, &in) == first) ? 0 : 1);
        Put(At(SQUARE_LIST), 4, 0u);
        found += ((first != 0) ? 1 : 0);
      }
    }
    Expect(differ == 0 && found > 100, "DLL: the barricade search as placed gives the game's answers");
  }
  for (const std::string& line : log_lines) {
    if (line.find("barricade search") != std::string::npos || line.find("step ahead") != std::string::npos) {
      std::printf("  %s\n", line.c_str());
    }
  }
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  AddVectoredExceptionHandler(0, [](EXCEPTION_POINTERS* error) -> LONG {
    const DWORD code = error->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_BREAKPOINT || code == EXCEPTION_ILLEGAL_INSTRUCTION) {
      std::printf("FAIL: exception %#lx at %#llx (address %#llx)\n", code, error->ContextRecord->Rip,
                  static_cast<unsigned long long>(error->ExceptionRecord->ExceptionInformation[1]));
      TerminateProcess(GetCurrentProcess(), code);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  if (argc < 2) {
    std::printf("SKIPPED: battle_wait_test.exe <game ELF> [searches | dll <dll> <case> | bench ...]\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  const std::wstring_view mode = (argc > 2) ? argv[2] : L"";
  if (mode == L"bench") {
    const std::wstring_view what = (argc > 3) ? argv[3] : L"";
    if (what == L"barricades") return BenchSearch(static_cast<size_t>((argc > 4) ? _wtoi(argv[4]) : 131));
    for (const Loop& loop : LOOPS) {
      if (what == std::wstring(loop.name, loop.name + std::strlen(loop.name))) return BenchLoop(loop, argc, argv);
    }
    std::printf("FAIL: no such bench\n");
    return 1;
  }
  if (mode == L"dll" && argc > 4) {
    const LoaderApi api = MakeApi("", GAME_HI_MIN);
    TestDll(api, argv[3], argv[4]);
  } else {
    Expect(game_code::BARRICADE_SEARCH_EXITS[0].target == 0x78d345 && game_code::BARRICADE_SEARCH_EXITS[1].target == 0x78d34a,
           "barricade search: on to the game's call, or behind it");
    TestSearch(mode.empty() ? 1000000 : static_cast<uint64_t>(_wtoi64(argv[2])));
    TestAhead();
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
